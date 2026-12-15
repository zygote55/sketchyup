#include "app/native_mcp.hpp"
#include "app/inspection_service.hpp"
#include "app/viewport.hpp"
#include "automation/compact_mcp.hpp"
#include "automation/inspection_validation.hpp"
#include "automation/local_mcp.hpp"
#include "automation/mcp.hpp"
#include "automation/native_proposal.hpp"
#include "automation/proposal_comparison.hpp"
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QScopeGuard>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <poll.h>
#include <utility>
namespace sketchy {
namespace {
QJsonArray nativeTools() {
    QJsonArray tools;
    for (const auto &value : sessionCapabilities()["operations"].toArray()) {
        const auto entry = value.toObject();
        if (entry["name"] == "session.describe")
            tools.append(QJsonObject{
                {"name", entry["name"]},
                {"description", "session.describe: shared versioned SketchyUp operation"},
                {"inputSchema", entry["parameters"]},
                {"annotations", QJsonObject{{"readOnlyHint", true},
                                            {"destructiveHint", false},
                                            {"idempotentHint", false},
                                            {"openWorldHint", false}}}});
    }
    for (const auto &value : desktopInspectionCapabilities()["queries"].toArray()) {
        const auto entry = value.toObject();
        if (entry["name"] == "view.capture")
            continue;
        tools.append(
            QJsonObject{{"name", entry["name"]},
                        {"description",
                         entry["name"].toString() + ": inspect the explicitly bound native window"},
                        {"inputSchema", entry["parameters"]},
                        {"annotations", QJsonObject{{"readOnlyHint", true},
                                                    {"destructiveHint", false},
                                                    {"idempotentHint", false},
                                                    {"openWorldHint", false}}}});
    }
    return tools;
}
// These are the named modeling commands consented to by starting Propose.
const QStringList &proposalCommands() {
    static const QStringList commands{"geometry.face", "geometry.translate",
                                      "assembly.window.resize", "material.create",
                                      "wall.slide", "wall.opening.set", "layout.distribute",
                                      "assert.measurement"};
    return commands;
}

QJsonObject closedSchema(QJsonObject properties, QJsonArray required = {}) {
    return {{"type", "object"}, {"properties", properties}, {"required", required},
            {"additionalProperties", false}};
}

QJsonObject textSchema(int maxLength, const char *pattern) {
    return {{"type", "string"}, {"maxLength", maxLength}, {"pattern", pattern}};
}

QJsonObject integerSchema(int min, int max) {
    return {{"type", "integer"}, {"minimum", min}, {"maximum", max}};
}

const QJsonArray &proposalTools() {
    static const auto tools = [] {
        const auto token = textSchema(128, "^[A-Za-z0-9_-]+$");
        const auto version = integerSchema(0, 100);
        const auto draft = closedSchema({{"draftHandle", token}}, {"draftHandle"});
        const auto proposal = closedSchema({{"proposalHandle", token}}, {"proposalHandle"});
        const auto versioned = closedSchema({{"draftHandle", token}, {"expectedVersion", version}},
                                            {"draftHandle", "expectedVersion"});
        const auto paged = closedSchema(
            {{"draftHandle", token}, {"expectedVersion", version},
             {"offset", integerSchema(0, std::numeric_limits<int>::max())},
             {"limit", integerSchema(1, proposalComparisonPageLimit)}},
            {"draftHandle", "expectedVersion"});
        const auto step = closedSchema(
            {{"stepId", textSchema(64, "^[A-Za-z0-9_-]+$")},
             {"input", QJsonObject{{"type", "object"},
                                  {"properties", QJsonObject{{"command",
                                      textSchema(128, "^[A-Za-z0-9_.-]+$")}}},
                                  {"required", QJsonArray{"command"}}}}},
            {"stepId", "input"});
        const auto append = closedSchema(
            {{"draftHandle", token}, {"expectedVersion", version}, {"operationId", token},
             {"steps", QJsonObject{{"type", "array"}, {"minItems", 1}, {"maxItems", 100},
                                   {"items", step}}}},
            {"draftHandle", "expectedVersion", "operationId", "steps"});
        const auto history = closedSchema(
            {{"label", QJsonObject{{"type", "string"}, {"minLength", 1}, {"maxLength", 512}}},
             {"taskId", QJsonObject{{"type", "string"}, {"minLength", 1}, {"maxLength", 128}}},
             {"request", QJsonObject{{"type", "string"}, {"maxLength", 4096}}},
             {"assistant", QJsonObject{{"type", "boolean"}}}});
        const auto begin = closedSchema(
            {{"documentId", textSchema(32, "^[0-9a-f]{32}$")},
             {"expectedRevision", textSchema(20, "^(0|[1-9][0-9]*)$")},
             {"ttlSeconds", integerSchema(1, 300)}, {"history", history}},
            {"documentId", "expectedRevision"});
        const auto tool = [](const char *name, const char *description, QJsonObject input,
                             QJsonObject example, bool readOnly = false, bool destructive = false) {
            return QJsonObject{
                {"name", name}, {"description", description}, {"inputSchema", input},
                {"example", example}, {"outputSchema", QJsonObject{{"type", "object"}}},
                {"annotations", QJsonObject{{"readOnlyHint", readOnly},
                                            {"destructiveHint", destructive},
                                            {"idempotentHint", QString::fromLatin1(name) != "model.draft_begin"},
                                            {"openWorldHint", false}}}};
        };
        const QJsonObject docExample{{"documentId", QString(32, 'a')}, {"expectedRevision", "0"}};
        const QJsonObject draftExample{{"draftHandle", "d_example"}};
        const QJsonObject versionExample{{"draftHandle", "d_example"}, {"expectedVersion", 1}};
        const QJsonObject proposalExample{{"proposalHandle", "p_example"}};
        const auto appendExample = [&](const char *command) {
            const auto input = compactCommandDescription(command)["example"].toObject();
            return QJsonObject{{"draftHandle", "d_example"}, {"expectedVersion", 1},
                               {"operationId", "edit_1"},
                               {"steps", QJsonArray{QJsonObject{{"stepId", "edit"},
                                                                 {"input", input}}}}};
        };
        return QJsonArray{
            tool("model.draft_begin", "Start a private proposal draft.", begin, docExample),
            tool("model.create", "Stage granted creation steps in an owned draft.", append,
                 appendExample("geometry.face")),
            tool("model.modify", "Stage granted modification steps in an owned draft.", append,
                 appendExample("geometry.translate")),
            tool("model.check", "Stage measurement checks in an owned draft.", append,
                 appendExample("assert.measurement")),
            tool("model.draft_describe", "Read the current version of an owned draft.", versioned,
                 versionExample, true),
            tool("model.diff", "Read a bounded change page for an owned draft.", paged,
                 versionExample, true),
            tool("model.compare", "Compare the live model with an owned draft in metres.", paged,
                 versionExample, true),
            tool("model.preview", "Seal an owned draft for human review.", versioned,
                 versionExample),
            tool("model.discard", "Request retirement of an owned draft or proposal.",
                 {{"type", "object"}, {"oneOf", QJsonArray{draft, proposal}}}, draftExample,
                 false, true),
            tool("proposal.status", "Read the current review state of an owned proposal.",
                 proposal, proposalExample, true),
            tool("proposal.reattach", "Reattach an owned proposal with its resume proof.",
                 closedSchema({{"proposalHandle", token},
                               {"resumeSecret", textSchema(43, "^[A-Za-z0-9_-]{43}$")}},
                              {"proposalHandle", "resumeSecret"}),
                 {{"proposalHandle", "p_example"}, {"resumeSecret", QString(43, 'A')}}),
            tool("proposal.subscribe",
                 "Subscribe to notifications/sketchyup/proposal_state for one owned proposal. "
                 "The reply includes the current review state.",
                 proposal, proposalExample),
            tool("proposal.unsubscribe", "Stop receiving updates for this proposal.",
                 proposal, proposalExample)};
    }();
    return tools;
}

bool peerEnded(QLocalSocket &socket) {
    if (socket.state() != QLocalSocket::ConnectedState)
        return true;
    // A peer can have closed before Qt delivers its disconnected signal.
    pollfd descriptor{int(socket.socketDescriptor()), POLLRDHUP, 0};
    return ::poll(&descriptor, 1, 0) > 0 &&
           (descriptor.revents & (POLLRDHUP | POLLHUP | POLLERR | POLLNVAL));
}

} // namespace
QJsonObject nativeMcpCapabilities() {
    auto result = mcpBaseCapabilities();
    result["transport"] = "stdio bridge to an explicitly launched private Linux filesystem socket";
    result["tools"] = nativeTools();
    result["selection"] = "Actual native window selection, context and camera";
    result["scope"] =
        "One explicitly opened native document session; replacement closes the endpoint";
    result["mutationAvailable"] = false;
    result["viewCaptureAvailable"] = false;
    auto limits = result["limits"].toObject();
    limits["clients"] = 2;
    limits["queuedOutputBytesPerClient"] = 2 * sessionResponseBytes;
    limits["retainedSnapshotBytesPerClient"] = 32 * 1024 * 1024;
    result["limits"] = limits;
    return result;
}
struct NativeMcpService::Impl : QObject {
    Viewport &view;
    const Document &document;
    Document::SaveStamp scope;
    const std::optional<bool> allowThumbnails;
    NativeProposalService *const proposals;
    std::optional<uint64_t> generation;
    std::function<void()> proposalChanged;
    bool compact() const { return allowThumbnails.has_value(); }
    QLocalServer listener;
    QTimer timer;
    struct Client : QObject {
        Impl &service;
        QLocalSocket *socket;
        std::unique_ptr<DesktopInspection> inspection;
        std::unique_ptr<McpServer> server;
        QElapsedTimer writeProgress;
        std::optional<NativeProposalService::Connection> proposalConnection;
        std::map<QString, QJsonObject> proposalSubscriptions;
        bool scheduled{}, closing{}, ended{}, active{true}, proposalRequest{};
        Client(Impl &service, QLocalSocket *socket)
            : QObject(&service), service(service), socket(socket),
              inspection(std::make_unique<DesktopInspection>(service.view)) {
            socket->setParent(this);
            socket->setReadBufferSize(sessionWireBytes + 2);
            if (service.generation)
                proposalConnection = service.proposals->connect(*service.generation);
            auto rollback = qScopeGuard([this] { detach(); });
            if (service.compact()) {
                const bool imagesGranted = *service.allowThumbnails;
                CompactMcpDesktop desktop{
                    compactDesktopViewTools(imagesGranted),
                    [this, imagesGranted](const QString &tool, const QJsonObject &arguments) {
                        serviceScope();
                        return inspection->executeCompactView(tool, arguments, imagesGranted);
                    },
                    std::nullopt};
                if (proposalConnection) {
                    desktop.proposal = CompactMcpProposal{
                        proposalTools(), proposalCommands(),
                        [this](const QString &tool, const QJsonObject &arguments,
                               const CompactDraftTargetLookup &lookup) {
                            return callProposal(tool, arguments, lookup);
                        },
                        [this](const QString &handle, int version) -> const Document & {
                            serviceScope();
                            if (!proposalConnection)
                                throw InspectionError("PERMISSION_DENIED",
                                                      "Proposal connection is unavailable");
                            return this->service.proposals->snapshot(*proposalConnection, handle, version);
                        }};
                }
                server = std::make_unique<McpServer>(compactMcpBackend(
                    service.document, CompactMcpProfile::Inspect, nullptr, false,
                    imagesGranted, std::move(desktop)));
            } else
                server = std::make_unique<McpServer>(McpBackend{
                    [this](const QJsonObject &request) {
                        serviceScope();
                        if (request.value("operation") == "session.describe") {
                            inspection_detail::validateParameters(
                                request, nativeTools()[0].toObject()["inputSchema"].toObject());
                            return state();
                        }
                        bool allowed = false;
                        for (const auto &tool : nativeTools())
                            if (tool.toObject()["name"] == request.value("query"))
                                allowed = true;
                        if (!allowed || request.contains("operation"))
                            throw InspectionError("INVALID_REQUEST",
                                                  "Tool is outside native inspection scope");
                        return inspection->execute(request);
                    },
                    [this] { return state(); }, [this] { inspection.reset(); }, nativeTools()});
            connect(socket, &QLocalSocket::readyRead, this, [this] { schedule(); });
            connect(socket, &QLocalSocket::bytesWritten, this, [this] {
                if (writeProgress.isValid())
                    writeProgress.restart();
                schedule();
            });
            connect(socket, &QLocalSocket::disconnected, this, [this] { drop(); });
            connect(socket, &QLocalSocket::errorOccurred, this,
                    [this](QLocalSocket::LocalSocketError) { drop(); });
            schedule();
            rollback.dismiss();
        }
        ~Client() override { detach(); }

