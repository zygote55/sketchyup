#include "app/native_mcp.hpp"
#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "automation/local_mcp.hpp"
#include "automation/mcp.hpp"
#include "io/document_io.hpp"
#include <QApplication>
#include <QColorSpace>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWindow>
#include <cmath>
#include <future>
#include <iostream>
#include <source_location>
using namespace sketchy;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
QJsonObject rpc(QJsonValue id, QString method, QJsonObject params = {}) {
    params["_meta"] = QJsonObject{{"io.modelcontextprotocol/protocolVersion", mcpProtocolVersion},
                                  {"io.modelcontextprotocol/clientCapabilities", QJsonObject{}}};
    return {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
}
QJsonObject query(const Document &doc, QString name, QJsonObject fields = {}) {
    fields["apiVersion"] = 1;
    fields["query"] = name;
    fields["documentId"] = QString::fromStdString(doc.identity());
    fields["expectedRevision"] = QString::number(doc.revision());
    return fields;
}
struct Client {
    QProcess process;
    explicit Client(const QString &path) {
        process.start(QCoreApplication::applicationDirPath() + "/sketchyup-cli",
                      {"--mcp-connect", path});
        check(QTest::qWaitFor([&] { return process.state() == QProcess::Running; }),
              "Bridge started");
    }
    ~Client() {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
        }
    }
    void send(QJsonObject request) {
        const auto bytes = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
        check(process.write(bytes) == bytes.size(), "Bridge input accepted");
    }
    QJsonObject read(qsizetype *wireBytes = nullptr) {
        check(QTest::qWaitFor([&] { return process.canReadLine(); }, 10000),
              ("Bridge reply: " + process.readAllStandardError()).constData());
        QJsonParseError error;
        const auto line = process.readLine();
        if (wireBytes)
            *wireBytes = line.size();
        auto result = QJsonDocument::fromJson(line, &error);
        check(error.error == QJsonParseError::NoError && result.isObject(), "Valid MCP reply");
        return result.object();
    }
    QJsonObject invoke(QString name, QJsonObject request) {
        send(rpc(1, "tools/call", {{"name", name}, {"arguments", request}}));
        return read();
    }
    void close() {
        process.closeWriteChannel();
        check(QTest::qWaitFor([&] { return process.state() == QProcess::NotRunning; }, 10000),
              "Bridge EOF exits");
        check(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
              "Graceful bridge exit");
    }
};
QJsonObject content(const QJsonObject &reply,
                    const std::source_location &call = std::source_location::current()) {
    const auto result = reply["result"].toObject();
    if (reply.contains("error") || result["isError"].toBool()) {
        const auto error = reply.contains("error") ? reply["error"].toObject()
                                                   : result["structuredContent"].toObject();
        const auto detail = QJsonDocument(error).toJson(QJsonDocument::Compact);
        throw std::runtime_error("Unexpected MCP failure at line " + std::to_string(call.line()) +
                                 ": " + detail.toStdString());
    }
    return result["structuredContent"].toObject();
}
QJsonObject failure(const QJsonObject &reply, const char *code) {
    const auto result = reply["result"].toObject();
    const auto error = result["structuredContent"].toObject();
    check(result["isError"] == true && error["code"] == code && !error.contains("data"),
          ("Expected image-free tool failure " + QByteArray(code) + ", received " +
           error["code"].toString().toUtf8()).constData());
    return error;
}

QJsonObject thumbnailArguments(const QJsonObject &state) {
    return {{"documentId", state["documentId"]}, {"expectedRevision", state["revision"]},
            {"viewStamp", state["viewStamp"]}, {"maxWidth", 512}, {"maxHeight", 384}};
}

bool listsTool(const QJsonArray &entries, QString name) {
    for (const auto &entry : entries)
        if (entry.toObject()["name"] == name)
            return true;
    return false;
}

