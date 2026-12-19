#include "app/native_mcp.hpp"
#include "app/viewport.hpp"
#include "automation/mcp.hpp"
#include "automation/native_proposal.hpp"
#include <QApplication>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTest>
#include <iostream>
#include <utility>

using namespace sketchy;
using namespace std::chrono_literals;

namespace {
void require(bool valid, const char *message) {
    if (!valid)
        throw std::runtime_error(message);
}

QByteArray encode(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject result(const QJsonObject &reply) {
    const auto response = reply["result"].toObject();
    require(!reply.contains("error") && response["isError"] == false,
            ("Expected tool success: " + encode(reply)).constData());
    return response["structuredContent"].toObject();
}

QJsonObject failure(const QJsonObject &reply) {
    if (reply.contains("error"))
        return reply["error"].toObject();
    const auto response = reply["result"].toObject();
    require(response["isError"] == true, "Expected tool refusal");
    return response["structuredContent"].toObject();
}

void code(const QJsonObject &reply, const char *expected) {
    const auto error = failure(reply);
    require(error["code"] == expected,
            ("Expected " + QByteArray(expected) + ": " + encode(error)).constData());
}

class Client {
  public:
    explicit Client(const QString &path) {
        socket_.connectToServer(path);
        require(QTest::qWaitFor([&] { return connected(); }), "Local socket connection");
    }
    void drop() { socket_.abort(); }
    bool connected() const { return socket_.state() == QLocalSocket::ConnectedState; }
    QJsonObject read() {
        require(QTest::qWaitFor([&] { return socket_.canReadLine(); }), "Local socket reply");
        const auto reply = QJsonDocument::fromJson(socket_.readLine());
        require(reply.isObject(), "Valid LF-framed JSON-RPC");
        return reply.object();
    }
    QJsonObject request(const QString &method, QJsonObject params = {}) {
        const auto id = send(method, std::move(params));
        for (;;) {
            auto message = read();
            if (message["id"] == id)
                return message;
            require(message["method"] == "notifications/sketchyup/proposal_state",
                    "Unexpected JSON-RPC reply");
            notifications_.append(message);
        }
    }
    QJsonObject call(const QString &name, QJsonObject arguments = {}) {
        return request("tools/call", {{"name", name}, {"arguments", arguments}});
    }
    void stopReading() {
        socket_.setReadBufferSize(1);
        for (int i = 0; i < 256; ++i)
            send("tools/list", {});
    }
    QJsonObject notification() {
        if (notifications_.isEmpty())
            return read();
        const auto message = notifications_.first().toObject();
        notifications_.removeFirst();
        return message;
    }

  private:
    int send(const QString &method, QJsonObject params) {
        params["_meta"] = QJsonObject{{"io.modelcontextprotocol/protocolVersion", mcpProtocolVersion},
                                      {"io.modelcontextprotocol/clientCapabilities", QJsonObject{}}};
        const auto id = ++sequence_;
        const auto line = encode({{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
                                  {"params", params}}) + '\n';
        require(socket_.write(line) == line.size(), "Accepted local socket write");
        return id;
    }

    QLocalSocket socket_;
    int sequence_{};
    QJsonArray notifications_;
};

QJsonObject begin(Client &client, const Document &doc, int ttl = 60) {
    return result(client.call("model.draft_begin",
        {{"documentId", QString::fromStdString(doc.identity())},
         {"expectedRevision", QString::number(doc.revision())}, {"ttlSeconds", ttl}}));
}

QJsonObject versioned(const QJsonObject &draft, int version) {
    return {{"draftHandle", draft["draftHandle"]}, {"expectedVersion", version}};
}

QJsonObject address(const QJsonObject &draft) {
    return {{"proposalHandle", draft["proposalHandle"]}};
}

QJsonObject proof(const QJsonObject &draft) {
    return {{"proposalHandle", draft["proposalHandle"]}, {"resumeSecret", draft["resumeSecret"]}};
}

QJsonObject faceStep() {
    return {{"stepId", "panel"}, {"input", QJsonObject{
        {"command", "geometry.face"},
        {"loops", QJsonArray{QJsonArray{QJsonArray{0, 0, 0}, QJsonArray{1, 0, 0},
                                      QJsonArray{1, 1, 0}, QJsonArray{0, 1, 0}}}}}}};
}

QJsonObject appendArgs(const QJsonObject &draft, QJsonArray steps) {
    auto args = versioned(draft, 0);
    args["operationId"] = "append_panel";
    args["steps"] = steps;
    return args;
}

void stage(Client &client, const QJsonObject &draft) {
    const auto args = appendArgs(draft, {faceStep()});
    const auto applied = result(client.call("model.create", args));
    require(applied["stageVersion"] == 1 && applied["replayed"] == false, "Stage one private edit");
    const auto replay = result(client.call("model.create", args));
    require(replay["stageVersion"] == 1 && replay["replayed"] == true, "Append replay is idempotent");
}

QJsonObject seal(Client &client, const QJsonObject &draft) {
    const auto sealed = result(client.call("model.preview", versioned(draft, 1)));
    require(sealed["proposalHandle"] == draft["proposalHandle"] && sealed["status"] == "pending" &&
                sealed["summary"].isObject(), "Seal exposes an owned proposal for human review");
    const auto replay = result(client.call("model.preview", versioned(draft, 1)));
    require(replay["summary"] == sealed["summary"] &&
                replay["proposalHandle"] == sealed["proposalHandle"], "Same-connection seal replay");
    return sealed;
}

void privateProjection(const QJsonObject &object) {
    const auto data = encode(object);
    for (const auto *field : {"requestId", "payloadHash", "resumeSecret", "transactionId", "stageId"})
        require(!data.contains(QByteArray("\"") + field + '\"'), "Host identity remains private");
}

void authority(Client &first, Client &second, const Document &doc, int &writes,
               NativeProposalService &host) {
    const auto summary = result(first.call("model.summary"));
    require(summary["profile"] == "propose" && summary["binding"] == "desktop" &&
                summary["grants"].toObject()["image"] == false, "Fixed Propose listener grant");
    const auto discovered = result(first.call("tools.describe", {{"name", "geometry.face"}}));
    require(discovered["kind"] == "command", "Granted commands can be discovered by name");
    for (const auto *tool : {"model.commit", "model.status", "model.reconcile", "model.save",
                             "document.save", "model.export", "report.schedule", "transaction.commit",
                             "transaction.cancel", "transaction.status", "transaction.reconcile",
                             "transaction.abort", "view.capture", "view.thumbnail"})
        require(first.call(tool).contains("error"), "Effectful or ungranted tool denied at dispatch");

    const QJsonObject start{{"documentId", QString::fromStdString(doc.identity())},
                            {"expectedRevision", QString::number(doc.revision())}};
    host.reserveEmbedded();
    code(first.call("model.draft_begin", start), "PROPOSAL_BUSY");
    host.releaseEmbedded();

    const auto draft = begin(first, doc);
    require(draft["draftHandle"].toString().startsWith("d_") &&
                draft["proposalHandle"].toString().startsWith("p_") &&
                draft["resumeSecret"].toString().size() == 43, "Distinct handles and resume proof");
    code(second.call("model.draft_begin", start), "PROPOSAL_BUSY");
    code(first.call("proposal.status", address(draft)), "INVALID_HANDLE");
    code(first.call("proposal.subscribe", address(draft)), "INVALID_HANDLE");
    code(second.call("model.draft_describe", versioned(draft, 0)), "INVALID_HANDLE");
    const auto before = writes;

    const QJsonObject nested{{"stepId", "compound"},
        {"input", QJsonObject{{"command", "component.edit"},
                             {"commands", QJsonArray{QJsonObject{{"command", "document.save"}}}}}}};
    failure(first.call("model.create", appendArgs(draft, {faceStep(), nested})));
    auto confused = appendArgs(draft, {faceStep()});
    confused["operation"] = "transaction.commit";
    failure(first.call("model.create", confused));
    auto inspection = versioned(draft, 0);
    inspection["query"] = "view.capture";
    failure(first.call("model.inspect", inspection));
    inspection["query"] = "document.describe";
    inspection["operation"] = "document.save";
    failure(first.call("model.inspect", inspection));

    const auto describe = result(first.call("model.draft_describe", versioned(draft, 0)));
    require(describe["stageVersion"] == 0 && describe["commandCount"] == 0,
            "A forbidden later child leaves no draft effects");
    privateProjection(describe);
    privateProjection(result(first.call("model.diff", versioned(draft, 0))));
    privateProjection(result(first.call("model.compare", versioned(draft, 0))));
    inspection.remove("operation");
    privateProjection(result(first.call("model.inspect", inspection)));
    require(writes == before && doc.bodies().empty(), "Draft reads and rejected effects never write");
    first.drop();
}
} // namespace

int main(int argc, char **argv) {
    QApplication application(argc, argv);
    try {
        QTemporaryDir files("/tmp/sketchyup-propose-XXXXXX");
        require(files.isValid(), "Private listener fixture directory");
        Document doc;
        Viewport view(doc);
        auto now = StagingSession::Clock::now();
        int writes = 0;
        NativeProposalService::Options options;
        options.transactions.monotonic = [&] { return now; };
        options.transactions.fault = [&](OutcomeStore::Phase) { ++writes; };
        NativeProposalService host(doc, files.filePath("outcomes"), options);
        const auto path = files.filePath("mcp.sock");
        int changes = 0;
        QString lastReview;
        auto service = std::make_unique<NativeMcpService>(view, path, false, host);
        require(service->listening(), "Propose listening");
        service->setProposalChanged([&] {
            ++changes;
            const auto review = host.review();
            lastReview = review ? review->status : QString{};
        });
        Client first(path), second(path);
        authority(first, second, doc, writes, host);

        // Reconnect without waiting for host-side socket deletion at the two-client limit.
        Client owner(path);
        const auto draft = begin(owner, doc);
        stage(owner, draft);
        const auto sealed = seal(owner, draft);
        privateProjection(sealed);
        require(doc.bodies().empty() && lastReview == "pending",
                "Seal refreshes native review before returning without publishing");
        code(second.call("proposal.status", address(draft)), "INVALID_HANDLE");
        code(second.call("proposal.subscribe", address(draft)), "INVALID_HANDLE");
        const auto takeover = failure(second.call("proposal.reattach", proof(draft)));
        code(second.call("model.discard", address(draft)), "INVALID_HANDLE");

        const auto review = host.review();
        require(review && review->status == "pending", "Native review owns the seal");
        failure(owner.call("model.discard", {{"requestId", review->pair.requestId},
                                            {"payloadHash", review->pair.payloadHash}}));
        failure(owner.call("model.discard", {{"draftHandle", draft["draftHandle"]},
                                             {"proposalHandle", draft["proposalHandle"]}}));
        require(host.review()->pair == review->pair, "Rejected discards preserve human review");
        owner.drop();

        Client resumed(path);
        auto wrong = proof(draft);
        wrong["resumeSecret"] = QString(43, 'A');
        const auto refuted = failure(resumed.call("proposal.reattach", wrong));
        const auto missing = failure(resumed.call("proposal.reattach", address(draft)));
        require(refuted == takeover && missing == takeover, "Uniform unavailable proof replies");
        require(result(resumed.call("proposal.reattach", proof(draft)))["status"] == "pending" &&
                    result(resumed.call("proposal.reattach", proof(draft)))["status"] == "pending",
                "Detached seal reattaches idempotently at the client limit");
        code(resumed.call("model.preview", versioned(draft, 1)), "INVALID_HANDLE");
        const auto beforeStatus = writes;
        const auto beforeRead = changes;
        privateProjection(result(resumed.call("proposal.status", address(draft))));
        privateProjection(result(resumed.call("proposal.subscribe", address(draft))));
        require(writes == beforeStatus && changes == beforeRead,
                "Status and subscription do not invoke host mutation or refresh");

        host.apply(review->pair);
        const auto revision = QString::number(doc.revision());
        require(doc.bodies().size() == 1, "Explicit native approval publishes once");
        const auto notice = resumed.notification();
        const auto changed = notice["params"].toObject();
        require(notice["method"] == "notifications/sketchyup/proposal_state" &&
                    changed["status"] == "applied" && changed["appliedRevision"] == revision,
                "Subscription reports the applied revision");
        privateProjection(changed);
        const auto unsubscribed = result(resumed.call("proposal.unsubscribe", address(draft)));
        require(unsubscribed["status"] == "unsubscribed", "Connection can release a subscription");
        resumed.drop();

        Client late(path);
        const auto terminal = result(late.call("proposal.reattach", proof(draft)));
        require(terminal["status"] == "applied" && terminal["appliedRevision"] == revision,
                "Terminal proof survives a lost delivery");
        doc.undo();
        const auto beforeLateDiscard = writes;
        require(result(late.call("model.discard", address(draft)))["appliedRevision"] == revision &&
                    doc.bodies().empty() && writes == beforeLateDiscard,
                "Late discard preserves the original outcome and human undo");

        auto expiring = begin(late, doc, 10);
        stage(late, expiring);
        seal(late, expiring);
        late.drop();
        now += 11s;
        host.maintain();
        Client afterExpiry(path);
        const auto expired = result(afterExpiry.call("proposal.reattach", proof(expiring)));
        require(expired["status"] == "aborted" && expired["reason"] == "EXPIRED",
                "The host retires a detached seal at the original deadline");

        auto discardable = begin(afterExpiry, doc);
        stage(afterExpiry, discardable);
        seal(afterExpiry, discardable);
        afterExpiry.drop();
        Client discardPeer(path);
        result(discardPeer.call("proposal.reattach", proof(discardable)));
        require(result(discardPeer.call("model.discard", address(discardable)))["status"] == "aborted",
                "Reattached owner can request scoped retirement");
        require(doc.bodies().empty(), "Retirement never changes native history");

        const auto revoking = begin(discardPeer, doc);
        stage(discardPeer, revoking);
        seal(discardPeer, revoking);
        service.reset();
        require(!host.review() && lastReview.isEmpty(),
                "Stopping retires a pending review and refreshes the native state");
        require(QTest::qWaitFor([&] { return !second.connected() && !discardPeer.connected(); }),
                "Stopping the listener closes both clients");
        service = std::make_unique<NativeMcpService>(view, path, false, host);
        Client fresh(path);
        code(fresh.call("proposal.reattach", proof(discardable)), "INVALID_HANDLE");
        code(fresh.call("proposal.reattach", proof(revoking)), "INVALID_HANDLE");

        const auto stale = begin(fresh, doc);
        stage(fresh, stale);
        seal(fresh, stale);
        doc.addFace({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}}, "Human edit");
        host.maintain();
        require(result(fresh.call("proposal.status", address(stale)))["status"] == "aborted" &&
                    doc.bodies().size() == 1, "Competing native edit wins and remains visible");
        // Discovery tokens are scoped to their originating connection. The grant
        // resolves an owned token against the live body before staging.
        Client modifier(path);
        const auto targetFor = [](Client &client) -> QJsonValue {
            const auto found = result(client.call("model.find", {{"text", "Human edit"}}));
            require(found["items"].toArray().size() == 1, "Found the live body");
            return found["items"].toArray()[0].toObject()["targetHandle"];
        };
        const auto edit = begin(modifier, doc);
        const auto move = [&](const QJsonValue &target) {
            return appendArgs(edit, {QJsonObject{
                {"stepId", "move"},
                {"input", QJsonObject{{"command", "geometry.translate"},
                                     {"body", QJsonObject{{"targetHandle", target}}},
                                     {"delta", QJsonArray{2, 0, 0}}}}}});
        };
        failure(modifier.call("model.modify", move(targetFor(fresh))));
        require(result(modifier.call("model.modify", move(targetFor(modifier))))["stageVersion"] == 1,
                "Modeling resolves a discovery handle on its owning socket");
        require(result(modifier.call("model.compare", versioned(edit, 1)))["changedCount"].toInt() > 0,
                "Numerical comparison observes the staged change without images");

        seal(modifier, edit);
        modifier.stopReading();
        require(result(fresh.call("model.summary"))["profile"] == "propose",
                "A slow reader does not block other clients");
        require(QTest::qWaitFor([&] { return service->clientCount() == 1; }, 12000),
                "Backpressure drops the slow connection and releases its slot");
        Client afterBackpressure(path);
        require(result(afterBackpressure.call("proposal.reattach", proof(edit)))["status"] ==
                    "pending",
                "Backpressure detaches the pending seal for reattachment");

        require(host.retireForClose(), "Retire work before replacing the document");
        const auto identity = doc.identity();
        doc.restore(identity, 1, {});
        require(!service->listening() && QTest::qWaitFor([&] { return !afterBackpressure.connected(); }),
                "Replacing with the same document ID invalidates socket access");
        std::cout << "Native Propose sockets passed grant, ownership, review, expiry and revocation\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
