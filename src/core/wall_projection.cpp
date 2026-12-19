#include "core/wall_projection.hpp"
#include "geometry/solid.hpp"
#include <algorithm>
#include <limits>
#include <numbers>
#include <ranges>
#include <set>
#include <string_view>

namespace sketchy {
namespace {
constexpr double margin = 4 * tolerance;
const double minSine = std::sin(15 * std::numbers::pi / 180.);

using Axes = std::map<Id, WallAxis>;
using WallIncidence = std::map<Id, std::vector<Id>>;
using RoleIds = std::map<std::string, Id>;
using Descendants = std::map<Id, std::vector<Id>>;
using Endpoints = std::array<Id, 2>;

void require(bool valid, const char *code) {
    if (!valid)
        throw std::runtime_error(code);
}

Vec3 leftOf(Vec3 direction) { return {-direction.y, direction.x, 0}; }

Vec3 intersection(Vec3 a, Vec3 u, Vec3 b, Vec3 v) {
    const double sine = cross(u, v).z;
    require(std::abs(sine) >= minSine, "JOIN_ANGLE");
    return a + u * (cross(b - a, v).z / sine);
}

double offset(const WallAxis &axis, bool left) { return left ? axis.left : axis.right; }

const WallAxis &resolveAxis(const WallGraph &graph, Id id, Axes &axes, std::set<Id> &active) {
    if (const auto found = axes.find(id); found != axes.end())
        return found->second;
    require(active.insert(id).second, "TEE_CYCLE");
    const auto &wall = graph.walls.at(id);
    const auto resolve = [&](Id nodeId) {
        const auto &node = graph.nodes.at(nodeId);
        if (const auto *point = std::get_if<WallPointNode>(&node))
            return Vec3{point->x, point->y, graph.elevation};
        const auto &tee = std::get<WallTeeNode>(node);
        const auto &carrier = resolveAxis(graph, tee.carrier, axes, active);
        require(tee.station > margin && tee.station < carrier.length - margin, "TEE_STATION");
        return carrier.start + carrier.dir * tee.station;
    };
    const auto start = resolve(wall.start);
    const auto end = resolve(wall.end);
    const auto span = length(end - start);
    require(span > margin, "AXIS_LENGTH");
    const auto justification = wall.justification;
    const double right = justification == WallJustification::Center ? -wall.thickness / 2
                       : justification == WallJustification::Right  ? -wall.thickness
                                                                    : 0;
    const double left = justification == WallJustification::Center ? wall.thickness / 2
                      : justification == WallJustification::Left   ? wall.thickness
                                                                   : 0;
    active.erase(id);
    return axes.emplace(id, WallAxis{start, end, (end - start) * (1 / span), span, right, left})
        .first->second;
}

WallQuad footprint(const WallGraph &graph, Id id, const Axes &axes, const WallIncidence &incident) {
    const auto &wall = graph.walls.at(id);
    const auto &axis = axes.at(id);
    const auto endCorner = [&](bool start, bool left) {
        const Id nodeId = start ? wall.start : wall.end;
        const auto point = start ? axis.start : axis.end;
        const auto outgoing = axis.dir * (start ? 1 : -1);
        const auto ownLine = point + leftOf(axis.dir) * offset(axis, left);
        const auto &atNode = incident.at(nodeId);
        if (const auto *tee = std::get_if<WallTeeNode>(&graph.nodes.at(nodeId))) {
            const auto &carrier = graph.walls.at(tee->carrier);
            const auto &carrierAxis = axes.at(tee->carrier);
            const auto normal = leftOf(carrierAxis.dir);
            const auto nearSide = offset(carrierAxis, dot(outgoing, normal) > 0);
            const auto corner = intersection(ownLine, axis.dir, point + normal * nearSide,
                                             carrierAxis.dir);
            require(length(corner - point) <= 4 * std::max(wall.thickness, carrier.thickness),
                    "JOIN_REACH");
            return corner;
        }
        if (atNode.size() == 1)
            return ownLine;
        const auto otherId = atNode[atNode.front() == id ? 1 : 0];
        const auto &other = graph.walls.at(otherId);
        const auto &otherAxis = axes.at(otherId);
        const bool otherStarts = other.start == nodeId;
        const bool ownOutgoingLeft = left == start;
        const bool otherLeft = !ownOutgoingLeft == otherStarts;
        const auto otherLine = point + leftOf(otherAxis.dir) * offset(otherAxis, otherLeft);
        const auto corner = intersection(ownLine, axis.dir, otherLine, otherAxis.dir);
        require(length(corner - point) <= 4 * std::max(wall.thickness, other.thickness),
                "JOIN_REACH");
        return corner;
    };

    WallQuad result{endCorner(true, false), endCorner(false, false), endCorner(false, true),
                    endCorner(true, true)};
    for (const auto point : result) {
        checkPoint(point);
        checkPoint({dot(point - axis.start, axis.dir), dot(point - axis.start, leftOf(axis.dir)),
                    graph.height});
    }
    require(dot(result[1] - result[0], axis.dir) > margin &&
                dot(result[2] - result[3], axis.dir) > margin, "JOIN_COLLAPSE");
    for (size_t i = 0; i < result.size(); ++i) {
        const auto edge = result[(i + 1) % 4] - result[i];
        const auto next = result[(i + 2) % 4] - result[(i + 1) % 4];
        const double span = length(edge);
        require(span > margin && cross(edge, next).z / span > margin, "JOIN_COLLAPSE");
    }
    return result;
}

// On any separating axis, a negative overlap is a gap.
double leastOverlap(const WallQuad &a, const WallQuad &b) {
    double result = std::numeric_limits<double>::infinity();
    for (const auto *quad : {&a, &b}) {
        for (size_t i = 0; i < quad->size(); ++i) {
            const auto normal = normalized(leftOf((*quad)[(i + 1) % 4] - (*quad)[i]));
            const auto project = [&](Vec3 point) { return dot(point - a[0], normal); };
            const auto first = std::ranges::minmax(a | std::views::transform(project));
            const auto second = std::ranges::minmax(b | std::views::transform(project));
            result = std::min(result, std::min(first.max, second.max) -
                                         std::max(first.min, second.min));
        }
    }
    return result;
}

Id carrierOf(const WallNode &node) {
    const auto *tee = std::get_if<WallTeeNode>(&node);
    return tee ? tee->carrier : 0;
}

bool joined(const WallGraph &graph, Id first, Id second) {
    const auto &a = graph.walls.at(first);
    const auto &b = graph.walls.at(second);
    return a.start == b.start || a.start == b.end || a.end == b.start || a.end == b.end ||
           carrierOf(graph.nodes.at(a.start)) == second ||
           carrierOf(graph.nodes.at(a.end)) == second ||
           carrierOf(graph.nodes.at(b.start)) == first ||
           carrierOf(graph.nodes.at(b.end)) == first;
}

struct Cut {
    Id placement{};
    WallOpeningKind kind{};
    double low{}, high{}, bottom{}, top{};
};

Cut cutBounds(Id placement, const WallOpening &opening) {
    return {placement, opening.kind, opening.station - opening.width / 2,
            opening.station + opening.width / 2, opening.sill, opening.sill + opening.height};
}

bool separated(double low, double high, double otherLow, double otherHigh) {
    return otherLow - high > margin || low - otherHigh > margin;
}

void checkOpenings(const WallGraph &graph, const WallPlan &plan) {
    std::set<Id> linked;
    for (const auto &[key, rule] : graph.rules) {
        linked.insert(key);
        if (const auto *spacing = std::get_if<WallEqualSpacing>(&rule))
            linked.insert(spacing->members.begin(), spacing->members.end());
        else if (const Id driver = std::get<WallFixedOffset>(rule).driver)
            linked.insert(driver);
    }
    std::map<Id, std::vector<Cut>> cuts;
    for (const auto &[placement, opening] : graph.openings) {
        require(placement && placement < std::numeric_limits<Id>::max() &&
                    !graph.walls.contains(placement) && graph.walls.contains(opening.wall),
                "OPENING_REFERENCE");
        require(opening.side == WallSide::Left || opening.side == WallSide::Right, "OPENING_SIDE");
        require(opening.kind == WallOpeningKind::Door || opening.kind == WallOpeningKind::Window,
                "OPENING_KIND");
        require(std::isfinite(opening.station) && std::isfinite(opening.sill) &&
                    std::isfinite(opening.width) && std::isfinite(opening.height) &&
                    opening.width > margin && opening.height > margin, "OPENING_SIZE");
        const auto cut = cutBounds(placement, opening);
        require((cut.kind == WallOpeningKind::Door ? cut.bottom == 0 : cut.bottom > margin) &&
                    cut.top < plan.height - margin, "OPENING_HEIGHT");

        const auto &axis = plan.axes.at(opening.wall);
        const auto &quad = plan.quads.at(opening.wall);
        const auto station = [&](size_t corner) {
            return dot(quad[corner] - axis.start, axis.dir);
        };
        const auto low = std::max(station(0), station(3));
        const auto high = std::min(station(1), station(2));
        require(cut.low > low + margin && cut.high < high - margin,
                linked.contains(placement) ? "WALL_RULE_CLEARANCE: Opening too close to a wall end"
                                           : "OPENING_END_CLEARANCE");
        if (const auto spans = plan.incomingTees.find(opening.wall);
            spans != plan.incomingTees.end()) {
            for (const auto &span : spans->second)
                require(separated(cut.low, cut.high, span.low, span.high),
                        linked.contains(placement) ? "WALL_RULE_CLEARANCE: Opening intersects a wall tee"
                                                   : "OPENING_TEE_CLEARANCE");
        }

        auto &wallCuts = cuts[opening.wall];
        for (const auto &other : wallCuts)
            require(separated(cut.low, cut.high, other.low, other.high) ||
                        separated(cut.bottom, cut.top, other.bottom, other.top),
                    linked.contains(placement) || linked.contains(other.placement)
                        ? "WALL_RULE_CLEARANCE: Openings overlap or have insufficient clearance"
                        : "OPENING_OVERLAP");
        wallCuts.push_back(cut);
    }
}
} // namespace

WallPlan solveWallGraph(const WallGraph &graph) {
    require(!graph.walls.empty() && graph.walls.size() <= maxWallGraphWalls, "WALL_BUDGET");
    require(graph.nodes.size() <= maxWallGraphNodes, "NODE_BUDGET");
    require(graph.openings.size() <= maxWallGraphOpenings, "OPENING_BUDGET");
    require(std::isfinite(graph.elevation) && std::isfinite(graph.height) &&
                graph.height > margin && std::abs(graph.elevation) <= coordinateLimit &&
                graph.height <= coordinateLimit &&
                graph.elevation + graph.height <= coordinateLimit, "WALL_LEVEL");
    require(!graph.nodes.empty() && graph.nodes.begin()->first != 0 &&
                graph.nodes.rbegin()->first < graph.nextNodeId, "NODE_ID");

    WallIncidence incident;
    for (const auto &[id, wall] : graph.walls) {
        require(id && id < std::numeric_limits<Id>::max(), "WALL_ID");
        require(std::isfinite(wall.thickness) && wall.thickness > margin &&
                    wall.thickness <= coordinateLimit, "WALL_THICKNESS");
        require(wall.justification == WallJustification::Center ||
                    wall.justification == WallJustification::Left ||
                    wall.justification == WallJustification::Right, "WALL_JUSTIFICATION");
        require(wall.start != wall.end, "AXIS_LENGTH");
        for (const Id node : {wall.start, wall.end}) {
            require(graph.nodes.contains(node), "NODE_REFERENCE");
            incident[node].push_back(id);
        }
        const auto startCarrier = carrierOf(graph.nodes.at(wall.start));
        require(!startCarrier || startCarrier != carrierOf(graph.nodes.at(wall.end)),
                "DUPLICATE_STEM");
    }
    std::map<Id, std::vector<double>> stations;
    for (const auto &[id, node] : graph.nodes) {
        require(incident.contains(id), "ORPHAN_NODE");
        const auto &walls = incident.at(id);
        if (const auto *point = std::get_if<WallPointNode>(&node)) {
            require(walls.size() <= 2, "JOIN_INCIDENCE");
            checkPoint({point->x, point->y, graph.elevation});
            continue;
        }
        const auto &tee = std::get<WallTeeNode>(node);
        require(walls.size() == 1, "TEE_INCIDENCE");
        require(graph.walls.contains(tee.carrier), "TEE_CARRIER");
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

    WallPlan result;
    result.elevation = graph.elevation;
    result.height = graph.height;
    std::set<Id> active;
    for (const auto &[id, wall] : graph.walls)
        (void)resolveAxis(graph, id, result.axes, active);
    auto &quads = result.quads;
    for (const auto &[id, wall] : graph.walls)
        quads.emplace(id, footprint(graph, id, result.axes, incident));
    for (const auto &[nodeId, node] : graph.nodes) {
        const auto *tee = std::get_if<WallTeeNode>(&node);
        if (!tee)
            continue;
        const auto stemId = incident.at(nodeId).front();
        const auto &stem = graph.walls.at(stemId);
        const auto &carrier = quads.at(tee->carrier);
        const auto &carrierAxis = result.axes.at(tee->carrier);
        const bool starts = stem.start == nodeId;
        const auto outgoing = result.axes.at(stemId).dir * (starts ? 1 : -1);
        const bool onLeft = dot(outgoing, leftOf(carrierAxis.dir)) > 0;
        const auto carrierLow = carrier[onLeft ? 3 : 0];
        const auto carrierHigh = carrier[onLeft ? 2 : 1];
        std::array<double, 2> capStations;
        const auto &stemQuad = quads.at(stemId);
        const std::array cap{stemQuad[starts ? 0 : 1], stemQuad[starts ? 3 : 2]};
        for (size_t i = 0; i < cap.size(); ++i) {
            require(dot(cap[i] - carrierLow, carrierAxis.dir) > margin &&
                        dot(carrierHigh - cap[i], carrierAxis.dir) > margin, "TEE_CLEARANCE");
            capStations[i] = dot(cap[i] - carrierAxis.start, carrierAxis.dir);
        }
        const auto [low, high] = std::minmax(capStations[0], capStations[1]);
        result.incomingTees[tee->carrier].push_back(
            {stemId, onLeft ? WallSide::Left : WallSide::Right, low, high});
    }
    for (auto first = quads.begin(); first != quads.end(); ++first) {
        for (auto second = std::next(first); second != quads.end(); ++second) {
            const auto overlap = leastOverlap(first->second, second->second);
            if (joined(graph, first->first, second->first))
                require(std::abs(overlap) <= tolerance, "JOIN_CONTACT");
            else
                require(overlap < -margin, "WALL_INTERSECTION");
        }
    }
    checkOpenings(graph, result);
    return result;
}

namespace {
void validateRoles(const RoleIds &roles, const auto &entities, Id nextId) {
    require(nextId && roles.size() == entities.size() && roles.size() <= maxWallGraphRolesPerTable,
            "WALL_ROLE_TABLE");
    std::set<Id> used;
    for (const auto &[role, id] : roles)
        require(!role.empty() && role.size() <= 128 && id && id < nextId &&
                    entities.contains(id) && used.insert(id).second, "WALL_ROLE_ID");
}

Id useRole(const std::string &role, RoleIds &roles, const RoleIds &previous, Id &nextId) {
    if (const auto existing = previous.find(role); existing != previous.end()) {
        roles.emplace(role, existing->second);
        return existing->second;
    }
    require(nextId < std::numeric_limits<Id>::max(), "WALL_ENTITY_ID_EXHAUSTED");
    const auto fresh = nextId++;
    roles.emplace(role, fresh);
    return fresh;
}

Endpoints endpoints(Id first, Id second) {
    return {std::min(first, second), std::max(first, second)};
}

struct ShellBuilder {
    WallProjection &projection;
    const WallTopologyRoles &oldRoles;
    std::map<Id, std::string> vertexRoles;
    std::map<Endpoints, std::string> floorEdges;

    Id vertex(const std::string &role, Vec3 point) {
        auto &surface = projection.body.surface;
        const auto id = useRole(role, projection.roles.vertices, oldRoles.vertices, surface.nextId);
        checkPoint(point);
        require(surface.vertices.emplace(id, point).second, "WALL_VERTEX_ROLE");
        vertexRoles.emplace(id, role);
        return id;
    }

    void face(const std::string &role, std::vector<std::vector<Id>> loops) {
        auto &surface = projection.body.surface;
        const auto id = useRole(role, projection.roles.faces, oldRoles.faces, surface.nextId);
        require(surface.faces.emplace(id, Face{id, std::move(loops)}).second, "WALL_FACE_ROLE");
    }

    void finishEdges() {
        auto &topology = projection.body.topology;
        // Traverse endpoint pairs once. Floor boundary spans have roles independent
        // of their end vertex, which can change when a door splits the floor.
        std::set<Endpoints> boundaries;
        for (const auto &[id, face] : projection.body.surface.faces)
            for (const auto &loop : face.loops)
                for (size_t i = 0; i < loop.size(); ++i)
                    boundaries.insert(endpoints(loop[i], loop[(i + 1) % loop.size()]));
        for (const auto &pair : boundaries) {
            const auto floor = floorEdges.find(pair);
            const auto &first = vertexRoles.at(pair[0]);
            const auto &second = vertexRoles.at(pair[1]);
            const auto role = floor != floorEdges.end() ? floor->second
                            : first < second            ? first + ":" + second
                                                        : second + ":" + first;
            const auto id = useRole(role, projection.roles.edges, oldRoles.edges, topology.nextId);
            require(topology.edges.emplace(id, EdgeRecord{pair[0], pair[1], false}).second,
                    "WALL_EDGE_ROLE");
        }
    }
};

std::string openingRole(const Cut &cut) {
    return (cut.kind == WallOpeningKind::Door ? "door/" : "window/") +
           std::to_string(cut.placement);
}

using Rim = std::array<Id, 4>;
struct CutRims {
    std::array<Rim, 2> sides;
    std::string role;
};

CutRims addCut(ShellBuilder &shell, const WallAxis &axis, const Cut &cut) {
    const auto role = openingRole(cut);
    const auto rim = [&](double y, std::string_view side) -> Rim {
        const auto prefix = role + "/" + std::string(side);
        return {shell.vertex(prefix + "/low-bottom", {cut.low, y, cut.bottom}),
                shell.vertex(prefix + "/low-top", {cut.low, y, cut.top}),
                shell.vertex(prefix + "/high-top", {cut.high, y, cut.top}),
                shell.vertex(prefix + "/high-bottom", {cut.high, y, cut.bottom})};
    };
    const auto right = rim(axis.right, "right");
    const auto left = rim(axis.left, "left");
    shell.face(role + "/low", {{right[0], left[0], left[1], right[1]}});
    shell.face(role + "/head", {{right[1], left[1], left[2], right[2]}});
    shell.face(role + "/high", {{right[2], left[2], left[3], right[3]}});
    if (cut.kind == WallOpeningKind::Window)
        shell.face(role + "/sill", {{right[3], left[3], left[0], right[0]}});
    return {{right, left}, role};
}

std::string floorEdgeRole(const std::string &floor, bool left) {
    return floor + (left ? "/left" : "/right");
}

void addFloor(ShellBuilder &shell, const std::string &role, std::array<Id, 2> start,
              std::array<Id, 2> end) {
    shell.face(role, {{start[0], start[1], end[1], end[0]}});
    for (size_t side = 0; side < start.size(); ++side)
        shell.floorEdges.emplace(endpoints(start[side], end[side]), floorEdgeRole(role, side != 0));
}

// The first floor piece starts at the wall cap. Each other piece starts just
// past a door and keeps that door's role even if the following door changes.
std::vector<std::string> addShell(ShellBuilder &shell, const WallAxis &axis, const WallQuad &quad,
                                  double height, const std::vector<Cut> &cuts) {
    constexpr std::array names{"start/right", "end/right", "end/left", "start/left"};
    Rim bottom, top;
    for (size_t i = 0; i < quad.size(); ++i) {
        const auto station = dot(quad[i] - axis.start, axis.dir);
        const double y = offset(axis, i >= 2);
        bottom[i] = shell.vertex(std::string(names[i]) + "/bottom", {station, y, 0});
        top[i] = shell.vertex(std::string(names[i]) + "/top", {station, y, height});
    }
    shell.face("start", {{bottom[0], top[0], top[3], bottom[3]}});
    shell.face("end", {{bottom[1], bottom[2], top[2], top[1]}});
    shell.face("top", {{top[0], top[1], top[2], top[3]}});

    std::vector<std::vector<Id>> right{{bottom[0]}}, left{{bottom[3]}};
    std::vector<std::string> floorRoles{"floor"};
    std::array floorStart{bottom[0], bottom[3]};
    for (const auto &cut : cuts) {
        const auto rims = addCut(shell, axis, cut);
        const auto &[r, l] = rims.sides;
        if (cut.kind == WallOpeningKind::Window) {
            right.emplace_back(r.begin(), r.end());
            left.emplace_back(l.begin(), l.end());
            continue;
        }
        right.front().insert(right.front().end(), r.begin(), r.end());
        left.front().insert(left.front().end(), l.begin(), l.end());
        addFloor(shell, floorRoles.back(), floorStart, {r[0], l[0]});
        floorRoles.push_back("floor/" + rims.role);
        floorStart = {r[3], l[3]};
    }
    addFloor(shell, floorRoles.back(), floorStart, {bottom[1], bottom[2]});
    right.front().insert(right.front().end(), {bottom[1], top[1], top[0]});
    left.front().insert(left.front().end(), {bottom[2], top[2], top[3]});
    for (auto &loop : left)
        std::ranges::reverse(loop);
    shell.face("right", std::move(right));
    shell.face("left", std::move(left));
    return floorRoles;
}

void retainRoles(const RoleIds &before, const RoleIds &after, Descendants &lineage) {
    for (const auto &[role, source] : before) {
        auto &targets = lineage[source];
        if (const auto survivor = after.find(role); survivor != after.end())
            targets.push_back(survivor->second);
    }
}

template <class Appearance>
void duplicateAppearance(const std::map<Id, Appearance> &before, std::map<Id, Appearance> &after,
                         Id source, Id target) {
    if (const auto style = before.find(source); style != before.end())
        after.emplace(target, style->second);
}

void splitFloorAppearance(WallProjection &projection, const Body &previous,
                          const WallTopologyRoles &old, const std::string &sourceRole,
                          const std::string &targetRole) {
    const auto source = old.faces.at(sourceRole);
    const auto target = projection.roles.faces.at(targetRole);
    auto &body = projection.body;
    projection.faceDescendants.at(source).push_back(target);
    duplicateAppearance(previous.faceColors, body.faceColors, source, target);
    duplicateAppearance(previous.faceMaterials, body.faceMaterials, source, target);
    duplicateAppearance(previous.faceTextureMappings, body.faceTextureMappings, source, target);
    for (bool left : {false, true}) {
        const auto sourceEdge = old.edges.at(floorEdgeRole(sourceRole, left));
        const auto targetEdge = projection.roles.edges.at(floorEdgeRole(targetRole, left));
        projection.edgeDescendants.at(sourceEdge).push_back(targetEdge);
        duplicateAppearance(previous.edgeAppearances, body.edgeAppearances, sourceEdge, targetEdge);
    }
}

void mapFloorChanges(WallProjection &projection, const Body &previous, const WallTopologyRoles &old,
                     const std::vector<std::string> &floorRoles) {
    // When a door is inserted, copy appearance from the surviving floor piece
    // it splits. Its ID and appearance stay with the original piece.
    std::string last;
    for (const auto &role : floorRoles) {
        if (old.faces.contains(role))
            last = role;
        else if (!last.empty())
            splitFloorAppearance(projection, previous, old, last, role);
    }

    // A removed door's floor piece merges into the preceding survivor in the
    // old floor order. The surviving floor and edges retain their appearance.
    std::vector<std::pair<double, std::string>> oldOrder;
    for (const auto &[role, id] : old.faces) {
        if (role != "floor" && !role.starts_with("floor/door/"))
            continue;
        const auto &loop = previous.surface.faces.at(id).loops.at(0);
        const double station = previous.surface.vertices.at(loop.at(0)).x;
        oldOrder.emplace_back(station, role);
    }
    std::ranges::sort(oldOrder);
    last.clear();
    for (const auto &[station, role] : oldOrder) {
        if (projection.roles.faces.contains(role)) {
            last = role;
        } else if (!last.empty()) {
            projection.faceDescendants.at(old.faces.at(role))
                .push_back(projection.roles.faces.at(last));
            for (bool left : {false, true})
                projection.edgeDescendants.at(old.edges.at(floorEdgeRole(role, left)))
                    .push_back(projection.roles.edges.at(floorEdgeRole(last, left)));
        }
    }
}
} // namespace

WallProjection projectWall(const WallGraph &graph, const WallPlan &plan, Id wall,
                           const Body *previous, const WallTopologyRoles *previousRoles) {
    require((previous != nullptr) == (previousRoles != nullptr), "WALL_PREVIOUS_PROJECTION");
    const auto &axis = plan.axes.at(wall);
    const auto &quad = plan.quads.at(wall);
    const WallTopologyRoles empty;
    const auto &oldRoles = previousRoles ? *previousRoles : empty;
    WallProjection result;
    auto &body = result.body;
    if (previous) {
        require(previous->id == wall, "WALL_PREVIOUS_PROJECTION");
        validateRoles(oldRoles.vertices, previous->surface.vertices, previous->surface.nextId);
        validateRoles(oldRoles.edges, previous->topology.edges, previous->topology.nextId);
        validateRoles(oldRoles.faces, previous->surface.faces, previous->surface.nextId);
        // Floor splits and merges use both boundary edges of every old span.
        // Reject inconsistent role keys before any lineage lookup.
        for (const auto &[role, id] : oldRoles.faces)
            if (role == "floor" || role.starts_with("floor/door/"))
                for (bool left : {false, true})
                    require(oldRoles.edges.contains(floorEdgeRole(role, left)), "WALL_ROLE_TABLE");
        body = *previous;
        body.surface = Surface{{}, {}, {}, previous->surface.nextId};
        body.topology = Topology{{}, previous->topology.nextId};
    } else {
        body.id = wall;
        body.name = "Wall " + std::to_string(wall);
    }
    // Columns are the solved orthonormal wall frame, with its origin at the
    // directed axis start and the shared graph base elevation.
    body.transform.m = {axis.dir.x, axis.dir.y, 0, 0, -axis.dir.y, axis.dir.x, 0, 0,
                        0, 0, 1, 0, axis.start.x, axis.start.y, axis.start.z, 1};
    body.transform.validate();

    std::vector<Cut> cuts;
    for (const auto &[placement, opening] : graph.openings)
        if (opening.wall == wall)
            cuts.push_back(cutBounds(placement, opening));
    std::ranges::sort(cuts, [](const Cut &a, const Cut &b) {
        return std::pair{a.low, a.placement} < std::pair{b.low, b.placement};
    });
    ShellBuilder shell{result, oldRoles, {}, {}};
    const auto floors = addShell(shell, axis, quad, plan.height, cuts);
    shell.finishEdges();
    body.surface.validate();
    const auto solid = analyzeSolidShells(body.surface, body.topology);
    if (!solid.report.volume)
        throw std::runtime_error("WALL_SOLID: " + solid.report.status);
    require(solid.shells.size() == 1 && solid.shells.front().signedVolume > 0, "WALL_SHELL");

    if (previous) {
        retainRoles(oldRoles.vertices, result.roles.vertices, result.vertexDescendants);
        retainRoles(oldRoles.edges, result.roles.edges, result.edgeDescendants);
        retainRoles(oldRoles.faces, result.roles.faces, result.faceDescendants);
        mapFloorChanges(result, *previous, oldRoles, floors);
        const auto retiredFace = [&](const auto &item) {
            return !body.surface.faces.contains(item.first);
        };
        std::erase_if(body.faceColors, retiredFace);
        std::erase_if(body.faceMaterials, retiredFace);
        std::erase_if(body.faceTextureMappings, retiredFace);
        std::erase_if(body.edgeAppearances,
                      [&](const auto &item) { return !body.topology.edges.contains(item.first); });
    }
    return result;
}
} // namespace sketchy
