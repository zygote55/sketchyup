#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "automation/commands.hpp"
#include "automation/mcp.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLocale>
#include <QPlainTextEdit>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sketchy;

namespace {
void check(bool condition, const QString &message) {
    if (!condition)
        throw std::runtime_error(message.toStdString());
}

template <class Widget> Widget &control(QObject &parent, const char *name) {
    auto *widget = parent.findChild<Widget *>(name);
    check(widget != nullptr, QString::fromLatin1(name));
    return *widget;
}

QDialog &connectionDialog(Window &window) {
    QDialog *visible = nullptr;
    check(QTest::qWaitFor([&] {
        for (auto *dialog : window.findChildren<QDialog *>("mcpInspectDialog")) {
            if (dialog->isVisible()) {
                visible = dialog;
                return true;
            }
        }
        return false;
    }), "Local MCP dialog opens");
    check(QTest::qWaitForWindowActive(visible), "Local MCP dialog accepts keyboard input");
    return *visible;
}

void press(QPushButton &button) {
    if (QGuiApplication::platformName() == "xcb")
        button.window()->activateWindow();
    button.setFocus(Qt::TabFocusReason);
    if (!QTest::qWaitFor([&] { return button.hasFocus(); }))
        throw std::runtime_error("Could not focus " + button.objectName().toStdString());
    QTest::keyClick(&button, Qt::Key_Space);
}

QString consent(Window &window, bool propose) {
    control<QAction>(window, "view.mcpInspect").trigger();
    auto &dialog = connectionDialog(window);
    auto &profile = control<QComboBox>(dialog, "mcpConsentProfile");
    auto &start = control<QPushButton>(dialog, "mcpInspectStart");
    check(profile.currentText() == "Inspect" && !start.isDefault() &&
              !control<QCheckBox>(dialog, "mcpInspectImages").isChecked(),
          "Consent defaults to Inspect with images disabled and requires explicit Start");
    if (propose)
        QTest::keyClick(&profile, Qt::Key_Down);
    check(profile.currentText() == (propose ? "Propose" : "Inspect"), "Selected MCP profile");
    press(start);
    auto &command = control<QLineEdit>(dialog, "mcpInspectCommand");
    check(command.isVisible() && command.isReadOnly() &&
              command.text().contains("sketchyup-cli") && command.text().contains(" --mcp-connect "),
          "Consent starts the listener and shows the bridge command");
    press(control<QPushButton>(dialog, "mcpInspectCopy"));
    const auto copied = QApplication::clipboard()->text();
    check(copied == command.text(), "Copy uses the exact command displayed by the window");
    QTest::keyClick(&dialog, Qt::Key_Escape);
    return copied;
}

class Bridge {
  public:
    explicit Bridge(const QString &command) {
        process_.start("/bin/sh", {"-c", "exec " + command});
        check(process_.waitForStarted(), "The desktop-issued CLI bridge starts");
        const auto discovery = rpc("server/discover")["result"].toObject();
        check(discovery["supportedVersions"].toArray().contains(mcpProtocolVersion),
              "Bridge negotiates the supported MCP protocol");
        const auto catalog = rpc("tools/list")["result"].toObject()["tools"].toArray();
        for (const auto &value : catalog)
            tools_.insert(value.toObject()["name"].toString());
        check(tools_.contains("model.find"), "The bound model offers target discovery");
    }

    ~Bridge() {
        if (process_.state() != QProcess::NotRunning) {
            process_.kill();
            process_.waitForFinished();
        }
    }

    bool offers(const QString &tool) const { return tools_.contains(tool); }

    QJsonObject call(const QString &tool, QJsonObject arguments = {}) {
        const auto reply = invoke(tool, arguments);
        const auto result = reply["result"].toObject();
        if (result["isError"] != false) {
            const auto error = reply.contains("error") ? reply["error"].toObject()
                                                       : result["structuredContent"].toObject();
            const auto code = error["code"].isDouble() ? QString::number(error["code"].toInt())
                                                       : error["code"].toString();
            throw std::runtime_error(
                QString("%1 failed (%2): %3").arg(tool, code, error["message"].toString()).toStdString());
        }
        return result["structuredContent"].toObject();
    }

