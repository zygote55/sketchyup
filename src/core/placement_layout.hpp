#pragma once
#include "core/model.hpp"
#include <set>

namespace sketchy {
inline constexpr int maxLayoutPlacements = 10000;

enum class LayoutAxis { X, Y, Z };
enum class LayoutAlignment { Minimum, Center, Maximum };

struct LayoutFrame {
    Id context{}; // Zero is world. Otherwise use the context's full local-to-world frame.
    LayoutAxis axis{LayoutAxis::X};
};

// Layout uses finite geometry extents in the chosen frame, including descendants.
// All roots must be independent, editable placements. The frame must stay fixed.
ChangeReport alignPlacements(Document &doc, const std::set<Id> &placements, LayoutFrame frame,
                             Id anchor, LayoutAlignment alignment);
// Keep start and end fixed. Order the interior by its original minimum coordinate,
// breaking ties by placement ID, and distribute the free span as nonnegative gaps.
ChangeReport distributePlacements(Document &doc, const std::set<Id> &placements, LayoutFrame frame,
                                  Id start, Id end);
} // namespace sketchy
