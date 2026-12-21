#include "automation/mcp.hpp"
#include "automation/inspection_validation.hpp"
#include "sketchyup/version.hpp"
#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QSet>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <future>
#include <iostream>
#include <unistd.h>
using namespace sketchy;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
void record(const QJsonObject &message) {
    const auto path = qEnvironmentVariable("SKETCHYUP_MCP_TRANSCRIPT");
    if (path.isEmpty())
        return;
    QFile file(path);
    check(file.open(QIODevice::WriteOnly | QIODevice::Append), "Open synthetic MCP transcript");
    file.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}
QJsonObject metadata() {
    return {{"io.modelcontextprotocol/protocolVersion", mcpProtocolVersion},
            {"io.modelcontextprotocol/clientCapabilities", QJsonObject{}}};
}
QJsonObject rpc(QJsonValue id, QString method, QJsonObject params = {}) {
    params["_meta"] = metadata();
    return {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
}
QJsonObject op(QString name, QJsonObject fields = {}) {
    fields["apiVersion"] = 1;
    fields["operation"] = name;
    return fields;
}
QJsonObject callRequest(QJsonValue id, QString name, QJsonObject args) {
    return rpc(id, "tools/call", {{"name", name}, {"arguments", args}});
}
QJsonObject invoke(McpServer &server, const QJsonObject &request) {
    const auto messages = server.handle(request);
    check(!messages.empty(), "MCP request returns response");
    for (const auto &m : messages)
        record(m.toObject());
    return messages[0].toObject();
}
class Client {
  public:
    QProcess process;
    qsizetype replyBytes{};
    explicit Client(QStringList args, const QString &isolatedRoot = {}) {
        auto env = QProcessEnvironment::systemEnvironment();
        for (const auto *name : {"DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM"})
            env.remove(name);
        if (!isolatedRoot.isEmpty()) {
            env.insert("HOME", isolatedRoot);
            env.insert("XDG_CONFIG_HOME", isolatedRoot + "/config");
            env.insert("XDG_DATA_HOME", isolatedRoot + "/data");
            env.insert("XDG_CACHE_HOME", isolatedRoot + "/cache");
            env.insert("PATH", isolatedRoot); // Keep optional host probes offline.
        }
        process.setProcessEnvironment(env);
        process.start(QStringLiteral(CLI_PATH), args);
        check(process.waitForStarted(10000), "Start MCP stdio server");
    }
    ~Client() {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
        }
    }
    void send(QJsonObject request) {
        const auto bytes = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
        check(process.write(bytes) == bytes.size() && process.waitForBytesWritten(10000),
              "Send MCP message");
    }
    QJsonObject read() {
        while (!process.canReadLine())
            check(process.waitForReadyRead(10000),
                  qPrintable(QString("Missing MCP message: %1")
                                 .arg(QString::fromUtf8(process.readAllStandardError()))));
        const auto line = process.readLine();
        check(line.endsWith('\n'), "MCP reply includes one LF frame delimiter");
        replyBytes = line.size();
        const auto parsed = QJsonDocument::fromJson(line);
        check(parsed.isObject(), "Only JSON-RPC on stdout");
        record(parsed.object());
        return parsed.object();
    }
    QJsonObject exchange(QJsonObject request) {
        send(request);
        const auto response = read();
        check(response["id"] == request["id"], "MCP response preserves ID");
        return response;
    }
    void finish() {
        process.closeWriteChannel();
        check((process.state() == QProcess::NotRunning || process.waitForFinished(10000)) &&
                  process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
              "Graceful MCP EOF");
    }
};
namespace {
constexpr auto contractKey = "sketchyup.org/contract";
QJsonObject contract(const QJsonObject &tool) {
    return tool["_meta"].toObject()[contractKey].toObject();
}
bool accepts(const QJsonObject &schema, const QJsonObject &value) {
    try {
        inspection_detail::validateParameters(value, schema);
        return true;
    } catch (const InspectionError &) {
        return false;
    }
}

void checkCatalogLimits() {
    auto makeBackend = [](QJsonArray tools) {
        return McpBackend{
            [](const QJsonObject &) { return QJsonObject{}; },
            [] { return QJsonObject{{"documentId", "test"}}; },
            [] {}, tools};
    };
    auto rejects = [&](const QJsonArray &tools) {
        try {
            McpServer server(makeBackend(tools));
            return false;
        } catch (const std::exception &error) {
            return QString::fromUtf8(error.what()) == "Invalid MCP backend";
        }
    };
    QJsonArray entries;
    for (int i = 0; i < mcpToolLimit; ++i)
        entries.append(QJsonObject{{"name", QString::number(i)}});
    const QString maxId(128, QChar(u'\0'));
    McpServer countBoundary(makeBackend(entries));
    check(countBoundary.handle(rpc(maxId, "tools/list"))[0].toObject()["result"]
              .toObject()["tools"].toArray().size() == mcpToolLimit,
          "Exactly 128 entries fit in one full MCP reply");
    entries.append(QJsonObject{{"name", "overflow"}});
    check(rejects(entries), "A 129-entry MCP catalog fails validation");

    const QJsonObject tool{{"name", "boundary"}, {"description", ""}};
    McpServer seed(makeBackend(QJsonArray{tool}));
    const auto empty = seed.handle(rpc(maxId, "tools/list"))[0].toObject();
    const auto emptyBytes = QJsonDocument(empty).toJson(QJsonDocument::Compact).size() + 1;
    auto padded = tool;
    padded["description"] = QString(mcpToolListBytes - emptyBytes, 'x');
    McpServer byteBoundary(makeBackend(QJsonArray{padded}));
    QBuffer input, output;
    input.setData(QJsonDocument(rpc(maxId, "tools/list")).toJson(QJsonDocument::Compact) + '\n');
    check(input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly) &&
              runMcpStream(byteBoundary, input, output) == 0 &&
              output.data().size() == mcpToolListBytes && output.data().endsWith('\n'),
          "Exactly 512 KiB including JSON-RPC framing, maximum escaped ID and LF is valid");
    padded["description"] = padded["description"].toString() + 'x';
    check(rejects(QJsonArray{padded}), "One LF-framed byte over 512 KiB fails catalog validation");
}

QByteArray frame(const QJsonObject &request) {
    return QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
}

McpBackend mockRenderBackend(std::function<QJsonObject(const QString &, const QJsonObject &)> call) {
    McpBackend backend;
    backend.state = [] { return QJsonObject{{"documentId", "test"}}; };
    backend.close = [] {};
    backend.tools = {QJsonObject{{"name", "model.render"}}, QJsonObject{{"name", "model.summary"}}};
    backend.compactCall = std::move(call);
    return backend;
}