    void unavailable(const QString &tool) {
        check(!offers(tool) && invoke(tool, {})["error"].toObject()["code"] == -32602,
              "Unavailable on this binding, including direct invocation: " + tool);
    }

    void close() {
        process_.closeWriteChannel();
        check(QTest::qWaitFor([&] { return process_.state() == QProcess::NotRunning; }, 10000),
              "Bridge closes after stdin EOF");
        check(process_.exitStatus() == QProcess::NormalExit && process_.exitCode() == 0,
              "Bridge exits cleanly");
    }

  private:
    QProcess process_;
    QSet<QString> tools_;
    int sequence_{};

    QJsonObject invoke(const QString &tool, const QJsonObject &arguments) {
        return rpc("tools/call", {{"name", tool}, {"arguments", arguments}});
    }

    QJsonObject rpc(const QString &method, QJsonObject params = {}) {
        const auto id = ++sequence_;
        params["_meta"] = QJsonObject{
            {"io.modelcontextprotocol/protocolVersion", mcpProtocolVersion},
            {"io.modelcontextprotocol/clientCapabilities", QJsonObject{}}};
        const auto line = QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id},
                                                    {"method", method}, {"params", params}})
                              .toJson(QJsonDocument::Compact) + '\n';
        check(process_.write(line) == line.size(), "Bridge accepts the MCP request");
        if (!QTest::qWaitFor([&] { return process_.canReadLine(); }, 10000))
            throw std::runtime_error(
                (method + ": bridge reply timed out. " + QString::fromUtf8(process_.readAllStandardError()))
                    .toStdString());
        const auto reply = QJsonDocument::fromJson(process_.readLine()).object();
        check(reply["jsonrpc"] == "2.0" && reply["id"] == id, "Bridge returns the matching JSON-RPC reply");
        return reply;
    }
};

struct Windows {
    QJsonObject left, right;
};

void near(double actual, double expected, const QString &what) {
    check(std::abs(actual - expected) < 1e-6,
          QString("%1: expected %2 m, got %3 m").arg(what).arg(expected).arg(actual));
}

Windows findWindows(Bridge &client, const QJsonObject &base, double leftWidth) {
    const auto found = client.call(
        "model.find", {{"documentId", base["documentId"]}, {"expectedRevision", base["revision"]},
                       {"filters", QJsonObject{{"role", "window"}, {"kind", "component"}}},
                       {"frame", QJsonObject{{"space", "world"}}},
                       {"bounds", QJsonObject{{"minimum", QJsonArray{-100, -100, -100}},
                                              {"maximum", QJsonArray{100, 100, 100}},
                                              {"relation", "intersects"}}}});
    const auto items = found["items"].toArray();
    check(found["revision"] == base["revision"] && found["total"] == 2 &&
              items.size() == 2 && !found.contains("nextCursor"),
          "Discovery finds two window occurrences at the requested live revision");
    const auto x = [](const QJsonObject &item) {
        const auto point = item["worldOrigin"].toArray();
        check(point.size() == 3 && point[0].isDouble(), "Discovery supplies the occurrence position");
        return point[0].toDouble();
    };
    Windows windows{items[0].toObject(), items[1].toObject()};
    if (x(windows.left) > x(windows.right))
        std::swap(windows.left, windows.right);
    check(x(windows.left) < x(windows.right) && windows.left["name"] == "Window A" &&
              windows.right["name"] == "Window B" && windows.left["parentName"] == "Recipe room" &&
              windows.right["parentName"] == windows.left["parentName"] &&
              !windows.left["targetHandle"].toString().isEmpty() &&
              !windows.right["targetHandle"].toString().isEmpty() &&
              windows.left["targetHandle"] != windows.right["targetHandle"],
          "The front-wall left and right windows resolve to distinct targets");
    const auto width = [](const QJsonObject &item) {
        const auto bounds = item["bounds"].toObject();
        const auto min = bounds["minimum"].toArray(), max = bounds["maximum"].toArray();
        check(min.size() == 3 && max.size() == 3, "Live occurrence has world bounds");
        return max[0].toDouble() - min[0].toDouble();
    };
    near(width(windows.left), leftWidth, "Live Window A outer width");
    near(width(windows.right), 1.2, "Live Window B outer width");
    return windows;
}

