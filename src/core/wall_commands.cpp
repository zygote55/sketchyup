#include "core/wall_commands.hpp"
#include "core/locked_entity_error.hpp"
#include "core/groups.hpp"
#include "core/wall_openings.hpp"
#include "core/wall_rules.hpp"
#include <algorithm>
#include <limits>
#include <string_view>

namespace sketchy {
namespace {
const WallGraph &existing(const Document &doc) {
    if (!doc.wallGraph())
        throw std::runtime_error("No connected walls in this document");
    return *doc.wallGraph();
}

Id allocateNode(WallGraph &graph, WallNode node) {
    if (graph.nextNodeId == std::numeric_limits<Id>::max())
        throw std::runtime_error("Wall node IDs exhausted");
    const Id id = graph.nextNodeId++;
    graph.nodes.emplace(id, node);
    return id;
}

Id endpoint(WallGraph &graph, const WallEndpoint &end) {
    if (auto id = std::get_if<Id>(&end)) {
        if (!graph.nodes.contains(*id))
            throw std::runtime_error("Unknown wall endpoint");
        return *id;
    }
    if (auto point = std::get_if<WallPointNode>(&end))
        return allocateNode(graph, *point);
    return allocateNode(graph, std::get<WallTeeNode>(end));
}

// Only publish once all wall solids and all bound placements have been prepared.
// Unchanged native records stay shared, including the carrier of a sliding tee.
ChangeReport publish(Document &doc, WallGraph graph, const char *label,
                     std::optional<Id> deletion = std::nullopt,
                     std::optional<std::pair<Id, Vec3>> slideDirection = std::nullopt) {
    if (doc.componentDraft())
        throw std::runtime_error("Walls require a document root");
    if (doc.wallGraph() == graph)
        return {};
    solveWallRules(graph, doc.wallGraph() ? &*doc.wallGraph() : nullptr);
    const auto plan = solveWallGraph(graph);
    if (slideDirection && dot(plan.axes.at(slideDirection->first).dir, slideDirection->second) <= 0)
        throw std::runtime_error("Slide would reverse the divider");
    Edit edit{label, {}};
    const auto &old = doc.wallGraph();
    for (auto &[id, wall] : graph.walls) {
        const bool retained = old && old->walls.contains(id);
        if (!retained) {
            if (id == std::numeric_limits<Id>::max())
                throw std::runtime_error("Wall body ID exhausted");
            edit.nextIdFloor = std::max(edit.nextIdFloor, id + 1);
        }
        const BodyPtr before = retained ? doc.bodies().at(id) : nullptr;
        auto projection = projectWall(graph, plan, id, before.get(),
                                      retained ? &old->walls.at(id).roles : nullptr);
        wall.roles = std::move(projection.roles);
        if (before && *before == projection.body)
            continue;
        // The projection transfers appearance using the same semantic roles as
        // its split/merge maps, including the surviving span of a merged floor.
        edit.changes.push_back({id, before, std::make_shared<Body>(std::move(projection.body)),
                                std::move(projection.faceDescendants),
                                std::move(projection.vertexDescendants),
                                std::move(projection.edgeDescendants), true});
    }
    appendWallOpeningChanges(doc, graph, plan, edit, deletion);
    edit.wallGraph.emplace(old, std::move(graph));
    return doc.apply(std::move(edit), doc.revision());
}

std::optional<Id> ruleReferencingOpening(const WallGraph &graph, Id placement) {
    if (const auto owner = wallRuleForOpening(graph, placement))
        return owner;
    for (const auto &[key, rule] : graph.rules)
        if (const auto *fixed = std::get_if<WallFixedOffset>(&rule);
            fixed && fixed->anchor == WallRuleAnchor::Opening && fixed->driver == placement)
            return key;
    return std::nullopt;
}

void requireEditableRule(const Document &doc, Id key, const WallRule &rule) {
    const auto checkLock = [&](Id id) {
        if (doc.bodies().contains(id) && persistentlyLocked(doc, id))
            throw LockedEntityError("WALL_RULE_LOCKED: Unlock entity " + std::to_string(id) +
                                     " before changing rule " + std::to_string(key));
    };
    checkLock(std::visit([](const auto &record) { return record.wall; }, rule));
    if (const auto *spacing = std::get_if<WallEqualSpacing>(&rule)) {
        for (Id member : spacing->members)
            checkLock(member);
    } else {
        checkLock(key);
        const auto &fixed = std::get<WallFixedOffset>(rule);
        if (fixed.anchor == WallRuleAnchor::Opening)
            checkLock(fixed.driver);
    }
}

ChangeReport removeOpening(Document &doc, Id placement, bool erase) {
    auto graph = existing(doc);
    if (const auto key = ruleReferencingOpening(graph, placement))
        throw std::runtime_error("WALL_RULE_RELEASE: Release rule " + std::to_string(*key) +
                                 " before detaching or deleting opening " + std::to_string(placement));
    if (!graph.openings.erase(placement))
        throw std::runtime_error("Placement is not bound to a wall");
    return publish(doc, std::move(graph), erase ? "Delete wall opening" : "Detach wall opening",
                   erase ? std::optional<Id>(placement) : std::nullopt);
}
} // namespace

void validateWallRuleLocks(const Document &doc, const std::optional<WallGraph> &before,
                           const std::optional<WallGraph> &after) {
    const auto checkChanged = [&](const WallGraph &graph, const std::optional<WallGraph> &other) {
        for (const auto &[key, rule] : graph.rules)
            if (!other || !other->rules.contains(key) || other->rules.at(key) != rule)
                requireEditableRule(doc, key, rule);
    };
    if (before)
        checkChanged(*before, after);
    if (after)
        checkChanged(*after, before);
}

void validateWallGraph(const Document &doc) {
    if (!doc.wallGraph())
        return;
    const auto &graph = *doc.wallGraph();
    const auto plan = solveWallGraph(graph);
    validateWallRules(graph, plan);
    for (const auto &[id, body] : doc.bodies())
        if (graph.walls.contains(body->parent))
            throw std::runtime_error("WALL_OWNED: wall geometry cannot have children");
    for (const auto &[id, wall] : graph.walls) {
        const auto &body = *doc.bodies().at(id);
        if (body.parent || body.kind != BodyKind::Geometry || body.terrainTile ||
            !body.guides.empty() || !body.curves.empty() || body.textSource ||
            doc.hostedComponents().hosts.contains(id))
            throw std::runtime_error("Invalid wall body or conflicting host");
        // Stored role IDs are authoritative, but their incidence, coordinates,
        // transform and complete coverage must match the regenerated solid.
        const auto projection = projectWall(graph, plan, id, &body, &wall.roles);
        if (projection.roles != wall.roles || projection.body.surface != body.surface ||
            projection.body.topology != body.topology || projection.body.transform != body.transform)
            throw std::runtime_error("Stored wall geometry disagrees with the wall graph");
    }
    for (const auto &[placement, attachment] : doc.hostedComponents().attachments)
        if (graph.openings.contains(placement) || graph.walls.contains(attachment->host))
            throw std::runtime_error("Conflicting wall and component attachment");
    validateWallOpenings(doc, graph, plan);
}

Id createWall(Document &doc, WallEndpoint start, WallEndpoint end, double thickness,
              WallJustification justification, std::optional<double> height,
              std::optional<double> elevation, ChangeReport *changes) {
    WallGraph graph;
    if (doc.wallGraph()) {
        graph = *doc.wallGraph();
        if ((height && graph.height != *height) || (elevation && graph.elevation != *elevation))
            throw std::runtime_error("Connected walls must share a height and elevation");
    } else {
        graph.height = height.value_or(3.);
        graph.elevation = elevation.value_or(0.);
        graph.nextNodeId = doc.nextWallNodeId();
    }
    const Id id = doc.nextId();
    const Id a = endpoint(graph, start);
    const Id b = endpoint(graph, end);
    graph.walls.emplace(id, Wall{a, b, thickness, justification, {}});
    auto result = publish(doc, std::move(graph), "Create connected wall");
    if (changes)
        *changes = std::move(result);
    return id;
}

ChangeReport moveWallNode(Document &doc, Id node, WallNode position) {
    auto graph = existing(doc);
    auto &prior = graph.nodes.at(node);
    const auto tee = std::get_if<WallTeeNode>(&prior);
    if (prior.index() != position.index() ||
        (tee && std::get<WallTeeNode>(position).carrier != tee->carrier))
        throw std::runtime_error("Moving an endpoint must preserve its join");
    prior = position;
    return publish(doc, std::move(graph), "Move wall node");
}

ChangeReport detachWallEnd(Document &doc, Id wall, bool start, WallPointNode position) {
    auto graph = existing(doc);
    auto &record = graph.walls.at(wall);
    Id &id = start ? record.start : record.end;
    if (std::holds_alternative<WallTeeNode>(graph.nodes.at(id))) {
        graph.nodes.at(id) = position;
    } else {
        const bool joined = std::ranges::any_of(graph.walls, [&](const auto &entry) {
            return entry.first != wall && (entry.second.start == id || entry.second.end == id);
        });
        if (!joined)
            throw std::runtime_error("Wall endpoint is already free");
        id = allocateNode(graph, position);
    }
    return publish(doc, std::move(graph), "Detach wall endpoint");
}

ChangeReport slideWall(Document &doc, Id wall, double distance) {
    auto graph = existing(doc);
    const auto &record = graph.walls.at(wall);
    const auto plan = solveWallGraph(graph);
    const auto &axis = plan.axes.at(wall);
    const Vec3 normal{-axis.dir.y, axis.dir.x, 0};
    for (Id id : {record.start, record.end}) {
        auto tee = std::get_if<WallTeeNode>(&graph.nodes.at(id));
        if (!tee)
            throw std::runtime_error("Slide requires two tee endpoints");
        const double along = dot(normal, plan.axes.at(tee->carrier).dir);
        if (!std::isfinite(distance) || std::abs(along) <= tolerance)
            throw std::runtime_error("Ambiguous divider slide");
        tee->station += distance / along;
    }
    return publish(doc, std::move(graph), "Slide wall", std::nullopt, std::pair{wall, axis.dir});
}

ChangeReport setWallOpening(Document &doc, Id placement, WallOpening opening) {
    auto graph = existing(doc);
    const auto prior = graph.openings.find(placement);
    if (prior != graph.openings.end()) {
        if (const auto owner = wallRuleForOpening(graph, placement);
            owner && prior->second.station != opening.station)
            throw std::runtime_error("WALL_RULE_DRIVEN: Opening " + std::to_string(placement) +
                                     " has a station driven by rule " + std::to_string(*owner) +
                                     ". Change or release the rule first");
        if (prior->second.wall != opening.wall || prior->second.kind != opening.kind)
            throw std::runtime_error("Detach an opening before changing its host or type");
    }
    graph.openings.insert_or_assign(placement, opening);
    return publish(doc, std::move(graph), "Set wall opening");
}

ChangeReport detachWallOpening(Document &doc, Id placement) {
    return removeOpening(doc, placement, false);
}

ChangeReport deleteWallOpening(Document &doc, Id placement) {
    return removeOpening(doc, placement, true);
}

ChangeReport editWallRules(Document &doc, const std::map<Id, std::optional<WallRule>> &edits) {
    if (edits.empty())
        return {};
    if (edits.size() > 2 * maxWallGraphRules)
        throw std::runtime_error("WALL_RULE_BUDGET: Too many wall rule edits");
    auto graph = existing(doc);
    for (const auto &[key, rule] : edits) {
        const auto prior = graph.rules.find(key);
        if (prior != graph.rules.end()) {
            if (rule && prior->second == *rule)
                continue;
            requireEditableRule(doc, key, prior->second);
            if (rule) {
                const auto *spacing = std::get_if<WallEqualSpacing>(&*rule);
                if (spacing && (spacing->members.empty() || spacing->members.front() != key))
                    throw std::runtime_error("WALL_RULE_MEMBERS: First member must identify the rule");
                if (prior->second.index() != rule->index() ||
                    (spacing && std::get<WallEqualSpacing>(prior->second).members != spacing->members))
                    throw std::runtime_error(
                        "WALL_RULE_CONFLICT: Release the existing rule before changing its type or members");
            }
        } else if (!rule) {
            throw std::runtime_error("WALL_RULE_REFERENCE: No wall rule " + std::to_string(key));
        }
        if (rule) {
            if (const auto *spacing = std::get_if<WallEqualSpacing>(&*rule);
                spacing && spacing->members.size() > maxWallRuleMembers)
                throw std::runtime_error("WALL_RULE_BUDGET: Too many equal-spacing members");
            requireEditableRule(doc, key, *rule);
            graph.rules.insert_or_assign(key, *rule);
        } else {
            graph.rules.erase(prior);
        }
    }
    const char *label = edits.size() == 1
                            ? (edits.begin()->second ? "Set wall rule" : "Release wall rule")
                            : "Edit wall rules";
    return publish(doc, std::move(graph), label);
}

ChangeReport setWallRule(Document &doc, Id key, WallRule rule) {
    return editWallRules(doc, {{key, std::move(rule)}});
}

ChangeReport releaseWallRule(Document &doc, Id key) {
    return editWallRules(doc, {{key, std::nullopt}});
}
} // namespace sketchy
