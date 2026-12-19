#include "core/wall_rooms.hpp"
#include "core/model.hpp"
#include "core/wall_projection.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <ranges>
#include <set>
#include <stdexcept>
#include <tuple>

namespace sketchy {
namespace {
using Diagnostic = WallRoomDiagnosticKind;
constexpr double margin = 4 * tolerance;

// A tee's two contact corners use the stem-side keys for both walls.
// An L uses the corresponding side of the lower-ID wall for each corner.
struct CornerKey {
    Id node{}, wall{};
    WallSide side{};
    auto operator<=>(const CornerKey &) const = default;
};

struct End {
    CornerKey key;
    Vec3 xy;
};

struct Edge {
    End from, to;
    Id wall{};
    std::optional<WallSide> side; // Empty at a free cap.
};

using Incidence = std::map<Id, std::vector<Id>>;
using SpanKey = std::tuple<Id, WallSide, Id, Id>;

struct Loop {
    std::vector<Vec3> footprint;
    std::vector<WallRoomSpan> boundary;
    std::vector<Id> walls, nodes;
    double area{};
};

WallSide sideOf(bool left) { return left ? WallSide::Left : WallSide::Right; }

End wallEnd(const WallGraph &graph, const WallPlan &plan, const Incidence &incidence,
            Id wall, bool start, bool left) {
    const auto &record = graph.walls.at(wall);
    const auto node = start ? record.start : record.end;
    const auto &incident = incidence.at(node);
    CornerKey key{node, wall, sideOf(left)};
    if (incident.size() == 2 && incident.front() != wall) {
        const auto other = incident.front();
        const bool otherStarts = graph.walls.at(other).start == node;
        const bool outgoingLeft = left == start;
        key = {node, other, sideOf(!outgoingLeft == otherStarts)};
    }
    const auto corner = left ? (start ? 3 : 2) : (start ? 0 : 1);
    auto point = plan.quads.at(wall)[corner];
    point.z = 0;
    return {key, point};
}

bool addFinishedSide(const WallGraph &graph, const WallPlan &plan, const Incidence &incidence,
                     Id wall, bool left, std::vector<Edge> &edges, WallRoomPlan &result) {
    auto from = wallEnd(graph, plan, incidence, wall, true, left);
    const auto finish = wallEnd(graph, plan, incidence, wall, false, left);
    const auto side = sideOf(left);
    const auto &axis = plan.axes.at(wall);
    std::vector<std::pair<End, End>> contacts;
    if (const auto it = plan.incomingTees.find(wall); it != plan.incomingTees.end()) {
        for (const auto &tee : it->second) {
            if (tee.side != side)
                continue;
            const auto &stem = graph.walls.at(tee.stem);
            const auto *startTee = std::get_if<WallTeeNode>(&graph.nodes.at(stem.start));
            const bool starts = startTee && startTee->carrier == wall;
            auto low = wallEnd(graph, plan, incidence, tee.stem, starts, false);
            auto high = wallEnd(graph, plan, incidence, tee.stem, starts, true);
            if (dot(high.xy - low.xy, axis.dir) < 0)
                std::swap(low, high);
            contacts.emplace_back(low, high);
        }
    }
    std::ranges::sort(contacts, {}, [&](const auto &contact) {
        return dot(contact.first.xy - axis.start, axis.dir);
    });
    const auto append = [&](End first, End last) {
        if (!left)
            std::swap(first, last);
        edges.push_back({first, last, wall, side});
    };
    for (const auto &[low, high] : contacts) {
        if (dot(low.xy - from.xy, axis.dir) <= margin) {
            result.diagnostics.push_back({Diagnostic::AmbiguousBoundary,
                                          {wall, low.key.wall}, {from.key.node, low.key.node},
                                          "Insufficient clearance between finished-side contacts"});
            return false;
        }
        append(from, low);
        from = high;
    }
    append(from, finish);
    return true;
}

std::vector<Edge> finishedEdges(const WallGraph &graph, const WallPlan &plan,
                                WallRoomPlan &result) {
    Incidence incidence;
    for (const auto &[id, wall] : graph.walls) {
        incidence[wall.start].push_back(id);
        incidence[wall.end].push_back(id);
    }
    std::vector<Edge> edges;
    // Two sides, up to two free caps per wall, and one extra span per tee.
    edges.reserve(4 * graph.walls.size() + graph.nodes.size());
    for (const auto &[wall, record] : graph.walls) {
        for (const auto node : {record.start, record.end}) {
            if (incidence.at(node).size() != 1 ||
                !std::holds_alternative<WallPointNode>(graph.nodes.at(node)))
                continue;
            const bool start = node == record.start;
            const auto from = wallEnd(graph, plan, incidence, wall, start, !start);
            const auto to = wallEnd(graph, plan, incidence, wall, start, start);
            edges.push_back({from, to, wall, std::nullopt});
            result.diagnostics.push_back({Diagnostic::OpenBoundary, {wall}, {node},
                                          "Wall ends at a free cap"});
        }
        if (!addFinishedSide(graph, plan, incidence, wall, true, edges, result) ||
            !addFinishedSide(graph, plan, incidence, wall, false, edges, result))
            return {};
    }
    return edges;
}

double signedArea(const std::vector<Vec3> &points) {
    const auto origin = points.front();
    double twiceArea = 0;
    for (size_t i = 1; i + 1 < points.size(); ++i)
        twiceArea += cross(points[i] - origin, points[i + 1] - origin).z;
    return twiceArea / 2;
}

void sortUnique(auto &values) {
    std::ranges::sort(values);
    values.erase(std::ranges::unique(values).begin(), values.end());
}

std::vector<Loop> traceLoops(const std::vector<Edge> &edges, WallRoomPlan &result) {
    std::map<CornerKey, size_t> outgoing, incoming;
    for (size_t i = 0; i < edges.size(); ++i) {
        const auto &edge = edges[i];
        if (!outgoing.emplace(edge.from.key, i).second || !incoming.emplace(edge.to.key, i).second) {
            result.diagnostics.push_back({Diagnostic::AmbiguousBoundary, {edge.wall},
                                          {edge.from.key.node, edge.to.key.node},
                                          "Multiple finished-face spans meet at a corner"});
            return {};
        }
    }
    std::vector<size_t> next;
    next.reserve(edges.size());
    for (const auto &edge : edges) {
        const auto after = outgoing.find(edge.to.key);
        if (after == outgoing.end() || length(edge.to.xy - edges[after->second].from.xy) > tolerance) {
            result.diagnostics.push_back({Diagnostic::AmbiguousBoundary, {edge.wall},
                                          {edge.to.key.node},
                                          "Finished-face spans do not meet at their declared contact"});
            return {};
        }
        next.push_back(after->second);
    }

    std::vector<Loop> loops;
    std::vector<bool> visited(edges.size());
    for (size_t start = 0; start < edges.size(); ++start) {
        if (visited[start])
            continue;
        auto &loop = loops.emplace_back();
        for (size_t i = start; !visited[i]; i = next[i]) {
            visited[i] = true;
            const auto &edge = edges[i];
            loop.footprint.push_back(edge.from.xy);
            loop.walls.push_back(edge.wall);
            loop.nodes.push_back(edge.from.key.node);
            if (edge.side)
                loop.boundary.push_back({edge.wall, *edge.side, edge.from.key.node,
                                         edge.to.key.node, edge.from.xy, edge.to.xy});
        }
        loop.area = signedArea(loop.footprint);
        sortUnique(loop.walls);
        sortUnique(loop.nodes);
    }
    return loops;
}

bool contains(const std::vector<Vec3> &polygon, Vec3 point) {
    // Boundary contact alone is not interior overlap.
    bool inside = false;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const auto a = polygon[i];
        const auto b = polygon[(i + 1) % polygon.size()];
        const auto direction = normalized(b - a);
        const auto station = dot(point - a, direction);
        if (station >= -tolerance && station <= length(b - a) + tolerance &&
            std::abs(cross(direction, point - a).z) <= tolerance)
            return false;
        if ((a.y > point.y) != (b.y > point.y) &&
            point.x - a.x < (point.y - a.y) * (b.x - a.x) / (b.y - a.y))
            inside = !inside;
    }
    return inside;
}

std::string identify(const WallGraph &graph, Loop &loop) {
    const auto key = [&](const WallRoomSpan &span) -> SpanKey {
        const auto &wall = graph.walls.at(span.wall);
        // Express side against a canonical axis direction so a remapped wall
        // reversal preserves the identity of the same physical face.
        const bool left = (span.side == WallSide::Left) == (wall.start < wall.end);
        return {span.wall, sideOf(left), span.fromNode, span.toNode};
    };
    // A wall side contributes a given ordered pair of incidence nodes at
    // most once. Its minimum key therefore fixes the rotation of the cycle.
    const auto first = std::ranges::min_element(loop.boundary, {}, key);
    const auto offset = static_cast<size_t>(first - loop.boundary.begin());
    const auto footprintStart = std::ranges::find(loop.footprint, first->from);
    std::ranges::rotate(loop.footprint, footprintStart);
    std::ranges::rotate(loop.boundary, loop.boundary.begin() + offset);

    std::string id = "room";
    for (const auto &span : loop.boundary) {
        const auto [wall, side, from, to] = key(span);
        id += "/" + std::to_string(wall) + (side == WallSide::Left ? "L:" : "R:") +
              std::to_string(from) + ":" + std::to_string(to);
    }
    return id;
}

bool coincidentRun(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
    const auto direction = normalized(b - a);
    return dot(direction, d - c) > margin &&
           std::abs(cross(direction, c - a).z) <= tolerance &&
           std::abs(cross(direction, d - a).z) <= tolerance &&
           std::min(length(b - a), dot(d - a, direction)) -
               std::max(0., dot(c - a, direction)) > margin;
}

bool sharedSpan(const WallRoomSpan &a, const WallRoomSpan &b) {
    if (a.wall != b.wall)
        return false;
    // Geometric overlap alone can cross a moved divider. Use it only in
    // overlappingInterior for rooms that have no matching incidence.
    return a.side == b.side && (a.fromNode == b.fromNode || a.toNode == b.toNode);
}

bool sharedBoundary(const WallRoom &a, const WallRoom &b) {
    return std::ranges::any_of(a.boundary, [&](const auto &first) {
        return std::ranges::any_of(b.boundary, [&](const auto &second) {
            return sharedSpan(first, second);
        });
    });
}

bool straddles(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
    const auto direction = normalized(b - a);
    const auto first = cross(direction, c - a).z;
    const auto second = cross(direction, d - a).z;
    return (first > tolerance && second < -tolerance) ||
           (first < -tolerance && second > tolerance);
}

bool overlappingInterior(const WallRoom &a, const WallRoom &b) {
    const auto &first = a.footprint;
    const auto &second = b.footprint;
    const auto enters = [](const auto &polygon, const auto &other) {
        // All vertices of an inscribed polygon can lie on the old boundary.
        for (size_t i = 0; i < polygon.size(); ++i) {
            const auto p = polygon[i], q = polygon[(i + 1) % polygon.size()];
            if (contains(other, p) || contains(other, (p + q) * .5))
                return true;
        }
        return false;
    };
    if (enters(first, second) || enters(second, first))
        return true;
    for (size_t i = 0; i < first.size(); ++i) {
        const auto p = first[i];
        const auto q = first[(i + 1) % first.size()];
        for (size_t j = 0; j < second.size(); ++j) {
            const auto r = second[j];
            const auto s = second[(j + 1) % second.size()];
            if ((straddles(p, q, r, s) && straddles(r, s, p, q)) ||
                coincidentRun(p, q, r, s))
                return true;
        }
    }
    return false;
}
} // namespace

