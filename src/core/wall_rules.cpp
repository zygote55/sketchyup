#include "core/wall_rules.hpp"
#include "core/wall_projection.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace sketchy {
namespace {
using Stations = std::map<Id, double>;

[[noreturn]] void fail(const char *code, Id key, const std::string &message) {
    throw std::runtime_error(std::string(code) + ": rule " + std::to_string(key) + ": " + message);
}

const WallOpening &openingOnHost(const WallGraph &graph, Id key, Id placement, Id wall) {
    const auto found = graph.openings.find(placement);
    if (!placement || found == graph.openings.end())
        fail("WALL_RULE_REFERENCE", key, "No bound opening " + std::to_string(placement));
    if (found->second.wall != wall)
        fail("WALL_RULE_HOST", key, "Opening " + std::to_string(placement) + " is on another wall");
    return found->second;
}

Stations evaluate(const WallGraph &graph, const WallPlan *plan) {
    if (graph.rules.size() > maxWallGraphRules)
        throw std::runtime_error("WALL_RULE_BUDGET: Too many wall rules");

    std::map<Id, Id> owners;
    bool needsLength = false;
    for (const auto &[key, rule] : graph.rules) {
        const Id wall = std::visit([](const auto &record) { return record.wall; }, rule);
        if (!wall || !graph.walls.contains(wall))
            fail("WALL_RULE_HOST", key, "No host wall " + std::to_string(wall));
        const auto addTarget = [&](Id placement) {
            openingOnHost(graph, key, placement, wall);
            const auto [owner, inserted] = owners.emplace(placement, key);
            if (!inserted)
                fail("WALL_RULE_CONFLICT", key, "Opening " + std::to_string(placement) +
                     " is already driven by rule " + std::to_string(owner->second));
        };
        if (const auto *fixed = std::get_if<WallFixedOffset>(&rule)) {
            addTarget(key);
            if (!std::isfinite(fixed->offset))
                fail("WALL_RULE_DRIVER", key, "Offset must be finite");
            switch (fixed->anchor) {
            case WallRuleAnchor::Start:
            case WallRuleAnchor::End:
                if (fixed->driver)
                    fail("WALL_RULE_DRIVER", key, "A wall end cannot have an opening driver");
                needsLength |= fixed->anchor == WallRuleAnchor::End;
                break;
            case WallRuleAnchor::Opening:
                openingOnHost(graph, key, fixed->driver, wall);
                break;
            default:
                fail("WALL_RULE_DRIVER", key, "Unknown offset anchor");
            }
        } else {
            const auto &spacing = std::get<WallEqualSpacing>(rule);
            if (spacing.members.size() < 2 || spacing.members.size() > maxWallRuleMembers ||
                spacing.members.front() != key)
                fail("WALL_RULE_MEMBERS", key, "Use two or more ordered members and key by the first");
            if (!std::isfinite(spacing.startMargin) || !std::isfinite(spacing.endMargin) ||
                spacing.startMargin < 0 || spacing.endMargin < 0)
                fail("WALL_RULE_CLEARANCE", key, "End margins must be finite and nonnegative");
            for (Id member : spacing.members)
                addTarget(member);
            needsLength = true;
        }
    }

    std::optional<WallPlan> axisPlan;
    if (needsLength && !plan) {
        // Resolve native wall axes without the old cuts, which may temporarily
        // extend past the host after an edit and before their stations are solved.
        WallGraph geometry;
        geometry.elevation = graph.elevation;
        geometry.height = graph.height;
        geometry.nextNodeId = graph.nextNodeId;
        geometry.nodes = graph.nodes;
        for (const auto &[id, wall] : graph.walls)
            geometry.walls.emplace(
                id, Wall{wall.start, wall.end, wall.thickness, wall.justification, {}});
        axisPlan = solveWallGraph(geometry);
        plan = &*axisPlan;
    }

    Stations result;
    std::set<Id> active;
    const auto visit = [&](auto &self, Id key) -> void {
        if (result.contains(key))
            return;
        if (!active.insert(key).second)
            fail("WALL_RULE_CYCLE", key, "Opening drivers form a cycle");
        const auto &rule = graph.rules.at(key);
        if (const auto *fixed = std::get_if<WallFixedOffset>(&rule)) {
            double anchor = 0;
            if (fixed->anchor == WallRuleAnchor::End) {
                anchor = plan->axes.at(fixed->wall).length;
            } else if (fixed->anchor == WallRuleAnchor::Opening) {
                if (const auto owner = owners.find(fixed->driver); owner != owners.end()) {
                    self(self, owner->second);
                    anchor = result.at(fixed->driver);
                } else {
                    anchor = graph.openings.at(fixed->driver).station;
                }
            }
            const double station = anchor + fixed->offset;
            if (!std::isfinite(station))
                fail("WALL_RULE_CLEARANCE", key, "Offset produces a non-finite station");
            result.emplace(key, station);
        } else {
            const auto &spacing = std::get<WallEqualSpacing>(rule);
            double available = plan->axes.at(spacing.wall).length -
                               spacing.startMargin - spacing.endMargin;
            for (Id member : spacing.members) {
                const double width = graph.openings.at(member).width;
                if (!std::isfinite(width) || width <= 0)
                    fail("WALL_RULE_CLEARANCE", key, "Opening widths must be positive and finite");
                available -= width;
            }
            const double gap = available / static_cast<double>(spacing.members.size() + 1);
            if (!std::isfinite(gap) || gap <= 4 * tolerance)
                fail("WALL_RULE_CLEARANCE", key,
                     "The host has insufficient length for the openings and margins");
            double edge = spacing.startMargin + gap;
            for (Id member : spacing.members) {
                const double width = graph.openings.at(member).width;
                result.emplace(member, edge + width / 2);
                edge += width + gap;
            }
        }
        active.erase(key);
    };

    for (const auto &[key, rule] : graph.rules)
        visit(visit, key);
    return result;
}

void checkStations(const WallGraph &graph, const Stations &stations) {
    for (const auto &[placement, station] : stations) {
        const double stored = graph.openings.at(placement).station;
        if (!std::isfinite(stored) || std::abs(stored - station) > tolerance)
            throw std::runtime_error("WALL_RULE_CONFLICT: Stored station of opening " +
                                     std::to_string(placement) + " disagrees with its rule");
    }
}
} // namespace

