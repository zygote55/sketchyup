#include "io/document_io.hpp"
#include "core/components.hpp"
#include "core/component_regeneration.hpp"
#include "core/document_limits.hpp"
#include "core/wall_graph.hpp"
#include "io/annotations_io.hpp"
#include "io/assets.hpp"
#include "io/component_parameters_io.hpp"
#include "io/document_decode_p.hpp"
#include "io/drawing_items_io.hpp"
#include "io/drawing_sheets_io.hpp"
#include "io/hosted_components_io.hpp"
#include "io/model_style_io.hpp"
#include "io/native_format.hpp"
#include "io/native_limits.hpp"
#include "io/reference_image_io.hpp"
#include "io/presentation_io.hpp"
#include "io/scenes_io.hpp"
#include "io/sections_io.hpp"
#include "io/solar_io.hpp"
#include "io/terrain_io.hpp"
#include "io/text_source_io.hpp"
#include "core/terrain.hpp"
#include "core/terrain_edit.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <limits>
#include <set>
#include <utility>
namespace sketchy {
// This access bridge is confined to native decoding. All adopted bodies were allocated
// by decodeBodies and their topology has already been validated. Remaining record
// validation and publication stay inside Document::restoreRecords.
struct DocumentDecodeAccess {
    template <class... Args> static void restore(Document &document, Args &&...args) {
        document.restoreRecords(true, false, std::forward<Args>(args)...);
    }
};
namespace {
constexpr qint64 fileLimit = NativeLimits::fileBytes;
constexpr qint64 modelLimit = NativeLimits::modelBytes;
QString sid(Id id) { return QString::number(id); }
// One JSON object keyed by a body's record ids. A QJsonObject keeps its keys sorted, and each insert
// moves the entries after its place. Inserting in id order, which the body maps iterate, makes
// that quadratic: 12 s to encode the 96,800 faces of one OBJ body (R113, D-102). The keys are
// sorted first here, so each insert appends. The object is the same.
template <class Records, class Encode>
QJsonObject keyedObject(const Records &records, Encode encode) {
    std::vector<std::pair<QString, QJsonValue>> entries;
    entries.reserve(records.size());
    for (const auto &[id, record] : records)
        entries.emplace_back(sid(id), encode(record));
    std::sort(entries.begin(), entries.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    QJsonObject object;
    for (const auto &[key, value] : entries)
        object.insert(key, value);
    return object;
}
Id readId(const QJsonValue &v, bool allowZero = false) {
    bool ok = false;
    auto s = v.toString();
    auto id = s.toULongLong(&ok);
    if (!v.isString() || !ok || (!allowZero && id == 0) || QString::number(id) != s)
        throw std::runtime_error("Invalid stable ID");
    return id;
}
double number(const QJsonValue &v) {
    if (!v.isDouble() || !std::isfinite(v.toDouble()))
        throw std::runtime_error("Expected finite number");
    return v.toDouble();
}
QJsonArray array(const QJsonValue &v) {
    if (!v.isArray())
        throw std::runtime_error("Expected array");
    return v.toArray();
}
QJsonObject object(const QJsonValue &v) {
    if (!v.isObject())
        throw std::runtime_error("Expected object");
    return v.toObject();
}
void supportedFields(const QJsonObject &record, const QStringList &allowed) {
    for (auto it = record.begin(); it != record.end(); ++it)
        if (!allowed.contains(it.key()))
            throw std::runtime_error("Unsupported document field: " + it.key().toStdString());
}
// Schema 36 stores one bounded graph and the correspondence for its projected topology.
constexpr qsizetype wallRoleKeyLimit = maxWallGraphRoleKeyBytes;

void checkWallGraphCounts(size_t nodes, size_t walls, size_t openings) {
    if (walls == 0 || walls > maxWallGraphWalls || nodes > maxWallGraphNodes ||
        openings > maxWallGraphOpenings)
        throw std::runtime_error("Invalid wall graph table counts");
}
void takeWallRoles(size_t &remaining, size_t count) {
    if (count > maxWallGraphRolesPerTable || count > remaining)
        throw std::runtime_error("Wall graph topology role limit exceeded");
    remaining -= count;
}
QJsonObject wallGraphRecord(const QJsonValue &value, const QStringList &fields) {
    const auto record = object(value);
    if (record.size() != fields.size())
        throw std::runtime_error("Invalid wall graph fields");
    for (const auto &field : fields)
        if (!record.contains(field))
            throw std::runtime_error("Invalid wall graph fields");
    return record;
}
Id readWallGraphRowId(const QJsonValue &value, Id &previous) {
    const Id id = readId(value);
    if (id <= previous)
        throw std::runtime_error("Wall graph IDs must be unique and in ascending order");
    previous = id;
    return id;
}
const char *wallJustificationName(WallJustification justification) {
    switch (justification) {
    case WallJustification::Center:
        return "center";
    case WallJustification::Left:
        return "left";
    case WallJustification::Right:
        return "right";
    }
    throw std::runtime_error("Invalid wall justification");
}
const char *wallRuleAnchorName(WallRuleAnchor anchor) {
    switch (anchor) {
    case WallRuleAnchor::Start:
        return "start";
    case WallRuleAnchor::End:
        return "end";
    case WallRuleAnchor::Opening:
        return "opening";
    }
    throw std::runtime_error("Invalid wall rule anchor");
}
WallRuleAnchor readWallRuleAnchor(const QJsonValue &value) {
    if (value == "start")
        return WallRuleAnchor::Start;
    if (value == "end")
        return WallRuleAnchor::End;
    if (value == "opening")
        return WallRuleAnchor::Opening;
    throw std::runtime_error("Invalid wall rule anchor");
}
WallJustification readWallJustification(const QJsonValue &value) {
    if (value == "center")
        return WallJustification::Center;
    if (value == "left")
        return WallJustification::Left;
    if (value == "right")
        return WallJustification::Right;
    throw std::runtime_error("Invalid wall justification");
}
WallSide readWallSide(const QJsonValue &value) {
    if (value == "left")
        return WallSide::Left;
    if (value == "right")
        return WallSide::Right;
    throw std::runtime_error("Invalid opening side");
}
WallOpeningKind readWallOpeningKind(const QJsonValue &value) {
    if (value == "door")
        return WallOpeningKind::Door;
    if (value == "window")
        return WallOpeningKind::Window;
    throw std::runtime_error("Invalid opening kind");
}
QJsonObject encodeWallRoles(const std::map<std::string, Id> &roles, size_t &remaining) {
    takeWallRoles(remaining, roles.size());
    QJsonObject result;
    for (const auto &[key, id] : roles) {
        if (key.empty() || key.size() > size_t(wallRoleKeyLimit))
            throw std::runtime_error("Invalid wall topology role key length");
        result[QString::fromStdString(key)] = sid(id);
    }
    return result;
}
std::map<std::string, Id> decodeWallRoles(const QJsonValue &value, size_t &remaining) {
    const auto roles = object(value);
    takeWallRoles(remaining, roles.size());
    std::map<std::string, Id> result;
    std::set<Id> ids;
    for (auto it = roles.begin(); it != roles.end(); ++it) {
        const auto key = it.key();
        if (key.isEmpty() || key.size() > wallRoleKeyLimit)
            throw std::runtime_error("Invalid wall topology role key length");
        const auto encoded = key.toUtf8();
        if (encoded.size() > wallRoleKeyLimit || QString::fromUtf8(encoded) != key)
            throw std::runtime_error("Invalid wall topology role key encoding or length");
        const auto id = readId(it.value());
        if (!ids.insert(id).second)
            throw std::runtime_error("Duplicate wall topology role ID");
        result.emplace(encoded.toStdString(), id);
    }
    return result;
}
QJsonArray encodeWallRules(const std::map<Id, WallRule> &rules) {
    if (rules.size() > maxWallGraphRules)
        throw std::runtime_error("Wall graph rule limit exceeded");
    QJsonArray rows;
    for (const auto &[id, rule] : rules) {
        if (const auto *fixed = std::get_if<WallFixedOffset>(&rule)) {
            rows.append(QJsonObject{{"id", sid(id)}, {"kind", "fixed-offset"},
                                    {"wall", sid(fixed->wall)},
                                    {"anchor", wallRuleAnchorName(fixed->anchor)},
                                    {"driver", sid(fixed->driver)}, {"offset", fixed->offset}});
        } else {
            const auto &spacing = std::get<WallEqualSpacing>(rule);
            if (spacing.members.size() > maxWallRuleMembers)
                throw std::runtime_error("Wall rule member limit exceeded");
            QJsonArray members;
            for (const auto member : spacing.members)
                members.append(sid(member));
            rows.append(QJsonObject{{"id", sid(id)}, {"kind", "equal-spacing"},
                                    {"wall", sid(spacing.wall)}, {"members", members},
                                    {"startMargin", spacing.startMargin},
                                    {"endMargin", spacing.endMargin}});
        }
    }
    return rows;
}
std::map<Id, WallRule> decodeWallRules(const QJsonValue &value) {
    const auto rows = array(value);
    if (rows.empty() || rows.size() > qsizetype(maxWallGraphRules))
        throw std::runtime_error("Invalid wall graph rule count");
    std::map<Id, WallRule> rules;
    Id previous{};
    for (const auto &value : rows) {
        const auto record = object(value);
        const auto kind = record["kind"];
        if (kind == "fixed-offset") {
            const auto row =
                wallGraphRecord(value, {"id", "kind", "wall", "anchor", "driver", "offset"});
            const auto id = readWallGraphRowId(row["id"], previous);
            const auto anchor = readWallRuleAnchor(row["anchor"]);
            const auto driver = readId(row["driver"], anchor != WallRuleAnchor::Opening);
            if (anchor != WallRuleAnchor::Opening && driver)
                throw std::runtime_error("Wall endpoint rule requires a zero driver");
            rules.emplace_hint(rules.end(), id,
                               WallFixedOffset{readId(row["wall"]), anchor, driver,
                                               number(row["offset"])});
        } else if (kind == "equal-spacing") {
            const auto row = wallGraphRecord(
                value, {"id", "kind", "wall", "members", "startMargin", "endMargin"});
            const auto id = readWallGraphRowId(row["id"], previous);
            const auto members = array(row["members"]);
            if (members.size() < 2 || members.size() > qsizetype(maxWallRuleMembers))
                throw std::runtime_error("Invalid wall rule member count");
            WallEqualSpacing spacing{readId(row["wall"]), {}, number(row["startMargin"]),
                                     number(row["endMargin"])};
            spacing.members.reserve(members.size());
            for (const auto &member : members)
                spacing.members.push_back(readId(member));
            rules.emplace_hint(rules.end(), id, std::move(spacing));
        } else {
            throw std::runtime_error("Invalid wall graph rule kind");
        }
    }
    return rules;
}
QJsonObject encodeWallGraph(const WallGraph &graph, Id nextNodeId) {
    checkWallGraphCounts(graph.nodes.size(), graph.walls.size(), graph.openings.size());
    QJsonArray nodes, walls, openings;
    for (const auto &[id, node] : graph.nodes) {
        if (const auto *point = std::get_if<WallPointNode>(&node))
            nodes.append(QJsonObject{{"id", sid(id)}, {"kind", "point"},
                                     {"x", point->x}, {"y", point->y}});
        else {
            const auto &tee = std::get<WallTeeNode>(node);
            nodes.append(QJsonObject{{"id", sid(id)}, {"kind", "tee"},
                                     {"carrier", sid(tee.carrier)}, {"station", tee.station}});
        }
    }
    size_t remaining = maxWallGraphRoles;
    for (const auto &[id, wall] : graph.walls) {
        QJsonObject roles{{"vertices", encodeWallRoles(wall.roles.vertices, remaining)},
                          {"edges", encodeWallRoles(wall.roles.edges, remaining)},
                          {"faces", encodeWallRoles(wall.roles.faces, remaining)}};
        walls.append(QJsonObject{{"id", sid(id)}, {"start", sid(wall.start)}, {"end", sid(wall.end)},
                                 {"thickness", wall.thickness},
                                 {"justification", wallJustificationName(wall.justification)},
                                 {"roles", roles}});
    }
    for (const auto &[id, opening] : graph.openings)
        openings.append(QJsonObject{
            {"id", sid(id)}, {"wall", sid(opening.wall)},
            {"side", opening.side == WallSide::Left ? "left" : "right"},
            {"kind", opening.kind == WallOpeningKind::Door ? "door" : "window"},
            {"station", opening.station}, {"sill", opening.sill},
            {"width", opening.width}, {"height", opening.height}});
    QJsonObject record{{"elevation", graph.elevation}, {"height", graph.height},
                       {"nextNodeId", sid(nextNodeId)}, {"nodes", nodes}, {"walls", walls},
                       {"openings", openings}};
    if (!graph.rules.empty())
        record["rules"] = encodeWallRules(graph.rules);
    return record;
}
WallGraph decodeWallGraph(const QJsonValue &value, bool hasRules) {
    QStringList fields{"elevation", "height", "nextNodeId", "nodes", "walls", "openings"};
    if (hasRules)
        fields.append("rules");
    const auto record = wallGraphRecord(value, fields);
    const auto nodes = array(record["nodes"]), walls = array(record["walls"]),
               openings = array(record["openings"]);
    checkWallGraphCounts(nodes.size(), walls.size(), openings.size());
    WallGraph graph;
    graph.elevation = number(record["elevation"]);
    graph.height = number(record["height"]);
    graph.nextNodeId = readId(record["nextNodeId"]);

    Id previousNode{};
    for (const auto &value : nodes) {
        const auto record = object(value);
        const auto kind = record["kind"];
        if (kind == "point") {
            const auto node = wallGraphRecord(value, {"id", "kind", "x", "y"});
            const Id id = readWallGraphRowId(node["id"], previousNode);
            graph.nodes.emplace_hint(graph.nodes.end(), id,
                                     WallPointNode{number(node["x"]), number(node["y"])});
        } else if (kind == "tee") {
            const auto node = wallGraphRecord(value, {"id", "kind", "carrier", "station"});
            const Id id = readWallGraphRowId(node["id"], previousNode);
            graph.nodes.emplace_hint(graph.nodes.end(), id,
                                     WallTeeNode{readId(node["carrier"]), number(node["station"])});
        } else {
            throw std::runtime_error("Invalid wall graph node kind");
        }
    }
    if (graph.nextNodeId <= previousNode)
        throw std::runtime_error("Invalid wall graph node allocator floor");

    size_t remaining = maxWallGraphRoles;
    Id previousWall{};
    for (const auto &value : walls) {
        const auto wall =
            wallGraphRecord(value, {"id", "start", "end", "thickness", "justification", "roles"});
        const Id id = readWallGraphRowId(wall["id"], previousWall);
        const auto roles = wallGraphRecord(wall["roles"], {"vertices", "edges", "faces"});
        graph.walls.emplace_hint(
            graph.walls.end(), id,
            Wall{readId(wall["start"]), readId(wall["end"]), number(wall["thickness"]),
                 readWallJustification(wall["justification"]),
                 {decodeWallRoles(roles["vertices"], remaining),
                  decodeWallRoles(roles["edges"], remaining),
                  decodeWallRoles(roles["faces"], remaining)}});
    }

    Id previousOpening{};
    for (const auto &value : openings) {
        const auto opening = wallGraphRecord(
            value, {"id", "wall", "side", "kind", "station", "sill", "width", "height"});
        const Id id = readWallGraphRowId(opening["id"], previousOpening);
        graph.openings.emplace_hint(
            graph.openings.end(), id,
            WallOpening{readId(opening["wall"]), readWallSide(opening["side"]),
                        readWallOpeningKind(opening["kind"]), number(opening["station"]),
                        number(opening["sill"]), number(opening["width"]),
                        number(opening["height"])});
    }
    if (hasRules)
        graph.rules = decodeWallRules(record["rules"]);
    return graph;
}
QJsonValue encodeTextureMapping(const std::optional<TextureMapping> &mapping) {
    if (!mapping)
        return QJsonValue::Null;
    const auto point = [](Vec3 p) { return QJsonArray{p.x, p.y, p.z}; };
    return QJsonObject{{"origin", point(mapping->origin)},
                       {"uGradient", point(mapping->uGradient)},
                       {"vGradient", point(mapping->vGradient)},
                       {"offset", QJsonArray{mapping->offset.u, mapping->offset.v}}};
}
// Scene records owned by a placement, other than that placement's own root. Schema 26
// stores none of them: they are exact projections of their definitions.
std::set<Id> placementMembers(const ComponentInstances &instances) {
    std::set<Id> members;
    for (const auto &[root, instance] : instances)
        for (const auto &[member, target] : instance->members)
            if (target != root)
                members.insert(target);
    return members;
}
// Scene allocator floors above the projected floor; projection starts each member at the
// floor of the definition record it copies (the referenced root for a nested placement).
QJsonObject placementFloors(const Document &doc, Id root, const ComponentInstance &instance) {
    QJsonObject floors;
    const auto &definition = *doc.definitions().at(instance.definition);
    // A parametric placement projects its variant's members (ADR 0165 §5), repeat
    // copies included; a nested placement starts from its own variant's root.
    const auto variant = doc.componentVariant(root);
    const auto &members = variant ? variant->members : definition.members;
    const auto &references = variant ? variant->references : definition.references;
    for (const auto &[member, target] : instance.members) {
        if (target == root)
            continue;
        const Body *prototype{};
        if (const auto reference = references.find(member); reference != references.end()) {
            const auto &child = *doc.definitions().at(reference->second);
            const auto nested = doc.componentVariant(target);
            prototype = nested ? nested->members.at(child.root).get()
                               : child.members.at(child.root).get();
        } else
            prototype = members.at(member).get();
        const auto &body = *doc.bodies().at(target);
        if (body.surface.nextId != prototype->surface.nextId ||
            body.topology.nextId != prototype->topology.nextId)
            floors[sid(target)] = QJsonArray{sid(body.surface.nextId), sid(body.topology.nextId)};
    }
    return floors;
}
std::string placementMismatch(Id member, Id instance, Id definition) {
    return "Stored member " + std::to_string(member) + " of component instance " +
           std::to_string(instance) + " differs from its definition " +
           std::to_string(definition) + " projection";
}
// Every placement not owned by another placement, in identity order.
std::vector<Id> topLevelPlacements(const ComponentInstances &instances) {
    const auto members = placementMembers(instances);
    std::vector<Id> roots;
    for (const auto &[root, instance] : instances)
        if (!members.contains(root))
            roots.push_back(root);
    return roots;
}
// Bound the expansion before allocating it, using validated definition sizes.
void boundPlacements(const std::map<Id, BodyPtr> &stored, const ComponentDefinitions &definitions,
                     const ComponentInstances &instances, const std::vector<Id> &roots,
                     const std::map<Id, ComponentSize> &sizes,
                     const ComponentVariantIndex &variants) {
    ComponentSize total;
    for (const auto &[id, body] : stored) {
        total.records += 1;
        total.vertices += body->surface.vertices.size();
        total.faces += body->surface.faces.size();
        total.wires += body->surface.wires.size();
        total.edges += body->topology.edges.size();
        total.curves += body->curves.size();
        total.guides += body->guides.size();
    }
    for (auto root : roots) {
        // The stored root is replaced by its projection, which the size already counts.
        if (!instances.at(root) || !sizes.contains(instances.at(root)->definition))
            throw std::runtime_error("Dangling component instance");
        // A parametric placement materializes its variant (ADR 0165 §5).
        const auto variant = variants.placements.find(root);
        const auto size =
            variant == variants.placements.end()
                ? sizes.at(instances.at(root)->definition)
                : componentVariantSize(*definitions.at(instances.at(root)->definition),
                                       variant->second, sizes);
        total.records += size.records - 1;
        total.vertices += size.vertices;
        total.faces += size.faces;
        total.wires += size.wires;
        total.edges += size.edges;
        total.curves += size.curves;
        total.guides += size.guides;
        total.placements += size.placements;
        if (!exceededLimit(limitCounts(total), LimitClass::Placement).empty()) {
            const auto &definition = *definitions.at(instances.at(root)->definition);
            checkLimits(limitCounts(total), LimitClass::Placement, "Document load",
                        "placement #" + std::to_string(root) + " of " +
                            definitionLimitContext(definition.name, definition.id));
        }
    }
}
// Schemas 8-25 store expanded members. Each must equal its projection under the
// canonical comparison; a mismatch names the member, placement and definition.
void verifyStoredPlacements(const ComponentDefinitions &definitions,
                            const ComponentInstances &instances,
                            const std::map<Id, BodyPtr> &bodies) {
    std::map<Id, Id> owner;
    for (const auto &[root, instance] : instances)
        for (const auto &[member, target] : instance->members)
            if (target != root || !owner.contains(target))
                owner[target] = root;
    for (auto root : topLevelPlacements(instances)) {
        if (!bodies.contains(root))
            throw std::runtime_error("Dangling component instance");
        for (const auto &[id, expected] :
             projectComponentPlacement(definitions, instances, root, *bodies.at(root))) {
            const auto placement = owner.contains(id) ? owner.at(id) : root;
            if (!bodies.contains(id) || !matchesComponentProjection(*expected, *bodies.at(id)))
                throw std::runtime_error(
                    placementMismatch(id, placement, instances.at(placement)->definition));
        }
    }
}
// Schema 26: rebuild every placement member from its definition and binding. From
// schema 28 a parametric placement is rebuilt from its variant, evaluated once for the
// whole document before any placement is projected.
void projectPlacements(const ComponentDefinitions &definitions,
                       const ComponentInstances &instances,
                       const std::map<Id, std::map<Id, std::pair<Id, Id>>> &floors,
                       std::map<Id, BodyPtr> &bodies, const ComponentVariantIndex &variants) {
    const auto members = placementMembers(instances);
    for (const auto &[id, body] : bodies)
        if (members.contains(id))
            throw std::runtime_error("Projected component member must not be stored");
    std::map<Id, std::pair<Id, Id>> allFloors;
    for (const auto &[root, records] : floors) {
        const auto &instance = *instances.at(root);
        for (const auto &[target, floor] : records) {
            if (target == root || std::none_of(instance.members.begin(), instance.members.end(),
                                               [&](const auto &m) { return m.second == target; }))
                throw std::runtime_error("Placement floor must name one of its members");
            allFloors[target] = floor;
        }
    }
    for (auto root : topLevelPlacements(instances)) {
        if (!bodies.contains(root))
            throw std::runtime_error("Dangling component instance");
        for (auto &[id, body] :
             projectComponentPlacement(definitions, instances, root, *bodies.at(root), allFloors,
                                       &variants)) {
            if (id == root)
                continue; // The stored root keeps its exact record; restore validates it.
            if (!bodies.emplace(id, std::move(body)).second)
                throw std::runtime_error("Projected component member collides with another record");
        }
    }
    // Every recorded floor must belong to a resolved member.
    for (const auto &[target, floor] : allFloors)
        if (!bodies.contains(target) || bodies.at(target)->surface.nextId != floor.first ||
            bodies.at(target)->topology.nextId != floor.second)
            throw std::runtime_error("Placement floor names an unresolved member");
}
std::optional<TextureMapping> decodeTextureMapping(const QJsonValue &value) {
    if (value.isNull())
        return {};
    const auto record = object(value);
    supportedFields(record, {"origin", "uGradient", "vGradient", "offset"});
    const auto point = [](const QJsonValue &value) {
        const auto values = array(value);
        if (values.size() != 3)
            throw std::runtime_error("Texture mapping vector requires three coordinates");
        return Vec3{number(values[0]), number(values[1]), number(values[2])};
    };
    const auto offset = array(record["offset"]);
    if (offset.size() != 2)
        throw std::runtime_error("Texture offset requires two coordinates");
    TextureMapping mapping{point(record["origin"]), point(record["uGradient"]),
                           point(record["vGradient"]), {number(offset[0]), number(offset[1])}};
    mapping.validate();
    return mapping;
}
// Native JSON stores an integer: -1 is Full, otherwise decimal places. The
// unit-specific range is validated by Document::restoreRecords.
int storedDisplayPrecision(const QJsonValue &value) {
    const auto number = value.toDouble(-2);
    if (!value.isDouble() || number < -1 || number > 16 || number != std::floor(number))
        throw std::runtime_error("Invalid document display precision");
    return int(number);
}
} // namespace
// Schema 33 (R100.b2): a material's texture size, written only when the material has one.
QJsonObject encodeTextureSize(const TextureSize &size) {
    return {{"width", size.width}, {"height", size.height}};
}
TextureSize decodeTextureSize(const QJsonValue &value) {
    const auto record = object(value);
    supportedFields(record, {"width", "height"});
    const TextureSize size{number(record["width"]), number(record["height"])};
    validateTextureSize(size);
    return size;
}
QJsonObject encodeCurve(Id id, const Curve &curve) {
    auto point = [](Vec3 p) { return QJsonArray{p.x, p.y, p.z}; };
    QJsonArray edges;
    for (auto edge : curve.edges)
        edges.append(QJsonArray{sid(edge.edge), edge.reversed});
    return {{"id", sid(id)},
            {"kind", curve.kind == CurveKind::Circle ? "circle"
                     : curve.kind == CurveKind::Arc  ? "arc"
                                                     : "pie"},
            {"center", point(curve.center)},
            {"xAxis", point(curve.xAxis)},
            {"yAxis", point(curve.yAxis)},
            {"radius", curve.radius},
            {"startAngle", curve.startAngle},
            {"sweepAngle", curve.sweepAngle},
            {"segments", int(curve.segments)},
            {"edges", edges}};
}
QJsonObject encodeGuide(Id id, const Guide &guide) {
    QJsonObject result{{"id", sid(id)},
                       {"kind", guide.kind == GuideKind::Point ? "point" : "line"},
                       {"origin", QJsonArray{guide.origin.x, guide.origin.y, guide.origin.z}}};
    if (guide.kind == GuideKind::Line)
        result["direction"] = QJsonArray{guide.direction.x, guide.direction.y, guide.direction.z};
    return result;
}
QJsonArray encodeBodies(const std::map<Id, BodyPtr> &records) {
    QJsonArray bodies;
    for (const auto &[id, b] : records) {
        // A terrain tile's vertices, faces, edges and edge appearances are written empty below
        // (its mesh is in the terrain-mesh chunk), so they are not built here.
        const bool tile = b->terrainTile;
        QJsonArray vertices, faces, wires, edges, curves, guides;
        if (!tile) {
            for (auto [vid, p] : b->surface.vertices)
                vertices.append(QJsonArray{sid(vid), p.x, p.y, p.z});
            for (const auto &[fid, f] : b->surface.faces) {
                QJsonArray loops;
                for (const auto &l : f.loops) {
                    QJsonArray loop;
                    for (Id v : l)
                        loop.append(sid(v));
                    loops.append(loop);
                }
                faces.append(QJsonObject{{"id", sid(fid)}, {"loops", loops}});
            }
        }
        for (auto w : b->surface.wires)
            wires.append(QJsonArray{sid(w[0]), sid(w[1])});
        if (!tile)
            for (const auto &[edgeId, edge] : b->topology.edges)
                edges.append(QJsonArray{sid(edgeId), sid(edge.a), sid(edge.b), edge.wire});
        for (const auto &[curveId, curve] : b->curves)
            curves.append(encodeCurve(curveId, curve));
        for (const auto &[guideId, guide] : b->guides)
            guides.append(encodeGuide(guideId, guide));
        QJsonArray transform;
        for (auto value : b->transform.m)
            transform.append(value);
        QJsonObject properties;
        for (const auto &[key, value] : b->properties)
            std::visit(
                [&](const auto &v) {
                    using T = std::decay_t<decltype(v)>;
                    if constexpr (std::is_same_v<T, std::string>)
                        properties[QString::fromStdString(key)] = QString::fromStdString(v);
                    else
                        properties[QString::fromStdString(key)] = v;
                },
                value);
        QJsonObject edgeAppearances;
        if (!tile)
            edgeAppearances = keyedObject(b->edgeAppearances, [](const auto &style) {
                return QJsonObject{
                    {"hidden", style.hidden}, {"soft", style.soft}, {"smooth", style.smooth}};
            });
        const auto faceColors = keyedObject(
            b->faceColors, [](const auto &color) { return QJsonArray{color[0], color[1], color[2]}; });
        const auto faceMaterials = keyedObject(b->faceMaterials, [](const auto &sides) {
            return QJsonArray{sid(sides.front), sid(sides.back)};
        });
        const auto faceTextureMappings = keyedObject(b->faceTextureMappings, [](const auto &sides) {
            return QJsonArray{encodeTextureMapping(sides.front), encodeTextureMapping(sides.back)};
        });
        bodies.append(
            QJsonObject{{"id", sid(id)},
                        {"materials", QJsonArray{sid(b->materials.front), sid(b->materials.back)}},
                        {"faceMaterials", faceMaterials},
                        {"faceTextureMappings", faceTextureMappings},
                        {"edgeAppearances", edgeAppearances},
                        {"parent", sid(b->parent)},
                        {"kind", b->referenceImage ? "reference_image" : b->kind == BodyKind::Group ? "group" : b->kind == BodyKind::Terrain ? "terrain" : "geometry"},
                        {"faceColors", faceColors},
                        {"hidden", b->hidden},
                        {"locked", b->locked},
                        {"tag", sid(b->tag)},
                        {"transform", transform},
                        {"properties", properties},
                        {"name", QString::fromStdString(b->name)},
                        {"color", QJsonArray{b->color[0], b->color[1], b->color[2]}},
                        {"nextId", sid(b->surface.nextId)},
                        {"nextEdgeId", sid(b->topology.nextId)},
                        {"edges", edges},
                        {"curves", curves},
                        {"guides", guides},
                        {"vertices", vertices},
                        {"faces", faces},
                        {"wires", wires}});
    }
    for (qsizetype i = 0; i < bodies.size(); ++i) {
        auto record = bodies[i].toObject();
        const auto &body = records.at(readId(record["id"]));
        if (body->textSource) record["textSource"] = encodeTextSource(*body->textSource);
        if (body->referenceImage) record["referenceImage"] = encodeReferenceImage(*body->referenceImage);
        // Schema 29 (ADR 0168 §2): a tile's mesh is in the terrain-mesh chunk, and its
        // edges and interior edge appearance are implied by it.
        if (body->terrain)
            record["terrain"] = encodeTerrainRecord(*body->terrain);
        if (body->terrainTile) {
            record["terrainTile"] = encodeTerrainTileMarker(body->tileKey);
            for (const auto *key : {"vertices", "faces", "edges"})
                record[key] = QJsonArray{};
            record["edgeAppearances"] = QJsonObject{};
        }
        bodies[i] = record;
    }
    return bodies;
}
QByteArray encodeDocument(const Document &doc, AssetStorage assetStorage) {
    QJsonArray bodies;
    {
        const auto members = placementMembers(doc.instances());
        std::map<Id, BodyPtr> stored;
        for (const auto &[id, body] : doc.bodies())
            if (!members.contains(id))
                stored.emplace_hint(stored.end(), id, body);
        bodies = encodeBodies(stored);
    }
    QJsonArray definitions, instances, tags, materials, assets;
    for (const auto &[id, asset] : doc.assets()) {
        const auto inlineData = asset->payload && assetStorage == AssetStorage::Inline;
        assets.append(QJsonObject{
            {"id", sid(id)},
            {"name", QString::fromStdString(asset->name)},
            {"mediaType", QString::fromStdString(asset->mediaType)},
            {"missing", !asset->payload},
            {"bytes", sid(asset->payload ? asset->payload->bytes().size() : 0)},
            {"data",
             inlineData ? QJsonValue(QString::fromLatin1(assetByteArray(asset->payload).toBase64()))
                        : QJsonValue::Null}});
    }
    for (const auto &[id, material] : doc.materials()) {
        QJsonObject record{
            {"id", sid(id)},
            {"name", QString::fromStdString(material->name)},
            {"color", QJsonArray{material->color[0], material->color[1], material->color[2]}},
            {"opacity", material->opacity},
            {"asset", sid(material->asset)}};
        if (material->textureSize)
            record["textureSize"] = encodeTextureSize(*material->textureSize);
        materials.append(record);
    }
    for (const auto &[id, tag] : doc.tags())
        tags.append(QJsonObject{{"id", sid(id)},
                                {"parent", sid(tag->parent)},
                                {"name", QString::fromStdString(tag->name)},
                                {"folder", tag->folder},
                                {"visible", tag->visible}});
    for (const auto &[id, definition] : doc.definitions()) {
        QJsonObject references;
        for (auto [member, target] : definition->references)
            references[sid(member)] = sid(target);
        QJsonValue glue = QJsonValue::Null;
        if (definition->glue) {
            const auto &record = *definition->glue;
            glue = QJsonObject{
                {"member", sid(record.member)},
                {"face", sid(record.face)},
                {"anchor", QJsonArray{record.anchor.x, record.anchor.y, record.anchor.z}},
                {"tangent", QJsonArray{record.tangent.x, record.tangent.y, record.tangent.z}},
                {"cutsOpening", record.cutsOpening}};
        }
        definitions.append(QJsonObject{{"id", sid(id)},
                                       {"root", sid(definition->root)},
                                       {"nextMemberId", sid(definition->nextMemberId)},
                                       {"name", QString::fromStdString(definition->name)},
                                       {"members", encodeBodies(definition->members)},
                                       {"references", references},
                                       {"glue", glue}});
    }
    for (const auto &[root, instance] : doc.instances()) {
        QJsonObject members;
        for (auto [member, target] : instance->members)
            members[sid(member)] = sid(target);
        instances.append(QJsonObject{{"root", sid(root)},
                                     {"definition", sid(instance->definition)},
                                     {"members", members},
                                     {"floors", placementFloors(doc, root, *instance)}});
    }
    const auto version = nativeDocumentVersionFor(doc);
    QJsonObject root{
                {"format", "sketchyup"},
                {"version", version},
                {"solar", encodeSolarSettings(doc.solar())},
                {"annotations", encodeAnnotations(doc.annotations())},
                {"nextAnnotationId", sid(doc.nextAnnotationId())},
                {"sections", encodeSections(doc.sections())},
                {"nextSectionId", sid(doc.nextSectionId())},
                {"activeSections", encodeActiveSections(doc.activeSections())},
                {"scenes", encodeScenes(doc.scenes())},
                {"nextSceneId", sid(doc.nextSceneId())},
                {"style", encodeModelStyle(doc.style())},
                {"displayUnits", QString::fromLatin1(unitCode(doc.displayUnits()).data())},
                {"displayPrecision", doc.displayPrecision()},
                {"revision", sid(doc.revision())},
                {"units", "m"},
                {"up", "Z"},
                {"documentId", QString::fromStdString(doc.identity())},
                {"nextId", sid(doc.nextId())},
                {"bodies", bodies},
                {"hosted", encodeHostedComponents(doc.hostedComponents())},
                {"definitions", definitions},
                {"instances", instances},
                {"nextDefinitionId", sid(doc.nextDefinitionId())},
                {"tags", tags},
                {"nextTagId", sid(doc.nextTagId())},
                {"materials", materials},
                {"nextMaterialId", sid(doc.nextMaterialId())},
                {"assets", assets},
                {"nextAssetId", sid(doc.nextAssetId())},
                {"assetStorage", assetStorage == AssetStorage::Inline ? "inline" : "external"}};
    if (version >= 28) {
        root["componentParameters"] = encodeComponentParameters(doc.definitions());
        root["componentParameterOverrides"] = encodeComponentParameterOverrides(doc.instances());
        root["nextComponentDriverId"] = sid(doc.nextComponentDriverId());
    }
    if (version >= 29) {
        root["site"] = encodeSiteOrigin(doc.site());
        const auto mesh = encodeTerrainMesh(doc.bodies());
        root["terrainMesh"] = mesh.isEmpty() || assetStorage == AssetStorage::External
                                  ? QJsonValue::Null
                                  : QJsonValue(QString::fromLatin1(mesh.toBase64()));
    }
    // Schema 30 (ADR 0173 §3): the camera path and render preset tables.
    if (version >= 30)
        root["presentation"] = encodePresentation(presentationTablesOf(doc));
    if (version >= 27) {
        root["drawingSheets"] = encodeDrawingSheets(doc.drawingSheets());
        root["nextDrawingSheetId"] = sid(doc.nextDrawingSheetId());
        root["drawingViews"] = encodeDrawingViews(doc.drawingViews());
        root["nextDrawingViewId"] = sid(doc.nextDrawingViewId());
        root["drawingItems"] = encodeDrawingItems(doc.drawingItems());
        root["nextDrawingItemId"] = sid(doc.nextDrawingItemId());
    }
    if (doc.wallGraph())
        root["wallGraph"] = encodeWallGraph(*doc.wallGraph(), doc.nextWallNodeId());
    auto bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (bytes.size() > (assetStorage == AssetStorage::Inline ? fileLimit : modelLimit))
        throw std::runtime_error("Document exceeds its JSON storage limit");
    return bytes;
}
// R096.a: `legacy` collects the terrains and tiles in the R095 development form (no source ids,
// no tiling, `terrainTile: true`); without it that form is refused.
std::map<Id, BodyPtr> decodeBodies(const QJsonValue &value, int version,
                                   std::set<Id> *legacy = nullptr) {
    auto records = array(value);
    checkLimits({0, size_t(records.size())}, LimitClass::Placement, "Document load",
                "stored body records");
    std::map<Id, BodyPtr> bodies;
    size_t totalVertices = 0, totalFaces = 0, totalGuides = 0;
    for (auto record : records) {
        auto o = object(record);
        QStringList allowed{"id", "name", "color", "nextId", "vertices", "faces", "wires"};
        if (version >= 2)
            allowed += {"parent", "transform", "properties"};
        if (version >= 3)
            allowed += {"nextEdgeId", "edges"};
        if (version >= 4)
            allowed.append("curves");
        if (version >= 5)
            allowed.append("guides");
        if (version >= 6)
            allowed += {"kind", "hidden", "locked"};
        if (version >= 7)
            allowed.append("faceColors");
        if (version >= 9)
            allowed.append("tag");
        if (version >= 10)
            allowed += {"materials", "faceMaterials"};
        if (version >= 13)
            allowed.append("edgeAppearances");
        if (version >= 16)
            allowed.append("faceTextureMappings");
        if (version >= 22) allowed.append("textSource");
        if (version >= 24) allowed.append("referenceImage");
        if (version >= 29)
            allowed += {"terrain", "terrainTile"};
        supportedFields(o, allowed);
        auto b = std::make_shared<Body>();
        b->id = readId(o["id"]);
        if (o.contains("referenceImage"))
            b->referenceImage = decodeReferenceImage(object(o["referenceImage"]),
                                                     version >= nativeReferenceGeoDocumentVersion);
        if (o.contains("textSource")) b->textSource = decodeTextSource(object(o["textSource"]));
        if (o.contains("terrain")) {
            bool old = false;
            b->terrain = decodeTerrainRecord(o["terrain"], legacy ? &old : nullptr,
                                             version >= nativeDemTerrainDocumentVersion);
            if (old)
                legacy->insert(b->id);
        }
        if (o.contains("terrainTile")) {
            bool old = false;
            b->tileKey = decodeTerrainTileMarker(o["terrainTile"], legacy ? &old : nullptr);
            if (old)
                legacy->insert(b->id);
            b->terrainTile = true;
            for (const auto *key : {"vertices", "faces", "wires", "edges"})
                if (!array(o[key]).isEmpty())
                    throw std::runtime_error(
                        "Terrain tile geometry belongs in the terrain-mesh chunk");
            if (!object(o["edgeAppearances"]).isEmpty())
                throw std::runtime_error("Terrain tile edge appearance is implied by its mesh");
        }
        if (version >= 16) {
            const auto mappings = object(o["faceTextureMappings"]);
            if (mappings.size() > Surface::bodyLimit)
                throw std::runtime_error("Too many face texture mappings");
            for (auto it = mappings.begin(); it != mappings.end(); ++it) {
                const auto sides = array(it.value());
                if (sides.size() != 2)
                    throw std::runtime_error("Expected front/back texture mappings");
                b->faceTextureMappings[readId(it.key())] =
                    {decodeTextureMapping(sides[0]), decodeTextureMapping(sides[1])};
            }
        }
        if (version >= 13) {
            const auto styles = object(o["edgeAppearances"]);
            if (styles.size() > qsizetype(Topology::edgeLimit))
                throw std::runtime_error("Too many edge appearance records");
            for (auto it = styles.begin(); it != styles.end(); ++it) {
                const auto flags = object(it.value());
                supportedFields(flags, {"hidden", "soft", "smooth"});
                if (!flags["hidden"].isBool() || !flags["soft"].isBool() ||
                    !flags["smooth"].isBool())
                    throw std::runtime_error("Expected boolean edge appearance flags");
                b->edgeAppearances[readId(it.key())] = {
                    flags["hidden"].toBool(), flags["soft"].toBool(), flags["smooth"].toBool()};
            }
        }
        if (version >= 10) {
            auto sides = [](const QJsonValue &value) {
                const auto values = array(value);
                if (values.size() != 2)
                    throw std::runtime_error("Expected front/back materials");
                return MaterialSides{readId(values[0], true), readId(values[1], true)};
            };
            b->materials = sides(o["materials"]);
            const auto assigned = object(o["faceMaterials"]);
            if (assigned.size() > Surface::bodyLimit)
                throw std::runtime_error("Too many face assignments");
            for (auto it = assigned.begin(); it != assigned.end(); ++it)
                b->faceMaterials[readId(it.key())] = sides(it.value());
        }
        if (version >= 9)
            b->tag = readId(o["tag"], true);
        if (version >= 6) {
            if ((o["kind"] != "geometry" && o["kind"] != "group" &&
                 !(version >= 24 && o["kind"] == "reference_image") &&
                 !(version >= 29 && o["kind"] == "terrain")) || !o["hidden"].isBool() ||
                !o["locked"].isBool())
                throw std::runtime_error("Invalid entity kind, visibility or lock");
            b->kind = o["kind"] == "reference_image" ? BodyKind::ReferenceImage
                      : o["kind"] == "group"         ? BodyKind::Group
                      : o["kind"] == "terrain"       ? BodyKind::Terrain
                                                     : BodyKind::Geometry;
            b->hidden = o["hidden"].toBool();
            b->locked = o["locked"].toBool();
        }
        if (!o["name"].isString())
            throw std::runtime_error("Invalid body name");
        b->name = o["name"].toString().toStdString();
        auto color = array(o["color"]);
        if (color.size() != 3)
            throw std::runtime_error("Invalid color");
        for (int i = 0; i < 3; ++i) {
            const auto component = number(color[i]);
            if (component < 0 || component > 1)
                throw std::runtime_error("Color component outside range");
            b->color[i] = component;
        }
        if (version >= 2) {
            b->parent = readId(o["parent"], true);
            auto transform = array(o["transform"]);
            if (transform.size() != 16)
                throw std::runtime_error("Invalid affine matrix size");
            for (int i = 0; i < 16; ++i)
                b->transform.m[i] = number(transform[i]);
            auto properties = object(o["properties"]);
            for (auto it = properties.begin(); it != properties.end(); ++it) {
                auto key = it.key().toStdString();
                if (it->isBool())
                    b->properties[key] = it->toBool();
                else if (it->isDouble())
                    b->properties[key] = number(*it);
                else if (it->isString())
                    b->properties[key] = it->toString().toStdString();
                else
                    throw std::runtime_error("Unsupported entity property value");
            }
        }
        if (version >= 7) {
            const auto colors = object(o["faceColors"]);
            for (auto it = colors.begin(); it != colors.end(); ++it) {
                const auto values = array(it.value());
                if (values.size() != 3)
                    throw std::runtime_error("Face color requires three components");
                std::array<float, 3> color;
                for (int i = 0; i < 3; ++i) {
                    const auto value = number(values[i]);
                    if (value < 0 || value > 1)
                        throw std::runtime_error("Face color component outside range");
                    color[i] = value;
                }
                b->faceColors[readId(it.key())] = color;
            }
        }
        b->surface.nextId = readId(o["nextId"]);
        auto vertices = array(o["vertices"]), faces = array(o["faces"]), wires = array(o["wires"]);
        totalVertices += vertices.size();
        totalFaces += faces.size();
        checkLimits({0, 0, totalVertices, totalFaces, size_t(wires.size())},
                    LimitClass::Placement, "Document load", "body #" + std::to_string(b->id));
        for (auto vertex : vertices) {
            auto a = array(vertex);
            if (a.size() != 4)
                throw std::runtime_error("Invalid vertex record");
            if (!b->surface.vertices
                     .emplace(readId(a[0]), Vec3{number(a[1]), number(a[2]), number(a[3])})
                     .second)
                throw std::runtime_error("Duplicate vertex ID");
        }
        for (auto face : faces) {
            auto f = object(face);
            supportedFields(f, {"id", "loops"});
            Face out;
            out.id = readId(f["id"]);
            for (auto loop : array(f["loops"])) {
                out.loops.emplace_back();
                for (auto id : array(loop))
                    out.loops.back().push_back(readId(id));
            }
            if (!b->surface.faces.emplace(out.id, std::move(out)).second)
                throw std::runtime_error("Duplicate face ID");
        }
        for (auto wire : wires) {
            auto a = array(wire);
            if (a.size() != 2)
                throw std::runtime_error("Invalid wire record");
            b->surface.wires.push_back({readId(a[0]), readId(a[1])});
        }
        if (version >= 3) {
            b->topology.nextId = readId(o["nextEdgeId"]);
            const auto edges = array(o["edges"]);
            if (size_t(edges.size()) > Topology::edgeLimit)
                throw std::runtime_error("Too many topology edges");
            for (auto edge : edges) {
                const auto record = array(edge);
                if (record.size() != 4 || !record[3].isBool())
                    throw std::runtime_error("Invalid edge record");
                if (!b->topology.edges
                         .emplace(
                             readId(record[0]),
                             EdgeRecord{readId(record[1]), readId(record[2]), record[3].toBool()})
                         .second)
                    throw std::runtime_error("Duplicate edge ID");
            }
        } else
            b->topology = Topology::rebuild(b->surface, {});
        // Legacy records need the same validation after rebuilding their edge IDs.
        // No later decoder step changes either the surface or its topology.
        b->topology.validate(b->surface);
        if (version >= 4) {
            const auto curves = array(o["curves"]);
            if (curves.size() > 1024)
                throw std::runtime_error("Too many curve records");
            auto point = [](const QJsonValue &value) {
                const auto p = array(value);
                if (p.size() != 3)
                    throw std::runtime_error("Invalid curve vector");
                return Vec3{number(p[0]), number(p[1]), number(p[2])};
            };
            for (const auto &value : curves) {
                const auto c = object(value);
                supportedFields(c, {"id", "kind", "center", "xAxis", "yAxis", "radius",
                                    "startAngle", "sweepAngle", "segments", "edges"});
                Curve curve;
                if (c["kind"] == "circle")
                    curve.kind = CurveKind::Circle;
                else if (c["kind"] == "arc")
                    curve.kind = CurveKind::Arc;
                else if (c["kind"] == "pie")
                    curve.kind = CurveKind::Pie;
                else
                    throw std::runtime_error("Unknown curve kind");
                curve.center = point(c["center"]);
                curve.xAxis = point(c["xAxis"]);
                curve.yAxis = point(c["yAxis"]);
                curve.radius = number(c["radius"]);
                curve.startAngle = number(c["startAngle"]);
                curve.sweepAngle = number(c["sweepAngle"]);
                const auto count = number(c["segments"]);
                if (count < 1 || count > 256 || count != std::floor(count))
                    throw std::runtime_error("Invalid curve segment count");
                curve.segments = unsigned(count);
                const auto edges = array(c["edges"]);
                if (size_t(edges.size()) > Topology::edgeLimit)
                    throw std::runtime_error("Too many curve edges");
                for (const auto &value : edges) {
                    const auto e = array(value);
                    if (e.size() != 2 || !e[1].isBool())
                        throw std::runtime_error("Invalid oriented curve edge");
                    curve.edges.push_back({readId(e[0]), e[1].toBool()});
                }
                if (!b->curves.emplace(readId(c["id"]), std::move(curve)).second)
                    throw std::runtime_error("Duplicate curve ID");
            }
        }
        if (version >= 5) {
            const auto guides = array(o["guides"]);
            totalGuides += guides.size();
            if (guides.size() > 1024)
                throw std::runtime_error("Guide count exceeds editing limits");
            checkLimits({.guides = totalGuides}, LimitClass::Placement, "Document load",
                        "body #" + std::to_string(b->id));
            auto vector = [&](const QJsonValue &value) {
                const auto values = array(value);
                if (values.size() != 3)
                    throw std::runtime_error("Guide vector requires three coordinates");
                return Vec3{number(values[0]), number(values[1]), number(values[2])};
            };
            for (const auto &value : guides) {
                const auto record = object(value);
                Guide guide;
                if (record["kind"] == "point") {
                    supportedFields(record, {"id", "kind", "origin"});
                    guide.kind = GuideKind::Point;
                } else if (record["kind"] == "line") {
                    supportedFields(record, {"id", "kind", "origin", "direction"});
                    guide.kind = GuideKind::Line;
                    guide.direction = vector(record["direction"]);
                } else
                    throw std::runtime_error("Unsupported guide kind");
                guide.origin = vector(record["origin"]);
                guide.validate();
                if (!b->guides.emplace(readId(record["id"]), guide).second)
                    throw std::runtime_error("Duplicate guide identity");
            }
        }
        if (!bodies.emplace(b->id, b).second)
            throw std::runtime_error("Duplicate body ID");
    }
    return bodies;
}
Document decodeDocument(const QByteArray &bytes, const AssetPayloads &payloads) {
    if (bytes.size() > fileLimit)
        throw std::runtime_error("Document exceeds the " + std::to_string(fileLimit / (1024 * 1024)) +
                                 " MiB JSON limit");
    QJsonParseError error;
    auto json = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !json.isObject())
        throw std::runtime_error("Invalid JSON document");
    return document_io_detail::decodeParsedDocument(json.object(), bytes.size(), payloads);
}
namespace {
// Schema 29: fill each tile body from the terrain-mesh chunk. The JSON names the
// tiles; the chunk must hold exactly those tiles, in ID order.
void restoreTerrainTiles(std::map<Id, BodyPtr> &bodies, const QByteArray &mesh) {
    std::vector<Id> tiles;
    for (const auto &[id, body] : bodies)
        if (body->terrainTile)
            tiles.push_back(id);
    if (tiles.empty() != mesh.isEmpty())
        throw std::runtime_error("Terrain tiles and the terrain-mesh chunk disagree");
    if (tiles.empty())
        return;
    const auto decoded = decodeTerrainMesh(mesh);
    if (decoded.size() != tiles.size())
        throw std::runtime_error("Terrain tiles and the terrain-mesh chunk disagree");
    for (size_t i = 0; i < tiles.size(); ++i) {
        const auto &tile = decoded[i];
        if (tile.body != tiles[i])
            throw std::runtime_error("Terrain tiles and the terrain-mesh chunk disagree");
        // decodeBodies allocated this record and owns its only reference.
        auto body = std::const_pointer_cast<Body>(bodies.at(tile.body));
        const auto built =
            makeTerrainTile(body->id, body->parent, body->name, tile.vertices, tile.triangles);
        if (body->surface.nextId < built.surface.nextId ||
            body->topology.nextId < built.topology.nextId)
            throw std::runtime_error("Terrain tile allocator is below its implicit IDs");
        body->surface.vertices = built.surface.vertices;
        body->surface.faces = built.surface.faces;
        body->topology.edges = built.topology.edges;
        body->edgeAppearances = built.edgeAppearances;
    }
}
// R096.a (ADR 0169 §7): a development document written by an R095 build (no source ids, no
// tiling, tiles marked `true`) loads with what it lacks derived: source ids 1..n in their
// canonical stored order, and the creation tiling of the stored mesh (tileTerrainTriangles over
// the tiles in ID order, whose buckets keep each tile's triangle order). A tile takes the key of
// the derived tile with exactly its triangles; a tile that matches none (a mesh changed behind
// its record) takes the cell of its first triangle's centroid and the next free part there.
// The form is all or nothing per terrain. Saving writes the new form. One loader branch,
// removable before the F03 release.
void deriveLegacyTerrain(std::map<Id, BodyPtr> &bodies, const std::set<Id> &legacy) {
    if (legacy.empty())
        return;
    std::map<Id, std::vector<Id>> tilesOf;
    for (const auto &[id, body] : bodies)
        if (body->terrainTile)
            tilesOf[body->parent].push_back(id);
    for (const auto &[id, body] : bodies) {
        if (!body->terrain)
            continue;
        const bool old = legacy.contains(id);
        for (const auto tile : tilesOf[id])
            if (legacy.contains(tile) != old)
                throw std::runtime_error("A terrain mixes the R095 and R096 forms");
        if (!old)
            continue;
        auto terrain = std::const_pointer_cast<Body>(body);
        auto &record = *terrain->terrain;
        assignTerrainSourceIds(record);
        // The creation tiling of the stored mesh.
        TerrainMesh mesh;
        std::vector<std::pair<std::size_t, std::size_t>> ranges; // triangles of each tile
        for (const auto tile : tilesOf[id]) {
            const auto part = terrainTileMesh(*bodies.at(tile));
            const auto base = std::uint32_t(mesh.vertices.size());
            const auto first = mesh.triangles.size();
            mesh.vertices.insert(mesh.vertices.end(), part.vertices.begin(), part.vertices.end());
            for (const auto &t : part.triangles)
                mesh.triangles.push_back({t[0] + base, t[1] + base, t[2] + base});
            ranges.push_back({first, mesh.triangles.size()});
        }
        if (mesh.triangles.empty())
            throw std::runtime_error("A terrain needs at least one tile");
        const auto tiling = tileTerrainTriangles(mesh);
        record.tiling = {tiling.originX, tiling.originY, tiling.cell};
        std::map<std::vector<std::uint32_t>, TerrainTileKey> derived;
        for (std::size_t t = 0; t < tiling.tiles.size(); ++t)
            derived[tiling.tiles[t]] = tiling.keys[t];
        std::set<TerrainTileKey> used;
        std::vector<std::pair<Id, std::size_t>> unmatched;
        for (std::size_t i = 0; i < tilesOf[id].size(); ++i) {
            std::vector<std::uint32_t> triangles;
            for (auto t = ranges[i].first; t < ranges[i].second; ++t)
                triangles.push_back(std::uint32_t(t));
            auto tile = std::const_pointer_cast<Body>(bodies.at(tilesOf[id][i]));
            const auto found = derived.find(triangles);
            if (found != derived.end() && used.insert(found->second).second)
                tile->tileKey = found->second;
            else
                unmatched.push_back({tile->id, ranges[i].first});
        }
        for (const auto &[tileId, first] : unmatched) {
            const auto &t = mesh.triangles[first];
            const auto a = mesh.vertices[t[0]], b = mesh.vertices[t[1]], c = mesh.vertices[t[2]];
            const auto cell = terrainCellOf(record.tiling, (a.x + b.x + c.x) / 3,
                                            (a.y + b.y + c.y) / 3);
            if (!cell)
                throw std::runtime_error("Invalid terrain tile grid");
            TerrainTileKey key{(*cell)[0], (*cell)[1], {}, 0};
            while (used.contains(key))
                ++key.part;
            used.insert(key);
            std::const_pointer_cast<Body>(bodies.at(tileId))->tileKey = key;
        }
        validateTerrainRecord(record);
    }
}
} // namespace
Document document_io_detail::decodeParsedDocument(const QJsonObject &root, qsizetype inputBytes,
                                                  const AssetPayloads &payloads,
                                                  const QByteArray *terrainMesh) {
    if (inputBytes < 0 || inputBytes > fileLimit)
        throw std::runtime_error("Document exceeds the " + std::to_string(fileLimit / (1024 * 1024)) +
                                 " MiB JSON limit");
    if (root["format"] != "sketchyup" || !root["version"].isDouble() ||
        (root["version"].toDouble() < 1 || root["version"].toDouble() > nativeDocumentVersion ||
         root["version"].toDouble() != std::floor(root["version"].toDouble())) ||
        root["units"] != "m" || root["up"] != "Z")
        throw std::runtime_error(
            "Unsupported document format, version, units or coordinate system");
    QStringList rootFields{"format", "version",    "revision", "units",
                           "up",     "documentId", "nextId",   "bodies"};
    if (root["version"].toInt() >= 8)
        rootFields += {"definitions", "instances", "nextDefinitionId"};
    if (root["version"].toInt() >= 9)
        rootFields += {"tags", "nextTagId"};
    if (root["version"].toInt() >= 10)
        rootFields += {"materials", "nextMaterialId"};
    if (root["version"].toInt() >= 11)
        rootFields += {"assets", "nextAssetId", "assetStorage"};
    else if (inputBytes > qsizetype(NativeLimits::legacyModelBytes) || !payloads.empty())
        throw std::runtime_error("Legacy document exceeds model limit or has unexpected assets");
    if (root["version"].toInt() >= 12)
        rootFields.append("displayUnits");
    if (root["version"].toInt() >= 15)
        rootFields.append("hosted");
    if (root["version"].toInt() >= 17)
        rootFields.append("style");
    if (root["version"].toInt() >= 18)
        rootFields += {"scenes", "nextSceneId"};
    if (root["version"].toInt() >= 19)
        rootFields += {"sections", "nextSectionId", "activeSections"};
    if (root["version"].toInt() >= 21)
        rootFields += {"annotations", "nextAnnotationId"};
    if (root["version"].toInt() >= 23) rootFields.append("solar");
    // Display precision (R084.r); older schemas migrate to Full.
    if (root["version"].toInt() >= 25) rootFields.append("displayPrecision");
    // Drawing sheets (ADR 0163); older schemas migrate to empty tables.
    if (root["version"].toInt() >= 27)
        rootFields += {"drawingSheets", "nextDrawingSheetId", "drawingViews", "nextDrawingViewId",
                       "drawingItems", "nextDrawingItemId"};
    // Component parameters (ADR 0165 §5); older schemas load with empty tables.
    const bool parameters = root["version"].toInt() >= 28;
    if (parameters)
        rootFields += {"componentParameters", "componentParameterOverrides",
                       "nextComponentDriverId"};
    // Terrain and site origin (ADR 0168 §2, §4); older schemas have neither.
    const bool terrain = root["version"].toInt() >= 29;
    if (terrain)
        rootFields += {"site", "terrainMesh"};
    // Camera paths and render presets (ADR 0173 §3); every schema-30 field is required.
    const bool presentation = root["version"].toInt() >= 30;
    if (presentation)
        rootFields.append("presentation");
    const bool hasWallGraph = root["version"].toInt() >= nativeWallGraphDocumentVersion;
    const bool hasWallRules = root["version"].toInt() >= nativeWallRulesDocumentVersion;
    if (hasWallGraph)
        rootFields.append("wallGraph");
    supportedFields(root, rootFields);
    // Every schema-28 field is required.
    for (const auto &field : rootFields)
        if (parameters && !root.contains(field))
            throw std::runtime_error("Missing document field: " + field.toStdString());
    if (terrainMesh && (!terrain || root["assetStorage"] != "external"))
        throw std::runtime_error("Unexpected terrain-mesh chunk");
    if (root["version"].toInt() >= 11 && root["assetStorage"] == "external" &&
        inputBytes > modelLimit)
        throw std::runtime_error("Packaged model exceeds the " + std::to_string(modelLimit / (1024 * 1024)) +
                                 " MiB JSON limit");
    std::optional<WallGraph> wallGraph;
    if (hasWallGraph)
        wallGraph = decodeWallGraph(root["wallGraph"], hasWallRules);
    std::set<Id> legacyTerrain;
    auto bodies = decodeBodies(root["bodies"], root["version"].toInt(), &legacyTerrain);
    // A wall projection must be present in the file rather than synthesized by placement expansion.
    if (wallGraph) {
        for (const auto &[id, wall] : wallGraph->walls) {
            const auto body = bodies.find(id);
            if (body == bodies.end() || body->second->kind != BodyKind::Geometry ||
                body->second->parent)
                throw std::runtime_error("Wall requires a stored root geometry body");
        }
    }
    ComponentDefinitions definitions;
    ComponentInstances instances;
    std::map<Id, std::map<Id, std::pair<Id, Id>>> floors;
    Id nextDefinitionId = 1;
    AssetRecords assets;
    Id nextAssetId = 1;
    if (root["version"].toInt() >= 11) {
        nextAssetId = readId(root["nextAssetId"]);
        const bool external = root["assetStorage"] == "external";
        if ((!external && root["assetStorage"] != "inline") || (!external && !payloads.empty()))
            throw std::runtime_error("Invalid asset storage mode");
        const auto records = array(root["assets"]);
        if (records.size() > 1024)
            throw std::runtime_error("Too many assets");
        std::set<Id> used;
        size_t total = 0;
        for (auto value : records) {
            const auto record = object(value);
            supportedFields(record, {"id", "name", "mediaType", "missing", "bytes", "data"});
            if (!record["name"].isString() || !record["mediaType"].isString() ||
                !record["missing"].isBool())
                throw std::runtime_error("Invalid asset metadata");
            const auto id = readId(record["id"]), size = readId(record["bytes"], true);
            if (size > AssetPayload::limit || size > assetTotalLimit - total)
                throw std::runtime_error("Asset data exceeds document limits");
            total += size;
            AssetPayloadPtr payload;
            if (record["missing"].toBool()) {
                if (size || !record["data"].isNull())
                    throw std::runtime_error("Missing asset cannot contain payload");
            } else if (external) {
                if (!record["data"].isNull() || !payloads.contains(id) || !payloads.at(id))
                    throw std::runtime_error("Packaged asset payload is absent");
                payload = payloads.at(id);
                used.insert(id);
            } else {
                if (!record["data"].isString())
                    throw std::runtime_error("Asset requires base64 payload");
                payload = decodeAssetPayload(record["data"].toString());
            }
            if (payload && payload->bytes().size() != size)
                throw std::runtime_error("Asset byte count mismatch");
            auto asset = std::make_shared<AssetRecord>(
                AssetRecord{id, record["name"].toString().toStdString(),
                            record["mediaType"].toString().toStdString(), payload});
            if (!assets.emplace(id, asset).second)
                throw std::runtime_error("Duplicate asset identity");
        }
        if (used.size() != payloads.size())
            throw std::runtime_error("Unreferenced packaged asset payload");
    }
    MaterialRecords materials;
    Id nextMaterialId = 1;
    if (root["version"].toInt() >= 10) {
        nextMaterialId = readId(root["nextMaterialId"]);
        const auto records = array(root["materials"]);
        if (records.size() > 1024)
            throw std::runtime_error("Too many materials");
        for (auto value : records) {
            const auto record = object(value);
            QStringList materialFields{"id", "name", "color", "opacity"};
            if (root["version"].toInt() >= 11)
                materialFields.append("asset");
            if (root["version"].toInt() >= nativeMaterialTextureSizeDocumentVersion)
                materialFields.append("textureSize");
            supportedFields(record, materialFields);
            if (!record["name"].isString())
                throw std::runtime_error("Invalid material name");
            const auto color = array(record["color"]);
            if (color.size() != 3)
                throw std::runtime_error("Invalid material color");
            auto material = std::make_shared<MaterialRecord>(MaterialRecord{
                readId(record["id"]),
                record["name"].toString().toStdString(),
                {float(number(color[0])), float(number(color[1])), float(number(color[2]))},
                float(number(record["opacity"])),
                root["version"].toInt() >= 11 ? readId(record["asset"], true) : Id{},
                root["version"].toInt() >= nativeMaterialTextureSizeDocumentVersion && record.contains("textureSize")
                    ? std::optional(decodeTextureSize(record["textureSize"]))
                    : std::nullopt});
            if (!materials.emplace(material->id, material).second)
                throw std::runtime_error("Duplicate material identity");
        }
    }
    TagRecords tags;
    Id nextTagId = 1;
    if (root["version"].toInt() >= 9) {
        nextTagId = readId(root["nextTagId"]);
        const auto records = array(root["tags"]);
        if (records.size() > 1024)
            throw std::runtime_error("Too many tags and folders");
        for (auto value : records) {
            const auto record = object(value);
            supportedFields(record, {"id", "parent", "name", "folder", "visible"});
            if (!record["name"].isString() || !record["folder"].isBool() ||
                !record["visible"].isBool())
                throw std::runtime_error("Invalid tag or folder record");
            auto tag = std::make_shared<TagRecord>(
                TagRecord{readId(record["id"]), readId(record["parent"], true),
                          record["name"].toString().toStdString(), record["folder"].toBool(),
                          record["visible"].toBool()});
            if (!tags.emplace(tag->id, tag).second)
                throw std::runtime_error("Duplicate tag identity");
        }
    }
    if (root["version"].toInt() >= 8) {
        nextDefinitionId = readId(root["nextDefinitionId"]);
        const auto definitionRecords = array(root["definitions"]);
        const auto instanceRecords = array(root["instances"]);
        // The most definitions a file holds: the document limit (R117 raised it from 1,024).
        if (definitionRecords.size() > componentDefinitionCountLimit)
            throw std::runtime_error("Too many component records");
        checkLimits({size_t(instanceRecords.size())}, LimitClass::Placement, "Document load",
                    "stored component instances");
        for (auto value : definitionRecords) {
            const auto record = object(value);
            QStringList allowed{"id", "root", "nextMemberId", "name", "members", "references"};
            if (root["version"].toInt() >= 14)
                allowed.append("glue");
            supportedFields(record, allowed);
            auto definition = std::make_shared<ComponentDefinition>();
            definition->id = readId(record["id"]);
            definition->root = readId(record["root"]);
            definition->nextMemberId = readId(record["nextMemberId"]);
            if (!record["name"].isString())
                throw std::runtime_error("Invalid component definition name");
            definition->name = record["name"].toString().toStdString();
            definition->members = decodeBodies(record["members"], root["version"].toInt());
            const auto references = object(record["references"]);
            for (auto it = references.begin(); it != references.end(); ++it)
                definition->references[readId(it.key())] = readId(it.value());
            if (root["version"].toInt() >= 14) {
                if (!record.contains("glue"))
                    throw std::runtime_error("Missing component glue field");
                if (!record["glue"].isNull()) {
                    const auto glue = object(record["glue"]);
                    supportedFields(glue, {"member", "face", "anchor", "tangent", "cutsOpening"});
                    auto point = [](const QJsonValue &value) {
                        const auto values = array(value);
                        if (values.size() != 3)
                            throw std::runtime_error(
                                "Glue point/direction needs three coordinates");
                        return Vec3{number(values[0]), number(values[1]), number(values[2])};
                    };
                    if (!glue["cutsOpening"].isBool())
                        throw std::runtime_error("Glue cutting behavior must be boolean");
                    definition->glue = ComponentGlue{readId(glue["member"]), readId(glue["face"]),
                                                     point(glue["anchor"]), point(glue["tangent"]),
                                                     glue["cutsOpening"].toBool()};
                }
            }
            if (!definitions.emplace(definition->id, definition).second)
                throw std::runtime_error("Duplicate component definition");
        }
        for (auto value : instanceRecords) {
            const auto record = object(value);
            QStringList allowed{"root", "definition", "members"};
            if (root["version"].toInt() >= 26)
                allowed.append("floors");
            supportedFields(record, allowed);
            auto instance = std::make_shared<ComponentInstance>();
            instance->definition = readId(record["definition"]);
            const auto members = object(record["members"]);
            checkLimits({0, size_t(members.size())}, LimitClass::Placement, "Document load",
                        "stored component member bindings");
            for (auto it = members.begin(); it != members.end(); ++it)
                instance->members[readId(it.key())] = readId(it.value());
            const auto placement = readId(record["root"]);
            if (!instances.emplace(placement, instance).second)
                throw std::runtime_error("Duplicate component instance root");
            if (root["version"].toInt() >= 26) {
                if (!record.contains("floors"))
                    throw std::runtime_error("Missing component placement floors");
                const auto records = object(record["floors"]);
                if (records.size() > members.size())
                    throw std::runtime_error("Too many component placement floors");
                auto &placementFloors = floors[placement];
                for (auto it = records.begin(); it != records.end(); ++it) {
                    const auto values = array(it.value());
                    if (values.size() != 2)
                        throw std::runtime_error("Placement floor requires surface and edge floors");
                    placementFloors[readId(it.key())] = {readId(values[0]), readId(values[1])};
                }
            }
        }
        if (parameters) {
            decodeComponentParameters(root["componentParameters"], definitions);
            decodeComponentParameterOverrides(root["componentParameterOverrides"], definitions,
                                              instances);
        }
        if (!instances.empty()) {
            // Expansion follows definitions, so reject cycles and dangling records first.
            const auto sizes = validateComponentDefinitions(definitions, nextDefinitionId, tags,
                                                            nextTagId, materials, nextMaterialId,
                                                            assets, nextAssetId);
            if (root["version"].toInt() >= 26) {
                // Schema 28: check every parameter record (names, types, canonical text,
                // the acyclic graph, driver targets, the allocator) and evaluate every
                // placement once, within the document evaluation budget, before any
                // placement is projected (ADR 0165 §5). Restore checks them again.
                auto variants = emptyComponentVariants();
                if (parameters) {
                    validateComponentParameterRecords(definitions, nullptr,
                                                      readId(root["nextComponentDriverId"]));
                    variants = computeComponentVariants(definitions, instances);
                }
                boundPlacements(bodies, definitions, instances, topLevelPlacements(instances),
                                sizes, *variants);
                projectPlacements(definitions, instances, floors, bodies, *variants);
            } else
                verifyStoredPlacements(definitions, instances, bodies);
        }
    }
    if (!root["documentId"].isString())
        throw std::runtime_error("Missing document ID");
    const bool sheets = root["version"].toInt() >= 27;
    const Id nextDrawingSheetId = sheets ? readId(root["nextDrawingSheetId"]) : 1,
             nextDrawingViewId = sheets ? readId(root["nextDrawingViewId"]) : 1,
             nextDrawingItemId = sheets ? readId(root["nextDrawingItemId"]) : 1;
    auto drawingSheets =
        sheets ? decodeDrawingSheets(root["drawingSheets"], nextDrawingSheetId,
                                     root["drawingViews"], nextDrawingViewId)
               : std::pair<DrawingSheetRecords, DrawingViewRecords>{};
    // Items are validated against the sheets, views and allocator on restore.
    auto drawingItems = sheets ? decodeDrawingItems(root["drawingItems"]) : DrawingItemRecords{};
    std::optional<SiteOrigin> site;
    if (terrain) {
        site = decodeSiteOrigin(root["site"],
                                root["version"].toInt() >= nativeGeographicSiteDocumentVersion);
        QByteArray mesh;
        if (root["assetStorage"] == "external") {
            if (!root["terrainMesh"].isNull())
                throw std::runtime_error("Packaged terrain mesh belongs in its chunk");
            if (terrainMesh)
                mesh = *terrainMesh;
        } else if (!root["terrainMesh"].isNull()) {
            if (!root["terrainMesh"].isString() ||
                size_t(root["terrainMesh"].toString().size()) > terrainMeshChunkLimit / 3 * 4 + 4)
                throw std::runtime_error("Invalid inline terrain mesh");
            const auto decoded = QByteArray::fromBase64Encoding(
                root["terrainMesh"].toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            if (!decoded || (*decoded).isEmpty())
                throw std::runtime_error("Invalid inline terrain mesh");
            mesh = *decoded;
        }
        restoreTerrainTiles(bodies, mesh);
        deriveLegacyTerrain(bodies, legacyTerrain);
    } else
        for (const auto &[id, body] : bodies)
            if (body->terrainTile || body->terrain)
                throw std::runtime_error("Terrain requires schema 29");
    PresentationTables presentationTables;
    if (presentation)
        presentationTables = decodePresentation(root["presentation"]);
    Document doc;
    DocumentDecodeAccess::restore(
        doc, root["documentId"].toString().toStdString(), readId(root["nextId"]), std::move(bodies),
        root["version"].toInt() >= 2 ? readId(root["revision"], true) : 0, std::move(definitions),
        std::move(instances), nextDefinitionId, std::move(tags), nextTagId, std::move(materials),
        nextMaterialId, std::move(assets), nextAssetId,
        root["version"].toInt() >= 12
            ? parseDisplayUnit(root["displayUnits"].toString().toStdString())
            : DisplayUnit::Meters,
        root["version"].toInt() >= 15 ? decodeHostedComponents(root["hosted"])
                                      : std::make_shared<const HostedComponents>(),
        root["version"].toInt() >= 17
            ? decodeModelStyle(root["style"], root["version"].toInt() >= 31)
            : ModelStyle{},
        root["version"].toInt() >= 18
            ? decodeScenes(root["scenes"], readId(root["nextSceneId"]),
                           root["version"].toInt() >= 20, root["version"].toInt() >= 23,
                           root["version"].toInt() >= 31)
            : SceneRecords{},
        root["version"].toInt() >= 18 ? readId(root["nextSceneId"]) : 1,
        root["version"].toInt() >= 19
            ? decodeSections(root["sections"], readId(root["nextSectionId"]))
            : SectionRecords{},
        root["version"].toInt() >= 19 ? readId(root["nextSectionId"]) : 1,
        root["version"].toInt() >= 19 ? decodeActiveSections(root["activeSections"])
                                      : ActiveSections{},
        root["version"].toInt() >= 21
            ? decodeAnnotations(root["annotations"], readId(root["nextAnnotationId"]))
            : AnnotationRecords{},
        root["version"].toInt() >= 21 ? readId(root["nextAnnotationId"]) : 1,
        root["version"].toInt() >= 23 ? decodeSolarSettings(root["solar"]) : SolarSettings{},
        root["version"].toInt() >= 25 ? storedDisplayPrecision(root["displayPrecision"])
                                      : fullDisplayPrecision,
        std::move(drawingSheets.first), nextDrawingSheetId, std::move(drawingSheets.second),
        nextDrawingViewId, std::move(drawingItems), nextDrawingItemId,
        parameters ? readId(root["nextComponentDriverId"]) : 1, std::move(site),
        std::move(presentationTables.cameraPaths), presentationTables.nextCameraPathId,
        std::move(presentationTables.renderPresets), presentationTables.nextRenderPresetId,
        false, std::move(wallGraph));
    return doc;
}
} // namespace sketchy
