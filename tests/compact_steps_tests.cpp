#include "automation/commands.hpp"
#include "automation/compact_steps.hpp"
#include "core/component_records.hpp"
#include <QCoreApplication>
#include <algorithm>
#include <iostream>

using namespace sketchy;

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

QJsonObject step(const char *id, QJsonObject input) {
    return {{"stepId", id}, {"input", input}};
}

QJsonObject metadata(const Document &doc) {
    return {{"apiVersion", 1},
            {"documentId", QString::fromStdString(doc.identity())},
            {"expectedRevision", QString::number(doc.revision())}};
}

template <typename Call>
void checkError(Call call, const char *code, const char *path, bool started) {
    try {
        call();
    } catch (const CompactStepError &error) {
        check(error.code() == code, error.what());
        check(error.path() == path && error.evaluationStarted() == started,
              "Compact error has the wrong path or effect");
        if (error.code() == "ASSERTION_FAILED") {
            const auto details = error.details();
            check(details["actual"] == QJsonArray{2, 0, 0} && details["expected"] == QJsonArray{3, 0, 0}
                      && details["space"] == "world" && details["unit"] == "m",
                  "Assertion failure reports typed measurement details");
        }
        if (error.path() == "/steps/0/input/width")
            check(error.details() == QJsonObject{{"minimum", .3}, {"maximum", 10}, {"unit", "m"}},
                  "Width refusal reports typed bounds");
        return;
    }
    throw std::runtime_error("Expected a compact step refusal");
}

void faceReferences() {
    Document base;
    const auto face = compactCommandDescription("geometry.face")["example"].toObject();
    const auto area = compactCommandDescription("assert.measurement")["example"].toObject();
    const auto move = compactCommandDescription("geometry.translate")["example"].toObject();
    const auto created = compileCompactSteps({}, {step("panel", face), step("area", area)},
                                             CompactStepClass::Create);
    check(created.steps[0].toObject()["input"].toObject()["name"] == "Face",
          "Face default was normalized");
    QJsonArray commands;
    auto first = base.readSnapshot();
    executeCompactBatch(first, metadata(base), created, {}, commands);
    check(commands[1].toObject()["body"].isString() && first.bodies().size() == 1,
          "The producing edit supplied the measured body");
    auto minimum = area;
    minimum["metric"] = "minimum";
    minimum["expected"] = QJsonArray{3, 0, 0};
    const auto failed = compileCompactSteps(created.steps, {step("move", move), step("min", minimum)},
                                            CompactStepClass::Modify);
    auto draft = base.readSnapshot();
    const auto originalCommands = commands;
    checkError([&] { executeCompactBatch(draft, metadata(base), failed, {}, commands); },
               "ASSERTION_FAILED", "/steps/1/input/expected", true);
    check(draft.bodies().empty() && draft.revision() == base.revision() && commands == originalCommands,
          "A failed assertion leaves the draft and previous resolution intact");
    minimum["expected"] = QJsonArray{2, 0, 0};
    const auto corrected = compileCompactSteps(created.steps, {step("move", move), step("min", minimum)},
                                               CompactStepClass::Modify);
    executeCompactBatch(draft, metadata(base), corrected, {}, commands);
    const auto body = commands[1].toObject()["body"].toString();
    check(draft.bodies().size() == 1 && commands[2].toObject()["body"] == body &&
              commands[3].toObject()["body"] == body && base.bodies().empty(),
          "Cumulative preparation resolved all uses against the same production site");
    auto priorMinimum = minimum;
    priorMinimum["expected"] = QJsonArray{0, 0, 0};
    const auto guarded = compileCompactSteps({}, {step("panel", face), step("origin", priorMinimum)},
                                             CompactStepClass::Create);
    const auto moved = compileCompactSteps(guarded.steps, {step("move", move)},
                                           CompactStepClass::Modify);
    auto candidate = base.readSnapshot();
    bool priorRejected = false;
    try {
        executeCompactBatch(candidate, metadata(base), moved, {}, commands);
    } catch (const CompactStepError &error) {
        priorRejected = error.code() == "ASSERTION_FAILED" && error.path().isEmpty() &&
                        error.details()["stepId"] == "origin";
    }
    check(priorRejected && candidate.bodies().empty(),
          "An earlier accepted assertion checks the final candidate and retains its step identity");
    checkError([&] { compileCompactSteps({}, {step("move", move), step("panel", face)},
                                         CompactStepClass::Create); },
               "INVALID_STEP_REFERENCE", "/steps/0/input/body", false);
    auto nested = face;
    nested["client-supplied-field"] = QJsonArray{move};
    checkError([&] { compileCompactSteps({}, {step("panel", nested)}, CompactStepClass::Create); },
               "INVALID_REQUEST", "/steps/0/input", false);
    checkError([&] { compileCompactSteps({}, {step("unsafe", {{"command", "component.edit"}})},
                                         CompactStepClass::Modify); },
               "PERMISSION_DENIED", "/steps/0/input/command", false);
}