QJsonObject stage(Bridge &client, const QJsonObject &base, const Windows &windows) {
    const auto draft = client.call("model.draft_begin",
        {{"documentId", base["documentId"]}, {"expectedRevision", base["revision"]},
         {"ttlSeconds", 180}});
    check(!draft["draftHandle"].toString().isEmpty() &&
              !draft["proposalHandle"].toString().isEmpty() &&
              draft["resumeSecret"].toString().size() == 43 && draft["stageVersion"] == 0,
          "Begin issues private draft and resume credentials");
    const QJsonObject resize{{"command", "assembly.window.resize"},
                             {"body", QJsonObject{{"targetHandle", windows.left["targetHandle"]}}},
                             {"scope", "instance"}, {"width", 1.4}};
    const auto reply = client.call("model.modify",
        {{"draftHandle", draft["draftHandle"]}, {"expectedVersion", 0}, {"operationId", "widen_left"},
         {"steps", QJsonArray{QJsonObject{{"stepId", "resize"}, {"input", resize}}}}});
    check(reply["stageVersion"] == 1, "MCP stages the selected instance-only resize");
    return draft;
}

QJsonObject versioned(const QJsonObject &draft) {
    return {{"draftHandle", draft["draftHandle"]}, {"expectedVersion", 1}};
}

QJsonObject address(const QJsonObject &draft) {
    return {{"proposalHandle", draft["proposalHandle"]}};
}

void verifyComparison(const QJsonObject &comparison, const QJsonObject &base) {
    const auto changes = comparison["changes"].toArray();
    check(comparison["documentId"] == base["documentId"] &&
              comparison["beforeRevision"] == base["revision"] &&
              comparison["afterRevision"] != base["revision"] && comparison["changedCount"].toInt() > 0 &&
              changes.size() == comparison["total"].toInt() && !comparison.contains("views"),
          "Numerical comparison pins the live and proposed revisions without images");
    const auto row = [&](const QString &kind, const QString &field, const QJsonValue &key) {
        for (const auto &value : changes) {
            const auto entry = value.toObject();
            const auto name = field == "id" ? entry["id"] : entry["after"].toObject().value(field);
            if (entry["kind"] == kind && name == key)
                return entry;
        }
        throw std::runtime_error(QString("Missing %1 comparison row for %2")
                                     .arg(kind, key.toString()).toStdString());
    };
    const auto left = row("instance", "name", "Window A");
    const auto right = row("instance", "name", "Window B");
    const auto oldDefinition = left["before"].toObject().value("definitionId");
    const auto newDefinition = left["after"].toObject().value("definitionId");
    check(left["scope"] == "instance" && left["change"] == "updated" && oldDefinition != newDefinition &&
              left["after"].toObject()["uniqueDefinition"] == true &&
              right["change"] == "unchanged" && right["before"] == right["after"] &&
              right["after"].toObject()["definitionId"] == oldDefinition,
          "Only Window A leaves the shared definition");
    const auto width = [](const QJsonObject &entry, const char *side) {
        return entry[side].toObject()["dimensions"].toObject()["local"].toArray().at(0).toDouble();
    };
    near(width(left, "before"), 1.2, "Compared Window A before");
    near(width(left, "after"), 1.4, "Compared Window A after");
    near(width(right, "after"), 1.2, "Compared Window B after");

    const auto opening = row("opening", "id", left["id"]);
    const auto sibling = row("opening", "id", right["id"]);
    check(opening["scope"] == "host" && opening["change"] == "updated" &&
              sibling["change"] == "unchanged" && sibling["before"] == sibling["after"],
          "Only the selected front-wall opening changes");
    near(opening["after"].toObject()["dimensions"].toObject()["width"].toDouble(), 1.4,
         "Compared Window A wall opening");
    near(sibling["after"].toObject()["dimensions"].toObject()["width"].toDouble(), 1.2,
         "Compared Window B wall opening");
}

