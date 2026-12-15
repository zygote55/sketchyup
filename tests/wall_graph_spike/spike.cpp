#include "fixtures.hpp"
#include "core/annotation_anchors.hpp"
#include "core/annotations.hpp"
#include "core/component_glue.hpp"
#include "core/component_parameters.hpp"
#include "core/component_regeneration.hpp"
#include "core/entity_measure.hpp"
#include "core/edge_appearance.hpp"
#include "core/materials.hpp"
#include "core/tags.hpp"
#include "geometry/boolean.hpp"
#include <algorithm>
#include <iostream>
#include <iterator>
#include <limits>
#include <numbers>
#include <ranges>
#include <set>

namespace spike {
namespace {
using Quad = std::array<Vec3, 4>;
constexpr double margin = 4 * tolerance;
const double minSine = std::sin(15 * std::numbers::pi / 180.);
constexpr size_t wallBudget = 64; // The offline fixture compares every wall pair.

void check(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

void near(double actual, double expected, const char *message) {
    check(std::abs(actual - expected) < 1e-8,
          std::string(message) + " expected " + std::to_string(expected) + " got " +
              std::to_string(actual));
}

void at(Vec3 actual, Vec3 expected, const char *message) {
    near(length(actual - expected), 0, message);
}

struct Refusal : std::runtime_error {
    using std::runtime_error::runtime_error;
};

void require(bool valid, const char *code) {
    if (!valid)
        throw Refusal(code);
}

template <class Error, class Operation, class Code>
void rejects(Operation operation, const std::string &expected, Code code) {
    try {
        operation();
    } catch (const Error &error) {
        check(code(error) == expected, "Expected " + expected + ", got " + error.what());
        return;
    }
    throw std::runtime_error("Expected refusal " + expected);
}

Vec3 left(Vec3 d) { return {-d.y, d.x, 0}; }
double crossXY(Vec3 a, Vec3 b) { return cross(a, b).z; }

Vec3 intersection(Vec3 a, Vec3 u, Vec3 b, Vec3 v) {
    const double sine = crossXY(u, v);
    require(std::abs(sine) >= minSine, "JOIN_ANGLE");
    return a + u * (crossXY(b - a, v) / sine);
}

struct Axis {
    Vec3 start, end, direction;
    double length;
};

using Axes = std::map<Id, Axis>;
using IncidenceMap = std::map<Id, std::vector<Id>>;

struct Plan {
    Axes axes;
    std::map<Id, Quad> quads;
    double height;
};

void checkCoordinate(Vec3 point) {
    require(std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z),
            "NONFINITE_POINT");
    require(std::abs(point.x) <= coordinateLimit && std::abs(point.y) <= coordinateLimit &&
                std::abs(point.z) <= coordinateLimit, "COORDINATE_LIMIT");
}

const Axis &resolveAxis(const Graph &g, Id id, Axes &axes, std::set<Id> &active) {
    if (const auto found = axes.find(id); found != axes.end())
        return found->second;
    require(active.insert(id).second, "TEE_CYCLE");
    const auto &wall = g.walls.at(id);
    const auto resolve = [&](Id nodeId) -> Vec3 {
        const auto &node = g.nodes.at(nodeId);
        if (const auto *point = std::get_if<Vec3>(&node))
            return {point->x, point->y, g.elevation};
        const auto &tee = std::get<Tee>(node);
        const auto &carrier = resolveAxis(g, tee.carrier, axes, active);
        require(tee.station > margin && tee.station < carrier.length - margin, "TEE_STATION");
        return carrier.start + carrier.direction * tee.station;
    };
    const auto start = resolve(wall.start);
    const auto end = resolve(wall.end);
    const auto span = length(end - start);
    require(span > margin, "AXIS_LENGTH");
    active.erase(id);
    return axes.emplace(id, Axis{start, end, (end - start) * (1 / span), span}).first->second;
}

double side(const Wall &wall, bool isLeft) {
    if (wall.justification == Justification::Center)
        return wall.thickness * (isLeft ? .5 : -.5);
    if (isLeft)
        return wall.justification == Justification::Left ? wall.thickness : 0;
    return wall.justification == Justification::Right ? -wall.thickness : 0;
}

Quad footprint(const Graph &g, Id id, const Axes &axes, const IncidenceMap &incident) {
    const auto &wall = g.walls.at(id);
    const auto &a = axes.at(id);
    const auto endCorner = [&](bool start, bool isLeft) {
        const Id nodeId = start ? wall.start : wall.end;
        const auto point = start ? a.start : a.end;
        const auto outgoing = a.direction * (start ? 1 : -1);
        const auto ownLine = point + left(a.direction) * side(wall, isLeft);
        const auto &atNode = incident.at(nodeId);
        if (const auto *tee = std::get_if<Tee>(&g.nodes.at(nodeId))) {
            const auto &carrier = g.walls.at(tee->carrier);
            const auto &c = axes.at(tee->carrier);
            const auto normal = left(c.direction);
            const auto nearSide = side(carrier, dot(outgoing, normal) > 0);
            const auto corner = intersection(ownLine, a.direction, point + normal * nearSide,
                                             c.direction);
            require(length(corner - point) <= 4 * std::max(wall.thickness, carrier.thickness),
                    "JOIN_REACH");
            return corner;
        }
        if (atNode.size() == 1)
            return ownLine;
        const auto otherId = atNode[atNode.front() == id ? 1 : 0];
        const auto &other = g.walls.at(otherId);
        const auto &b = axes.at(otherId);
        const bool otherStarts = other.start == nodeId;
        const bool ownOutgoingLeft = (isLeft == start);
        const bool otherLeft = (!ownOutgoingLeft == otherStarts);
        const auto otherLine = point + left(b.direction) * side(other, otherLeft);
        const auto corner = intersection(ownLine, a.direction, otherLine, b.direction);
        require(length(corner - point) <= 4 * std::max(wall.thickness, other.thickness),
                "JOIN_REACH");
        return corner;
    };

    Quad result{endCorner(true, false), endCorner(false, false), endCorner(false, true),
                endCorner(true, true)};
    for (const auto point : result)
        checkCoordinate(point);
    require(dot(result[1] - result[0], a.direction) > margin &&
                dot(result[2] - result[3], a.direction) > margin, "JOIN_COLLAPSE");
    for (size_t i = 0; i < result.size(); ++i) {
        const auto edge = result[(i + 1) % 4] - result[i];
        const auto next = result[(i + 2) % 4] - result[(i + 1) % 4];
        require(length(edge) > margin && crossXY(edge, next) / length(edge) > margin,
                "JOIN_COLLAPSE");
    }
    return result;
}

// Convex separating-axis test. The least signed overlap is negative for a gap.
double leastOverlap(const Quad &a, const Quad &b) {
    double result = std::numeric_limits<double>::infinity();
    for (const auto &quad : {a, b}) {
        for (size_t i = 0; i < quad.size(); ++i) {
            const auto n = normalized(left(quad[(i + 1) % 4] - quad[i]));
            const auto projection = [&](Vec3 p) { return dot(p - a[0], n); };
            const auto first = std::ranges::minmax(a | std::views::transform(projection));
            const auto second = std::ranges::minmax(b | std::views::transform(projection));
            result = std::min(result, std::min(first.max, second.max) -
                                         std::max(first.min, second.min));
        }
    }
    return result;
}

Id carrierOf(const Node &node) {
    const auto *tee = std::get_if<Tee>(&node);
    return tee ? tee->carrier : 0;
}

bool joined(const Graph &g, Id first, Id second) {
    const auto &a = g.walls.at(first);
    const auto &b = g.walls.at(second);
    return a.start == b.start || a.start == b.end || a.end == b.start || a.end == b.end ||
           carrierOf(g.nodes.at(a.start)) == second || carrierOf(g.nodes.at(a.end)) == second ||
           carrierOf(g.nodes.at(b.start)) == first || carrierOf(g.nodes.at(b.end)) == first;
}

Plan solve(const Graph &g) {
    require(!g.walls.empty() && g.walls.size() <= wallBudget, "WALL_BUDGET");
    require(std::isfinite(g.elevation) && std::isfinite(g.height) && g.height > margin &&
                std::abs(g.elevation) <= coordinateLimit && g.height <= coordinateLimit &&
                g.elevation + g.height <= coordinateLimit, "WALL_LEVEL");
    require(!g.nodes.empty() && g.nodes.begin()->first != 0 &&
                g.nodes.rbegin()->first < g.nextNodeId, "NODE_ID");
    IncidenceMap incident;
    for (const auto &[id, wall] : g.walls) {
        require(id != 0, "WALL_ID");
        require(std::isfinite(wall.thickness) && wall.thickness > margin &&
                    wall.thickness <= coordinateLimit, "WALL_THICKNESS");
        require(wall.start != wall.end, "AXIS_LENGTH");
        for (const Id node : {wall.start, wall.end}) {
            require(g.nodes.contains(node), "NODE_REFERENCE");
            incident[node].push_back(id);
        }
        const auto startCarrier = carrierOf(g.nodes.at(wall.start));
        require(!startCarrier || startCarrier != carrierOf(g.nodes.at(wall.end)), "DUPLICATE_STEM");
    }
    std::map<Id, std::vector<double>> stations;
    for (const auto &[id, node] : g.nodes) {
        require(incident.contains(id), "ORPHAN_NODE");
        const auto &walls = incident.at(id);
        if (const auto *point = std::get_if<Vec3>(&node)) {
            require(walls.size() <= 2, "JOIN_INCIDENCE");
            checkCoordinate(*point);
            require(point->z == 0, "WALL_LEVEL");
            continue;
        }
        const auto &tee = std::get<Tee>(node);
        require(walls.size() == 1, "TEE_INCIDENCE");
        require(g.walls.contains(tee.carrier), "TEE_CARRIER");
        require(tee.carrier != walls.front(), "SELF_STEM");
        require(std::isfinite(tee.station), "TEE_STATION");
        stations[tee.carrier].push_back(tee.station);
    }
    for (auto &[carrier, positions] : stations) {
        std::ranges::sort(positions);
        require(std::ranges::adjacent_find(positions, [](double a, double b) {
                    return b - a <= tolerance;
                }) == positions.end(), "DUPLICATE_STEM");
    }

    Plan result{{}, {}, g.height};
    std::set<Id> active;
    for (const auto &[id, wall] : g.walls)
        (void)resolveAxis(g, id, result.axes, active);
    auto &quads = result.quads;
    for (const auto &[id, wall] : g.walls)
        quads.emplace(id, footprint(g, id, result.axes, incident));
    for (const auto &[nodeId, node] : g.nodes) {
        const auto *tee = std::get_if<Tee>(&node);
        if (!tee)
            continue;
        const auto stemId = incident.at(nodeId).front();
        const auto &stem = g.walls.at(stemId);
        const auto &carrier = quads.at(tee->carrier);
        const auto &c = result.axes.at(tee->carrier);
        const bool starts = stem.start == nodeId;
        const auto outgoing = result.axes.at(stemId).direction * (starts ? 1 : -1);
        const bool onLeft = dot(outgoing, left(c.direction)) > 0;
        const auto low = carrier[onLeft ? 3 : 0];
        const auto high = carrier[onLeft ? 2 : 1];
        for (const auto cap : {starts ? 0 : 1, starts ? 3 : 2}) {
            const auto point = quads.at(stemId)[cap];
            require(dot(point - low, c.direction) > margin &&
                        dot(high - point, c.direction) > margin, "TEE_CLEARANCE");
        }
    }
    for (auto a = quads.begin(); a != quads.end(); ++a) {
        for (auto b = std::next(a); b != quads.end(); ++b) {
            const auto overlap = leastOverlap(a->second, b->second);
            if (joined(g, a->first, b->first))
                require(std::abs(overlap) <= tolerance, "JOIN_CONTACT");
            else
                require(overlap < -margin, "WALL_INTERSECTION");
        }
    }
    return result;
}

Surface prism(const std::vector<Vec3> &loop, double height) {
    Surface body;
    body.extrude(body.addFace({loop}), height);
    return body;
}

double volume(const Surface &surface) {
    const auto report = inspectSolid(surface, Topology::rebuild(surface, {}));
    check(report.status == "solid" && report.volume.has_value(), report.status);
    return *report.volume;
}

Id faceTowards(const Surface &s, Vec3 normal) {
    for (const auto &[id, face] : s.faces)
        if (dot(s.normal(id), normal) > 1 - tolerance)
            return id;
    throw std::runtime_error("Missing expected side face");
}

// Keep fixture walls local to their ordered axes. The transform carries rigid motion.
Body project(const Plan &plan, Id id) {
    const auto &a = plan.axes.at(id);
    const auto n = left(a.direction);
    std::vector<Vec3> local;
    for (Vec3 point : plan.quads.at(id)) {
        const Vec3 localPoint{dot(point - a.start, a.direction), dot(point - a.start, n), 0};
        checkCoordinate(localPoint);
        local.push_back(localPoint);
    }
    Body result;
    result.id = id;
    result.name = "Wall " + std::to_string(id);
    result.transform = Transform::translation(a.start) *
                       Transform::rotation({0, 0, 1}, std::atan2(a.direction.y, a.direction.x));
    result.surface = prism(local, plan.height);
    result.topology = Topology::rebuild(result.surface, {});
    return result;
}

bool sameLocalShape(const Surface &a, const Surface &b) {
    if (a.faces != b.faces || a.vertices.size() != b.vertices.size())
        return false;
    for (const auto &[id, point] : a.vertices)
        if (!b.vertices.contains(id) || length(point - b.vertices.at(id)) > tolerance)
            return false;
    return true;
}

ChangeReport publish(Document &doc, const Plan &plan, const std::string &label, Id hostedWall = 0) {
    Edit edit{label, {}};
    for (const auto &[id, quad] : plan.quads) {
        auto projected = project(plan, id);
        const auto old = doc.bodies().contains(id) ? doc.bodies().at(id) : nullptr;
        if (old) {
            auto candidate = *old;
            candidate.transform = projected.transform;
            if (id != hostedWall ||
                !sameLocalShape(projected.surface, doc.hostedComponents().hosts.at(id)->uncut)) {
                // The oriented four-corner prism retains its face loops and vertex roles.
                const auto &roles = id == hostedWall
                    ? doc.hostedComponents().hosts.at(id)->uncut : old->surface;
                check(projected.surface.faces == roles.faces &&
                          projected.surface.vertices.size() == roles.vertices.size(),
                      "Projection must preserve base prism roles");
                projected.surface.nextId = std::max(projected.surface.nextId, old->surface.nextId);
                candidate.surface = std::move(projected.surface);
                candidate.topology = Topology::rebuild(candidate.surface, old->topology);
            }
            projected = std::move(candidate);
        }
        projected.topology.validate(projected.surface);
        (void)volume(projected.surface);
        if (!old || projected != *old)
            edit.changes.push_back({id, old, std::make_shared<Body>(std::move(projected))});
    }
    return doc.apply(std::move(edit), doc.revision());
}

Graph detach(const Graph &original, Id id, bool start, Vec3 freePoint) {
    auto candidate = original;
    auto &wall = candidate.walls.at(id);
    auto &endpoint = start ? wall.start : wall.end;
    auto &node = candidate.nodes.at(endpoint);
    if (std::holds_alternative<Tee>(node)) {
        node = freePoint;
    } else {
        size_t references = 0;
        for (const auto &[wallId, record] : original.walls)
            references += (record.start == endpoint) + (record.end == endpoint);
        require(references == 2, "DETACH_INCIDENCE");
        require(candidate.nextNodeId < std::numeric_limits<Id>::max(), "NODE_ID");
        endpoint = candidate.nextNodeId++;
        candidate.nodes.emplace(endpoint, freePoint);
    }
    return candidate;
}

Graph slideDivider(const Graph &original, const Plan &before, Id id, double distance) {
    auto moved = original;
    const auto &wall = original.walls.at(id);
    const auto &divider = before.axes.at(id);
    for (Id end : {wall.start, wall.end}) {
        auto &tee = std::get<Tee>(moved.nodes.at(end));
        const auto &carrier = before.axes.at(tee.carrier);
        const auto point = intersection(divider.start - left(divider.direction) * distance,
                                        divider.direction, carrier.start, carrier.direction);
        tee.station = dot(point - carrier.start, carrier.direction);
    }
    return moved;
}

void corners() {
    const auto plan = solve(angledCorner());
    const auto &quads = plan.quads;
    at(quads.at(1)[0], {-.4, -.2, 0}, "Angled miter exterior");
    at(quads.at(1)[3], {.15, .2, 0}, "Angled miter interior");
    at(quads.at(1)[0], quads.at(2)[3], "First seam endpoint matches");
    at(quads.at(1)[3], quads.at(2)[0], "Second seam endpoint matches");
    near(volume(project(plan, 1).surface), 4.95, "Corner first wall volume");
    near(volume(project(plan, 2).surface), 1.845, "Corner second wall volume");

    const auto graph = angledTee();
    const auto tee = solve(graph);
    at(tee.quads.at(2)[0], {2.15, .2, 0}, "Angled tee right endpoint");
    at(tee.quads.at(2)[3], {1.9, .2, 0}, "Angled tee left endpoint");
    near(volume(project(tee, 1).surface), 2.4, "Angled tee left-justified carrier volume");
    near(volume(project(tee, 2).surface), 1.695, "Angled tee stem volume");

    auto chain = graph;
    // Put the downstream wall before both carriers in ID order.
    chain.nodes.emplace(5, Tee{2, 1.5});
    chain.nodes.emplace(6, Vec3{1.3, 2.4, 0});
    chain.walls.emplace(3, chain.walls.at(1));
    chain.walls.at(1) = {5, 6, .2};
    std::get<Tee>(chain.nodes.at(3)).carrier = 3;
    chain.nextNodeId = 7;
    const auto chained = solve(chain);
    at(chained.axes.at(1).start, {2.9, 1.2, 0}, "Resolve nested carrier station");
    const double downstreamVolume = volume(project(chained, 1).surface);
    near(downstreamVolume, 1.08, "Nested stem volume");

    auto reversed = chain;
    for (Id id : {2, 3}) {
        auto &wall = reversed.walls.at(id);
        std::swap(wall.start, wall.end);
        wall.justification = Justification::Right;
    }
    for (Id id : {3, 5}) {
        auto &reference = std::get<Tee>(reversed.nodes.at(id));
        reference.station = chained.axes.at(reference.carrier).length - reference.station;
    }
    const auto reversedPlan = solve(reversed);
    for (const auto &[id, quad] : chained.quads)
        for (size_t i = 0; i < quad.size(); ++i)
            at(reversedPlan.quads.at(id)[(i + (id == 1 ? 0 : 2)) % quad.size()], quad[i],
               "Reversing asymmetric walls and remapping stations preserves footprints");
    auto slid = chain;
    std::get<Tee>(slid.nodes.at(3)).station = 2.5;
    const auto slidPlan = solve(slid);
    const auto slidOrigin = slidPlan.axes.at(1).start;
    at(slidOrigin, {2.5 + 1.5 * 1.3 / std::hypot(1.3, 2.4),
                   1.5 * 2.4 / std::hypot(1.3, 2.4), 0}, "Upstream slide reevaluates nested station");

    auto elevated = graph;
    elevated.elevation = -2;
    elevated.height = 2.5;
    const auto elevatedPlan = solve(elevated);
    at(elevatedPlan.axes.at(2).start, {2, 0, -2}, "Tee uses graph base elevation");
    const auto elevatedWall = project(elevatedPlan, 1);
    at(elevatedWall.transform.point({0, 0, elevated.height}), {0, 0, .5},
       "Projection uses graph height and elevation");
    near(volume(elevatedWall.surface), 2, "Elevated carrier volume");

    std::cout << "L seam (-0.4,-0.2) to (0.15,0.2), shells 4.95 + 1.845 m^3; "
                 "angled T shells 2.4 + 1.695 m^3\n"
              << "Chained tee start (2.9,1.2) -> (" << slidOrigin.x << ',' << slidOrigin.y
              << "), initial stem " << downstreamVolume
              << " m^3; reversed asymmetric footprints agree\n";
}

void cornerEdits() {
    auto original = angledCorner();
    original.nodes.emplace(4, Vec3{8, 0, 0});
    original.nodes.emplace(5, Vec3{10, 0, 0});
    original.walls.emplace(3, Wall{4, 5, .2});
    original.nextNodeId = 6;

    Document doc;
    publish(doc, solve(original), "Create L corner");
    const auto paint = createMaterial(doc, "Corner paint", {.4f, .3f, .2f});
    const auto capPaint = createMaterial(doc, "Cap paint", {.2f, .7f, .4f});
    const auto tag = createTag(doc, "Partition");
    assignTag(doc, 2, tag);
    assignMaterial(doc, 2, {}, paint);
    const auto cap = faceTowards(doc.bodies().at(2)->surface, {0, 0, 1});
    assignMaterial(doc, 2, cap, capPaint);
    const auto edge = doc.bodies().at(2)->topology.edges.begin()->first;
    setEdgeAppearance(doc, {{2, SelectionKind::Edge, edge}}, 2, true, {}, {});
    const auto before = doc.bodies();
    const auto floor = doc.nextId();
    const auto initialHistory = doc.history();
    const auto initialRevision = doc.revision();

    auto moved = original;
    moved.nodes.at(1) = Vec3{0, 1, 0};
    const auto movedPlan = solve(moved);
    at(movedPlan.quads.at(1)[0], movedPlan.quads.at(2)[3], "Moved exterior seam matches");
    at(movedPlan.quads.at(1)[3], movedPlan.quads.at(2)[0], "Moved interior seam matches");
    const auto moveReport = publish(doc, movedPlan, "Move L corner");
    const auto afterMove = doc.bodies();
    check(doc.history().total == initialHistory.total + 1 &&
              doc.revision() == initialRevision + 1 && afterMove.at(1) != before.at(1) &&
              afterMove.at(2) != before.at(2) && afterMove.at(3) == before.at(3),
          "A single corner move updates both incident bodies");

    const auto detached = detach(moved, 2, true, {1.2, 1.8, 0});
    check(detached.walls.at(1).start == 1 && detached.walls.at(2).start == 6 &&
              detached.nextNodeId == 7 && std::get<Vec3>(detached.nodes.at(1)) == Vec3{0, 1, 0},
          "The detached wall receives a new node and the surviving node retains its ID");
    const auto detachedPlan = solve(detached);
    const auto &main = detachedPlan.axes.at(1);
    const auto &departing = detachedPlan.axes.at(2);
    const auto &first = detachedPlan.quads.at(1);
    const auto &second = detachedPlan.quads.at(2);
    near(dot(first[3] - first[0], main.direction), 0, "A square cap closes the surviving wall");
    near(dot(second[3] - second[0], departing.direction), 0, "A square cap closes the detached wall");
    const double gap = dot(second[0] - first[3], left(main.direction));
    near(gap, 1.1 / std::hypot(1., .25) - .2, "Detached material clearance");
    const auto detachReport = publish(doc, detachedPlan, "Detach L corner");
    const auto afterDetach = doc.bodies();
    check(doc.history().total == initialHistory.total + 2 &&
              doc.revision() == initialRevision + 2 && afterDetach.at(1) != afterMove.at(1) &&
              afterDetach.at(2) != afterMove.at(2) && afterDetach.at(3) == before.at(3),
          "A single corner detach replaces both caps");

    const auto retainedRoles = [](const Body &old, const Body &updated, const TopologyChanges &change) {
        const auto identity = [](const EntityChanges &entities, const auto &records) {
            check(entities.created.empty() && entities.deleted.empty() &&
                      entities.descendants.size() == records.size(),
                  "The native report covers all retained roles");
            for (const auto &[id, record] : records)
                check(entities.descendants.at(id) == std::vector<Id>{id},
                      "Each retained role maps to the same native ID");
        };
        identity(change.vertices, old.surface.vertices);
        identity(change.edges, old.topology.edges);
        identity(change.faces, old.surface.faces);
        check(!change.vertices.modified.empty(), "The projection changes native vertices");
        auto expected = old;
        expected.transform = updated.transform;
        expected.surface.vertices = updated.surface.vertices;
        check(expected == updated, "Native role loops, edge incidence, metadata and floors survive");
    };
    check(moveReport.size() == 2 && detachReport.size() == 2, "Reports name the two edited walls");
    for (Id id : {1, 2}) {
        retainedRoles(*before.at(id), *afterMove.at(id), moveReport.at(id));
        retainedRoles(*afterMove.at(id), *afterDetach.at(id), detachReport.at(id));
    }
    const auto &painted = *afterDetach.at(2);
    check(painted.tag == tag && painted.materials == MaterialSides{paint, paint} &&
              painted.faceMaterials.at(cap) == MaterialSides{capPaint, capPaint} &&
              edgeAppearance(painted, edge).hidden && doc.nextId() == floor,
          "The detached wall retains tag, body and face materials, edge style and native allocator");

    doc.undo();
    check(doc.bodies() == afterMove, "Undo detach restores both moved walls");
    const auto revision = doc.revision();
    const auto history = doc.history();
    rejects<Refusal>([&] {
        const auto coincident = detach(moved, 2, true, std::get<Vec3>(moved.nodes.at(1)));
        publish(doc, solve(coincident), "Coincident detach");
    }, "WALL_INTERSECTION", [](const auto &error) { return error.what(); });
    check(doc.bodies() == afterMove && doc.revision() == revision && doc.nextId() == floor &&
              doc.canRedo() && doc.history().position == history.position &&
              doc.history().total == history.total && doc.history().bytes == history.bytes &&
              moved.nextNodeId == 6,
          "Coincident detach preserves native state, redo and fixture allocator");
    doc.undo();
    check(doc.bodies() == before, "Undo move restores both starting walls");
    doc.redo();
    check(doc.bodies() == afterMove, "Redo move restores both moved walls");
    doc.redo();
    check(doc.bodies() == afterDetach && doc.nextId() == floor,
          "Redo detach restores both square caps and their appearance");

    const auto printVolumes = [](const auto &bodies) {
        std::cout << volume(bodies.at(1)->surface) << " + " << volume(bodies.at(2)->surface);
    };
    std::cout << "L move and detach volumes ";
    printVolumes(before);
    std::cout << " -> ";
    printVolumes(afterMove);
    std::cout << " -> ";
    printVolumes(afterDetach);
    std::cout << " m^3; detach clearance " << gap
              << " m; stable native roles, metadata and Undo/Redo\n";
}

std::array<double, 2> roomAreas(const std::map<Id, Quad> &q) {
    // Known loops from this rectangle fixture. Read finish lines from the solved footprints.
    const double depth = q.at(3)[3].y - q.at(1)[3].y;
    return {(q.at(5)[3].x - q.at(4)[3].x) * depth,
            (q.at(2)[3].x - q.at(5)[0].x) * depth};
}

void areas(const std::map<Id, Quad> &quads, double west, double east) {
    const auto measured = roomAreas(quads);
    near(measured[0], west, "West clear floor area");
    near(measured[1], east, "East clear floor area");
}

const FacePlacementOptions windowPlacement{{2, -.1, 1.4}, {1, 0, 0}};

Id attachWindow(Document &doc, Id host) {
    const Id window = doc.addFace({{{0, 0, 0}, {1, 0, 0}, {1, 1.2, 0}, {0, 1.2, 0}}}, "Window");
    const auto definition = createComponent(doc, window, "Window");
    const auto &def = *doc.definitions().at(definition.definition);
    const Id member = definition.movedGeometry.at(window);
    const Id profile = def.members.at(member)->surface.faces.begin()->first;
    setComponentGlue(doc, definition.definition,
                     ComponentGlue{member, profile, {.5, .6, 0}, {1, 0, 0}, true});
    const Id entry = faceTowards(doc.bodies().at(host)->surface, {0, -1, 0});
    attachComponent(doc, definition.instance, host, entry, windowPlacement);
    return definition.instance;
}

void openingsAndEdits() {
    const auto original = twoRooms();
    const auto plan = solve(original);
    const auto &quads = plan.quads;
    areas(quads, 22.04, 33.64);
    at(quads.at(5)[0], {4.1, .1, 0}, "Lower T stem terminates at carrier face");
    at(quads.at(5)[2], {3.9, 5.9, 0}, "Upper T stem terminates at carrier face");

    Document doc;
    publish(doc, plan, "Create plan");
    const auto material = createMaterial(doc, "Painted plaster", {.2f, .3f, .4f});
    assignMaterial(doc, 4, {}, material);
    const auto initial = doc.bodies();
    double total = 0;
    for (const auto &[id, body] : initial)
        total += volume(body->surface);
    near(total, 22.68, "Plan material volume");
    near(volume(initial.at(5)->surface), 3.48, "Uncut divider");

    const auto detached = detach(original, 5, true, {4, .35, 0});
    check(detached.walls.at(5).start == original.walls.at(5).start &&
              detached.nextNodeId == original.nextNodeId &&
              std::holds_alternative<Vec3>(detached.nodes.at(5)),
          "Tee detach converts the stem node in place");
    const auto detachedPlan = solve(detached);
    const auto &detachedQuads = detachedPlan.quads;
    publish(doc, detachedPlan, "Detach lower endpoint");
    near(detachedQuads.at(5)[0].y - detachedQuads.at(1)[3].y, .25, "Detach gap");
    near(volume(doc.bodies().at(5)->surface), 3.33, "Detached divider volume");
    for (Id id : {1, 2, 3, 4})
        check(doc.bodies().at(id) == initial.at(id), "Detach preserves neighbor body and appearance");
    doc.undo();
    check(doc.bodies() == initial, "One Undo restores all native bodies after detach");

    const Id window = attachWindow(doc, 5);
    const auto &uncut = initial.at(5)->surface;
    const Id entry = faceTowards(uncut, {0, -1, 0});
    const auto beforeMove = doc.bodies();
    const auto hosted = doc.hostedRecords();
    const auto &opening = hosted->hosts.at(5)->openings.at(window);
    check(opening.jambs.size() == 4, "Hosted window has four reveals");
    near(volume(beforeMove.at(5)->surface), 3.24, "Window removes 0.24 m^3");
    const Id rimVertex = opening.vertices.begin()->second[0];
    const auto rim = beforeMove.at(5)->surface.vertices.at(rimVertex);
    const auto rimBefore = doc.worldTransform(5).point(rim);

    // Parallel carriers preserve the divider's local cut. The stations move in opposite
    // directions because the carriers have opposite orientations.
    const auto moved = slideDivider(original, plan, 5, 1);
    near(std::get<Tee>(moved.nodes.at(5)).station, 5, "Lower carrier station");
    near(std::get<Tee>(moved.nodes.at(6)).station, 5, "Upper carrier station");
    const auto movedPlan = solve(moved);
    areas(movedPlan.quads, 27.84, 27.84);
    const auto oldPosition = doc.worldTransform(window).point({});
    const auto revision = doc.revision();
    const auto history = doc.history().total;
    publish(doc, movedPlan, "Move shared divider", 5);
    check(doc.revision() == revision + 1 && doc.history().total == history + 1,
          "Shared move commits exactly one native edit");
    at(doc.worldTransform(window).point({}) - oldPosition, {1, 0, 0},
       "R059 moves attached placement with host");
    at(doc.worldTransform(5).point(doc.bodies().at(5)->surface.vertices.at(rimVertex)) - rimBefore,
       {1, 0, 0}, "The actual cut moves with its host");
    check(doc.hostedRecords() == hosted &&
              doc.bodies().at(5)->surface == beforeMove.at(5)->surface,
          "Rigid move preserves the binding and reveal topology");
    for (Id id : {1, 2, 3, 4})
        check(doc.bodies().at(id) == beforeMove.at(id), "Move preserves unrelated body and appearance");
    near(volume(doc.bodies().at(5)->surface), 3.24, "Translated cut divider volume");
    const auto afterMove = doc.bodies();
    doc.undo();
    check(doc.bodies() == beforeMove && doc.hostedRecords() == hosted, "Undo restores pre-move state");
    doc.redo();
    check(doc.bodies() == afterMove && doc.hostedRecords() == hosted, "Redo restores moved state");
    doc.undo();

    const auto beforeRejected = doc.revision();
    rejects<OpeningError>([&] { publish(doc, detachedPlan, "Detach a cut wall", 5); },
                          "HOST_CHANGED", [](const auto &error) { return error.code(); });
    check(doc.bodies() == beforeMove && doc.hostedRecords() == hosted &&
              doc.revision() == beforeRejected && doc.canRedo(),
          "Rejected hosted reshape preserves bodies, bindings, revision and redo");

    const auto rebuilt = project(detachedPlan, 5);
    const auto rebuiltEntry = faceTowards(rebuilt.surface, {0, -1, 0});
    const std::vector<Vec3> windowProfile{{1.5, -.1, .8}, {2.5, -.1, .8},
                                          {2.5, -.1, 2}, {1.5, -.1, 2}};
    const auto recut = cutHostedOpening(rebuilt.surface, rebuiltEntry, windowProfile);
    near(volume(recut.edit.surface), 3.09, "Fresh cut on the shortened prism");

    const std::vector<Vec3> door{{3, -.1, 0}, {3.9, -.1, 0}, {3.9, -.1, 2.1}, {3, -.1, 2.1}};
    rejects<OpeningError>([&] { cutHostedOpening(uncut, entry, door); }, "OPENING_PROFILE",
                          [](const auto &error) { return error.code(); });
    const auto cutter = prism({{3, -.2, -.2}, {3.9, -.2, -.2},
                               {3.9, .2, -.2}, {3, .2, -.2}}, 2.3);
    const auto notch = booleanSolids(beforeMove.at(5)->surface, cutter, BooleanOperation::Subtract);
    check(notch.parts.size() == 1, "Floor notch leaves one connected solid");
    near(volume(notch.parts.front().surface), 2.862, "Door and window leave expected material");

    auto overlap = opening.profile;
    overlap.corners[0].point.x += .1;
    std::vector<Vec3> points;
    for (const auto &corner : overlap.corners)
        points.push_back(corner.point);
    rejects<OpeningError>([&] { cutHostedOpening(beforeMove.at(5)->surface, entry, points); },
                          "OPENING_PROFILE", [](const auto &error) { return error.code(); });
    std::cout << "Plan 22.68 m^3; clear areas 22.04 / 33.64 -> 27.84 / 27.84 m^2; "
                 "detach gap 0.25 m and divider 3.33 m^3\n"
                 "R059 window 3.48 -> 3.24 m^3; fresh shortened cut 3.09 m^3; "
                 "window + experimental notch 2.862 m^3; "
                 "native Undo/Redo and hosted reshape refusal verified\n";
}

// The baseline keeps its semantic IDs. Re-key R059 output by the window's source
// corners and edges, then verify that every face has the expected incidence.
void retainWindowCut(Body &wall, HostOpening &newOpening, const Surface &baseline,
                     const Surface &freshCut, const HostOpening &oldOpening) {
    check(freshCut.vertices.size() == wall.surface.vertices.size() &&
              freshCut.faces.size() == wall.surface.faces.size(),
          "Re-keyed cut requires unchanged face and vertex counts");
    std::map<Id, Id> identities;
    for (const auto &[id, point] : baseline.vertices) {
        identities.emplace(id, id);
    }
    for (const auto &[id, face] : baseline.faces)
        identities.emplace(id, id);
    check(newOpening.exit == oldOpening.exit &&
              newOpening.vertices.size() == oldOpening.vertices.size() &&
              newOpening.jambs.size() == oldOpening.jambs.size(),
          "New cut must have the same source correspondence");
    for (auto &[key, pair] : newOpening.vertices) {
        const auto retained = oldOpening.vertices.at(key);
        for (size_t side = 0; side < pair.size(); ++side)
            check(identities.emplace(pair[side], retained[side]).second, "Cut vertex ID collision");
        pair = retained;
    }
    for (auto &[key, face] : newOpening.jambs) {
        const auto retained = oldOpening.jambs.at(key);
        check(identities.emplace(face, retained).second, "Reveal ID collision");
        face = retained;
    }

    for (const auto &[id, point] : freshCut.vertices)
        wall.surface.vertices.at(identities.at(id)) = point;
    for (const auto &[id, face] : freshCut.faces) {
        auto loops = face.loops;
        for (auto &loop : loops)
            for (auto &vertex : loop)
                vertex = identities.at(vertex);
        check(wall.surface.faces.at(identities.at(id)).loops == loops,
              "Re-keyed cut must reproduce every retained face loop");
    }
    wall.topology = Topology::rebuild(wall.surface, wall.topology, wall.topology.nextId);
    near(volume(wall.surface), volume(freshCut), "Re-keyed cut keeps validated draft volume");

}

// This fixture has one retained opening and a prism with unchanged role incidence.
// Projected prism IDs follow its ordered footprint; cut IDs follow source glue keys.
Edit reshapeDraft(const Document &doc, const Graph &candidate, Id host, Id window) {
    const auto oldBody = doc.bodies().at(host);
    const auto &oldHost = *doc.hostedComponents().hosts.at(host);
    const auto &oldOpening = oldHost.openings.at(window);
    validateHostedComponents(doc.hostedComponents(), doc.bodies(), doc.definitions(), doc.instances());

    auto projected = project(solve(candidate), host);
    check(projected.surface.faces == oldHost.uncut.faces && projected.surface.wires.empty() &&
              oldHost.uncut.wires.empty() && oldHost.openings.size() == 1,
          "Fixture requires unchanged prism roles and one opening");

    // A private document lets R059 derive the new profile, pose and cut together.
    auto draft = doc.readSnapshot();
    detachComponent(draft, window);
    const auto oldBaseline = draft.bodies().at(host);
    auto newBaseline = std::make_shared<Body>(*oldBaseline);
    newBaseline->transform = projected.transform;
    newBaseline->surface = std::move(projected.surface);
    newBaseline->surface.nextId = oldBaseline->surface.nextId;
    newBaseline->topology = Topology::rebuild(newBaseline->surface, oldBaseline->topology);
    draft.apply({"Project shortened prism", {{host, oldBaseline, newBaseline}}}, draft.revision());
    attachComponent(draft, window, host, oldOpening.profile.face, windowPlacement);

    auto newHost = std::make_shared<HostedSurface>(*draft.hostedComponents().hosts.at(host));
    auto &newOpening = newHost->openings.at(window);
    const auto &freshCut = draft.bodies().at(host)->surface;
    auto wall = std::make_shared<Body>(*oldBody);
    wall->transform = newBaseline->transform;
    retainWindowCut(*wall, newOpening, newHost->uncut, freshCut, oldOpening);

    auto records = std::make_shared<HostedComponents>(draft.hostedComponents());
    records->hosts[host] = std::move(newHost);
    Edit edit{"Reshape hosted divider", {{host, oldBody, wall}}};
    if (*doc.bodies().at(window) != *draft.bodies().at(window))
        edit.changes.push_back({window, doc.bodies().at(window), draft.bodies().at(window)});
    edit.hosted = HostedChange{doc.hostedRecords(), std::move(records)};
    // The dedicated draft supplies complete records, as in hosted room adoption.
    // Document::apply still validates the re-keyed cut, attachment pose and locks.
    edit.hostedResolved = true;
    return edit;
}

void hostedReshape() {
    const auto original = twoRooms();
    constexpr Id host = 5;
    Document doc;
    publish(doc, solve(original), "Create hosted reshape plan");
    const auto wallPaint = createMaterial(doc, "Wall paint", {.2f, .3f, .4f});
    const auto revealPaint = createMaterial(doc, "Reveal paint", {.7f, .2f, .1f});
    assignMaterial(doc, host, {}, wallPaint);
    const Id window = attachWindow(doc, host);
    const auto beforeRecords = doc.hostedRecords();
    const auto &beforeOpening = beforeRecords->hosts.at(host)->openings.at(window);
    const auto &[sourceEdge, reveal] = *beforeOpening.jambs.begin();
    assignMaterial(doc, host, reveal, revealPaint);
    const Id a = beforeOpening.vertices.at(sourceEdge[0])[0];
    const Id b = beforeOpening.vertices.at(sourceEdge[1])[0];
    const auto &edges = doc.bodies().at(host)->topology.edges;
    const auto rim = std::ranges::find_if(edges, [&](const auto &entry) {
        return entry.second.a == std::min(a, b) && entry.second.b == std::max(a, b);
    });
    check(rim != edges.end(), "Window has a native rim edge");
    const Id rimEdge = rim->first;
    setEdgeAppearance(doc, {{host, SelectionKind::Edge, rimEdge}}, host, true, {}, {});

    const auto detached = detach(original, 5, true, {4, .35, 0});
    const auto before = doc.bodies();
    const auto beforeInstances = doc.instances();
    const auto beforeHistory = doc.history();
    const auto beforeRevision = doc.revision();
    const auto beforeFloor = doc.nextId();
    const auto oldAnchor = doc.worldTransform(window).point({.5, .6, 0});
    const auto oldRim = doc.worldTransform(host).point(before.at(host)->surface.vertices.at(a));
    doc.apply(reshapeDraft(doc, detached, host, window), beforeRevision);
    const auto afterHistory = doc.history();
    check(doc.revision() == beforeRevision + 1 && afterHistory.total == beforeHistory.total + 1 &&
              afterHistory.position == beforeHistory.position + 1 &&
              afterHistory.entries.back().label == "Reshape hosted divider",
          "Hosted reshape publishes exactly one native edit");
    const auto after = doc.bodies();
    const auto afterRecords = doc.hostedRecords();
    const auto &afterOpening = afterRecords->hosts.at(host)->openings.at(window);
    near(volume(before.at(host)->surface), 3.24, "Original cut volume");
    near(volume(afterRecords->hosts.at(host)->uncut), 3.33, "Shortened uncut volume");
    near(volume(after.at(host)->surface), 3.09, "Shortened cut volume");
    at(doc.worldTransform(window).point({.5, .6, 0}) - oldAnchor, {0, .35, 0},
       "Component anchor keeps its station from the new wall start");
    at(doc.worldTransform(host).point(after.at(host)->surface.vertices.at(a)) - oldRim, {0, .35, 0},
       "Retained rim vertex moves with the component");
    const auto &definition = *doc.definitions().at(beforeInstances.at(window)->definition);
    const auto &member = *definition.members.at(definition.glue->member);
    for (const auto &[key, pair] : afterOpening.vertices) {
        at(doc.worldTransform(window).point(member.surface.vertices.at(key)),
           doc.worldTransform(host).point(after.at(host)->surface.vertices.at(pair[0])),
           "Every component outline corner aligns with its entry rim");
    }
    check(afterOpening.vertices == beforeOpening.vertices &&
              afterOpening.jambs == beforeOpening.jambs &&
              after.at(host)->surface.faces == before.at(host)->surface.faces &&
              after.at(host)->topology == before.at(host)->topology &&
              after.at(host)->surface.nextId == before.at(host)->surface.nextId &&
              doc.instances() == beforeInstances && doc.nextId() == beforeFloor,
          "Reshape retains wall, instance, base, rim and reveal IDs and allocator floors");
    check(after.at(host)->materials == MaterialSides{wallPaint, wallPaint} &&
              after.at(host)->faceMaterials.at(reveal) == MaterialSides{revealPaint, revealPaint} &&
              edgeAppearance(*after.at(host), rimEdge).hidden,
          "Reshape retains body material, reveal material and rim edge style");
    for (Id id : {1, 2, 3, 4})
        check(after.at(id) == before.at(id), "Reshape preserves neighboring records");

    doc.undo();
    check(doc.bodies() == before && doc.hostedRecords() == beforeRecords &&
              doc.instances() == beforeInstances && doc.canRedo(),
          "Undo restores old cut, appearance, placement and hosted records");
    const auto undoneRevision = doc.revision();
    const auto undoneHistory = doc.history();
    const auto unchanged = [&] {
        const auto history = doc.history();
        check(doc.bodies() == before && doc.hostedRecords() == beforeRecords &&
                  doc.instances() == beforeInstances && doc.revision() == undoneRevision &&
                  doc.nextId() == beforeFloor && doc.canRedo() &&
                  history.total == undoneHistory.total && history.position == undoneHistory.position &&
                  history.bytes == undoneHistory.bytes,
              "Rejected reshape preserves all published state and redo");
    };
    auto tooShort = original;
    // The 2 m anchor still fits, but the 2.5 m far corner runs past the end cap.
    tooShort.nodes.at(6) = Vec3{4, 2.3, 0};
    rejects<OpeningError>([&] { doc.apply(reshapeDraft(doc, tooShort, host, window), doc.revision()); },
                          "OPENING_PROFILE", [](const auto &error) { return error.code(); });
    unchanged();

    // Prove that submitting a composed edit still checks the live placement against the cut.
    auto misaligned = reshapeDraft(doc, detached, host, window);
    std::erase_if(misaligned.changes, [&](const auto &change) { return change.id == window; });
    rejects<OpeningError>([&] { doc.apply(std::move(misaligned), doc.revision()); },
                          "HOST_ALIGNMENT", [](const auto &error) { return error.code(); });
    unchanged();

    doc.redo();
    check(doc.bodies() == after && doc.hostedRecords() == afterRecords &&
              doc.instances() == beforeInstances && doc.nextId() == beforeFloor,
          "Redo restores shortened cut, appearance, placement and hosted records");
    std::cout << "Dedicated hosted reshape 3.24 -> 3.09 m^3; window and rim move 0.35 m; "
                 "stable IDs/appearance, one native edit, Undo/Redo and atomic refusals verified\n";
}

struct Rectangle {
    double low, high, sill, head;
};

Rectangle rectangle(const std::vector<Vec3> &points, bool wallPlane) {
    const auto stations = std::ranges::minmax(points | std::views::transform(&Vec3::x));
    const auto heights = std::ranges::minmax(points | std::views::transform(
        [=](Vec3 p) { return wallPlane ? p.z : p.y; }));
    return {stations.min, stations.max, heights.min, heights.max};
}

constexpr double doorStation = 3.45;
constexpr double doorHeight = 2.1;

ParameterValue doorWidth(double metres) {
    return ParameterQuantity{quantizeParameterLength(metres), {1, 0}};
}

std::vector<OpeningCorner> doorOutline(const Document &doc, Id door) {
    const auto &definition = *doc.definitions().at(doc.instances().at(door)->definition);
    const auto variant = componentVariantDefinition(definition, doc.componentVariant(door));
    const auto resolved = resolveComponentGlue(variant);
    const auto &keys = variant.members.at(variant.glue->member)
                           ->surface.faces.at(variant.glue->face).loops.front();
    std::vector<OpeningCorner> corners;
    for (size_t i = 0; i < keys.size(); ++i)
        corners.push_back({keys[i], resolved.profile.at(i)});
    return corners;
}

struct DoorFrame {
    std::array<OpeningCorner, 4> corners; // Low sill, low head, high head, high sill.
    Rectangle bounds;
    Transform local;
};

DoorFrame doorFrame(const Document &doc, Id door, double sideOffset) {
    const auto outline = doorOutline(doc, door);
    check(outline.size() == 4, "Fixture requires a rectangular door profile");
    std::vector<Vec3> points;
    for (const auto &corner : outline)
        points.push_back(corner.point);
    auto bounds = rectangle(points, false);
    const std::array<Vec3, 4> roles{{{bounds.low, bounds.sill, 0}, {bounds.low, bounds.head, 0},
                                    {bounds.high, bounds.head, 0}, {bounds.high, bounds.sill, 0}}};
    near(bounds.sill, 0, "Door profile meets floor");
    near(bounds.head, doorHeight, "Door profile head");
    const double shift = doorStation - (bounds.low + bounds.high) / 2;
    const auto local = Transform::translation({shift, sideOffset, 0}) *
                       Transform::rotation({1, 0, 0}, std::numbers::pi / 2);
    DoorFrame frame{{}, {bounds.low + shift, bounds.high + shift, 0, bounds.head}, local};
    for (size_t i = 0; i < roles.size(); ++i) {
        const auto source = std::ranges::find_if(outline, [&](const auto &corner) {
            return length(corner.point - roles[i]) < tolerance;
        });
        check(source != outline.end(), "Door inherits all four source corner roles");
        frame.corners[i] = {source->key, {roles[i].x + shift, sideOffset, roles[i].y}};
    }
    return frame;
}

struct FloorNotch {
    Body body;
    DoorFrame door;
    Id floor{}, farFloor{};
    std::map<Id, std::array<Id, 2>> corners;
    std::map<std::array<Id, 2>, Id> reveals;
};

std::array<Id, 2> sourceEdge(Id a, Id b) {
    return {std::min(a, b), std::max(a, b)};
}

// Build the notch at the boundary of both finished sides and split the floor.
// The original floor ID follows its low-station piece. The three reveals are
// keyed by the door profile edges above the threshold.
FloorNotch floorNotch(Body base, const Document &doc, Id door, double height,
                      const Rectangle &window) {
    const Id entry = faceTowards(base.surface, {0, -1, 0});
    const Id exit = faceTowards(base.surface, {0, 1, 0});
    const Id floor = faceTowards(base.surface, {0, 0, -1});
    const auto sideOffset = [&](Id face) {
        return base.surface.vertices.at(base.surface.faces.at(face).loops.front().front()).y;
    };
    const double front = sideOffset(entry), back = sideOffset(exit);
    auto frame = doorFrame(doc, door, front);
    const auto &bounds = frame.bounds;
    require(bounds.high - bounds.low > margin && bounds.head > margin &&
                height - bounds.head > margin, "DOOR_PROFILE");
    require(bounds.high + margin < window.low || window.high + margin < bounds.low ||
                bounds.head + margin < window.sill, "DOOR_WINDOW_CLEARANCE");

    const std::array<Id, 2> sides{entry, exit};
    std::array<std::array<Id, 2>, 2> ends{};
    for (size_t side = 0; side < sides.size(); ++side) {
        const auto &loop = base.surface.faces.at(sides[side]).loops.front();
        std::vector<Id> bottom;
        for (Id id : loop)
            if (base.surface.vertices.at(id).z == 0)
                bottom.push_back(id);
        check(bottom.size() == 2, "Each prism side must have one floor edge");
        const auto station = [&](Id id) { return base.surface.vertices.at(id).x; };
        std::ranges::sort(bottom, {}, station);
        require(bounds.low - station(bottom[0]) > margin &&
                    station(bottom[1]) - bounds.high > margin, "DOOR_JOIN_CLEARANCE");
        ends[side] = {bottom[0], bottom[1]};
    }

    FloorNotch result{std::move(base), std::move(frame), floor, 0, {}, {}};
    auto &surface = result.body.surface;
    std::array<std::array<Id, 4>, 2> rim{};
    for (size_t i = 0; i < result.door.corners.size(); ++i) {
        const auto &corner = result.door.corners[i];
        auto opposite = corner.point;
        opposite.y = back;
        rim[0][i] = surface.vertex(corner.point);
        rim[1][i] = surface.vertex(opposite);
        result.corners[corner.key] = {rim[0][i], rim[1][i]};
    }

    bool frontAscending = false;
    for (size_t side = 0; side < sides.size(); ++side) {
        auto &loop = surface.faces.at(sides[side]).loops.front();
        const auto low = std::ranges::find(loop, ends[side][0]);
        const auto high = std::ranges::find(loop, ends[side][1]);
        const auto lowIndex = static_cast<size_t>(low - loop.begin());
        const auto highIndex = static_cast<size_t>(high - loop.begin());
        const bool ascending = (lowIndex + 1) % loop.size() == highIndex;
        const auto insertAt = (ascending ? low : high) + 1;
        if (ascending)
            loop.insert(insertAt, rim[side].begin(), rim[side].end());
        else
            loop.insert(insertAt, rim[side].rbegin(), rim[side].rend());
        if (side == 0)
            frontAscending = ascending;
    }

    auto &lowFloor = surface.faces.at(floor).loops.front();
    auto highFloor = lowFloor;
    for (size_t side = 0; side < sides.size(); ++side) {
        *std::ranges::find(lowFloor, ends[side][1]) = rim[side][0];
        *std::ranges::find(highFloor, ends[side][0]) = rim[side][3];
    }
    result.farFloor = surface.addFaceIds({highFloor});
    for (size_t i = 0; i + 1 < rim[0].size(); ++i) {
        auto a = i, b = i + 1;
        if (!frontAscending)
            std::swap(a, b);
        const auto key = sourceEdge(result.door.corners[a].key, result.door.corners[b].key);
        result.reveals[key] =
            surface.addFaceIds({{rim[0][b], rim[0][a], rim[1][a], rim[1][b]}});
    }
    result.body.topology = Topology::rebuild(surface, result.body.topology);
    surface.validate();
    result.body.topology.validate(surface);
    const auto shells = analyzeSolidShells(surface, result.body.topology);
    check(shells.report.status == "validated_shells" && shells.shells.size() == 1,
          "The notched baseline must be one validated closed shell");
    return result;
}

Rectangle windowBounds(const HostOpening &window) {
    std::vector<Vec3> points;
    for (const auto &corner : window.profile.corners)
        points.push_back(corner.point);
    return rectangle(points, true);
}

Id edgeBetween(const Body &body, Id a, Id b) {
    const auto edge = std::ranges::find_if(body.topology.edges, [&](const auto &entry) {
        return sourceEdge(entry.second.a, entry.second.b) == sourceEdge(a, b);
    });
    check(edge != body.topology.edges.end(), "Opening rim must have a native edge");
    return edge->first;
}

// The detached door proxy owns an R093 instance override. Only the window has
// an R059 binding. Its stored uncut surface is the fixture's notched baseline.
Edit mixedDraft(const Document &doc, const Graph &before, const Graph &after,
                Id host, Id door, Id window, double width) {
    const auto oldWall = doc.bodies().at(host);
    const auto &oldHost = *doc.hostedComponents().hosts.at(host);
    const auto &priorWindow = oldHost.openings.at(window);
    const auto windowBox = windowBounds(priorWindow);
    validateHostedComponents(doc.hostedComponents(), doc.bodies(), doc.definitions(), doc.instances());
    const auto oldPlan = solve(before);
    const auto oldNotch = floorNotch(project(oldPlan, host), doc, door, oldPlan.height, windowBox);
    check(oldNotch.body.surface == oldHost.uncut &&
              doc.worldTransform(door) == oldWall->transform * oldNotch.door.local,
          "Old door proxy and notch must agree with the stored baseline");

    auto draft = doc.readSnapshot();
    overrideComponentParameters(draft, door, {{"width", doorWidth(width)}});
    const auto plan = solve(after);
    const auto notch = floorNotch(project(plan, host), draft, door, plan.height, windowBox);
    check(notch.corners == oldNotch.corners && notch.reveals == oldNotch.reveals &&
              notch.floor == oldNotch.floor && notch.farFloor == oldNotch.farFloor,
          "Regeneration retains both floor pieces and every door source correspondence");
    for (const auto &[id, quad] : plan.quads)
        if (id != host)
            check(quad == oldPlan.quads.at(id), "Mixed fixture only projects the changed divider");

    auto fresh = regenerateHost(notch.body.surface, notch.body, {}, {{window, priorWindow.profile}});
    auto &opening = fresh.openings.at(window);
    auto wall = std::make_shared<Body>(*oldWall);
    wall->transform = notch.body.transform;
    retainWindowCut(*wall, opening, notch.body.surface, fresh.body.surface, priorWindow);

    Edit edit{"Move and shorten mixed divider, resize door", {}};
    Change wallChange{host, oldWall, wall};
    for (const auto &[key, pair] : notch.corners) {
        wallChange.vertexDescendants[pair[0]] = {pair[0]};
        wallChange.vertexDescendants[pair[1]] = {pair[1]};
    }
    const auto addRimLineage = [&](const auto &corners, const auto &reveals) {
        for (const auto &[key, face] : reveals) {
            wallChange.faceDescendants[face] = {face};
            for (size_t side = 0; side < 2; ++side) {
                const Id id = edgeBetween(*wall, corners.at(key[0])[side], corners.at(key[1])[side]);
                wallChange.edgeDescendants[id] = {id};
            }
        }
    };
    addRimLineage(notch.corners, notch.reveals);
    addRimLineage(opening.vertices, opening.jambs);
    edit.changes.push_back(std::move(wallChange));

    const auto oldDoor = doc.bodies().at(door);
    auto movedDoor = std::make_shared<Body>(*draft.bodies().at(door));
    movedDoor->transform = wall->transform * notch.door.local;
    edit.changes.push_back({door, oldDoor, movedDoor});
    for (const auto &[member, id] : draft.instances().at(door)->members)
        if (id != door && draft.bodies().at(id) != doc.bodies().at(id))
            edit.changes.push_back({id, doc.bodies().at(id), draft.bodies().at(id)});
    const auto oldWindow = doc.bodies().at(window);
    auto movedWindow = std::make_shared<Body>(*oldWindow);
    movedWindow->transform = wall->transform * oldWall->transform.inverse() * oldWindow->transform;
    edit.changes.push_back({window, oldWindow, movedWindow});
    appendSceneMetadataChanges(edit, doc, draft);
    // The parameter draft has not seen the new wall and opening placement.
    // Let native publication resolve anchors against the complete edit.
    edit.annotationsResolved = false;
    edit.drawingAnchorsResolved = false;
    auto records = std::make_shared<HostedComponents>(doc.hostedComponents());
    records->hosts[host] =
        std::make_shared<HostedSurface>(HostedSurface{notch.body.surface, std::move(fresh.openings)});
    edit.hosted = HostedChange{doc.hostedRecords(), std::move(records)};
    return edit;
}

void mixedOpenings() {
    constexpr Id host = 5;
    const auto original = twoRooms();
    const auto plan = solve(original);
    Document doc;
    publish(doc, plan, "Create mixed opening plan");
    const auto source = doc.addFace({{{0, 0, 0}, {.9, 0, 0}, {.9, doorHeight, 0},
                                      {0, doorHeight, 0}}}, "Door profile");
    const auto created = createComponent(doc, source, "Door profile");
    const Id door = created.instance;
    const Id member = created.movedGeometry.at(source);
    const auto &definition = *doc.definitions().at(created.definition);
    const Id profile = definition.members.at(member)->surface.faces.begin()->first;
    setComponentGlue(doc, created.definition,
                     ComponentGlue{member, profile, {.45, doorHeight / 2, 0}, {1, 0, 0}, true});
    defineComponentParameter(doc, created.definition,
                             {"width", "Width", ParameterType::Length, ComponentParameterMode::Input,
                              "0.9 m", .6, 3., .05, {}});
    driveComponent(doc, created.definition, 0,
                   {ComponentDriverKind::Stretch, member, "width", ComponentAxis::X, .45, 1, {}, {}});
    const Id sibling =
        placeComponent(doc, created.definition, Transform::translation({20, 0, 0})).instance;

    const auto rejectedBodies = doc.bodies();
    const auto rejectedRevision = doc.revision();
    const auto rejectedHosted = doc.hostedRecords();
    const Id side = faceTowards(doc.bodies().at(host)->surface, {0, -1, 0});
    rejects<OpeningError>(
        [&] { attachComponent(doc, door, host, side, {{doorStation, -.1, doorHeight / 2}, {1, 0, 0}}); },
        "OPENING_PROFILE", [](const auto &error) { return error.code(); });
    check(doc.bodies() == rejectedBodies && doc.revision() == rejectedRevision &&
              doc.hostedRecords() == rejectedHosted,
          "Native cutting attachment refuses floor contact without publishing");

    const auto notch = floorNotch(project(plan, host), doc, door, plan.height, {1.5, 2.5, .8, 2});
    const auto doorBody = doc.bodies().at(door);
    auto placedDoor = std::make_shared<Body>(*doorBody);
    placedDoor->transform = notch.body.transform * notch.door.local;
    Edit install{"Project test-only door notch", {{host, doc.bodies().at(host),
                                                 std::make_shared<Body>(notch.body)},
                                                {door, doorBody, placedDoor}}};
    install.changes.front().faceDescendants[notch.floor] = {notch.floor, notch.farFloor};
    const auto installed = doc.apply(std::move(install), doc.revision());
    check(installed.at(host).faces.descendants.at(notch.floor) ==
              std::vector<Id>{notch.floor, notch.farFloor}, "Floor lineage covers both split pieces");
    const Id window = attachWindow(doc, host);
    const auto &windowOpening = doc.hostedComponents().hosts.at(host)->openings.at(window);
    const Id windowReveal = windowOpening.jambs.begin()->second;
    const auto key = sourceEdge(notch.door.corners[0].key, notch.door.corners[1].key);
    const Id doorReveal = notch.reveals.at(key);
    const Id doorRim = edgeBetween(*doc.bodies().at(host), notch.corners.at(key[0])[0],
                                   notch.corners.at(key[1])[0]);
    const Id jambVertex = notch.corners.at(key[0])[0];
    AnnotationRecord label;
    label.kind = AnnotationKind::Label;
    label.name = label.text = "Door jamb";
    label.anchors = {vertexAnchor(doc, host, jambVertex)};
    const Id marker = createAnnotation(doc, std::move(label));
    const auto checkMarker = [&] {
        const auto &anchor = doc.annotations().at(marker)->anchors.at(0);
        const auto current = vertexAnchor(doc, host, jambVertex);
        check(anchor.entity == current.entity, "Jamb label retains its vertex");
        at(anchor.fallback, current.fallback, "Jamb label tracks the final wall transform");
    };
    checkMarker();
    const auto wallPaint = createMaterial(doc, "Mixed wall paint", {.2f, .3f, .4f});
    const auto jambPaint = createMaterial(doc, "Mixed jamb paint", {.7f, .2f, .1f});
    assignMaterial(doc, host, {}, wallPaint);
    assignMaterial(doc, host, doorReveal, jambPaint);
    assignMaterial(doc, host, windowReveal, jambPaint);
    setEdgeAppearance(doc, {{host, SelectionKind::Edge, doorRim}}, host, true, {}, {});
    setEntityProperties(doc, host, {{"finish", std::string("Painted plaster")}});
    setEntityProperties(doc, door, {{"mark", std::string("D-01")}});
    const auto before = doc.bodies();
    const auto records = doc.hostedRecords();
    const auto instances = doc.instances();
    const auto definitions = doc.definitions();
    const std::array floors{doc.nextId(), doc.nextDefinitionId(), doc.nextComponentDriverId()};
    const auto history = doc.history();
    const auto revision = doc.revision();
    const auto oldWindowPosition = doc.worldTransform(window).point({});
    const auto oldDoorPose = doc.worldTransform(door) * notch.door.local.inverse();
    const auto moved = detach(slideDivider(original, plan, host, 1), host, true, {5, .35, 0});
    auto edit = mixedDraft(doc, original, moved, host, door, window, 1.2);
    const auto duplicate = mixedDraft(doc, original, moved, host, door, window, 1.2);
    check(edit.changes.size() == duplicate.changes.size() &&
              *edit.hosted->after == *duplicate.hosted->after &&
              *edit.instances.front().after == *duplicate.instances.front().after,
          "Repeated drafts generate equal hosted records and overrides");
    for (size_t i = 0; i < edit.changes.size(); ++i)
        check(*edit.changes[i].after == *duplicate.changes[i].after,
              "Repeated drafts generate equal native geometry, poses and metadata");

    const auto report = doc.apply(std::move(edit), revision).at(host);
    const auto after = doc.bodies();
    const auto afterInstances = doc.instances();
    const auto afterRecords = doc.hostedRecords();
    const auto &wall = *after.at(host);
    const auto &newHost = *afterRecords->hosts.at(host);
    const auto &newWindow = newHost.openings.at(window);
    checkMarker();
    const auto resized = doorFrame(doc, door, -.1);
    const Id sceneMember = afterInstances.at(door)->members.at(member);
    const auto clear = [&](const Body &body, size_t side) {
        const Id a = notch.corners.at(notch.door.corners[0].key)[side];
        const Id b = notch.corners.at(notch.door.corners[3].key)[side];
        return length(body.surface.vertices.at(a) - body.surface.vertices.at(b));
    };
    for (size_t side = 0; side < 2; ++side) {
        near(clear(*before.at(host), side), .9, "Old clear jamb width on each finish");
        near(clear(wall, side), 1.2, "Resized clear jamb width on each finish");
    }
    near(resized.bounds.high - resized.bounds.low, 1.2, "R093 profile resolves to clear width");
    const auto siblingDoor = doorFrame(doc, sibling, -.1);
    near(siblingDoor.bounds.high - siblingDoor.bounds.low, .9, "Sibling stays at the default width");
    near(volume(before.at(host)->surface), 2.862, "Original mixed cut volume");
    near(volume(newHost.uncut), 2.826, "Shortened and resized notch volume before the window cut");
    near(volume(wall.surface), 2.586, "Final mixed cut volume");
    const auto shells = analyzeSolidShells(wall.surface, wall.topology);
    check(shells.report.status == "validated_shells" && shells.shells.size() == 1,
          "Mixed wall has one closed native shell");
    const Vec3 delta{1, .35, 0};
    at(doc.worldTransform(window).point({}) - oldWindowPosition, delta, "Hosted window moves with wall");
    at((doc.worldTransform(door) * resized.local.inverse()).point({}) - oldDoorPose.point({}),
       delta, "Door station frame moves with wall");
    for (const auto &corner : resized.corners) {
        const Id id = notch.corners.at(corner.key)[0];
        at(wall.surface.vertices.at(id), corner.point, "Resized door outline follows the notch rim");
        at(doc.worldTransform(sceneMember).point(after.at(sceneMember)->surface.vertices.at(corner.key)),
           doc.worldTransform(host).point(wall.surface.vertices.at(id)),
           "Materialized door variant aligns with the entry rim");
        check(report.vertices.descendants.at(id) == std::vector<Id>{id},
              "Door source corner retains native lineage");
    }
    check(newWindow == windowOpening && wall.surface.faces == before.at(host)->surface.faces &&
              wall.topology == before.at(host)->topology &&
              wall.surface.nextId == before.at(host)->surface.nextId &&
              report.edges.descendants.at(doorRim) == std::vector<Id>{doorRim} &&
              report.faces.descendants.at(doorReveal) == std::vector<Id>{doorReveal} &&
              report.faces.descendants.at(windowReveal) == std::vector<Id>{windowReveal},
          "Floor, door and window topology retain native IDs and selected lineage");
    check(wall.materials == MaterialSides{wallPaint, wallPaint} &&
              wall.faceMaterials.at(doorReveal) == MaterialSides{jambPaint, jambPaint} &&
              wall.faceMaterials.at(windowReveal) == MaterialSides{jambPaint, jambPaint} &&
              edgeAppearance(wall, doorRim).hidden && wall.properties == before.at(host)->properties &&
              after.at(door)->properties == before.at(door)->properties,
          "Rebuild preserves wall, reveal, rim and door metadata");
    check(afterInstances.at(door)->members == instances.at(door)->members &&
              afterInstances.at(door)->overrides.at("width") == doorWidth(1.2) &&
              afterInstances.at(window) == instances.at(window) &&
              afterInstances.at(sibling) == instances.at(sibling) && doc.definitions() == definitions &&
              afterRecords->attachments.contains(window) && !afterRecords->attachments.contains(door),
          "Width is instance-scoped and the native window stays bound");
    for (Id id : {1, 2, 3, 4})
        check(after.at(id) == before.at(id), "Mixed edit preserves perimeter records");
    const auto sameFloors = [&] {
        return floors == std::array{doc.nextId(), doc.nextDefinitionId(), doc.nextComponentDriverId()};
    };
    check(doc.revision() == revision + 1 && doc.history().total == history.total + 1 &&
              doc.history().position == history.position + 1 && sameFloors(),
          "Wall move, reshape, and door resize publish in a single native edit");

    doc.undo();
    check(doc.bodies() == before && doc.instances() == instances && doc.hostedRecords() == records,
          "One Undo restores both openings, poses, metadata and override");
    checkMarker();
    const auto undone = doc.history();
    const auto undoneRevision = doc.revision();
    const auto refuse = [&](const Graph &candidate, double width, const char *code) {
        rejects<Refusal>(
            [&] { doc.apply(mixedDraft(doc, original, candidate, host, door, window, width), doc.revision()); },
            code, [](const auto &error) { return error.what(); });
        const auto current = doc.history();
        check(doc.bodies() == before && doc.instances() == instances && doc.definitions() == definitions &&
                  doc.hostedRecords() == records && doc.revision() == undoneRevision && sameFloors() &&
                  current.total == undone.total && current.position == undone.position &&
                  current.bytes == undone.bytes && doc.canRedo(),
              "Refusal preserves bodies, records, allocators, revision and redo");
    };
    refuse(moved, 1.9, "DOOR_WINDOW_CLEARANCE"); // Low jamb touches the window at station 2.5.
    refuse(moved, 2, "DOOR_WINDOW_CLEARANCE");   // Low jamb overlaps the window by 0.05 m.
    auto shortAtTee = moved;
    shortAtTee.nodes.at(3) = Vec3{10, 4.4, 0};
    shortAtTee.nodes.at(4) = Vec3{0, 4.4, 0};
    refuse(shortAtTee, 1.2, "DOOR_JOIN_CLEARANCE"); // High jamb at 4.05 crosses T cap at 3.95.
    auto badAlignment = mixedDraft(doc, original, moved, host, door, window, 1.2);
    std::erase_if(badAlignment.changes, [&](const auto &change) { return change.id == window; });
    rejects<OpeningError>([&] { doc.apply(std::move(badAlignment), doc.revision()); },
                          "HOST_ALIGNMENT", [](const auto &error) { return error.code(); });
    check(doc.bodies() == before && doc.instances() == instances && doc.definitions() == definitions &&
              doc.hostedRecords() == records && doc.revision() == undoneRevision && sameFloors() &&
              doc.history().position == undone.position && doc.canRedo(),
          "Native rejection of the composed edit preserves the mixed divider and Redo");
    doc.redo();
    check(doc.bodies() == after && doc.instances() == afterInstances &&
              doc.hostedRecords() == afterRecords && sameFloors(),
          "One Redo restores both openings, poses, metadata and override");
    checkMarker();

    std::cout << "Mixed divider: 2.862 -> 2.586 m^3, one closed shell; clear door width "
                 "0.9 -> 1.2 m on both finishes; move 1 m and detach 0.35 m\n"
                 "One native edit and Undo/Redo retain floor, rim, reveal and instance IDs "
                 "and metadata; jamb contact, overlap and T-cap refusals preserve state\n"
                 "R059 native cutting attachment rejects the floor-touching door (OPENING_PROFILE); "
                 "fixture owns the notch and drives it from an R093 door proxy\n";
}

void invalidJoins() {
    size_t count = 0;
    const auto expect = [&](const Graph &g, const char *error) {
        rejects<Refusal>([&] { solve(g); }, error, [](const auto &e) { return e.what(); });
        ++count;
    };
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    auto graph = angledCorner();
    graph.nodes.at(3) = Vec3{3, .01, 0};
    expect(graph, "JOIN_ANGLE");
    graph.nodes.at(3) = Vec3{-3, 0, 0};
    expect(graph, "JOIN_ANGLE");
    graph.nodes.at(3) = Vec3{.03, .04, 0};
    expect(graph, "JOIN_COLLAPSE");
    graph.nodes.at(3) = Vec3{};
    expect(graph, "AXIS_LENGTH");
    graph.nodes.at(3) = Vec3{3, .86, 0};
    graph.walls.at(1).thickness = .2;
    graph.walls.at(1).justification = Justification::Left;
    graph.walls.at(2).justification = Justification::Right;
    expect(graph, "JOIN_REACH");

    graph = angledTee();
    graph.nodes.at(4) = Vec3{3.8, .516, 0};
    graph.walls.at(2).justification = Justification::Right;
    expect(graph, "JOIN_REACH");
    graph.nodes.at(4) = Vec3{3.8, .1, 0};
    expect(graph, "JOIN_ANGLE");

    graph = angledCorner();
    graph.nodes.at(3) = Vec3{nan, 1, 0};
    expect(graph, "NONFINITE_POINT");
    graph.nodes.at(3) = Vec3{1, 1, inf};
    expect(graph, "NONFINITE_POINT");
    graph.nodes.at(3) = Vec3{1, 1, .01};
    expect(graph, "WALL_LEVEL");
    graph.nodes.at(3) = Vec3{coordinateLimit + 1, 1, 0};
    expect(graph, "COORDINATE_LIMIT");
    graph = angledCorner();
    for (const double thickness : {0., -.1, nan, inf, coordinateLimit + 1}) {
        graph.walls.at(1).thickness = thickness;
        expect(graph, "WALL_THICKNESS");
    }
    graph = angledCorner();
    graph.height = 0;
    expect(graph, "WALL_LEVEL");
    graph.height = 3;
    graph.elevation = coordinateLimit;
    expect(graph, "WALL_LEVEL");
    graph.elevation = nan;
    expect(graph, "WALL_LEVEL");

    graph = angledCorner();
    graph.nodes.emplace(graph.nextNodeId++, Vec3{0, -3, 0});
    expect(graph, "ORPHAN_NODE");
    graph.walls.emplace(3, Wall{1, 4, .2});
    expect(graph, "JOIN_INCIDENCE");
    graph.walls.emplace(4, Wall{1, 5, .2});
    expect(graph, "NODE_REFERENCE");
    graph.nodes.emplace(graph.nextNodeId++, Vec3{-4, 0, 0});
    expect(graph, "JOIN_INCIDENCE");
    graph = angledCorner();
    graph.walls.at(2).end = 1;
    expect(graph, "AXIS_LENGTH");
    graph = angledCorner();
    graph.walls.at(2).end = 2;
    graph.nodes.erase(3);
    expect(graph, "JOIN_ANGLE");

    graph = angledTee();
    graph.nodes.at(3) = Tee{8, 2};
    expect(graph, "TEE_CARRIER");
    graph.nodes.at(3) = Tee{2, 2};
    expect(graph, "SELF_STEM");
    graph.nodes.at(4) = Tee{1, 3};
    graph.nodes.at(3) = Tee{1, 2};
    expect(graph, "DUPLICATE_STEM");
    graph = angledTee();
    graph.nodes.at(1) = Tee{2, 1};
    expect(graph, "TEE_CYCLE");
    graph = angledTee();
    graph.nodes.emplace(graph.nextNodeId++, Vec3{2, -3, 0});
    graph.walls.emplace(3, Wall{3, 5, .2});
    expect(graph, "TEE_INCIDENCE");
    graph.nodes.emplace(graph.nextNodeId++, Tee{1, 2});
    graph.walls.at(3).start = 6;
    expect(graph, "DUPLICATE_STEM");

    graph = twoRooms();
    for (const double station : {0., -1., 10., 11., nan, inf}) {
        graph.nodes.at(5) = Tee{1, station};
        expect(graph, "TEE_STATION");
    }
    graph = twoRooms();
    graph.nodes.at(5) = Tee{1, .15};
    graph.nodes.at(6) = Tee{3, 9.85};
    expect(graph, "TEE_CLEARANCE");
    graph = twoRooms();
    expect(slideDivider(graph, solve(graph), 5, 7), "TEE_STATION");

    auto tapered = graph;
    tapered.nodes.at(3) = Vec3{5, 6, 0};
    tapered.nodes.at(6) = Tee{3, 1};
    const auto invalidSlide = slideDivider(tapered, solve(tapered), 5, 2);
    near(std::get<Tee>(invalidSlide.nodes.at(5)).station, 6, "Lower station stays in range");
    near(std::get<Tee>(invalidSlide.nodes.at(6)).station, -1, "Upper station leaves its carrier");
    expect(invalidSlide, "TEE_STATION");

    expect(detach(graph, 5, true, {4, 0, 0}), "WALL_INTERSECTION");
    expect(detach(graph, 5, true, {4, .1 + margin / 2, 0}), "WALL_INTERSECTION");
    graph.nodes.emplace(graph.nextNodeId++, Vec3{2, 3, 0});
    graph.nodes.emplace(graph.nextNodeId++, Vec3{8, 3, 0});
    graph.walls.emplace(6, Wall{7, 8, .2});
    expect(graph, "WALL_INTERSECTION");

    graph = angledTee();
    graph.nodes.emplace(graph.nextNodeId++, Tee{2, 2.9});
    graph.nodes.emplace(graph.nextNodeId++, Vec3{.54, 3.52, 0});
    graph.walls.emplace(3, Wall{5, 6, .2});
    (void)solve(graph);
    graph.nodes.at(3) = Tee{1, 2.5};
    expect(graph, "TEE_STATION");

    graph = angledCorner();
    for (size_t id = 3; id <= wallBudget + 1; ++id)
        graph.walls.emplace(id, graph.walls.at(1));
    expect(graph, "WALL_BUDGET");
    std::cout << count << " typed geometry refusals verified\n";
}
} // namespace
} // namespace spike

int main() {
    try {
        spike::corners();
        spike::cornerEdits();
        spike::openingsAndEdits();
        spike::hostedReshape();
        spike::mixedOpenings();
        spike::invalidJoins();
        std::cout << "R160 offline fixtures passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