WallRoomPlan deriveWallRooms(const WallGraph &graph) {
    WallRoomPlan result;
    if (graph.walls.empty() && graph.nodes.empty() && graph.openings.empty())
        return result;

    WallPlan plan;
    try {
        plan = solveWallGraph(graph);
    } catch (const std::runtime_error &error) {
        result.diagnostics.push_back({Diagnostic::InvalidGraph, {}, {}, error.what()});
        return result;
    }

    auto loops = traceLoops(finishedEdges(graph, plan, result), result);
    std::set<size_t> unsupported;
    for (const auto &obstacle : loops) {
        if (obstacle.area >= 0)
            continue;
        // A negative loop bounds wall material or an entire disconnected
        // assembly. If nested inside a room, it cuts a hole in that footprint.
        std::optional<size_t> container;
        for (size_t i = 0; i < loops.size(); ++i) {
            const auto &room = loops[i];
            if (room.area > 0 && (!container || room.area < loops[*container].area) &&
                contains(room.footprint, obstacle.footprint.front()))
                container = i;
        }
        if (container) {
            auto walls = loops[*container].walls;
            auto nodes = loops[*container].nodes;
            walls.insert(walls.end(), obstacle.walls.begin(), obstacle.walls.end());
            nodes.insert(nodes.end(), obstacle.nodes.begin(), obstacle.nodes.end());
            sortUnique(walls);
            sortUnique(nodes);
            unsupported.insert(*container);
            result.diagnostics.push_back({Diagnostic::UnsupportedHole, std::move(walls),
                                          std::move(nodes),
                                          "A disconnected wall boundary forms a room hole"});
        }
    }

    for (size_t i = 0; i < loops.size(); ++i) {
        auto &loop = loops[i];
        if (loop.footprint.size() < 3 || std::abs(loop.area) <= margin * margin) {
            result.diagnostics.push_back({Diagnostic::AmbiguousBoundary, std::move(loop.walls),
                                          std::move(loop.nodes), "Finished-face loop has degenerate area"});
            continue;
        }
        if (loop.area < 0 || unsupported.contains(i))
            continue;
        auto id = identify(graph, loop);
        result.rooms.push_back({std::move(id), {}, plan.elevation, std::move(loop.footprint),
                                loop.area, std::move(loop.boundary)});
    }
    std::ranges::sort(result.rooms, {}, &WallRoom::id);
    for (size_t i = 0; i < result.rooms.size(); ++i)
        result.rooms[i].name = "Room " + std::to_string(i + 1);
    return result;
}