void openPipe(QFile &reader, QFile &writer) {
    int fds[2];
    check(::pipe(fds) == 0 &&
              reader.open(fds[0], QIODevice::ReadOnly | QIODevice::Unbuffered,
                          QFileDevice::AutoCloseHandle) &&
              writer.open(fds[1], QIODevice::WriteOnly | QIODevice::Unbuffered,
                          QFileDevice::AutoCloseHandle),
          "Open mock MCP pipe");
}

void send(QFile &writer, const QByteArray &bytes) {
    check(writer.write(bytes) == bytes.size(), "Write mock MCP request bytes");
}

void checkRenderCancellation(McpWireProtocol protocol) {
    const bool adapter = protocol == McpWireProtocol::Adapter20251125;
    const auto toolCall = [adapter](QJsonValue id, const QString &name) {
        auto request = callRequest(id, name, {});
        if (adapter)
            request["params"] = QJsonObject{{"name", name}, {"arguments", QJsonObject{}}};
        return frame(request);
    };
    enum class Stop { Notification, InputEof, OutputDisconnect };
    for (const auto stop : {Stop::Notification, Stop::InputEof, Stop::OutputDisconnect}) {
        QFile input, writer, outputReader, outputWriter;
        QBuffer capture;
        openPipe(input, writer);
        check(capture.open(QIODevice::WriteOnly), "Open mock response buffer");
        if (stop == Stop::OutputDisconnect)
            openPipe(outputReader, outputWriter);
        std::function<bool()> canceled;
        const QString id = "render";
        int renderCalls = 0, summaryCalls = 0;
        bool closed = false, observedCancellation = false;
        auto backend = mockRenderBackend([&](const QString &name, const QJsonObject &) -> QJsonObject {
            if (name == "model.summary") {
                ++summaryCalls;
                check(!canceled, "The render probe is removed before a later request runs");
                return {{"revision", 1}};
            }
            ++renderCalls;
            check(canceled && !canceled(), "An open stream does not cancel an active render");
            if (stop == Stop::Notification) {
                const auto notification = [](const QJsonValue &requestId) {
                    return frame({{"jsonrpc", "2.0"}, {"method", "notifications/cancelled"},
                                  {"params", QJsonObject{{"requestId", requestId}}}});
                };
                const auto matching = notification(id);
                const auto partial = matching.size() / 2;
                send(writer, notification("other") + toolCall(2, "model.render") +
                                 toolCall(3, "model.summary") + matching.first(partial));
                check(!canceled() && capture.data().count('\n') == int(adapter) && !summaryCalls,
                      "Read-ahead ignores unrelated IDs and partial frames and defers dispatch");
                send(writer, matching.sliced(partial));
                check(canceled(), "A complete notification with the active ID cancels the render");
                writer.close();
            } else if (stop == Stop::InputEof) {
                writer.close();
                check(canceled(), "Stdin EOF cancels the render");
            } else {
                outputReader.close();
                check(canceled(), "A disconnected stdout reader cancels the render");
            }
            observedCancellation = true;
            throw std::runtime_error("Mock render stopped");
        });
        backend.setRenderCanceled = [&](auto probe) { canceled = std::move(probe); };
        backend.close = [&] { closed = true; };
        McpServer server(std::move(backend));
        if (adapter) {
            const QJsonObject init{
                {"protocolVersion", mcpAdapter20251125Version}, {"capabilities", QJsonObject{}},
                {"clientInfo", QJsonObject{{"name", "test"}, {"version", "1"}}}};
            send(writer, frame({{"jsonrpc", "2.0"}, {"id", 0}, {"method", "initialize"},
                                {"params", init}}) +
                             frame({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}));
        }
        send(writer, toolCall(id, "model.render"));
        auto &output = stop == Stop::OutputDisconnect ? static_cast<QIODevice &>(outputWriter)
                                                      : static_cast<QIODevice &>(capture);
        const auto status = runMcpStream(server, input, output, protocol);
        check(status == (stop == Stop::OutputDisconnect ? 1 : 0) && closed && !canceled &&
                  renderCalls == 1 && observedCancellation,
              "Canceled transport cleans up without launching a queued render");
        if (stop == Stop::OutputDisconnect)
            continue;
        auto lines = capture.data().split('\n');
        if (adapter)
            check(!lines.empty() && QJsonDocument::fromJson(lines.takeFirst()).object()
                      ["result"].toObject()["protocolVersion"] == mcpAdapter20251125Version,
                  "Adapter acknowledges initialize before handling renders");
        const auto first = QJsonDocument::fromJson(lines.first()).object();
        check(first["id"] == id && first["result"].toObject()["isError"].toBool(),
              "Canceled mock call returns one error with its original ID");
        if (stop == Stop::Notification) {
            check(lines.size() == 4 && summaryCalls == 1,
                  "Pipelined requests are processed after the canceled response");
            const auto busy = QJsonDocument::fromJson(lines[1]).object();
            const auto error = busy["result"].toObject()["structuredContent"].toObject();
            const auto summary = QJsonDocument::fromJson(lines[2]).object();
            check(busy["id"].toInt() == 2 && error["code"] == "RENDER_BUSY" &&
                      summary["id"].toInt() == 3 && !summary["result"].toObject()["isError"].toBool(),
                  "Competing render receives a busy reply in request order");
        } else {
            check(lines.size() == 2, "EOF yields one framed response");
        }
    }
}

void checkRenderInputLimit() {
    QTemporaryFile input;
    QBuffer output;
    const auto render = frame(callRequest(1, "model.render", {}));
    const auto oversized = QByteArray(8 * sessionWireBytes, ' ') + '\n';
    check(input.open() && input.write(render + oversized) == render.size() + oversized.size() &&
              input.flush() && input.seek(0) && output.open(QIODevice::WriteOnly),
          "Open a mock render stream with oversized pipelined input");
    std::function<bool()> canceled;
    bool bounded = false;
    auto backend = mockRenderBackend([&](const QString &, const QJsonObject &) {
        const bool stillRunning = canceled && !canceled();
        const auto readBytes = ::lseek(input.handle(), 0, SEEK_CUR);
        bounded = stillRunning && readBytes > render.size() &&
                  readBytes <= render.size() + 4 * sessionWireBytes;
        return QJsonObject{};
    });
    backend.setRenderCanceled = [&](auto probe) { canceled = std::move(probe); };
    McpServer server(std::move(backend));
    check(runMcpStream(server, input, output) == 1 && bounded && !canceled,
          "Read-ahead is bounded and a pipelined oversized frame closes the stream");
    const auto lines = output.data().split('\n');
    check(lines.size() == 3 && QJsonDocument::fromJson(lines[0]).object()["id"].toInt() == 1 &&
              QJsonDocument::fromJson(lines[1]).object().contains("error"),
          "Input framing failure follows the active render response");
}