void seal(Bridge &client, const QJsonObject &draft) {
    const auto receipt = client.call("model.preview", versioned(draft));
    const auto summary = receipt["summary"].toObject();
    check(receipt["proposalHandle"] == draft["proposalHandle"] && receipt["status"] == "pending" &&
              summary["origin"] == "external" && summary["target"] == "Window A" &&
              summary["scope"] == "instance",
          "The sealed MCP proposal identifies the external origin, target and instance scope");
}

void roomWorkflow(Window &window) {
    auto &doc = window.document();
    auto &view = *window.viewport();
    const auto recipe = executeBatch(
        doc, {{"apiVersion", 1},
              {"documentId", QString::fromStdString(doc.identity())},
              {"expectedRevision", QString::number(doc.revision())},
              {"commands", QJsonArray{QJsonObject{{"command", "assembly.room"}}}}});
    const auto room = recipe["recipeOperations"].toArray().at(0).toObject();
    const auto root = room["room"].toString().toULongLong();
    const auto right = room["windows"].toArray().at(1).toObject()["body"].toString().toULongLong();
    check(doc.bodies().contains(root) && doc.bodies().contains(right), "Room recipe placed in the live window");
    view.refresh();
    view.fit();
    window.resize(1100, 800);
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "Room window is exposed");

    const auto revision = QString::number(doc.revision());
    const auto history = doc.history().position;
    {
        Bridge inspect(consent(window, false));
        const auto base = inspect.call("model.summary");
        check(base["binding"] == "desktop" && base["profile"] == "inspect" &&
                  base["revision"] == revision && base["dirty"] == true,
              "Inspect reads the real live, unsaved room in the bound window");
        findWindows(inspect, base, 1.2);
        inspect.unavailable("model.draft_begin");
        inspect.unavailable("view.thumbnail");
        inspect.close();
    }
    control<QAction>(window, "view.mcpInspect").trigger();
    press(control<QPushButton>(connectionDialog(window), "mcpInspectRevoke"));

    const auto command = consent(window, true);
    QJsonObject draft;
    {
        Bridge client(command);
        const auto base = client.call("model.summary");
        const auto grants = base["grants"].toObject();
        check(base["binding"] == "desktop" && base["profile"] == "propose" &&
                  base["revision"] == revision && grants["inspect"] == true &&
                  grants["image"] == false && grants["save"] == false && grants["export"] == false &&
                  grants["automate"] == false,
              "Propose binds this live room with image, save, export and direct automation denied");
        for (const auto *tool : {"model.commit", "transaction.commit", "model.reconcile",
                                 "model.save", "model.export", "view.thumbnail", "view.capture"})
            client.unavailable(QString::fromLatin1(tool));

        const auto windows = findWindows(client, base, 1.2);
        view.enterContext(root);
        view.setSelection(right);
        check(view.selectionState().entities().contains({right, SelectionKind::Body, 0}),
              "The native selection changed to the other window after discovery");
        draft = stage(client, base, windows);
        auto request = versioned(draft);
        request["limit"] = 100;
        verifyComparison(client.call("model.compare", request), base);
        seal(client, draft);
        check(client.call("proposal.status", address(draft))["status"] == "pending" &&
                  client.call("model.summary") == base && doc.history().position == history,
              "Compare and seal preserve the live revision and history");
        findWindows(client, base, 1.2);
        client.close();
    }

    auto &review = control<QPushButton>(window, "mcpProposalReview");
    check(QTest::qWaitFor([&] { return review.isVisible(); }),
          "A sealed proposal remains reviewable after losing the client connection");
    press(review);
    auto &panel = *window.assistantPanel();
    const auto target = control<QLabel>(panel, "assistantExternalTarget").text();
    const auto measured = control<QPlainTextEdit>(panel, "assistantExternalMeasurements").toPlainText();
    auto &apply = control<QPushButton>(panel, "assistantExternalApply");
    check(apply.isVisible() && apply.isEnabled() && target.contains("Window A") &&
              target.contains("instance") && measured.contains("Before") && measured.contains("Proposed") &&
              measured.contains("1.2 m") && measured.contains("1.4 m"),
          "Native review displays the instance target and measured widening with images disabled");
    check(QString::number(doc.revision()) == revision && doc.history().position == history,
          "Opening review still leaves the document unchanged");
    press(apply);
    check(doc.history().position == history + 1 && doc.history().total == history + 1 &&
              !apply.isEnabled(), "Keyboard Apply publishes once as one native history entry");

    Bridge resumed(command);
    auto proof = address(draft);
    proof["resumeSecret"] = draft["resumeSecret"];
    const auto applied = resumed.call("proposal.reattach", proof);
    const auto after = resumed.call("model.summary");
    check(applied["status"] == "applied" && applied["appliedRevision"] == after["revision"] &&
              after["revision"] != revision, "Reattachment reports the original human-applied revision");
    findWindows(resumed, after, 1.4);

    control<QAction>(window, "edit.undo").trigger();
    check(doc.history().position == history, "One native Undo returns to the recipe history position");
    const auto undone = resumed.call("model.summary");
    const auto originals = findWindows(resumed, undone, 1.2);
    check(resumed.call("proposal.status", address(draft)) == applied,
          "Undo preserves the original terminal receipt");

    const auto stale = stage(resumed, undone, originals);
    seal(resumed, stale);
    // The user can still remove the recipe room while a proposal is pending.
    view.enterContext(0);
    view.setSelection(root);
    control<QAction>(window, "edit.delete").trigger();
    check(!doc.bodies().contains(root), "A competing native edit succeeds during pending review");
    check(QTest::qWaitFor([&] { return !review.isVisible(); }),
          "The competing edit retires the pending proposal");
    const auto retired = resumed.call("proposal.status", address(stale));
    check(retired["status"] == "aborted" && retired["reason"] == "STALE_REVISION" && !retired.contains("appliedRevision") &&
              !apply.isEnabled(), "The stale proposal cannot publish over a native edit");
    control<QAction>(window, "edit.undo").trigger();
    findWindows(resumed, resumed.call("model.summary"), 1.2);
    resumed.close();
}
} // namespace

int main(int argc, char **argv) {
    QTemporaryDir settings, outcomes;
    qputenv("XDG_CONFIG_HOME", settings.path().toUtf8());
    QLocale::setDefault(QLocale::c());
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    setDefaultViewportFormat(format);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QSettings preferences("SketchyUp", "SketchyUp");
    preferences.setValue("defaultUnits", "m");
    preferences.setValue("recoverySeconds", 0);
    preferences.setValue("assistant/provider", "None");
    try {
        check(settings.isValid() && outcomes.isValid(), "Fixture settings and outcomes are isolated");
        AssistantPanel::HostServices services;
        services.outcomeRoot = outcomes.path();
        Window window(nullptr, services);
        roomWorkflow(window);
        std::cout << "Desktop MCP room proposal passed Inspect, Propose, Apply, Undo and stale retirement\n";
    } catch (const std::exception &error) {
        std::cerr << "Desktop MCP room proposal: " << error.what() << '\n';
        return 1;
    }
}
