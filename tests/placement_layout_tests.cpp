#include "automation/commands.hpp"
#include "core/placement_layout.hpp"
#include "io/document_io.hpp"
#include "placement_layout_fixture.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <iostream>
#include <numeric>

using namespace sketchy;
using namespace sketchy::layout_test;
namespace {
QJsonObject batch(const Document &doc, QJsonArray commands) {
    return {{"apiVersion", 1}, {"documentId", QString::fromStdString(doc.identity())},
            {"expectedRevision", QString::number(doc.revision())}, {"commands", commands}};
}

void sameBodies(const Document &a, const Document &b) {
    check(a.bodies().size() == b.bodies().size(), "Layout preserves the number of body records");
    for (const auto &[id, body] : a.bodies())
        check(*body == *b.bodies().at(id), "Body records match");
}

template <class Operation>
void refuse(Document &doc, const char *reason, Operation operation) {
    const auto stamp = doc.saveStamp();
    const auto count = doc.history().total;
    try {
        operation();
    } catch (const std::exception &error) {
        check(std::string_view(error.what()).find(reason) != std::string_view::npos, error.what());
        check(doc.isCurrentSnapshot(stamp) && doc.history().total == count,
              "A failed layout preserves the document and history");
        return;
    }
    throw std::runtime_error("Expected the layout to fail");
}

void geometryAndHistory() {
    CabinetLayout fixture;
    const auto &[left, middle, right] = fixture.cabinets;
    const auto &baseline = fixture.doc;
    auto manual = baseline;
    distributePlacements(manual, fixture.placements(), {fixture.frame, LayoutAxis::X}, left, right);
    fixture.checkGaps(manual);
    check(manual.bodies().at(left) == baseline.bodies().at(left) &&
              manual.bodies().at(right) == baseline.bodies().at(right),
          "Both fixed placement records remain unchanged");
    for (const auto &[id, before] : baseline.bodies()) {
        auto expected = *before;
        const auto &after = *manual.bodies().at(id);
        if (id == middle) {
            near(after.transform.m[12], 5.5, "The middle cabinet translates along X");
            near(after.transform.m[13], 2, "Spacing preserves Y coordinates");
            expected.transform.m[12] = after.transform.m[12];
            expected.transform.m[13] = after.transform.m[13];
        }
        check(after == expected, "Geometry, parents and linear transforms survive");
    }
    check(manual.definitions() == baseline.definitions() && manual.instances() == baseline.instances(),
          "Spacing preserves definitions, bindings and member identities");

    auto dispatched = baseline;
    executeBatch(dispatched, batch(dispatched, {fixture.distribution()}));
    sameBodies(manual, dispatched);
    check(dispatched.history().total == baseline.history().total + 1, "Layout adds one history entry");
    dispatched.undo();
    sameBodies(baseline, dispatched);
    dispatched.redo();
    sameBodies(manual, dispatched);
    refuse(dispatched, "Batch has no committed changes", [&] {
        executeBatch(dispatched, batch(dispatched, {fixture.distribution()}));
    });

    for (auto alignment : {"minimum", "center", "maximum"}) {
        auto aligned = baseline;
        executeBatch(aligned, batch(aligned, {fixture.alignment(alignment)}));
        const auto edge = [&](Id id) {
            const auto [low, high] = fixture.extent(aligned, id, 1);
            return std::string_view(alignment) == "minimum" ? low
                   : std::string_view(alignment) == "maximum" ? high : std::midpoint(low, high);
        };
        const auto expected = std::string_view(alignment) == "minimum" ? .5
                              : std::string_view(alignment) == "maximum" ? 1.2 : .85;
        near(edge(middle), expected, "Middle cabinet aligned to the requested reference");
        near(edge(right), expected, "Right cabinet aligned to the requested reference");
        check(aligned.bodies().at(left) == baseline.bodies().at(left), "Anchor stays byte exact");
        near(fixture.extent(aligned, middle, 0).first, 2.8, "Alignment preserves the X extent");
    }
}

void sharedDefinitionAndEditScopes() {
    CabinetLayout fixture;
    auto &doc = fixture.doc;
    const auto middle = fixture.cabinets[1];
    const auto definition = doc.instances().at(middle)->definition;
    const auto sibling = placeComponent(doc, definition, Transform::translation({4, 5, 0}),
                                        fixture.frame).instance;
    const auto baseline = doc;

    for (const auto &command : {fixture.alignment(), fixture.distribution()}) {
        const auto nested = QJsonArray{command};
        auto edit = QJsonObject{{"command", "component.edit"},
                                {"definition", QString::number(definition)}, {"commands", nested}};
        refuse(doc, "outside component edit mode", [&] { executeBatch(doc, batch(doc, {edit})); });
        edit["instance"] = QString::number(middle);
        refuse(doc, "outside component edit mode", [&] { executeBatch(doc, batch(doc, {edit})); });
        const QJsonObject editInstance{{"command", "component.edit_instance"},
                                       {"body", QString::number(middle)}, {"commands", nested}};
        refuse(doc, "outside component edit mode", [&] {
            executeBatch(doc, batch(doc, {editInstance}));
        });
    }

    executeBatch(doc, batch(doc, {fixture.distribution()}));
    fixture.checkGaps(doc);
    check(doc.definitions() == baseline.definitions() && doc.instances() == baseline.instances(),
          "Spacing preserves the shared definition and both instance bindings");
    for (const auto &[canonical, member] : baseline.instances().at(sibling)->members)
        check(doc.bodies().at(member) == baseline.bodies().at(member) &&
                  doc.worldTransform(member) == baseline.worldTransform(member),
              "The unselected sibling and its members stay in place");
    doc.undo();
    sameBodies(baseline, doc);
}

void refusals() {
    CabinetLayout fixture;
    auto &doc = fixture.doc;
    const auto &[left, middle, right] = fixture.cabinets;
    auto command = fixture.distribution();
    // The right cabinet is now closer than the middle cabinet's complete width.
    doc.transform(right, Transform::translation({1.9, -.4, 0}), fixture.frame);
    refuse(doc, "too little space", [&] {
        executeBatch(doc, batch(doc, {fixture.alignment(), command}));
    });
    doc.undo();

    setEntityState(doc, right, std::nullopt, true);
    refuse(doc, "locked", [&] { executeBatch(doc, batch(doc, {command})); });
    doc.undo();

    const auto child = box(doc, 1, 1, 1);
    const auto group = createGroup(doc, {child}, "Group with locked contents");
    setEntityState(doc, child, std::nullopt, true);
    refuse(doc, "locked", [&] {
        alignPlacements(doc, {left, group}, {}, left, LayoutAlignment::Center);
    });

    command["frame"] = QString::number(middle);
    refuse(doc, "frame must stay fixed", [&] { executeBatch(doc, batch(doc, {command})); });
    command = fixture.distribution();
    command["end"] = command["start"];
    refuse(doc, "distinct selected ends", [&] { executeBatch(doc, batch(doc, {command})); });
    refuse(doc, "contain one another", [&] {
        alignPlacements(doc, {fixture.frame, middle}, {}, middle, LayoutAlignment::Minimum);
    });

    const auto host = box(doc, 8, 8, .5);
    Id top{};
    for (const auto &[face, record] : doc.bodies().at(host)->surface.faces)
        if (doc.bodies().at(host)->surface.normal(face).z > .99)
            top = face;
    check(top != 0, "Host has a top face");
    const auto binding = doc.instances().at(middle);
    const auto member = std::find_if(binding->members.begin(), binding->members.end(),
                                     [&](const auto &entry) { return entry.second != middle; });
    check(member != binding->members.end(), "Cabinet has a geometry member");
    const auto [canonical, middleMember] = *member;
    const auto sourceFace = doc.bodies().at(middleMember)->surface.faces.begin()->first;
    setComponentGlue(doc, binding->definition,
                     ComponentGlue{canonical, sourceFace, {}, {1, 0, 0}, false});
    attachComponent(doc, middle, host, top, {{3, 3, .5}});
    for (const auto hosted : {host, middle})
        refuse(doc, "host or attached placement", [&] {
            alignPlacements(doc, {left, hosted}, {}, left, LayoutAlignment::Center);
        });
}

void orderAndExactFit() {
    Document doc;
    const auto first = box(doc, 1, 1, 1);
    const auto narrow = box(doc, 1, 1, 1);
    const auto wide = box(doc, 2, 1, 1);
    const auto last = box(doc, 1, 1, 1);
    doc.move(narrow, {2, 0, 0});
    doc.move(wide, {2, 0, 0});
    doc.move(last, {4, 0, 0});
    distributePlacements(doc, {last, wide, narrow, first}, {}, first, last);
    near(doc.worldTransform(narrow).point({}).x, 1, "Tied minima order by placement ID");
    near(doc.worldTransform(wide).point({}).x, 2, "Exact fit allows zero gaps");
}

void farRotatedExactFit() {
    Document doc;
    const auto first = box(doc, 1, 1, 1);
    const auto narrow = box(doc, 1, 1, 1);
    const auto wide = box(doc, 2, 1, 1);
    const auto last = box(doc, 1, 1, 1);
    const std::set<Id> placements{first, narrow, wide, last};
    const auto frame = createGroup(doc, placements, "Far rotated frame");
    doc.transform(narrow, Transform::translation({2 + tolerance / 5, 1, 0}), frame);
    doc.transform(wide, Transform::translation({2, 3, 0}), frame);
    doc.transform(last, Transform::translation({4, 4, 0}), frame);
    doc.transform(frame, Transform::translation({900000, -800000, 0}) *
                             Transform::rotation({0, 0, 1}, .63));

    const auto firstBody = doc.bodies().at(first);
    const auto lastBody = doc.bodies().at(last);
    distributePlacements(doc, placements, {frame, LayoutAxis::X}, first, last);
    near(doc.bodies().at(narrow)->transform.m[12], 1, "Near-tied minima order by placement ID");
    near(doc.bodies().at(wide)->transform.m[12], 2, "Exact fit has zero gaps in the far frame");
    check(doc.bodies().at(first) == firstBody && doc.bodies().at(last) == lastBody,
          "Exact fit preserves both fixed ends");

    const auto stamp = doc.saveStamp();
    const auto count = doc.history().total;
    distributePlacements(doc, placements, {frame, LayoutAxis::X}, first, last);
    check(doc.isCurrentSnapshot(stamp) && doc.history().total == count,
          "Repeating spacing in the far frame creates no edit");

    doc.transform(last, Transform::translation({4 - tolerance / 4, 4, 0}), frame);
    doc.transform(narrow, Transform::translation({1.5, 1, 0}), frame);
    distributePlacements(doc, placements, {frame, LayoutAxis::X}, first, last);
    near(doc.bodies().at(narrow)->transform.m[12], 1, "A sub-tolerance deficit uses zero gaps");
    near(doc.bodies().at(wide)->transform.m[12], 2, "Spacing does not introduce negative gaps");
}

void toleranceGroups() {
    Document doc;
    const auto first = box(doc, 1, 1, 1);
    const auto outside = box(doc, 1, 1, 1);
    const auto inside = box(doc, 1, 1, 1);
    const auto lowest = box(doc, 1, 1, 1);
    const auto last = box(doc, 1, 1, 1);
    doc.move(outside, {2 + 1.5 * tolerance, 0, 0});
    doc.move(inside, {2 + .75 * tolerance, 0, 0});
    doc.move(lowest, {2, 0, 0});
    doc.move(last, {4, 0, 0});
    distributePlacements(doc, {first, outside, inside, lowest, last}, {}, first, last);
    near(doc.bodies().at(inside)->transform.m[12], 1, "The first tie group orders by ID");
    near(doc.bodies().at(lowest)->transform.m[12], 2, "The lowest coordinate starts the group");
    near(doc.bodies().at(outside)->transform.m[12], 3, "Ties do not extend past the group's tolerance");
}

void affineFrameAndDocumentBounds() {
    Document doc;
    const auto anchor = box(doc, 1, 1, 1);
    const auto moving = box(doc, 2, 1, 1);
    const auto group = createGroup(doc, {anchor}, "Sheared anchor frame");
    Transform frame;
    frame.m[8] = .5;
    frame.m[10] = -2;
    doc.transform(group, frame);
    doc.move(moving, {1, 0, 2});
    // The fixed cabinet has local Z [0, 1], while the independent box has Z [-1.5, -1].
    const auto original = doc.worldTransform(moving).point({});
    alignPlacements(doc, {anchor, moving}, {group, LayoutAxis::Z}, anchor, LayoutAlignment::Maximum);
    const auto result = doc.worldTransform(moving).point({});
    near(result.x - original.x, 1, "Z alignment follows the chosen shear direction");
    near(result.y - original.y, 0, "Alignment preserves the other frame coordinates");
    near(result.z - original.z, -4, "Z alignment follows the reflected frame axis");

    doc.transform(anchor, Transform::translation({coordinateLimit - 1, 0, 0}));
    const auto narrow = box(doc, .5, 1, 1);
    refuse(doc, "within one million meters", [&] {
        alignPlacements(doc, {narrow, moving, anchor}, {}, anchor, LayoutAlignment::Minimum);
    });
}

#ifdef CLI_PATH
void cliDispatch() {
    CabinetLayout fixture;
    QTemporaryDir files;
    check(files.isValid(), "Create a temporary CLI test directory");
    const auto source = files.filePath("kitchen.sketchyup");
    const auto output = files.filePath("spaced.sketchyup");
    saveDocument(fixture.doc, source);
    QFile script(files.filePath("layout.json"));
    check(script.open(QIODevice::WriteOnly), "Open the CLI layout script");
    const QJsonArray commands{fixture.alignment(), fixture.distribution()};
    check(script.write(QJsonDocument(commands).toJson()) > 0, "Write the CLI layout script");
    script.close();

    QProcess cli;
    cli.start(CLI_PATH, {"--input", source, "--script", script.fileName(), "--output", output});
    check(cli.waitForFinished(10000), "CLI layout completes");
    if (cli.exitStatus() != QProcess::NormalExit || cli.exitCode() != 0)
        throw std::runtime_error(cli.readAllStandardError().toStdString());
    auto dispatched = fixture.doc;
    executeBatch(dispatched, batch(dispatched, commands));
    const auto scripted = loadDocument(output);
    fixture.checkGaps(scripted);
    sameBodies(dispatched, scripted);
}
#endif
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        geometryAndHistory();
        sharedDefinitionAndEditScopes();
        refusals();
        orderAndExactFit();
        farRotatedExactFit();
        toleranceGroups();
        affineFrameAndDocumentBounds();
#ifdef CLI_PATH
        cliDispatch();
#endif
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