void checkRenderResponseLimit() {
    const auto request = callRequest(QString(128, QChar(u'\0')), "model.render", {});
    QString metadataPadding = QStringLiteral("é\n\"");
    const auto render = [&](const QString &, const QJsonObject &) {
        return QJsonObject{{"data", QString(491520, 'A')}, {"metadata", metadataPadding}};
    };
    McpServer server(mockRenderBackend(render));
    const auto framedSize = [&] { return frame(server.handle(request)[0].toObject()).size(); };
    auto fill = [&](qsizetype target) {
        metadataPadding = QStringLiteral("é\n\"");
        auto remaining = target - framedSize();
        if (remaining % 2) {
            metadataPadding.append(QChar(u'\0'));
            remaining = target - framedSize();
        }
        check(remaining >= 0 && remaining % 2 == 0, "Prepare metadata padding for framed limit");
        metadataPadding.append(QString(remaining / 2, 'x'));
    };
    const auto exchange = [&] {
        QBuffer input, output;
        input.setData(frame(request));
        check(input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly),
              "Open mock image response stream");
        McpServer stream(mockRenderBackend(render));
        check(runMcpStream(stream, input, output) == 0, "Render response limit preserves the stream");
        return output.data();
    };
    fill(sessionResponseBytes);
    const auto boundary = exchange();
    const auto result = QJsonDocument::fromJson(boundary).object()["result"].toObject();
    const auto structured = result["structuredContent"].toObject();
    const auto text = result["content"].toArray()[0].toObject()["text"].toString().toUtf8();
    check(boundary.size() == sessionResponseBytes && boundary.endsWith('\n') &&
              !result["isError"].toBool() && structured["data"].toString().size() == 491520 &&
              QJsonDocument::fromJson(text).object() == structured,
          "At-limit render includes both image projections, escaped ID, and LF");

    fill(sessionResponseBytes + 1);
    const auto overflow = exchange();
    const auto response = QJsonDocument::fromJson(overflow).object();
    const auto overflowResult = response["result"].toObject();
    const auto error = overflowResult["structuredContent"].toObject();
    check(response["id"] == request["id"] && overflowResult["isError"].toBool() &&
              error["code"] == "LIMIT_EXCEEDED" &&
              error["details"].toObject()["reason"] == "response_bytes" &&
              !error.contains("data") && overflow.size() < 4096 && overflow.endsWith('\n'),
          "One byte over the complete MCP reply limit yields a small image-free error");
}

