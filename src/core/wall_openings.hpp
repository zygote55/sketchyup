#pragma once
#include "core/wall_projection.hpp"
#include <optional>

namespace sketchy {
struct Edit;

// Validate the stored component binding, rectangular glue profile and solved pose.
// The graph and its plan have already passed the wall geometry checks.
void validateWallOpenings(const Document &document, const WallGraph &graph, const WallPlan &plan);

// Add placement poses, opening dimension overrides and optional deletion to the wall edit.
// The graph is the only attachment record for these openings.
void appendWallOpeningChanges(const Document &document, const WallGraph &candidate,
                              const WallPlan &plan, Edit &edit,
                              std::optional<Id> deletePlacement = std::nullopt);
} // namespace sketchy
