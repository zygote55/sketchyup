#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "automation/mcp.hpp"
#include "io/document_io.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <utility>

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
    if (QGuiApplication::platformName() == "wayland")
        check(QTest::qWaitForWindowExposed(visible), "Local MCP dialog is visible");
    else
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

QString consentToPropose(Window &window) {
    control<QAction>(window, "view.mcpInspect").trigger();
    auto &dialog = connectionDialog(window);
    auto &profile = control<QComboBox>(dialog, "mcpConsentProfile");
    auto &start = control<QPushButton>(dialog, "mcpInspectStart");
    check(profile.currentText() == "Inspect" && !start.isDefault() &&
              !control<QCheckBox>(dialog, "mcpInspectImages").isChecked(),
          "Consent defaults to Inspect with images disabled and requires explicit Start");
    QTest::keyClick(&profile, Qt::Key_Down);
    check(profile.currentText() == "Propose", "Selected the Propose profile");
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

    QJsonObject refuse(const QString &tool, const QJsonObject &arguments) {
        const auto result = invoke(tool, arguments)["result"].toObject();
        check(result["isError"] == true, tool + " returns a structured refusal");
        return result["structuredContent"].toObject();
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

const auto dividerName = "Shared Divider";
const auto doorName = "Divider Door";
const auto windowName = "Divider Window";
const auto sheetName = "Revision Plan";
const std::array furnitureNames{"West Bench", "Middle Cabinet", "East Chest"};

void near(double actual, double expected, const QString &what) {
    check(std::abs(actual - expected) < 1e-6,
          QString("%1: expected %2, got %3").arg(what).arg(expected).arg(actual));
}

QByteArray workflow(const QString &mode, const QString &path) {
    const auto directory = QDir(QCoreApplication::applicationDirPath());
    auto helper = directory.filePath("architecture_workflow_tests");
#ifdef Q_OS_WIN
    helper += ".exe";
#endif
    QProcess process;
    process.start(helper, {mode, path});
    check(process.waitForStarted(), "Starts the architecture workflow fixture helper");
    check(process.waitForFinished(30000), mode + " did not finish: " + process.errorString());
    const auto output = process.readAllStandardOutput();
    check(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
          mode + " failed for " + QFileInfo(path).fileName() + '\n' +
              QString::fromUtf8(process.readAllStandardError()) + QString::fromUtf8(output));
    return output;
}

QJsonDocument normalized(const QString &path) {
    const auto result = QJsonDocument::fromJson(workflow("--normalize", path));
    check(!result.isNull(), "The workflow helper returns a normalized JSON document");
    return result;
}

QJsonObject versioned(const QJsonObject &draft, int version) {
    return {{"draftHandle", draft["draftHandle"]}, {"expectedVersion", version}};
}

QJsonObject append(const QJsonObject &draft, int version, const QString &operation, QJsonArray steps) {
    auto request = versioned(draft, version);
    request["operationId"] = operation;
    request["steps"] = steps;
    return request;
}

QJsonObject step(const QString &id, const QJsonObject &input) {
    return {{"stepId", id}, {"input", input}};
}

QJsonObject named(const QJsonArray &items, const QString &name) {
    QJsonObject match;
    for (const auto &value : items) {
        const auto item = value.toObject();
        if (item["name"] == name) {
            check(match.isEmpty(), "Unique name in inspection result for " + name);
            match = item;
        }
    }
    check(!match.isEmpty(), "Inspection includes " + name);
    return match;
}

QJsonObject findTarget(Bridge &client, const QJsonObject &base, const QString &name) {
    const auto found = client.call("model.find",
        {{"documentId", base["documentId"]}, {"expectedRevision", base["revision"]}, {"text", name}});
    check(found["documentId"] == base["documentId"] && found["revision"] == base["revision"] &&
              found["matchStatus"] == "unique" && found["total"] == 1 &&
              !found.contains("nextCursor"),
          "Find resolves exactly one target at the live revision for " + name);
    const auto item = named(found["items"].toArray(), name);
    const auto handle = item["targetHandle"].toString();
    check(!handle.isEmpty() && item["reasons"].toArray().contains("name_exact"),
          "Find supplies an edit handle for the exact name " + name);
    return {{"targetHandle", handle}};
}

class Inspection {
  public:
    Inspection(Bridge &client, QJsonObject scope) : client_(client), scope_(std::move(scope)) {}

    QJsonObject read(const QString &query, const QJsonObject &arguments = {}) const {
        auto request = scope_;
        request["query"] = query;
        request["arguments"] = arguments;
        const auto response = client_.call("model.inspect", request);
        check(response["query"] == query && response["data"].isObject(), "Inspection returns " + query);
        return response["data"].toObject();
    }

    QJsonObject entity(const QString &name) const {
        // Inspection queries use references for measurements. Edit handles always come from Find.
        const auto matches = read("entities.query", {{"nameContains", name}});
        return named(matches["items"].toArray(), name);
    }

    QJsonObject bounds(const QJsonObject &entity) const {
        return read("measure.entity", {{"target", entity["ref"]}, {"space", "world"}})
            ["bounds"].toObject();
    }

  private:
    Bridge &client_;
    QJsonObject scope_;
};

double coordinate(const QJsonObject &bounds, const QString &field, int axis) {
    const auto point = bounds[field].toArray();
    check(point.size() == 3 && point.at(axis).isDouble(), "Inspection returns finite world bounds");
    return point.at(axis).toDouble();
}

void verifyAreas(QJsonArray rooms, double first, double second, const QString &source) {
    check(rooms.size() == 2, source + " has two closed rooms");
    std::array<double, 2> areas{};
    for (int i = 0; i < 2; ++i) {
        const QJsonValue area = rooms.at(i).toObject().value("netArea");
        bool parsed = false;
        const double formatted = area.toString().toDouble(&parsed);
        check(area.isDouble() || parsed, source + " supplies numerical net room areas");
        areas.at(i) = area.toDouble(formatted);
    }
    std::ranges::sort(areas);
    near(areas[0], first, source + " smaller net room area");
    near(areas[1], second, source + " larger net room area");
}

void verifyPlan(const Inspection &model, double firstArea, double secondArea,
                double southStation, double northStation, double doorX, double windowX) {
    const auto graph = model.read("document.describe")["wallGraph"].toObject();
    check(graph["wallCount"] == 5 && graph["openingCount"] == 2 &&
              graph["diagnostics"].isArray() && graph["diagnostics"].toArray().isEmpty(),
          "The plan retains its five connected walls, two hosted openings and closed boundaries");
    verifyAreas(graph["rooms"].toArray(), firstArea, secondArea, "Wall graph");

    const auto divider = model.entity(dividerName);
    const auto dividerId = divider["ref"].toObject()["body"].toString();
    const auto wall = divider["wall"].toObject();
    const auto start = wall["start"].toObject();
    const auto end = wall["end"].toObject();
    check(!dividerId.isEmpty() && start["kind"] == "tee" && end["kind"] == "tee",
          "Shared Divider remains attached to both perimeter walls");
    near(start["station"].toDouble(-1), southStation, "South tee station");
    near(end["station"].toDouble(-1), northStation, "North tee station");

    const auto door = model.entity(doorName);
    const auto window = model.entity(windowName);
    const auto doorOpening = door["wallOpening"].toObject();
    const auto windowOpening = window["wallOpening"].toObject();
    check(doorOpening["wall"] == dividerId && doorOpening["kind"] == "door" &&
              doorOpening["side"] == "right" && windowOpening["wall"] == dividerId &&
              windowOpening["kind"] == "window" && windowOpening["side"] == "left",
          "Both named openings keep their host, kind and side");
    near(doorOpening["station"].toDouble(-1), 1.5, "Door opening station");
    near(doorOpening["width"].toDouble(-1), .9, "Door opening width");
    near(windowOpening["station"].toDouble(-1), 4, "Window opening station");
    near(windowOpening["width"].toDouble(-1), 1, "Window opening width");
    near(coordinate(model.bounds(door), "minimum", 0), doorX, "Door body's west bound");
    near(coordinate(model.bounds(window), "minimum", 0), windowX, "Window body's west bound");

    const auto quantities = model.read("report.run", {{"request", QJsonObject{
        {"metrics", QJsonArray{"architecture"}}, {"precision", "full"}}}});
    const auto architecture = quantities["architecture"].toObject();
    const auto walls = architecture["walls"].toArray();
    check(walls.size() == 5 && architecture["openings"].toArray().size() == 2 &&
              architecture["warnings"].isArray() && architecture["warnings"].toArray().isEmpty() &&
              named(walls, dividerName)["openingCount"] == 2,
          "Architecture quantities include both openings on the shared divider");
    verifyAreas(architecture["rooms"].toArray(), firstArea, secondArea, "Quantities report");
}

void verifyLayout(const Inspection &model) {
    std::array<QJsonObject, furnitureNames.size()> bounds;
    QJsonArray ids;
    for (std::size_t i = 0; i < furnitureNames.size(); ++i) {
        const auto entity = model.entity(furnitureNames[i]);
        ids.append(entity["ref"].toObject()["body"]);
        bounds[i] = model.bounds(entity);
    }
    near(coordinate(bounds[0], "minimum", 0), .5, "West Bench's fixed position");
    near(coordinate(bounds[2], "minimum", 0), 3, "East Chest's fixed position");
    const std::array cabinetDimensions{1., .5, .9};
    for (int axis = 0; axis < 3; ++axis)
        near(coordinate(bounds[1], "dimensions", axis), cabinetDimensions.at(axis),
             "Middle Cabinet dimensions");

    // The fixture uses boxes. Overlap in Y and Z makes each X gap the actual clearance.
    const auto verifyClearance = [&](std::size_t left, std::size_t right, double distance) {
        for (int axis = 1; axis < 3; ++axis) {
            check(coordinate(bounds[left], "minimum", axis) < coordinate(bounds[right], "maximum", axis) &&
                      coordinate(bounds[right], "minimum", axis) < coordinate(bounds[left], "maximum", axis),
                  "The furniture boxes overlap in each direction perpendicular to X");
        }
        near(coordinate(bounds[right], "minimum", 0) - coordinate(bounds[left], "maximum", 0), distance,
             QString("Clearance between %1 and %2").arg(furnitureNames[left], furnitureNames[right]));
    };
    verifyClearance(0, 1, .375);
    verifyClearance(1, 2, .375);
    verifyClearance(0, 2, 1.75);

    const auto clearance = model.read("geometry.clearance", {{"bodies", ids}, {"pairBudget", 3}});
    const auto pairs = clearance["items"].toArray();
    check(clearance["space"] == "world" && clearance["pairsExamined"] == 3 && pairs.size() == 3 &&
              clearance["total"] == 3 && clearance["nextCursor"].isNull(), "Solid clearance covers all three furniture pairs");
    std::array<double, 3> distances{};
    for (int i = 0; i < 3; ++i) {
        const auto pair = pairs.at(i).toObject();
        check(pair["classification"] == "separated" && pair["distance"].isDouble(),
              "Each furniture pair has positive solid clearance");
        distances.at(i) = pair["distance"].toDouble();
    }
    std::ranges::sort(distances);
    near(distances[0], .375, "First adjacent solid clearance");
    near(distances[1], .375, "Second adjacent solid clearance");
    near(distances[2], 1.75, "Outer solid clearance");
}

QJsonObject planSheet(const Inspection &model) {
    const auto sheet = named(model.read("drawing_sheets.query")["items"].toArray(), sheetName);
    check(sheet["views"] == 1 && sheet["items"] == 1 && !sheet["id"].toString().isEmpty(),
          "Revision Plan retains one drawing view and one dimension");
    return model.read("drawing_sheet.describe", {{"sheet", sheet["id"]}});
}

QJsonObject planView(const Inspection &model, const QJsonObject &sheet) {
    const auto views = sheet["views"].toArray();
    const auto view = named(views, "Two-Room Plan");
    return model.read("drawing_view.describe", {{"view", view["id"]}})["status"].toObject();
}

void architectureWorkflow(Window &window, const QTemporaryDir &files) {
    const auto fixture = files.filePath("revision.sketchyup");
    const auto manual = files.filePath("manual.sketchyup");
    const auto checkpoint = files.filePath("checkpoint.sketchyup");
    workflow("--write-fixture", fixture);
    workflow("--write-manual", manual);
    const auto original = normalized(fixture);
    const auto expected = normalized(manual);
    check(original != expected, "Manual revision differs from the starting model");

    window.resize(1100, 800);
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "Architecture window is exposed");
    window.openPath(fixture);
    auto &doc = window.document();
    const auto revision = QString::number(doc.revision());
    const auto history = doc.history();
    const auto startingBytes = encodeDocument(doc);
    const auto liveUnchanged = [&] {
        const auto currentHistory = doc.history();
        return QString::number(doc.revision()) == revision && currentHistory.position == history.position &&
               currentHistory.total == history.total && currentHistory.bytes == history.bytes &&
               encodeDocument(doc) == startingBytes;
    };
    const auto checkpointModel = [&] {
        auto snapshot = doc.readSnapshot();
        saveDocument(snapshot, checkpoint);
        return normalized(checkpoint);
    };
    check(checkpointModel() == original && !doc.dirty(), "Desktop opens the canonical starting file");

    const auto command = consentToPropose(window);
    QJsonObject draft;
    {
        Bridge client(command);
        const auto base = client.call("model.summary");
        const auto grants = base["grants"].toObject();
        check(base["binding"] == "desktop" && base["profile"] == "propose" &&
                  base["revision"] == revision && base["dirty"] == false &&
                  grants["inspect"] == true && grants["image"] == false &&
                  grants["save"] == false && grants["export"] == false && grants["automate"] == false,
              "Propose grants inspection and staging of this saved desktop document");
        for (const auto *tool : {"model.commit", "transaction.commit", "model.save", "model.export"})
            client.unavailable(QString::fromLatin1(tool));

        const auto divider = findTarget(client, base, dividerName);
        const auto door = findTarget(client, base, doorName);
        const auto hostedWindow = findTarget(client, base, windowName);
        check(door != hostedWindow, "The hosted door and window have different edit handles");
        QJsonArray furniture;
        for (const auto *name : furnitureNames)
            furniture.append(findTarget(client, base, name));
        const Inspection live(client, {{"documentId", base["documentId"]}, {"expectedRevision", revision}});
        const double doorX = coordinate(live.bounds(live.entity(doorName)), "minimum", 0);
        const double windowX = coordinate(live.bounds(live.entity(windowName)), "minimum", 0);
        verifyPlan(live, 22.04, 33.64, 4., 6., doorX, windowX);
        const auto originalSheet = planSheet(live);
        const auto originalView = planView(live, originalSheet);

        draft = client.call("model.draft_begin",
            {{"documentId", base["documentId"]}, {"expectedRevision", revision}, {"ttlSeconds", 180}});
        check(!draft["draftHandle"].toString().isEmpty() && !draft["proposalHandle"].toString().isEmpty() &&
                  draft["resumeSecret"].toString().size() == 43 && draft["stageVersion"] == 0,
              "The socket opens a private versioned proposal draft");
        const auto slide = client.call("model.modify", append(draft, 0, "slide_divider",
            {step("slide", {{"command", "wall.slide"}, {"wall", divider}, {"distance", -1}})}));
        check(slide["stageVersion"] == 1, "Slide stages at version one");

        const Inspection slid(client, versioned(draft, 1));
        const auto beforeRefusal = slid.read("document.describe");
        const auto doorBeforeRefusal = slid.entity(doorName);
        const auto impossible = step("blocked_door", {{"command", "wall.opening.set"},
            {"placement", door}, {"wall", divider}, {"side", "right"}, {"kind", "door"},
            {"station", 1.5}, {"sill", 0}, {"width", 6}, {"height", 2.1}});
        const auto failure = client.refuse("model.modify", append(draft, 1, "blocked_opening", {impossible}));
        const auto effects = failure["effects"].toObject();
        check(failure["code"] == "WALL_RULE_CLEARANCE" && failure["path"] == "/steps/0/input/width" &&
                  effects["evaluation"] == "started" && effects["draft"] == "unchanged" &&
                  effects["publication"] == "unchanged" && effects["outcome"] == "unchanged",
              "The blocked opening is refused during evaluation with no draft or publication effect: " +
                  QString::fromUtf8(QJsonDocument(failure).toJson(QJsonDocument::Compact)));
        check(client.call("model.draft_describe", versioned(draft, 1))["stageVersion"] == 1 &&
                  slid.read("document.describe") == beforeRefusal &&
                  slid.entity(doorName) == doorBeforeRefusal && client.call("model.summary") == base &&
                  liveUnchanged(),
              "Refusing the opening preserves the accepted slide, draft version and live document");

        const auto distribute = step("distribute", {{"command", "layout.distribute"}, {"placements", furniture},
            {"frame", "world"}, {"axis", "x"}, {"start", furniture.at(0)}, {"end", furniture.at(2)}});
        const auto dimension = step("cabinet_dimensions", {{"command", "assert.measurement"},
            {"body", furniture.at(1)}, {"space", "world"}, {"metric", "dimensions"},
            {"expected", QJsonArray{1, .5, .9}}, {"tolerance", 1e-6}});
        const auto layout = client.call("model.modify", append(draft, 1, "distribute_furniture",
            {distribute, dimension}));
        check(layout["stageVersion"] == 2, "Furniture distribution advances the same draft");
        const auto stagedScope = versioned(draft, 2);
        const Inspection staged(client, stagedScope);
        verifyPlan(staged, 27.84, 27.84, 5., 5., doorX + 1, windowX + 1);
        verifyLayout(staged);
        const auto stagedSheet = planSheet(staged);
        const auto stagedView = planView(staged, stagedSheet);
        check(stagedSheet["id"] == originalSheet["id"] && originalView["state"] == "current" &&
                  stagedView["state"] == "stale" &&
                  !originalView["fingerprint"].toString().isEmpty() &&
                  !stagedView["fingerprint"].toString().isEmpty() &&
                  stagedView["fingerprint"] != originalView["fingerprint"],
              "The same drawing sheet resolves with a changed plan fingerprint in the draft");

        const auto comparison = client.call("model.compare", stagedScope);
        check(comparison["documentId"] == base["documentId"] && comparison["beforeRevision"] == revision &&
                  comparison["afterRevision"] != revision && comparison["changedCount"].toInt() > 0,
              "Comparison shows changes against the original live revision");

        const auto receipt = client.call("model.preview", stagedScope);
        check(receipt["proposalHandle"] == draft["proposalHandle"] && receipt["status"] == "pending" &&
                  receipt["summary"].toObject()["origin"] == "external" &&
                  client.call("model.summary") == base && liveUnchanged(),
              "Sealing the proposal leaves the live file and its native history unchanged");
        client.close();
    }

    auto &review = control<QPushButton>(window, "mcpProposalReview");
    check(QTest::qWaitFor([&] { return review.isVisible(); }),
          "The desktop can review the proposal after the client disconnects");
    press(review);
    auto &panel = *window.assistantPanel();
    auto &apply = control<QPushButton>(panel, "assistantExternalApply");
    const auto measurements = control<QPlainTextEdit>(panel, "assistantExternalMeasurements").toPlainText();
    check(apply.isVisible() && apply.isEnabled() && measurements.contains("Before") &&
              measurements.contains("Proposed") && liveUnchanged(),
          "Native review displays the comparison before publishing the changes");
    press(apply);
    check(doc.history().position == history.position + 1 && doc.history().total == history.total + 1 &&
              !apply.isEnabled() && doc.dirty(),
          "Keyboard Apply publishes one native history entry");

    {
        Bridge resumed(command);
        const auto applied = resumed.call("proposal.reattach",
            {{"proposalHandle", draft["proposalHandle"]}, {"resumeSecret", draft["resumeSecret"]}});
        const auto live = resumed.call("model.summary");
        check(applied["status"] == "applied" && applied["appliedRevision"] == live["revision"] &&
                  live["revision"] != revision,
              "The resume proof reports the revision published by native Apply");
        resumed.close();
    }
    check(checkpointModel() == expected, "The applied model matches the independent manual revision");

    control<QAction>(window, "edit.undo").trigger();
    check(doc.history().position == history.position && checkpointModel() == original,
          "One desktop Undo restores the original normalized model");
    control<QAction>(window, "edit.redo").trigger();
    check(doc.history().position == history.position + 1 && checkpointModel() == expected,
          "One desktop Redo restores the manual revision");

    control<QAction>(window, "file.save").trigger();
    check(!doc.dirty() && normalized(fixture) == expected,
          "Desktop Save writes the manual revision to the open file");
    workflow("--verify", fixture);
    window.openPath(fixture);
    check(!doc.dirty() && checkpointModel() == expected,
          "Reopening the saved file restores the same normalized model");
}
} // namespace

int main(int argc, char **argv) {
    QTemporaryDir settings, outcomes, files;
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
        check(settings.isValid() && outcomes.isValid() && files.isValid(),
              "Settings, proposal outcomes and model files use isolated directories");
        AssistantPanel::HostServices services;
        services.outcomeRoot = outcomes.path();
        Window window(nullptr, services);
        architectureWorkflow(window, files);
        std::cout << "Desktop architecture proposal matched the manual revision through Apply, Undo, Redo and reload\n";
    } catch (const std::exception &error) {
        std::cerr << "Desktop architecture proposal: " << error.what() << '\n';
        return 1;
    }
}
