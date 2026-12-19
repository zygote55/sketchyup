#pragma once
#include "core/model.hpp"

namespace sketchy {
// A node ID joins a free point. A fresh point or tee allocates a new endpoint.
// The first wall sets the common height and elevation, in metres.
using WallEndpoint = std::variant<Id, WallPointNode, WallTeeNode>;
Id createWall(Document &doc, WallEndpoint start, WallEndpoint end, double thickness,
              WallJustification justification = WallJustification::Center,
              std::optional<double> height = {}, std::optional<double> elevation = {},
              ChangeReport *changes = nullptr);
ChangeReport moveWallNode(Document &doc, Id node, WallNode position);
ChangeReport detachWallEnd(Document &doc, Id wall, bool start, WallPointNode position);
// Translate a tee-to-tee divider along its left normal, retaining both joins.
ChangeReport slideWall(Document &doc, Id wall, double distance);

// A placement can have only one binding. Detach leaves it at its current pose.
ChangeReport setWallOpening(Document &doc, Id placement, WallOpening opening);
ChangeReport detachWallOpening(Document &doc, Id placement);
ChangeReport deleteWallOpening(Document &doc, Id placement);

// Replace or release the rules in a single edit. A null entry releases its rule
// and leaves the opening stations at their current values.
ChangeReport editWallRules(Document &doc, const std::map<Id, std::optional<WallRule>> &edits);
ChangeReport setWallRule(Document &doc, Id key, WallRule rule);
ChangeReport releaseWallRule(Document &doc, Id key);
} // namespace sketchy