void compactDesktop(Window &window, const QTemporaryDir &files) {
    auto &view = *window.viewport();
    auto &doc = window.document();
    const auto bytes = encodeContainer(doc);
    const auto original = doc.saveStamp();
    const auto path = files.filePath("compact.sock");
    {
        NativeMcpService service(view, path, false);
        Client client(path);
        const auto summary = content(client.invoke("model.summary", {}));
        check(summary["binding"] == "desktop" && summary["profile"] == "inspect" &&
                  summary["grants"].toObject()["image"] == false,
              "Compact listener without images reports desktop Inspect");
        client.send(rpc(1, "tools/list"));
        const auto catalog = client.read()["result"].toObject()["tools"].toArray();
        check(listsTool(catalog, "view.describe") && !listsTool(catalog, "view.thumbnail") &&
                  !listsTool(catalog, "model.render") && !listsTool(catalog, "session.describe"),
              "Compact catalog projects only granted tools");
        check(content(client.invoke("tools.search", {{"text", "view.thumbnail"}}))["items"]
                  .toArray().isEmpty(),
              "Search hides the ungranted image tool");
        failure(client.invoke("tools.describe", {{"name", "view.thumbnail"}}),
                "UNSUPPORTED_CAPABILITY");
        check(client.invoke("view.thumbnail", {}).contains("error") &&
                  client.invoke("model.render", {}).contains("error") &&
                  client.invoke("model.draft_begin", {}).contains("error"),
              "Ungranted tools use unknown-tool errors");
        auto escalation = rpc(2, "tools/call", {{"name", "view.thumbnail"}});
        auto params = escalation["params"].toObject();
        auto meta = params["_meta"].toObject();
        meta["io.modelcontextprotocol/clientCapabilities"] = QJsonObject{{"image", true}};
        params["_meta"] = meta;
        escalation["params"] = params;
        client.send(escalation);
        check(client.read().contains("error"), "Client capability claims do not grant images");
        const auto state = content(client.invoke("view.describe", {}));
        check(state["documentId"] == summary["documentId"] &&
                  state["view"].toObject()["rendererReady"] == true,
              "Camera metadata remains available without image consent");
        check(!content(client.invoke("model.inspect", {{"query", "document.describe"}})).isEmpty(),
              "Compact bound model inspection works alongside viewport metadata");
        failure(client.invoke("model.inspect", {{"query", "view.thumbnail"}}), "PERMISSION_DENIED");
        client.close();
    }
    check(!QFile::exists(path), "Stopping compact listener releases its endpoint immediately");
    auto service = std::make_unique<NativeMcpService>(view, path, true);
    Client client(path);
    check(content(client.invoke("model.summary", {}))["grants"].toObject()["image"] == true,
          "New listener explicitly grants thumbnails");
    client.send(rpc(17, "tools/list"));
    const auto catalog = client.read()["result"].toObject()["tools"].toArray();
    check(listsTool(catalog, "view.thumbnail") && !listsTool(catalog, "model.render") &&
              !listsTool(catalog, "view.capture"),
          "Desktop image consent exposes the thumbnail tool only");
    check(listsTool(content(client.invoke("tools.search", {{"text", "view.thumbnail"}}))["items"]
                        .toArray(), "view.thumbnail") &&
              content(client.invoke("tools.describe", {{"name", "view.thumbnail"}}))
                  ["example"].toObject().contains("viewStamp"),
          "Thumbnail is consistently advertised through compact discovery");
    auto state = content(client.invoke("view.describe", {}));
    auto args = thumbnailArguments(state);
    const auto call = rpc(QString(128, '"'), "tools/call",
                          {{"name", "view.thumbnail"}, {"arguments", args}});
    client.send(call);
    qsizetype wireBytes{};
    const auto reply = client.read(&wireBytes);
    const auto capture = content(reply);
    const auto result = reply["result"].toObject();
    const auto text = result["content"].toArray()[0].toObject()["text"].toString();
    const auto png = QByteArray::fromBase64(capture["data"].toString().toLatin1(),
                                           QByteArray::AbortOnBase64DecodingErrors);
    const auto image = QImage::fromData(png, "PNG");
    const auto camera = capture["view"].toObject();
    const auto sourceWidth = capture["sourceWidth"].toInt();
    const auto sourceHeight = capture["sourceHeight"].toInt();
    check(!image.isNull() && image.colorSpace() == QColorSpace(QColorSpace::SRgb) &&
              image.width() == capture["width"] && image.height() == capture["height"] &&
              image.width() <= std::min(512, sourceWidth) &&
              image.height() <= std::min(384, sourceHeight) &&
              std::abs(image.width() * sourceHeight - image.height() * sourceWidth) <=
                  std::max(sourceWidth, sourceHeight),
          "Thumbnail is an actual sRGB PNG fitted to the source without upscaling");
    check(camera == state["view"].toObject() && capture["viewStamp"] == state["viewStamp"] &&
              camera["devicePixelRatio"] == view.devicePixelRatioF() &&
              std::abs(sourceWidth - view.width() * view.devicePixelRatioF()) <= 1 &&
              std::abs(sourceHeight - view.height() * view.devicePixelRatioF()) <= 1,
          "Thumbnail reports the expected camera and physical framebuffer size");
    const auto sha = QCryptographicHash::hash(png, QCryptographicHash::Sha256).toHex();
    check(capture["sha256"] == QString::fromLatin1(sha) &&
              png.size() <= 360 * 1024 && wireBytes <= sessionResponseBytes &&
              QJsonDocument::fromJson(text.toUtf8()).object() == capture &&
              reply["id"] == call["id"],
          "Complete LF-framed reply, both MCP representations, and PNG honor wire bounds");

    {
        Client other(path);
        failure(other.invoke("view.thumbnail", args), "STALE_SOURCE");
        other.close();
    }

    auto invalid = args;
    invalid["maxWidth"] = 1025;
    check(failure(client.invoke("view.thumbnail", invalid), "LIMIT_EXCEEDED")["details"]
              .toObject()["reason"] == "image_dimensions",
          "Oversize dimensions are refused with a bounded error");
    invalid = args;
    invalid["path"] = files.filePath("forbidden.png");
    failure(client.invoke("view.thumbnail", invalid), "INVALID_REQUEST");
    check(!QFile::exists(invalid["path"].toString()), "Thumbnail cannot write a requested file");
    view.standardView(1);
    view.fit();
    check(failure(client.invoke("view.thumbnail", args), "STALE_SOURCE")["details"]
              .toObject()["reason"] == "source_invalidated",
          "Camera change invalidates thumbnail source");
    view.setTool(Viewport::Tool::Rectangle);
    view.setDrawingPlane(DrawingPlane::make({}, {0, 0, 1}, {1, 0, 0}));
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, view.project({2, 2, 0}).toPoint());
    check(QTest::qWaitFor([&] { return view.inspectionBusy(); }), "Pending viewport gesture");
    state = content(client.invoke("view.describe", {}));
    failure(client.invoke("view.thumbnail", thumbnailArguments(state)), "VIEW_BUSY");
    check(view.inspectionBusy(), "Busy refusal preserves the pending gesture");
    view.cancel();
    view.setTool(Viewport::Tool::Select);
    window.hide();
    state = content(client.invoke("view.describe", {}));
    check(state["view"].toObject()["visible"] == false, "Hidden viewport reports unavailable");
    failure(client.invoke("view.thumbnail", thumbnailArguments(state)), "VIEW_UNAVAILABLE");
    check(content(client.invoke("model.summary", {}))["documentId"] == state["documentId"] &&
              doc.isCurrentSnapshot(original) && encodeContainer(doc) == bytes,
          "Hidden capture refusal leaves numerical tools and the model intact");
    client.close();

    QLocalSocket slow;
    slow.setReadBufferSize(1);
    slow.connectToServer(path);
    check(QTest::qWaitFor([&] {
        return slow.state() == QLocalSocket::ConnectedState && service->clientCount() == 1;
    }), "Compact slow reader connected");
    const auto list = QJsonDocument(rpc(1, "tools/list")).toJson(QJsonDocument::Compact) + '\n';
    const auto flood = list.repeated(300);
    check(slow.write(flood) == flood.size(), "Slow reader queues bounded input");
    {
        Client healthy(path);
        check(content(healthy.invoke("model.summary", {}))["binding"] == "desktop",
              "Backpressured compact peer does not block other connections");
        healthy.close();
    }
    check(QTest::qWaitFor([&] { return service->clientCount() == 0; }, 8000),
          "Stalled compact peer is reclaimed without draining its reply");
    slow.abort();

    Client replacement(path);
    check(QTest::qWaitFor([&] { return service->clientCount() == 1; }),
          "Compact replacement test attached");
    const auto id = doc.identity();
    window.openPath("examples/m4-room-study.sketchyup");
    check(doc.identity() == id && !doc.owns(original), "Same file reopened with a new owner stamp");
    check(!service->listening() && !QFile::exists(path) &&
              QTest::qWaitFor([&] { return replacement.process.state() == QProcess::NotRunning; }),
          "Reopening the same document revokes its compact listener and old connection");

    service = std::make_unique<NativeMcpService>(view, path, false);
    Client revoked(path);
    check(QTest::qWaitFor([&] { return service->clientCount() == 1; }), "Revocation test attached");
    service.reset();
    check(!QFile::exists(path) &&
              QTest::qWaitFor([&] { return revoked.process.state() == QProcess::NotRunning; }),
          "Explicit revocation closes the socket and active connections");
}