void windowResize() {
    Document base;
    auto setup = metadata(base);
    setup["commands"] = QJsonArray{QJsonObject{{"command", "assembly.room"}}};
    const auto room = executeBatch(base, setup)["recipeOperations"].toArray()[0].toObject();
    const auto window = room["windows"].toArray()[0].toObject()["body"].toString().toULongLong();
    const auto description = compactCommandDescription("assembly.window.resize");
    const auto outputs = description["outputSchema"].toObject()["properties"].toObject();
    check(outputs["body"].toObject()["const"] == "body" &&
              outputs["glass"].toObject()["const"] == "body",
          "Window resize advertises the placement and glass as typed body outputs");
    const auto resize = description["example"].toObject();
    const auto dimensions = QJsonObject{{"command", "assert.measurement"},
                                        {"body", QJsonObject{{"stepId", "resize"}, {"output", "body"}}},
                                        {"space", "local"}, {"metric", "dimensions"},
                                        {"expected", QJsonArray{1.4, .1, 1}}, {"tolerance", .001}};
    auto clear = dimensions;
    clear["body"] = QJsonObject{{"stepId", "resize"}, {"output", "glass"}};
    clear["expected"] = QJsonArray{1.24, 0, .84};
    auto move = compactCommandDescription("geometry.translate")["example"].toObject();
    move["body"] = clear["body"];
    checkError([&] { compileCompactSteps({}, {step("resize", resize), step("move", move)},
                                         CompactStepClass::Modify); },
               "INVALID_STEP_REFERENCE", "/steps/1/input/body", false);
    auto outOfRange = resize;
    outOfRange["width"] = 1400;
    checkError([&] { compileCompactSteps({}, {step("resize", outOfRange)}, CompactStepClass::Modify); },
               "INVALID_REQUEST", "/steps/0/input/width", false);
    CompactTargetResolver resolve = [&](const QString &handle, CompactTargetKind kind,
                                        const Document &candidate, qsizetype index) -> Id {
        check(handle == "t_window" && candidate.instances().contains(window) &&
                  index == 0 && kind == CompactTargetKind::Instance,
              "Only the resize consumes the original placement handle");
        return window;
    };
    auto draft = base.readSnapshot();
    QJsonArray commands;
    const auto steps = compileCompactSteps({}, {step("resize", resize), step("size", dimensions)},
                                           CompactStepClass::Modify);
    const auto checked = compileCompactSteps(steps.steps, {step("clear", clear)},
                                             CompactStepClass::Check);
    const auto result = executeCompactBatch(draft, metadata(base), checked, resolve, commands);
    const auto report = result["recipeOperations"].toArray()[0].toObject();
    check(report["scope"] == "instance" && report["outerWidth"] == 1.4 &&
              commands[0].toObject()["body"] == QString::number(window) &&
              commands[1].toObject()["body"] == QString::number(window),
          "Compact preparation used the instance-only window recipe");
    const auto glass = commands[2].toObject()["body"].toString().toULongLong();
    const auto &placement = *draft.instances().at(window);
    check(report["madeUnique"].toBool() && glass != window &&
              draft.bodies().at(glass)->parent == window &&
              std::get<std::string>(draft.bodies().at(glass)->properties.at("recipe.role")) ==
                  "glass" &&
              std::ranges::any_of(placement.members, [=](const auto &entry) {
                  return entry.second == glass;
              }),
          "The measured glass belongs to the resized placement after the definition split");

    auto denied = base.readSnapshot();
    const auto revision = denied.revision();
    const auto previousCommands = commands;
    checkError([&] {
        executeCompactBatch(denied, metadata(base), checked, resolve, commands,
                            [&](const Document &, Id id, qsizetype index) {
                                if (index == 2 && id == glass)
                                    throw InspectionError("PERMISSION_DENIED", "Outside scope");
                            });
    }, "INVALID_STEP_REFERENCE", "/steps/0/input/body", true);
    check(denied.revision() == revision && commands == previousCommands,
          "A denied glass reference leaves the candidate and resolution intact");
}

void materialCreate() {
    Document base;
    const auto description = compactCommandDescription("material.create");
    check(description["outputSchema"].toObject()["properties"].toObject().isEmpty(),
          "Material creation exposes no step output");
    const auto swatch = QJsonObject{{"command", "material.create"},
                                    {"name", "Intervening swatch"},
                                    {"color", QJsonArray{0.2, 0.4, 0.6}}};
    const auto steps = compileCompactSteps({}, {step("swatch", swatch)}, CompactStepClass::Create);
    auto area = compactCommandDescription("assert.measurement")["example"].toObject();
    area["body"] = QJsonObject{{"stepId", "swatch"}, {"output", "body"}};
    checkError([&] { compileCompactSteps(steps.steps, {step("area", area)},
                                         CompactStepClass::Check); },
               "INVALID_STEP_REFERENCE", "/steps/0/input/body", false);
    auto textured = swatch;
    textured["asset"] = "1";
    checkError([&] { compileCompactSteps({}, {step("swatch", textured)},
                                         CompactStepClass::Create); },
               "INVALID_REQUEST", "/steps/0/input", false);

    auto draft = base.readSnapshot();
    QJsonArray commands;
    const auto checkRoot = [](const Document &, Id id, qsizetype index) {
        check(!id && index == 0, "Material creation checks root scope");
    };
    checkError([&] {
        executeCompactBatch(draft, metadata(base), steps, {}, commands,
                            [&](const Document &candidate, Id id, qsizetype index) {
                                checkRoot(candidate, id, index);
                                throw InspectionError("PERMISSION_DENIED", "Outside scope");
                            });
    }, "PERMISSION_DENIED", "/steps/0/input", false);
    check(draft.materials() == base.materials() && commands.isEmpty(),
          "Root scope refusal leaves the draft unchanged");

    const auto result = executeCompactBatch(draft, metadata(base), steps, {}, commands, checkRoot);
    const auto created = result["createdMaterials"].toArray();
    check(created.size() == 1 && commands == QJsonArray{swatch} && draft.bodies().empty(),
          "The compact batch created a material through the shared executor");
    const auto &material = *draft.materials().at(created[0].toString().toULongLong());
    check(material.name == "Intervening swatch" &&
              material.color == std::array{0.2f, 0.4f, 0.6f} && material.opacity == 1 &&
              !material.asset && !material.textureSize,
          "The shared executor created the requested untextured swatch");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        faceReferences();
        windowResize();
        materialCreate();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