WallRoomPlan deriveWallRooms(const Document &document) {
    const auto &graph = document.wallGraph();
    return graph ? deriveWallRooms(*graph) : WallRoomPlan{};
}

WallRoomChanges compareWallRooms(const WallRoomPlan &before, const WallRoomPlan &after) {
    WallRoomChanges result;
    std::map<std::string, const WallRoom *> previous, current;
    for (const auto &room : before.rooms)
        previous.emplace(room.id, &room);
    for (const auto &room : after.rooms) {
        if (previous.erase(room.id))
            result.retained.push_back(room.id);
        else
            current.emplace(room.id, &room);
    }
    std::ranges::sort(result.retained);

    // Connected components of the bipartite relationship graph capture every
    // candidate in a split or merge, including many-to-many changes.
    std::vector<const WallRoom *> rooms;
    for (const auto &[id, room] : previous)
        rooms.push_back(room);
    const auto oldCount = rooms.size();
    for (const auto &[id, room] : current)
        rooms.push_back(room);
    std::vector<std::vector<size_t>> adjacent(rooms.size());
    const auto link = [&](size_t i, size_t j) {
        adjacent[i].push_back(j);
        adjacent[j].push_back(i);
    };
    for (size_t i = 0; i < oldCount; ++i)
        for (size_t j = oldCount; j < rooms.size(); ++j)
            if (sharedBoundary(*rooms[i], *rooms[j]))
                link(i, j);

    // A newly enclosed room can lie wholly inside its former room and
    // share none of its walls. Use overlap for rooms with no incidence
    // match, without letting a moved divider override existing matches.
    std::vector<bool> hasBoundaryMatch;
    hasBoundaryMatch.reserve(rooms.size());
    for (const auto &matches : adjacent)
        hasBoundaryMatch.push_back(!matches.empty());
    for (size_t i = 0; i < oldCount; ++i)
        for (size_t j = oldCount; j < rooms.size(); ++j)
            if ((!hasBoundaryMatch[i] || !hasBoundaryMatch[j]) &&
                overlappingInterior(*rooms[i], *rooms[j]))
                link(i, j);

    using Kind = WallRoomRelationshipKind;
    std::vector<bool> seen(rooms.size());
    for (size_t i = 0; i < rooms.size(); ++i) {
        if (seen[i])
            continue;
        auto &change = result.affected.emplace_back();
        std::vector<size_t> pending{i};
        seen[i] = true;
        for (size_t j = 0; j < pending.size(); ++j) {
            const auto index = pending[j];
            (index < oldCount ? change.before : change.after).push_back(rooms[index]->id);
            for (const auto neighbor : adjacent[index]) {
                if (!seen[neighbor]) {
                    seen[neighbor] = true;
                    pending.push_back(neighbor);
                }
            }
        }
        std::ranges::sort(change.before);
        std::ranges::sort(change.after);
        const auto oldSize = change.before.size();
        const auto newSize = change.after.size();
        change.kind = oldSize == 0 ? Kind::Added : newSize == 0 ? Kind::Removed :
                      oldSize == 1 ? (newSize == 1 ? Kind::Changed : Kind::Split) :
                      newSize == 1 ? Kind::Merged : Kind::Ambiguous;
    }
    return result;
}

} // namespace sketchy
