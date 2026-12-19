#pragma once
#include "geometry/surface.hpp"
#include <cstddef>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace sketchy {
inline constexpr std::size_t maxWallGraphWalls = 64;
inline constexpr std::size_t maxWallGraphNodes = 128;
inline constexpr std::size_t maxWallGraphOpenings = 256;
inline constexpr std::size_t maxWallGraphRules = maxWallGraphOpenings;
inline constexpr std::size_t maxWallRuleMembers = maxWallGraphOpenings;
inline constexpr std::size_t maxWallGraphRolesPerTable = 8192;
inline constexpr std::size_t maxWallGraphRoles = 32768;
inline constexpr std::size_t maxWallGraphRoleKeyBytes = 128;

struct WallPointNode {
    double x{}, y{};
    bool operator==(const WallPointNode &) const = default;
};

struct WallTeeNode {
    Id carrier{};
    double station{};
    bool operator==(const WallTeeNode &) const = default;
};

using WallNode = std::variant<WallPointNode, WallTeeNode>;

enum class WallJustification { Center, Left, Right };
enum class WallSide { Left, Right };
enum class WallOpeningKind { Door, Window };

// Each table connects a surviving projection role to its native entity ID.
struct WallTopologyRoles {
    std::map<std::string, Id> vertices, edges, faces;
    bool operator==(const WallTopologyRoles &) const = default;
};

struct Wall {
    Id start{}, end{};
    double thickness{};
    WallJustification justification{WallJustification::Center};
    WallTopologyRoles roles;
    bool operator==(const Wall &) const = default;
};

struct WallOpening {
    Id wall{};
    WallSide side{WallSide::Left};
    WallOpeningKind kind{WallOpeningKind::Door};
    double station{}, sill{}, width{}, height{};
    bool operator==(const WallOpening &) const = default;
};

enum class WallRuleAnchor { Start, End, Opening };

struct WallFixedOffset {
    Id wall{};
    WallRuleAnchor anchor{WallRuleAnchor::Start};
    Id driver{};
    double offset{}; // Signed displacement along the host's start-to-end axis.
    bool operator==(const WallFixedOffset &) const = default;
};

struct WallEqualSpacing {
    Id wall{};
    std::vector<Id> members; // Opening placements in start-to-end order.
    double startMargin{}, endMargin{}; // Added to the common gap at each host end.
    bool operator==(const WallEqualSpacing &) const = default;
};

using WallRule = std::variant<WallFixedOffset, WallEqualSpacing>;

struct WallGraph {
    double elevation{}, height{};
    Id nextNodeId{1};
    std::map<Id, WallNode> nodes;
    std::map<Id, Wall> walls;            // Keyed by the native wall body ID.
    std::map<Id, WallOpening> openings;  // Keyed by the native instance placement root ID.
    std::map<Id, WallRule> rules;         // Keyed by the first (or only) driven placement.
    bool operator==(const WallGraph &) const = default;
};

class Document;
void validateWallGraph(const Document &document);
} // namespace sketchy