void checkContracts(const QString &root) {
    const QString model = root + "/contract.sketchyup";
    Client cli({"--mcp", "--input", QStringLiteral(SOURCE_DIR "/tests/fixtures/terrain-dem-v34.sketchyup"),
                "--output", model, "--outcomes", root + "/contract-outcomes"}, root);
    const QString maxId(128, QChar(u'\0'));
    const auto list = cli.exchange(rpc(maxId, "tools/list"))["result"].toObject();
    const auto listBytes = cli.replyBytes;
    cli.exchange(rpc(1, "tools/list"));
    const auto numericIdBytes = cli.replyBytes;
    const auto tools = list["tools"].toArray();
    check(tools == mcpToolCatalog() && listBytes <= mcpToolListBytes && !list.contains("nextCursor"),
          "Full process catalog matches discovery and fits the framed response budget");
    for (const auto *method : {"tools/list", "resources/list", "resources/templates/list"}) {
        for (const QJsonValue cursor : {QJsonValue("nonempty"), QJsonValue(0), QJsonValue()})
            check(cli.exchange(rpc(1, method, {{"cursor", cursor}}))["error"].toObject()["code"] ==
                      -32602, "Catalog cursors reject nonempty and nonstring values");
        const auto page = cli.exchange(rpc(1, method, {{"cursor", ""}}))["result"].toObject();
        check(!page.isEmpty() && !page.contains("nextCursor"), "Empty cursor yields one complete page");
    }
    QMap<QString, QJsonObject> definitions;
    const QSet<QString> effects{"read", "ephemeral", "draft", "save", "schedule-store",
                                "library-read", "host-probe", "outcome-maintenance",
                                "durable-intent", "abort", "document-commit", "reconciliation"};
    for (const auto &value : tools) {
        const auto tool = value.toObject();
        const auto name = tool["name"].toString();
        const auto spec = contract(tool);
        const auto input = tool["inputSchema"].toObject();
        const auto examples = input["examples"].toArray();
        const auto description = tool["description"].toString();
        if (description.size() < 35 || description.startsWith(name + ':') ||
            description.contains("shared versioned SketchyUp operation") ||
            !effects.contains(spec["effect"].toString()) || spec["scope"].toString().isEmpty() ||
            spec["commonErrorCodes"].toArray().isEmpty() ||
            !spec["bindings"].toArray().contains("headless-mcp") ||
            !spec["bindings"].toArray().contains("headless-session") ||
            examples.size() != 1 || !accepts(input, examples[0].toObject()))
            throw std::runtime_error(("Invalid or unclassified MCP contract for " + name).toStdString());
        definitions.insert(name, tool);
    }

    auto *connection = &cli;
    QSet<QString> successes;
    int errorResults = 0, id = 10;
    QJsonObject state;
    auto call = [&](QString name, const QJsonObject &overrides = {}, QString error = {}) {
        const auto tool = definitions.value(name);
        const auto input = tool["inputSchema"].toObject();
        auto arguments = input["examples"].toArray()[0].toObject();
        if (arguments.contains("documentId"))
            arguments["documentId"] = state["documentId"];
        if (arguments.contains("expectedRevision"))
            arguments["expectedRevision"] = state["revision"];
        for (auto it = overrides.begin(); it != overrides.end(); ++it) {
            if (it.value().isNull())
                arguments.remove(it.key());
            else
                arguments[it.key()] = it.value();
        }
        const auto response = connection->exchange(callRequest(id++, name, arguments));
        const auto result = response["result"].toObject();
        const auto value = result["structuredContent"].toObject();
        const auto content = result["content"].toArray();
        const auto text = content[0].toObject()["text"].toString();
        const auto successSchema = tool["outputSchema"].toObject();
        const auto errorSchema = contract(tool)["errorOutputSchema"].toObject();
        const bool failed = !error.isEmpty();
        if (result["isError"] != failed || content.size() != 1 ||
            QJsonDocument::fromJson(text.toUtf8()).object() != value ||
            !accepts(failed ? errorSchema : successSchema, value) ||
            accepts(failed ? successSchema : errorSchema, value) ||
            (failed && value["code"] != error))
            throw std::runtime_error(("MCP contract rejected " + name + ": " +
                QString::fromUtf8(QJsonDocument(response).toJson(QJsonDocument::Compact).left(2000)))
                    .toStdString());
        if (failed)
            ++errorResults;
        else
            successes.insert(name);
        return value;
    };

    state = call("session.describe");
    const auto terrain = call("entities.query", {{"kind", "terrain"}})["data"].toObject()
                             ["items"].toArray()[0].toObject()["ref"].toObject();
    call("terrain.describe", {{"body", terrain["body"]}});
    call("terrain.elevation_at", {{"body", terrain["body"]}});
    call("site.convert");
    call("entity.resolve_body", {{"body", terrain["body"]}});
    const auto captured = call("snapshot.begin");
    const auto snapshot = captured["snapshotId"];
    call("document.describe", {{"snapshotId", snapshot}});
    call("snapshot.release", {{"snapshotId", snapshot}});
    call("document.describe", {{"snapshotId", snapshot}}, "SNAPSHOT_UNAVAILABLE");
    call("selection.get", {}, "UNAVAILABLE_CONTEXT");
    call("document.describe", {{"expectedRevision", "18446744073709551615"}}, "STALE_REVISION");
    call("entities.query", {{"cursor", "bad"}}, "INVALID_CURSOR");

    const auto exported = call("catalog.export")["data"].toObject();
    call("catalog.list", {{"library", QJsonValue::Null}, {"catalog", exported["data"]}});

    auto begin = [&] {
        const auto draft = call("transaction.begin");
        return QJsonObject{{"transactionId", draft["transactionId"]}};
    };
    auto draft = begin();
    call("transaction.describe", draft);
    auto append = draft;
    append["expectedVersion"] = 0;
    append["commands"] = QJsonArray{QJsonObject{{"command", "unregistered"}}};
    call("transaction.apply", append, "INVALID_REQUEST");
    append.remove("commands");
    const auto applied = call("transaction.apply", append);
    const auto replay = call("transaction.apply", append);
    check(applied["replayed"] == false && replay["replayed"] == true &&
              replay["operationId"] == applied["operationId"] && replay["stageVersion"] == 1 &&
              replay["createdIds"] == applied["createdIds"],
          "Apply validates both a fresh append and its replay");
    auto malformedApply = applied;
    malformedApply["unexpected"] = true;
    check(!accepts(definitions["transaction.apply"]["outputSchema"].toObject(), malformedApply),
          "Apply output rejects undeclared fields");
    auto inspect = draft;
    auto nested = QJsonObject{{"apiVersion", 1}, {"query", "document.inventory"},
                              {"documentId", state["documentId"]}, {"kind", "material"},
                              {"expectedRevision", QString::number(state["revision"].toString().toULongLong() + 1)}};
    inspect["request"] = nested;
    call("transaction.inspect", inspect);
    const auto proposedRequest = inspect;
    call("transaction.diff", draft);
    nested["expectedRevision"] = state["revision"];
    inspect["request"] = nested;
    call("transaction.inspect", inspect, "STALE_REVISION");
    inspect["request"] = QJsonObject{{"apiVersion", 1}, {"operation", "report.schedule"}};
    call("transaction.inspect", inspect, "INVALID_REQUEST");

    auto preview = draft;
    preview["expectedVersion"] = 1;
    auto seal = call("transaction.preview", preview);
    call("transaction.describe", draft);
    call("transaction.inspect", proposedRequest);
    auto durable = QJsonObject{{"requestId", seal["requestId"]}, {"payloadHash", seal["payloadHash"]}};
    call("transaction.status", durable);
    const auto sealedAbort = call("transaction.abort", draft);
    check(sealedAbort["status"] == "aborted" && sealedAbort["requestId"] == seal["requestId"] &&
              sealedAbort["payloadHash"] == seal["payloadHash"] &&
              sealedAbort["result"].toObject()["reason"] == "CANCELLED",
          "Sealed abort validates the durable cancellation outcome");
    auto malformedAbort = sealedAbort;
    malformedAbort["transactionId"] = draft["transactionId"];
    check(!accepts(definitions["transaction.abort"]["outputSchema"].toObject(), malformedAbort),
          "Abort output rejects mixed draft and durable fields");
    call("transaction.cancel", durable);
    draft = begin();
    const auto unsealedAbort = call("transaction.abort", draft);
    check(unsealedAbort["status"] == "aborted" &&
              unsealedAbort["transactionId"] == draft["transactionId"],
          "Unsealed abort validates the draft identity");
    draft = begin();
    call("transaction.apply", draft);
    preview["transactionId"] = draft["transactionId"];
    seal = call("transaction.preview", preview);
    durable = QJsonObject{{"requestId", seal["requestId"]}, {"payloadHash", seal["payloadHash"]}};
    call("transaction.commit", durable);
    call("transaction.status", durable);
    state = call("session.describe");
    call("document.save");
    for (const auto *name : {
             "session.capabilities", "report.schedule", "solar.describe", "reference_images.query",
             "texts.query", "annotations.query", "sections.query", "sections.effective",
             "saved_scenes.query", "catalog.library", "style.export", "drawing_sheets.query",
             "drawing_views.status", "drawing_items.query", "measure.distance", "measure.angle",
             "site.describe", "report.run", "terrain.inspect_source", "document.unused_records",
             "document.inventory", "transaction.reconcile"})
        call(name);
    call("report.run", {{"request", QJsonObject{{"metrics", QJsonArray{"counts"}}}}});

    const auto script = root + "/contract-setup.json";
    const auto room = root + "/contract-room.sketchyup";
    QProcess recipe;
    recipe.start(QStringLiteral(CLI_PATH),
                 {"--recipe", QStringLiteral(SOURCE_DIR "/examples/room-recipe-v1.json"),
                  "--new", "--output", room, "--outcomes", root + "/room-outcomes"});
    check(recipe.waitForFinished(15000) && recipe.exitCode() == 0, "Prepare room process fixture");
    QFile commands(script);
    check(commands.open(QIODevice::WriteOnly), "Write contract model fixture script");
    commands.write(R"([
        {"command":"geometry.face","name":"Contract face","loops":[[[20,20,0],[21,20,0],[21,21,0],[20,21,0]]]},
        {"command":"saved_scene.create","name":"Front","snapshot":{"camera":{"target":[0,0,0],"yaw":0,"pitch":0,"distance":10,"fieldOfView":45,"orthographic":true},"visibility":{"bodies":[],"tags":[],"hidden":[],"showHidden":false}}},
        {"command":"saved_scene.create","name":"Side","snapshot":{"camera":{"target":[0,0,0],"yaw":0,"pitch":0,"distance":10,"fieldOfView":45,"orthographic":false}}},
        {"command":"render_preset.create","name":"Contract preset","width":64,"height":64,"samples":1,"seed":0,"engine":"cycles"},
        {"command":"section.create","name":"Contract cut","context":"0","space":"world","plane":{"normal":[0,0,1],"offset":0}},
        {"command":"annotation.create","name":"Contract note","kind":"label","text":"Check position","anchors":[{"kind":"point","space":"world","point":[1,2,3]}]}
    ])");
    commands.close();
    QProcess setup;
    const auto fixture = root + "/contract-fixture.sketchyup";
    setup.start(QStringLiteral(CLI_PATH), {"--script", script, "--input", room, "--output", fixture});
    check(setup.waitForFinished(15000), "Finish typed inspection fixture setup");
    const auto setupOutput = setup.readAllStandardOutput();
    if (setup.exitCode() != 0)
        throw std::runtime_error("Prepare typed inspection fixture: " + setupOutput.toStdString() +
                                 setup.readAllStandardError().toStdString());
    const auto setupResult = QJsonDocument::fromJson(setupOutput).object();
    const auto scenes = setupResult["createdScenes"].toArray();

    cli.finish();
    Client roomClient({"--mcp", "--input", fixture, "--outcomes", root + "/fixture-outcomes"}, root);
    connection = &roomClient;
    state = call("session.describe");
    call("saved_scene.describe", {{"scene", scenes[0]}});
    call("saved_scene.visibility", {{"scene", scenes[0]}});
    call("section.describe", {{"section", setupResult["createdSections"].toArray()[0]}});
    call("annotation.describe", {{"annotation", setupResult["createdAnnotations"].toArray()[0]}});
    const auto presets = call("document.inventory", {{"kind", "render_preset"}})["data"].toObject();
    const auto preset = presets["items"].toArray()[0].toObject()["ref"].toObject().value("id");
    call("render_preset.describe", {{"preset", preset}});
    draft = begin();
    append = draft;
    append["commands"] = QJsonArray{QJsonObject{{"command", "camera_path.create"}, {"name", "Contract path"},
        {"keyframes", scenes}, {"timing", QJsonObject{{"framesPerSecond", 24}, {"transitionSteps", 2}, {"holdSteps", 1}}}}};
    call("transaction.apply", append);
    preview["transactionId"] = draft["transactionId"];
    seal = call("transaction.preview", preview);
    call("transaction.commit", {{"requestId", seal["requestId"]}, {"payloadHash", seal["payloadHash"]}});
    state = call("session.describe");
    const auto paths = call("document.inventory", {{"kind", "camera_path"}})["data"].toObject();
    const auto path = paths["items"].toArray()[0].toObject()["ref"].toObject().value("id");
    call("camera_path.describe", {{"path", path}});
    call("presentation.describe", {{"path", path}, {"presets", QJsonArray{preset}}});

    auto commitDrawingCommands = [&](QJsonArray commands) {
        auto idFields = begin();
        idFields["commands"] = commands;
        const auto applied = call("transaction.apply", idFields);
        idFields.remove("commands");
        idFields["expectedVersion"] = applied["stageVersion"];
        const auto sealed = call("transaction.preview", idFields);
        call("transaction.commit", {{"requestId", sealed["requestId"]},
                                    {"payloadHash", sealed["payloadHash"]}});
        state = call("session.describe");
        return applied["createdIds"].toObject();
    };
    const auto sheetRecords = commitDrawingCommands(QJsonArray{QJsonObject{
        {"command", "drawing_sheet.create"}, {"name", "Contract sheet"},
        {"paper", QJsonObject{{"widthMm", 420}, {"heightMm", 297}}}}});
    const auto sheet = sheetRecords["createdDrawingSheets"].toArray().at(0);
    call("drawing_sheet.describe", {{"sheet", sheet}});
    call("drawing_sheets.export_preflight", {}, "UNAVAILABLE_CONTEXT");
    const auto drawing = commitDrawingCommands(QJsonArray{QJsonObject{
        {"command", "drawing_view.create"}, {"name", "Contract view"}, {"sheet", sheet},
        {"source", QJsonObject{{"kind", "scene"}, {"scene", scenes[0]}}},
        {"frame", QJsonObject{{"xMm", 20}, {"yMm", 20}, {"widthMm", 200}, {"heightMm", 150}}},
        {"scaleDenominator", 50}}});
    const auto view = drawing["createdDrawingViews"].toArray().at(0);
    call("drawing_view.describe", {{"view", view}});


    const auto faceBody = call("entities.query", {{"nameContains", "Contract face"}})["data"].toObject()
                              ["items"].toArray()[0].toObject()["ref"].toObject();
    for (const auto *name : {"entity.describe", "entity.properties", "geometry.diagnose", "measure.entity"})
        call(name, {{"target", faceBody}});
    const auto topology = call("topology.query", {{"target", faceBody}})["data"].toObject();
    const auto face = topology["items"].toArray()[0].toObject()["ref"].toObject();
    call("topology.face_loop", {{"target", face}});
    const auto edges = call("topology.query", {{"target", faceBody}, {"kind", "edge"}})["data"].toObject();
    const auto edge = edges["items"].toArray()[0].toObject()["ref"].toObject();
    call("topology.incidence", {{"target", edge}});
    call("topology.incidence", {{"target", face}}, "INVALID_TARGET");
    const auto items = commitDrawingCommands(QJsonArray{QJsonObject{
        {"command", "drawing_item.create"}, {"sheet", sheet}, {"kind", "label"},
        {"data", QJsonObject{
            {"text", "Contract label"},
            {"textAt", QJsonObject{{"xMm", 250}, {"yMm", 60}}},
            {"target", QJsonObject{{"kind", "view"}, {"view", view},
                {"anchor", QJsonObject{{"kind", "edge"}, {"body", edge["body"]},
                                       {"edge", edge["id"]}, {"fraction", 0.5}}}}}}}}});
    const auto item = items["createdDrawingItems"].toArray().at(0);
    call("drawing_item.describe", {{"item", item}});
    call("drawing_item.reattach_candidates", {{"item", item}});
    const auto definitionsPage = call("document.inventory", {{"kind", "definition"}})["data"].toObject();
    const auto definition = definitionsPage["items"].toArray()[0].toObject()["ref"].toObject().value("id");
    const auto placements = call("component.instances", {{"definition", definition}})["data"].toObject();
    const auto placement = placements["items"].toArray()[0].toObject()["ref"].toObject().value("body");
    call("component_parameters.describe", {{"definition", definition}});
    call("component_parameters.evaluate", {{"definition", definition}});
    call("component_parameters.values", {{"body", placement}});
    call("geometry.clearance", {{"bodies", QJsonArray{faceBody["body"], placement}}});
    call("report.run", {{"request", QJsonObject{{"metrics", QJsonArray{"architecture"}}}}});

    roomClient.finish();
    Client textClient({"--mcp", "--input", QStringLiteral(SOURCE_DIR "/tests/fixtures/editable-text-v22.sketchyup"),
                       "--outcomes", root + "/text-outcomes"}, root);
    connection = &textClient;
    state = call("session.describe");
    const auto texts = call("texts.query")["data"].toObject()["items"].toArray();
    call("text.describe", {{"body", texts[0].toObject()["body"]}});
    textClient.finish();

    Client referenceClient({"--mcp", "--input", QStringLiteral(SOURCE_DIR "/tests/fixtures/reference-geo-v35.sketchyup"),
                            "--outcomes", root + "/reference-outcomes"}, root);
    connection = &referenceClient;
    state = call("session.describe");
    const auto images = call("reference_images.query")["data"].toObject()["items"].toArray();
    check(!images.isEmpty(), "Reference fixture has a placed image");
    const auto image = call("reference_image.describe", {{"body", images[0].toObject()["body"]}})
                           ["data"].toObject();
    const auto pixels = image["pixels"].toObject();
    check(pixels["status"] == "ready" && pixels["width"] == 8 && pixels["height"] == 6,
          "Reference image detail reports the decoded fixture dimensions");
    referenceClient.finish();

    Client curvesClient({"--mcp", "--input", QStringLiteral(SOURCE_DIR "/tests/fixtures/container-curves-v4.sketchyup"),
                         "--outcomes", root + "/curves-outcomes"}, root);
    connection = &curvesClient;
    state = call("session.describe");
    const auto bodies = call("entities.query", {{"kind", "geometry"}, {"recursive", true}})
                            ["data"].toObject()["items"].toArray();
    check(!bodies.isEmpty(), "Curve fixture has geometry bodies");
    const auto curves = call("topology.query", {{"target", bodies[0].toObject()["ref"]}, {"kind", "curve"}})
                            ["data"].toObject()["items"].toArray();
    check(!curves.isEmpty(), "First geometry body in the curve fixture has a curve");
    const auto members = call("topology.curve_edges", {{"target", curves[0].toObject()["ref"]}})
                             ["data"].toObject();
    check(members["total"] == 24 &&
              members["items"].toArray()[0].toObject()["edge"].toObject()["kind"] == "edge",
          "Curve edge detail reports the migrated circle's ordered edge references");
    curvesClient.finish();

    int unmet = 0;
    for (auto it = definitions.begin(); it != definitions.end(); ++it) {
        const auto precondition = contract(it.value())["unmetProcessPrecondition"].toString();
        if (successes.contains(it.key()) == !precondition.isEmpty())
            throw std::runtime_error(("Process fixture and precondition mismatch for " + it.key()).toStdString());
        unmet += !precondition.isEmpty();
    }
    std::cout << tools.size() << " catalog tools, " << numericIdBytes << " numeric-ID reply bytes, "
              << listBytes << " maximum-ID reply bytes, "
              << successes.size() << " process successes, " << unmet << " unmet preconditions, "
              << errorResults << " process tool errors\n";
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        QFile schema(QStringLiteral(SOURCE_DIR "/docs/api/mcp-2026-07-28.json"));
        check(schema.open(QIODevice::ReadOnly) &&
                  QJsonDocument::fromJson(schema.readAll()).object() == mcpCapabilities(),
              "MCP discovery artifact matches registry");
        QTemporaryDir files;
        check(files.isValid(), "MCP test storage");
        checkCatalogLimits();
        checkRenderCancellation(McpWireProtocol::Native);
        checkRenderCancellation(McpWireProtocol::Adapter20251125);
        checkRenderInputLimit();
        checkRenderResponseLimit();
        checkContracts(files.path());
        // Include both grant projections in the pinned upstream transcript.
        for (const bool automate : {false, true}) {
            QStringList args{"--mcp", "--profile", automate ? "automate" : "inspect", "--input",
                             QStringLiteral(SOURCE_DIR "/examples/m5-room-before.sketchyup")};
            if (automate)
                args << "--outcomes" << files.path() + "/compact-outcomes" << "--output"
                     << files.path() + "/compact-copy.sketchyup";
            Client client(args, files.path());
            check(client.exchange(rpc(1, "server/discover")).contains("result"),
                  "Compact discovery succeeds");
            check(client.exchange(rpc(3, "tools/list"))["result"].toObject()["tools"].toArray()
                      .size() == (automate ? 15 : 5), "Compact catalog matches grant");
            const auto summary = client.exchange(callRequest(4, "model.summary", {}));
            check(summary["result"].toObject()["isError"] == false, "Compact summary succeeds");
            const auto bad = client.exchange(callRequest(5, "model.inspect", {{"query", "missing"}}));
            check(bad["result"].toObject()["isError"] == true, "Structured compact error");
            client.finish();
        }
        {
            AutomationSession session({{},
                                       files.path() + "/protocol.sketchyup",
                                       files.path() + "/protocol-outcomes",
                                       true});
            McpServer server(session);
            check(invoke(server, callRequest(900, "session.describe",
                                             {{"apiVersion", 1},
                                              {"operation", "session.describe"},
                                              {"query", "view.capture"}}))
                      .contains("error"),
                  "Mixed dispatch discriminators rejected before backend execution");

            const auto tools = invoke(server, rpc(1, "tools/list"))["result"].toObject();
            check(tools["resultType"] == "complete" &&
                      tools["tools"].toArray() == mcpToolCatalog() &&
                      tools["cacheScope"] == "private" && tools["ttlMs"] == 0,
                  "Modern tools list works without a handshake and matches shared schemas");
            auto missing = rpc(2, "server/discover");
            missing["params"] = QJsonObject{};
            check(invoke(server, missing)["error"].toObject()["code"] == -32602,
                  "Metadata is required on every request");
            auto unsupported = rpc(3, "server/discover");
            auto params = unsupported["params"].toObject(), meta = metadata();
            meta["io.modelcontextprotocol/protocolVersion"] = "2025-11-25";
            params["_meta"] = meta;
            unsupported["params"] = params;
            const auto rejected = invoke(server, unsupported)["error"].toObject();
            check(rejected["code"] == -32022 &&
                      rejected["data"].toObject()["supported"].toArray() ==
                          QJsonArray{mcpProtocolVersion},
                  "Unsupported version reports modern negotiation error");
            check(invoke(server, rpc(4, "initialize"))["error"].toObject()["code"] == -32601,
                  "Legacy handshake is not silently accepted");
            check(invoke(server, rpc(5, "resources/read", {{"uri", "file:///etc/passwd"}}))["error"]
                          .toObject()["code"] == -32602,
                  "Arbitrary resource files are outside scope");
            check(
                invoke(server, callRequest(6, "shell", op("shell")))["error"].toObject()["code"] ==
                    -32602,
                "No shell tool is exposed");
            check(
                invoke(server, callRequest(7, "session.describe", op("transaction.begin")))["error"]
                        .toObject()["code"] == -32602,
                "Tool name cannot smuggle another registered operation");
            auto invalid = rpc(QJsonValue::Null, "tools/list");
            const auto badId = invoke(server, invalid);
            check(badId["error"].toObject()["code"] == -32600 && !badId.contains("id"),
                  "Malformed modern request ID is omitted in error");
            const auto info = session.execute(op("session.describe"));
            QJsonObject selection{{"apiVersion", 1},
                                  {"documentId", info["documentId"]},
                                  {"expectedRevision", info["revision"]},
                                  {"query", "selection.get"}};
            const auto unavailable =
                invoke(server, callRequest(8, "selection.get", selection))["result"].toObject();
            check(unavailable["isError"] == true &&
                      unavailable["structuredContent"].toObject()["code"] == "UNAVAILABLE_CONTEXT",
                  "Headless MCP cannot invent desktop selection");
            auto wrong =
                op("transaction.begin", {{"documentId", "foreign"}, {"expectedRevision", "0"}});
            const auto scope =
                invoke(server, callRequest(9, "transaction.begin", wrong))["result"].toObject();
            check(scope["isError"] == true &&
                      scope["structuredContent"].toObject()["code"] == "WRONG_DOCUMENT",
                  "Shared model errors remain actionable tool results");
            bool limited = false;
            for (int i = 0; i < 150; ++i) {
                const auto r = invoke(server, callRequest(100 + i, "session.describe",
                                                          op("session.describe")))["result"]
                                   .toObject();
                const auto value = r["structuredContent"].toObject();
                if (value["code"] == "RATE_LIMIT") {
                    limited = true;
                    const auto tool = mcpToolCatalog().first().toObject();
                    const auto errorSchema = contract(tool)["errorOutputSchema"].toObject();
                    auto missingDelay = value;
                    missingDelay.remove("retryAfterMs");
                    auto wrongDelay = value;
                    wrongDelay["retryAfterMs"] = 1000;
                    auto extraDetails = value;
                    extraDetails["details"] = QJsonObject{};
                    auto ordinaryWithDelay = value;
                    ordinaryWithDelay["code"] = "INVALID_REQUEST";
                    check(r["isError"] == true && accepts(errorSchema, value) &&
                              !accepts(errorSchema, missingDelay) && !accepts(errorSchema, wrongDelay) &&
                              !accepts(errorSchema, extraDetails) &&
                              !accepts(errorSchema, ordinaryWithDelay) &&
                              !accepts(tool["outputSchema"].toObject(), value),
                          "Rate limit is a closed isError shape with its fixed retryAfterMs");
                }
            }
            check(limited, "Tool invocation rate is bounded");
            auto thread = std::async(std::launch::async, [&] {
                try {
                    server.handle(rpc(1000, "tools/list"));
                } catch (const InspectionError &e) {
                    return e.code() == "WRONG_THREAD";
                }
                return false;
            });
            check(thread.get(), "Protocol dispatch is owner-thread confined");
        }
        const auto model = files.path() + "/live.sketchyup",
                   outcomes = files.path() + "/live-outcomes";
        QJsonObject info, sealed, receipt;
        QString uri;
        {
            Client cli({"--mcp", "--new", "--output", model, "--outcomes", outcomes});
            const auto discovered = cli.exchange(rpc(1, "server/discover"))["result"].toObject();
            check(discovered["supportedVersions"].toArray() == QJsonArray{mcpProtocolVersion} &&
                      discovered["_meta"]
                              .toObject()["io.modelcontextprotocol/serverInfo"]
                              .toObject() == QJsonObject{{"name", "sketchyup"},
                                                         {"version", SKETCHYUP_VERSION}},
                  "MCP server discovery identifies current protocol and release");
            info =
                cli.exchange(callRequest(2, "session.describe", op("session.describe")))["result"]
                    .toObject()["structuredContent"]
                    .toObject();
            const auto resources =
                cli.exchange(rpc(3, "resources/list"))["result"].toObject()["resources"].toArray();
            check(resources.size() == 1, "Exactly one bound document-state resource");
            uri = resources[0].toObject()["uri"].toString();
            cli.send(rpc("events", "subscriptions/listen",
                         {{"notifications", QJsonObject{{"resourceSubscriptions", QJsonArray{uri}},
                                                        {"toolsListChanged", true}}}}));
            const auto ack = cli.read();
            check(ack["method"] == "notifications/subscriptions/acknowledged" &&
                      ack["params"]
                              .toObject()["_meta"]
                              .toObject()["io.modelcontextprotocol/subscriptionId"] == "events" &&
                      !ack["params"].toObject()["notifications"].toObject().contains(
                          "toolsListChanged"),
                  "Subscription first acknowledges only supported filters");
            auto scoped = [&](QString name, QJsonObject fields = {}) {
                fields["documentId"] = info["documentId"];
                return op(name, fields);
            };
            const auto begun = cli.exchange(callRequest(
                4, "transaction.begin",
                scoped("transaction.begin", {{"expectedRevision", "0"}})))["result"]
                                   .toObject()["structuredContent"]
                                   .toObject();
            const auto id = begun["transactionId"].toString();
            const auto apply =
                scoped("transaction.apply",
                       {{"transactionId", id},
                        {"expectedVersion", 0},
                        {"operationId", "units"},
                        {"commands",
                         QJsonArray{QJsonObject{{"command", "document.units"}, {"units", "mm"}}}}});
            check(cli.exchange(callRequest(5, "transaction.apply", apply))["result"]
                          .toObject()["isError"] == false,
                  "Shared mutation applies privately over MCP");
            sealed = cli.exchange(callRequest(
                6, "transaction.preview",
                scoped("transaction.preview",
                       {{"transactionId", id}, {"expectedVersion", 1}})))["result"]
                         .toObject()["structuredContent"]
                         .toObject();
            auto durable = [&](QString name) {
                return scoped(name, {{"requestId", sealed["requestId"]},
                                     {"payloadHash", sealed["payloadHash"]}});
            };
            receipt = cli.exchange(callRequest(7, "transaction.commit",
                                               durable("transaction.commit")))["result"]
                          .toObject();
            check(receipt["structuredContent"].toObject()["status"] == "committed",
                  "MCP commit succeeds once");
            const auto event = cli.read();
            check(event["method"] == "notifications/resources/updated" &&
                      event["params"].toObject()["uri"] == uri,
                  "Commit emits bounded resource update after response");
            check(cli.exchange(callRequest(8, "transaction.commit",
                                           durable("transaction.commit")))["result"]
                          .toObject() == receipt,
                  "MCP lost-reply retry retains original outcome");
            cli.send({{"jsonrpc", "2.0"},
                      {"method", "notifications/cancelled"},
                      {"params", QJsonObject{{"requestId", 7}}}});
            check(cli.exchange(callRequest(9, "transaction.status",
                                           durable("transaction.status")))["result"]
                          .toObject()["structuredContent"]
                          .toObject()["status"] == "committed",
                  "Late JSON-RPC cancellation does not undo completed commit or reply to "
                  "notification");
            cli.send({{"jsonrpc", "2.0"},
                      {"method", "notifications/cancelled"},
                      {"params", QJsonObject{{"requestId", "events"}}}});
            check(cli.exchange(callRequest(
                      10, "document.save",
                      scoped("document.save", {{"expectedRevision", "1"}})))["result"]
                          .toObject()["isError"] == false,
                  "Scoped save uses shared API");
            const auto state =
                cli.exchange(rpc(11, "resources/read", {{"uri", uri}}))["result"].toObject();
            check(state["contents"].toArray().size() == 1,
                  "Cancelled subscription leaves no queued save notification");
            for (int i = 0; i < 8; ++i) {
                cli.send(rpc(
                    20 + i, "subscriptions/listen",
                    {{"notifications", QJsonObject{{"resourceSubscriptions", QJsonArray{uri}}}}}));
                check(cli.read()["method"] == "notifications/subscriptions/acknowledged",
                      "Bounded subscription accepted");
            }
            check(cli.exchange(rpc(30, "subscriptions/listen",
                                   {{"notifications", QJsonObject{}}}))["error"]
                          .toObject()["code"] == -32602,
                  "Ninth subscription rejected");
            check(cli.exchange(rpc(20, "tools/list"))["error"].toObject()["code"] == -32602,
                  "In-flight subscription ID cannot be reused");
            cli.finish();
            int ended = 0;
            while (cli.process.canReadLine()) {
                const auto end = cli.read();
                check(end["result"]
                              .toObject()["_meta"]
                              .toObject()["io.modelcontextprotocol/subscriptionId"] == end["id"],
                      "EOF closes subscription with original identity");
                ++ended;
            }
            check(ended == 8, "All uncancelled subscriptions end gracefully");
        }
        {
            Client cli({"--mcp", "--input", model, "--outcomes", outcomes});
            const auto retried = cli.exchange(callRequest(
                1, "transaction.commit",
                op("transaction.commit", {{"documentId", info["documentId"]},
                                          {"requestId", sealed["requestId"]},
                                          {"payloadHash", sealed["payloadHash"]}})))["result"]
                                     .toObject();
            check(retried == receipt, "Fresh MCP process resolves original durable receipt");
            const auto begun = cli.exchange(callRequest(
                2, "transaction.begin",
                op("transaction.begin",
                   {{"documentId", info["documentId"]}, {"expectedRevision", "1"}})))["result"]
                                   .toObject()["structuredContent"]
                                   .toObject();
            const auto id = begun["transactionId"].toString();
            cli.exchange(callRequest(
                3, "transaction.apply",
                op("transaction.apply",
                   {{"documentId", info["documentId"]},
                    {"transactionId", id},
                    {"expectedVersion", 0},
                    {"operationId", "unsaved"},
                    {"commands",
                     QJsonArray{QJsonObject{{"command", "document.units"}, {"units", "m"}}}}})));
            sealed = cli.exchange(callRequest(
                4, "transaction.preview",
                op("transaction.preview", {{"documentId", info["documentId"]},
                                           {"transactionId", id},
                                           {"expectedVersion", 1}})))["result"]
                         .toObject()["structuredContent"]
                         .toObject();
            cli.finish();
        }
        {
            AutomationSession reopened({model, {}, outcomes});
            const auto status = reopened.execute(
                op("transaction.status", {{"documentId", info["documentId"]},
                                          {"requestId", sealed["requestId"]},
                                          {"payloadHash", sealed["payloadHash"]}}));
            check(status["status"] == "aborted" &&
                      loadDocument(model).displayUnits() == DisplayUnit::Millimeters,
                  "Disconnect retires uncommitted staging without reverting committed geometry");
        }
        for (const auto &bytes :
             {QByteArray("not-json\n[]\n"), QByteArray(sessionWireBytes + 1, 'x') + '\n',
              QByteArray(65, '[') + QByteArray(65, ']') + '\n'}) {
            AutomationSession session({model, {}, outcomes});
            McpServer server(session);
            QBuffer input, output;
            input.setData(bytes);
            input.open(QIODevice::ReadOnly);
            output.open(QIODevice::WriteOnly);
            const auto code = runMcpStream(server, input, output);
            check(code == (bytes.startsWith("not-json") ? 0 : 1),
                  "Fatal framing limits are distinct from recoverable protocol errors");
            for (const auto &line : output.data().split('\n'))
                if (!line.isEmpty()) {
                    const auto object = QJsonDocument::fromJson(line).object();
                    record(object);
                    check(object["jsonrpc"] == "2.0" && object.contains("error"),
                          "Malformed wire input produces only protocol errors");
                }
        }
        std::cout << "Modern MCP discovery, shared transactions, bounded subscriptions, "
                     "cancellation and reconnect passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