        bool detach() {
            if (!active)
                return false;
            active = false;
            proposalSubscriptions.clear();
            const auto connection = std::exchange(proposalConnection, std::nullopt);
            if (!connection || !service.ownsDocument())
                return false;
            service.proposals->disconnect(*connection);
            return true;
        }
        void drop(bool reportChange = true) {
            if (ended)
                return;
            ended = true;
            const bool detached = detach();
            socket->abort();
            QTimer::singleShot(0, &service, [owner = &service] {
                std::erase_if(owner->clients, [](const auto &client) { return client->ended; });
            });
            if (detached && reportChange)
                service.notifyProposalChanged();
        }
        template <typename Action> QJsonObject mutateProposal(Action &&action) {
            const bool wasUncertain = service.proposals->uncertain();
            try {
                auto reply = action();
                proposalRequest = true;
                return reply;
            } catch (...) {
                // A failing durable mutation may still have installed a fence.
                proposalRequest = !wasUncertain && service.proposals->uncertain();
                throw;
            }
        }
        QJsonObject callProposal(const QString &tool, const QJsonObject &args,
                                 const CompactDraftTargetLookup &lookup) {
            serviceScope();
            if (!proposalConnection)
                throw InspectionError("PERMISSION_DENIED", "Proposal connection is unavailable");
            auto &host = *service.proposals;
            const auto connection = *proposalConnection;
            QJsonObject schema;
            for (const auto &entry : proposalTools()) {
                if (entry.toObject()["name"] == tool) {
                    schema = entry.toObject()["inputSchema"].toObject();
                    break;
                }
            }
            if (schema.isEmpty())
                throw InspectionError("PERMISSION_DENIED", "Proposal tool is unavailable");
            // A malformed or missing proof is equivalent to a wrong proof. The
            // host gives the same unavailable response for foreign and missing records.
            try {
                inspection_detail::validateWithPaths(args, schema);
            } catch (const InspectionError &) {
                if (tool == "proposal.reattach" &&
                    args.size() == int(args.contains("proposalHandle")) +
                                       int(args.contains("resumeSecret")))
                    return host.reattach(connection, {}, {});
                throw;
            }
            const auto draft = args["draftHandle"].toString();
            const auto proposal = args["proposalHandle"].toString();
            const auto version = args["expectedVersion"].toInt();
            const auto offset = args["offset"].toInt();
            if (tool == "model.draft_begin") {
                bool parsed = false;
                const auto revision = args["expectedRevision"].toString().toULongLong(&parsed);
                if (!parsed)
                    throw CompactStepError("INVALID_REQUEST", "Revision is out of range",
                                           "/expectedRevision");
                return mutateProposal([&] {
                    return host.begin(connection, args["documentId"].toString(), revision,
                                      args["ttlSeconds"].toInt(60), args["history"].toObject());
                });
            }
            if (tool == "model.create" || tool == "model.modify" || tool == "model.check") {
                const auto wrapper = tool == "model.create" ? CompactStepClass::Create
                                     : tool == "model.modify" ? CompactStepClass::Modify
                                                               : CompactStepClass::Check;
                return mutateProposal([&] {
                    return host.append(connection, draft, version, args["operationId"].toString(),
                                       wrapper, args["steps"].toArray(), lookup);
                });
            }
            if (tool == "model.preview")
                return mutateProposal([&] { return host.preview(connection, draft, version); });
            if (tool == "model.draft_describe")
                return host.describe(connection, draft, version);
            if (tool == "model.diff")
                return host.diff(connection, draft, version, offset, args["limit"].toInt(50));
            if (tool == "model.compare")
                return compareProposal(service.document,
                                       host.snapshot(connection, draft, version), offset,
                                       args["limit"].toInt(25));
            if (tool == "model.discard")
                return mutateProposal([&] {
                    return draft.isEmpty() ? host.discardProposal(connection, proposal)
                                           : host.discardDraft(connection, draft);
                });
            if (tool == "proposal.status")
                return host.status(connection, proposal);
            if (tool == "proposal.reattach")
                return mutateProposal([&] {
                    return host.reattach(connection, proposal, args["resumeSecret"].toString());
                });
            if (tool == "proposal.subscribe") {
                const auto status = host.status(connection, proposal);
                if (proposalSubscriptions.size() >= 8 && !proposalSubscriptions.contains(proposal))
                    throw InspectionError("LIMIT_EXCEEDED",
                                          "At most eight proposal subscriptions may be active");
                proposalSubscriptions.insert_or_assign(proposal, notificationState(status));
                return status;
            }
            if (tool == "proposal.unsubscribe") {
                proposalSubscriptions.erase(proposal);
                return {{"proposalHandle", proposal}, {"status", "unsubscribed"}};
            }
            throw InspectionError("PERMISSION_DENIED", "Proposal tool is unavailable");
        }
        static QJsonObject notificationState(QJsonObject status) {
            status.remove("expiresInMs");
            return status;
        }
        void proposalUpdates(QJsonArray &messages) {
            if (!proposalConnection || proposalSubscriptions.empty())
                return;
            const auto connection = *proposalConnection;
            const auto &host = *service.proposals;
            for (auto it = proposalSubscriptions.begin(); it != proposalSubscriptions.end();) {
                QJsonObject status;
                try {
                    status = host.status(connection, it->first);
                } catch (const InspectionError &) {
                    it = proposalSubscriptions.erase(it);
                    continue;
                }
                const auto current = notificationState(status);
                if (it->second != current) {
                    messages.append(QJsonObject{{"jsonrpc", "2.0"},
                                                {"method", "notifications/sketchyup/proposal_state"},
                                                {"params", status}});
                    it->second = current;
                }
                ++it;
            }
        }
        void serviceScope() {
            if (!service.ownsDocument())
                throw InspectionError("WRONG_DOCUMENT", "Native MCP document session was replaced");
        }
        QJsonObject state() {
            serviceScope();
            const auto &doc = service.document;
            return {
                {"apiVersion", 1},
                {"documentId", QString::fromStdString(doc.identity())},
                {"revision", QString::number(doc.revision())},
                {"dirty", doc.dirty()},
                {"selectionAvailable", true},
                {"viewAvailable", true},
                {"mutationAvailable", false},
                {"editorState", QString::fromLatin1(desktopInspectionStamp(service.view).toHex())}};
        }
        void schedule() {
            if (scheduled)
                return;
            scheduled = true;
            QTimer::singleShot(0, this, [this] {
                scheduled = false;
                pump();
            });
        }
        void send(const QJsonArray &messages) {
            QByteArray bytes;
            for (const auto &message : messages) {
                const auto line =
                    QJsonDocument(message.toObject()).toJson(QJsonDocument::Compact) + '\n';
                if (line.size() > sessionResponseBytes ||
                    bytes.size() + line.size() > 2 * sessionResponseBytes)
                    throw InspectionError("LIMIT_EXCEEDED",
                                          "Native MCP response exceeds transport bound");
                bytes += line;
            }
            if (service.compact() && !bytes.isEmpty()) {
                serviceScope();
                writeProgress.start();
            }
            if (socket->bytesToWrite() + bytes.size() > 2 * sessionResponseBytes ||
                (!bytes.isEmpty() && socket->write(bytes) != bytes.size()))
                throw InspectionError("TRANSPORT_ERROR",
                                      "Cannot queue bounded native MCP response");
        }
        void pump() {
            if (ended)
                return;
            service.removeEnded();
            if (ended || socket->state() != QLocalSocket::ConnectedState)
                return;
            if (service.compact() && !service.ownsDocument()) {
                service.revoke();
                return;
            }
            if (socket->bytesToWrite()) {
                if (writeProgress.isValid() && writeProgress.hasExpired(5000))
                    drop();
                return;
            }
            writeProgress.invalidate();
            if (closing) {
                socket->disconnectFromServer();
                return;
            }
            try {
                serviceScope();
                if (socket->canReadLine()) {
                    const auto line = socket->readLine(sessionWireBytes + 2);
                    if (line.size() > sessionWireBytes)
                        throw InspectionError("LIMIT_EXCEEDED", "MCP message exceeds 66 KiB");
                    checkAutomationDepth(line);
                    QJsonParseError error;
                    const auto json = QJsonDocument::fromJson(line, &error);
                    if (error.error != QJsonParseError::NoError)
                        send({McpServer::error(-32700, "Invalid JSON")});
                    else if (!json.isObject())
                        send({McpServer::error(-32600, "JSON-RPC batching is not supported")});
                    else if (json.object() ==
                             QJsonObject{{"jsonrpc", "2.0"},
                                         {"method", "notifications/sketchyup/close"}}) {
                        closing = true;
                        if (detach())
                            service.notifyProposalChanged();
                        send(server->close());
                    } else {
                        const auto messages = server->handle(json.object());
                        if (std::exchange(proposalRequest, false))
                            service.notifyProposalChanged();
                        send(messages);
                    }
                    schedule();
                } else if (socket->bytesAvailable() > sessionWireBytes)
                    throw InspectionError("LIMIT_EXCEEDED", "MCP message exceeds 66 KiB");
                else {
                    auto messages = server->poll();
                    proposalUpdates(messages);
                    send(messages);
                }
            } catch (const std::exception &e) {
                if (service.compact() &&
                    !service.ownsDocument()) {
                    service.revoke();
                    return;
                }
                closing = true;
                const bool detached = detach();
                if (std::exchange(proposalRequest, false) || detached)
                    service.notifyProposalChanged();
                try {
                    send({McpServer::error(-32603, "Native MCP stream closed",
                                           QJsonValue::Undefined, automationFailure(e))});
                } catch (...) {
                    drop();
                    return;
                }
                schedule();
            }
        }
    };
    std::vector<std::unique_ptr<Client>> clients;
    bool ownsDocument() const { return document.owns(scope); }
    int clientCount() const {
        return int(std::ranges::count_if(clients, [](const auto &client) { return client->active; }));
    }
    void removeEnded() {
        if (compact())
            for (const auto &client : clients)
                if (!client->ended && peerEnded(*client->socket))
                    client->drop();
    }
    void notifyProposalChanged() const {
        if (proposalChanged)
            proposalChanged();
    }
    void revoke(bool reportChange = true) {
        listener.close();
        timer.stop();
        for (const auto &client : clients)
            client->drop(false);
        if (const auto stopped = std::exchange(generation, std::nullopt);
            stopped && ownsDocument()) {
            proposals->stopListener(*stopped);
            if (reportChange)
                notifyProposalChanged();
        }
    }

