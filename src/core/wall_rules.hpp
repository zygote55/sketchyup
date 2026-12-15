#pragma once
#include "core/wall_graph.hpp"
#include <optional>

namespace sketchy {
class Document;
struct WallPlan;

// Return the owning rule key for a driven opening, including group members.
std::optional<Id> wallRuleForOpening(const WallGraph &graph, Id placement);

// Apply calculated stations only after every rule has been evaluated successfully.
// The wall projection separately checks cut geometry and clearance at joins.
void solveWallRules(WallGraph &graph, const WallGraph *previous = nullptr);

// Validate stored stations without repairing them. Reuse a solved plan when available.
void validateWallRules(const WallGraph &graph);
void validateWallRules(const WallGraph &graph, const WallPlan &plan);

// Rule metadata can change even when a wall's cuts and opening poses stay put.
void validateWallRuleLocks(const Document &doc, const std::optional<WallGraph> &before,
                           const std::optional<WallGraph> &after);
} // namespace sketchy
