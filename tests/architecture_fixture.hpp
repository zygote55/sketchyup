#pragma once

#include "core/annotation_anchors.hpp"
#include "core/drawing_sheets.hpp"
#include "core/groups.hpp"
#include "core/scenes.hpp"
#include "core/wall_commands.hpp"
#include "io/assembly_source.hpp"
#include "io/component_library.hpp"
#include "io/drawing_items.hpp"
#include <QFile>
#include <array>
#include <cmath>
#include <stdexcept>

namespace sketchy::architecture_test {

inline constexpr auto southName = "South Wall";
inline constexpr auto eastName = "East Wall";
inline constexpr auto northName = "North Wall";
inline constexpr auto westName = "West Wall";
inline constexpr auto dividerName = "Shared Divider";
inline constexpr auto doorName = "Divider Door";
inline constexpr auto windowName = "Divider Window";
inline constexpr auto sheetName = "Revision Plan";
inline constexpr auto viewName = "Two-Room Plan";

struct Furniture {
    const char *name;
    double x, width, depth, height;
};

inline constexpr std::array furniture{
    Furniture{"West Bench", .5, .75, .6, .5},
    Furniture{"Middle Cabinet", 1.5, 1, .5, .9},
    Furniture{"East Chest", 3, .5, .7, .7},
};
inline constexpr double furnitureY = 2.5;

inline void check(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

inline void near(double actual, double expected, const std::string &message) {
    check(std::abs(actual - expected) < 1e-7,
          message + " (expected " + std::to_string(expected) + ", got " + std::to_string(actual) + ")");
}

inline void acceptPlanView(Document &doc, Id view) {
    const auto status = evaluateDrawingView(doc, view);
    check(!status.fingerprint.empty(), "Plan view must have a measured fingerprint");
    acceptDrawingViews(doc, {{view, {doc.revision(), status.fingerprint}}});
}

inline Id insertOpeningAssembly(Document &doc, const QString &sourceDirectory, const char *slug,
                                const char *name) {
    QFile file(sourceDirectory + "/resources/assemblies/" + slug + ".json");
    check(file.open(QIODevice::ReadOnly), "Cannot read assembly " + std::string(slug));
    const auto bundle = decodeComponentBundle(buildAssemblyBundle(file.readAll()));
    const Id instance = insertLibraryComponent(doc, bundle).component.instance;
    renameEntity(doc, instance, name);
    return instance;
}

inline void addPlanSheet(Document &doc, Id west, Id divider) {
    SceneSnapshot top;
    top.camera = SceneCamera{};
    top.camera->target = {5, 3, 0};
    top.camera->yaw = 0;
    top.camera->pitch = 90;
    top.camera->distance = 20;
    top.camera->orthographic = true;
    const Id scene = createScene(doc, "Plan from Above", top);
    const Id sheet = createDrawingSheet(doc, sheetName, {420, 297}, "A-151", 10);
    DrawingViewRecord record;
    record.name = viewName;
    record.sheet = sheet;
    record.source = {DrawingViewSourceKind::Scene, scene};
    record.frame = {20, 20, 260, 180};
    record.scaleDenominator = 50;
    const Id view = createDrawingView(doc, record);

    // The two finished jamb vertices lie on y = .1. The stable wall roles move
    // the second vertex with the divider while the first remains at x = .1.
    const auto &walls = doc.wallGraph()->walls;
    DrawingDimensionItem dimension;
    dimension.view = view;
    dimension.anchors = {
        vertexAnchor(doc, west, walls.at(west).roles.vertices.at("end/left/top")),
        vertexAnchor(doc, divider, walls.at(divider).roles.vertices.at("start/left/top"))};
    dimension.orientation = DrawingDimensionOrientation::Aligned;
    dimension.offsetMm = -10;
    const auto mapping = drawingViewMapping(doc, view);
    check(mapping.projection.has_value(), "Plan view must have a measured projection");
    for (std::size_t i = 0; i < dimension.anchors.size(); ++i) {
        const auto point = mapping.projection->worldToSheet(dimension.anchors[i].fallback);
        dimension.lastMm[i] = {point.x, point.y};
    }
    createDrawingItem(doc, sheet, dimension);
    acceptPlanView(doc, view);
}

inline Document createFixture(const QString &sourceDirectory) {
    Document doc;
    const Id south = createWall(doc, WallPointNode{0, 0}, WallPointNode{10, 0}, .2);
    const auto first = doc.wallGraph()->walls.at(south);
    const Id east = createWall(doc, first.end, WallPointNode{10, 6}, .2);
    const Id north = createWall(doc, doc.wallGraph()->walls.at(east).end, WallPointNode{0, 6}, .2);
    const Id west = createWall(doc, doc.wallGraph()->walls.at(north).end, first.start, .2);
    const Id divider = createWall(doc, WallTeeNode{south, 4}, WallTeeNode{north, 6}, .2);
    for (const auto &[id, name] : {std::pair{south, southName}, {east, eastName}, {north, northName},
                                  {west, westName}, {divider, dividerName}})
        renameEntity(doc, id, name);

    const Id door = insertOpeningAssembly(doc, sourceDirectory, "interior-door", doorName);
    const Id window = insertOpeningAssembly(doc, sourceDirectory, "casement-window", windowName);
    setWallOpening(doc, door, {divider, WallSide::Right, WallOpeningKind::Door, 1.5, 0, .9, 2.1});
    setWallOpening(doc, window, {divider, WallSide::Left, WallOpeningKind::Window, 4, .8, 1, 1.2});
    editWallRules(doc, {{door, WallFixedOffset{divider, WallRuleAnchor::Start, 0, 1.5}},
                        {window, WallFixedOffset{divider, WallRuleAnchor::Opening, door, 2.5}}});

    for (const auto &item : furniture) {
        const Id body = doc.addFace({{{0, 0, 0}, {item.width, 0, 0}, {item.width, item.depth, 0},
                                     {0, item.depth, 0}}}, item.name);
        doc.extrude(body, doc.bodies().at(body)->surface.faces.begin()->first, item.height);
        doc.transform(body, Transform::translation({item.x, furnitureY, 0}));
    }
    addPlanSheet(doc, west, divider);
    return doc;
}

} // namespace sketchy::architecture_test