    Impl(Viewport &view, const QString &path, std::optional<bool> thumbnails = std::nullopt,
         NativeProposalService *host = nullptr)
        : view(view), document(view.document()), allowThumbnails(thumbnails), proposals(host) {
        if (QThread::currentThread() != view.thread())
            throw InspectionError("WRONG_THREAD", "Native MCP must run on the GUI thread");
        scope = document.saveStamp();
        const auto checked = checkedMcpSocketPath(path, false);
        listener.setSocketOptions(QLocalServer::UserAccessOption);
        listener.setMaxPendingConnections(2);
        if (!listener.listen(checked))
            throw InspectionError("TRANSPORT_ERROR", "Cannot listen on native MCP endpoint");
        if (proposals)
            generation = proposals->startListener({proposalCommands(), {}});
        connect(&listener, &QLocalServer::newConnection, this, [this] {
            while (listener.hasPendingConnections()) {
                QPointer<QLocalSocket> socket = listener.nextPendingConnection();
                try {
                    removeEnded();
                    if (clientCount() >= 2 || !ownsDocument())
                        throw InspectionError("LIMIT_EXCEEDED",
                                              "Native MCP connection unavailable");
                    if (!socket)
                        continue;
                    checkMcpPeer(socket->socketDescriptor());
                    clients.push_back(std::make_unique<Client>(*this, socket.data()));
                } catch (...) {
                    if (socket) {
                        socket->abort();
                        socket->deleteLater();
                    }
                }
            }
        });
        if (compact())
            connect(&view, &QObject::destroyed, this, [this] { revoke(false); });
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!ownsDocument()) {
                revoke();
                return;
            }
            for (const auto &client : clients)
                client->schedule();
        });
        timer.start(50);
    }
    ~Impl() override { revoke(); }
};
NativeMcpService::NativeMcpService(Viewport &view, const QString &path)
    : impl_(std::make_unique<Impl>(view, path)) {}
NativeMcpService::NativeMcpService(Viewport &view, const QString &path, bool allowThumbnails)
    : impl_(std::make_unique<Impl>(view, path, allowThumbnails)) {}
NativeMcpService::NativeMcpService(Viewport &view, const QString &path, bool allowThumbnails,
                                   NativeProposalService &host)
    : impl_(std::make_unique<Impl>(view, path, allowThumbnails, &host)) {}
NativeMcpService::~NativeMcpService() = default;
bool NativeMcpService::listening() const {
    if (!impl_->listener.isListening())
        return false;
    if (impl_->compact() && !impl_->ownsDocument()) {
        impl_->revoke();
        return false;
    }
    return true;
}
int NativeMcpService::clientCount() const { return impl_->clientCount(); }
void NativeMcpService::setProposalChanged(std::function<void()> callback) {
    impl_->proposalChanged = std::move(callback);
}
} // namespace sketchy