std::optional<Id> wallRuleForOpening(const WallGraph &graph, Id placement) {
    if (graph.rules.contains(placement))
        return placement;
    for (const auto &[key, rule] : graph.rules)
        if (const auto *spacing = std::get_if<WallEqualSpacing>(&rule);
            spacing && std::ranges::find(spacing->members, placement) != spacing->members.end())
            return key;
    return std::nullopt;
}

void solveWallRules(WallGraph &graph, const WallGraph *previous) {
    std::optional<Stations> prior;
    for (const auto &[placement, station] : evaluate(graph, nullptr)) {
        auto &stored = graph.openings.at(placement).station;
        if (stored == station)
            continue;
        // A valid file can retain sub-tolerance roundoff. An unrelated edit must
        // not rewrite a locked placement. Still apply even tiny driver changes.
        if (previous && std::abs(stored - station) <= tolerance &&
            previous->openings.contains(placement) &&
            previous->openings.at(placement).station == stored) {
            if (!prior)
                prior = evaluate(*previous, nullptr);
            if (const auto old = prior->find(placement);
                old != prior->end() && old->second == station)
                continue;
        }
        stored = station;
    }
}

void validateWallRules(const WallGraph &graph) {
    checkStations(graph, evaluate(graph, nullptr));
}

void validateWallRules(const WallGraph &graph, const WallPlan &plan) {
    checkStations(graph, evaluate(graph, &plan));
}
} // namespace sketchy