int main(int argc, char **argv) {
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    sketchy::setDefaultViewportFormat(format);
    QTemporaryDir files;
    qputenv("XDG_CONFIG_HOME", files.path().toUtf8());
    QApplication app(argc, argv);
    if (app.arguments().contains("--print-capabilities")) {
        std::cout << QJsonDocument(nativeMcpCapabilities()).toJson().toStdString();
        return 0;
    }
    QSettings("SketchyUp", "SketchyUp").setValue("recoverySeconds", 0);
    Window window;
    try {
        window.openPath("examples/m4-room-study.sketchyup");
        window.resize(1280, 850);
        window.show();
        check(QTest::qWaitForWindowExposed(&window), "Native window exposed");
        auto &view = *window.viewport();
        auto &doc = window.document();
        window.activateWindow();
        check(QTest::qWaitFor(
                  [&] { return QGuiApplication::focusWindow() == window.windowHandle(); }),
              "Native focus");
        view.setFocus();
        check(QTest::qWaitFor([&] { return view.hasFocus() && view.rendererReady(); }),
              "Viewport ready");
        Id room{}, selected{}, second{};
        for (const auto &[id, body] : doc.bodies()) {
            if (body->name == "Room study")
                room = id;
            if (body->name == "Window A")
                selected = id;
            if (body->name == "Window B")
                second = id;
        }
        check(room && selected && second, "Fixture targets exist");
        view.enterContext(room);
        view.selectEntities({{selected, SelectionKind::Body, 0}});
        view.fit();
        QCoreApplication::processEvents();
        const auto bytes = encodeContainer(doc);
        const auto stamp = doc.saveStamp();
        const auto selection = view.selectionState().entities();
        QFile schema("docs/api/mcp-native-2026-07-28.json");
        check(schema.open(QIODevice::ReadOnly) &&
                  QJsonDocument::fromJson(schema.readAll()).object() == nativeMcpCapabilities(),
              "Published native MCP schema matches executable");
        const auto unsafe = files.filePath("unsafe");
        QDir().mkdir(unsafe);
        QFile::setPermissions(unsafe, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner | QFileDevice::ReadOther);
        bool denied = false;
        try {
            checkedMcpSocketPath(unsafe + "/endpoint", false);
        } catch (const InspectionError &) {
            denied = true;
        }
        check(denied, "Nonprivate socket parent rejected");
        const auto occupied = files.filePath("occupied");
        QFile marker(occupied);
        check(marker.open(QIODevice::WriteOnly), "Create existing endpoint marker");
        marker.write("preserve");
        marker.close();
        denied = false;
        try {
            NativeMcpService existing(view, occupied);
        } catch (const InspectionError &) {
            denied = true;
        }
        check(denied && marker.open(QIODevice::ReadOnly) && marker.readAll() == "preserve",
              "Existing endpoint preserved");
        auto wrongThread = std::async(std::launch::async, [&] {
            try {
                NativeMcpService wrong(view, files.filePath("wrong-thread.sock"));
            } catch (const InspectionError &error) {
                return error.code() == "WRONG_THREAD";
            }
            return false;
        });
        check(wrongThread.get(), "Wrong-thread native binding rejected before reading document");
        const auto path = files.filePath("native.sock");
        NativeMcpService service(view, path);
        Client client(path);
        client.send(rpc(1, "tools/list"));
        const auto catalog = client.read()["result"].toObject()["tools"].toArray();
        check(catalog == nativeMcpCapabilities()["tools"].toArray(),
              "Native discovery matches actual catalog");
        // ADR 0175 §9 (R101.d): the native list carries the report query, and never the schedule
        // operation, which writes the user-level store rather than inspecting the window.
        bool reportRun = false;
        for (const auto &tool : catalog) {
            const auto name = tool.toObject()["name"].toString();
            check(!name.startsWith("transaction.") && name != "document.save" &&
                      name != "view.capture" && name != "report.schedule",
                  "No unscoped write or large capture tools");
            reportRun = reportRun || name == "report.run";
        }
        check(reportRun, "Native MCP lists the report query");
        const auto state = content(client.invoke(
            "session.describe", {{"apiVersion", 1}, {"operation", "session.describe"}}));
        check(state["selectionAvailable"] == true && state["mutationAvailable"] == false,
              "Honest native session capabilities");
        const auto selectedData =
            content(client.invoke("selection.get", query(doc, "selection.get")))["data"].toObject();
        check(selectedData["total"] == 1, "Real native selection over stdio bridge");
        const auto ref = selectedData["items"].toArray()[0].toObject()["ref"].toObject();
        const auto measured = content(client.invoke(
            "measure.entity",
            query(doc, "measure.entity", {{"target", ref}, {"space", "local"}})))["data"]
                                  .toObject();
        check(std::abs(measured["bounds"].toObject()["dimensions"].toArray()[0].toDouble() - 1.2) <
                  tolerance,
              "Real selected window measures 1.2 m");
        const auto camera =
            content(client.invoke("view.describe", query(doc, "view.describe")))["data"].toObject();
        check(camera["selectedCount"] == 1 && camera["clipFromWorld"].toArray().size() == 16,
              "Real camera metadata");
        auto stale = query(doc, "selection.get");
        stale["expectedRevision"] = "0";
        check(client.invoke("selection.get", stale)["result"]
                      .toObject()["structuredContent"]
                      .toObject()["code"] == "STALE_REVISION",
              "Stale query rejected");
        auto wrong = query(doc, "selection.get");
        wrong["documentId"] = "other";
        check(client.invoke("selection.get", wrong)["result"].toObject()["isError"] == true,
              "Wrong document rejected");
        check(client.invoke("document.save", {{"apiVersion", 1}, {"operation", "document.save"}})
                  .contains("error"),
              "Write tool rejected");
        auto confused = query(doc, "view.capture");
        confused["operation"] = "selection.get";
        check(client.invoke("selection.get", confused).contains("error"),
              "Mixed discriminator cannot bypass catalog");
        check(encodeContainer(doc) == bytes && doc.isCurrentSnapshot(stamp) &&
                  view.selectionState().entities() == selection,
              "Inspection preserves model, history and selection");
        client.send(rpc(2, "resources/list"));
        const auto uri = client.read()["result"]
                             .toObject()["resources"]
                             .toArray()[0]
                             .toObject()["uri"]
                             .toString();
        client.send(
            rpc(7, "subscriptions/listen",
                {{"notifications", QJsonObject{{"resourceSubscriptions", QJsonArray{uri}}}}}));
        check(client.read()["method"] == "notifications/subscriptions/acknowledged",
              "Resource subscription acknowledged");
        view.selectEntities({{second, SelectionKind::Body, 0}});
        check(client.read()["method"] == "notifications/resources/updated",
              "Manual selection change notifies despite unchanged count and revision");
        client.close();
        check(client.read()["id"] == 7, "EOF completes outstanding subscription");
        check(window.isVisible() && encodeContainer(doc) == bytes && service.listening(),
              "Disconnect leaves editor and model alive");
        check(QTest::qWaitFor([&] { return service.clientCount() == 0; }),
              "Disconnected client reclaimed");
        Client first(path), another(path);
        check(QTest::qWaitFor([&] { return service.clientCount() == 2; }), "Two clients admitted");
        Client excess(path);
        check(QTest::qWaitFor([&] { return excess.process.state() == QProcess::NotRunning; }),
              "Third client rejected");
        first.close();
        another.close();
        check(QTest::qWaitFor([&] { return service.clientCount() == 0; }),
              "Client slots reclaimed");
        // Raw same-user peer checks the service bound independently of the bridge.
        QLocalSocket raw;
        raw.connectToServer(path);
        check(QTest::qWaitFor([&] { return raw.state() == QLocalSocket::ConnectedState; }),
              "Raw peer connected");
        raw.write(QByteArray(sessionWireBytes + 2, ' '));
        check(QTest::qWaitFor([&] { return raw.state() == QLocalSocket::UnconnectedState; }),
              "Oversized unterminated wire closed");
        check(QTest::qWaitFor([&] { return service.clientCount() == 0; }),
              "Oversized peer reclaimed");
        QLocalSocket slow;
        slow.setReadBufferSize(1);
        slow.connectToServer(path);
        check(QTest::qWaitFor([&] { return slow.state() == QLocalSocket::ConnectedState; }),
              "Slow peer connected");
        const auto listRequest =
            QJsonDocument(rpc(1, "tools/list")).toJson(QJsonDocument::Compact) + '\n';
        for (int i = 0; i < 200; ++i)
            slow.write(listRequest);
        QTest::qWait(150);
        {
            Client healthy(path);
            const auto health = content(healthy.invoke(
                "session.describe", {{"apiVersion", 1}, {"operation", "session.describe"}}));
            check(health["documentId"] == QString::fromStdString(doc.identity()),
                  "Backpressured client does not block GUI or another client");
            healthy.close();
        }
        slow.abort();
        check(QTest::qWaitFor([&] { return service.clientCount() == 0; }),
              "Slow reader disconnect reclaimed");
        // EOF without a final newline still delivers the final request before closing.
        {
            Client finalLine(path);
            finalLine.process.write(
                QJsonDocument(rpc(44, "server/discover")).toJson(QJsonDocument::Compact));
            finalLine.close();
            check(finalLine.read()["id"] == 44, "Unterminated final request survives bridge EOF");
        }
        check(QTest::qWaitFor([&] { return service.clientCount() == 0; }),
              "Final-line client reclaimed");
        Client replacement(path);
        check(QTest::qWaitFor([&] { return service.clientCount() == 1; }),
              "Replacement test attached");
        window.openPath("examples/m4-room-study.sketchyup");
        check(QTest::qWaitFor([&] {
                  return !service.listening() &&
                         replacement.process.state() == QProcess::NotRunning;
              }),
              "Reopening same identity closes old document session scope");
        check(window.isVisible(), "Scope replacement does not close window");
        // The old listener can shut down before Wayland presents the replacement model.
        // Capture only after the reopened viewport has drawn a frame at the current scale.
        QSignalSpy frames(&view, &QOpenGLWidget::frameSwapped);
        view.update();
        check(QTest::qWaitFor([&] {
            return !frames.isEmpty() && window.windowHandle()->isExposed() && view.rendererReady();
        }), "Reopened viewport presented a frame");
        compactDesktop(window, files);
        std::cout << "Native MCP selection, scope, subscriptions, EOF and resource bounds passed; "
                     "platform="
                  << QGuiApplication::platformName().toStdString()
                  << " DPR=" << window.devicePixelRatioF() << '\n';
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
