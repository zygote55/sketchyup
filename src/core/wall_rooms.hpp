#pragma once
#include "core/wall_graph.hpp"
#include <vector>

namespace sketchy {

// Spans follow the footprint with the room on the left. Joins use graph node
// IDs, and each end of a tee contact uses the same tee node ID.
struct WallRoomSpan {
    Id wall{};
    WallSide side{WallSide::Left};
    Id fromNode{}, toNode{};
    Vec3 from, to;
    bool operator==(const WallRoomSpan &) const = default;
};

struct WallRoom {
    std::string id, name;
    double level{};                 // Graph elevation in metres.
    std::vector<Vec3> footprint;    // XY (z = 0), counterclockwise, implicitly closed.
    double signedNetArea{};         // Square metres.
    std::vector<WallRoomSpan> boundary; // Finished sides. Free caps are in the footprint.
    bool operator==(const WallRoom &) const = default;
};

enum class WallRoomDiagnosticKind { OpenBoundary, InvalidGraph, AmbiguousBoundary, UnsupportedHole };

struct WallRoomDiagnostic {
    WallRoomDiagnosticKind kind{};
    std::vector<Id> walls, nodes;
    std::string detail;
    bool operator==(const WallRoomDiagnostic &) const = default;
};

struct WallRoomPlan {
    std::vector<WallRoom> rooms;
    std::vector<WallRoomDiagnostic> diagnostics;
    bool operator==(const WallRoomPlan &) const = default;
};

enum class WallRoomRelationshipKind { Added, Removed, Changed, Split, Merged, Ambiguous };

struct WallRoomRelationship {
    WallRoomRelationshipKind kind{};
    std::vector<std::string> before, after;
    bool operator==(const WallRoomRelationship &) const = default;
};

struct WallRoomChanges {
    std::vector<std::string> retained;
    std::vector<WallRoomRelationship> affected;
};

// Derive from authored incidence and uncut finished faces, including at openings.
WallRoomPlan deriveWallRooms(const WallGraph &graph);
WallRoomPlan deriveWallRooms(const Document &document);

// Compare revisions of the same authored plan. Exact identities survive;
// changed rooms are grouped by shared spans and, when needed, overlapping
// footprints. Relationships never reassign a room identity.
WallRoomChanges compareWallRooms(const WallRoomPlan &before, const WallRoomPlan &after);

} // namespace sketchy
