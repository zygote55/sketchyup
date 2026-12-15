# 0191 · Driving dimensions for wall openings

This decision extends [the wall graph](0187-wall-graph.md) for the local 1.15
development build. A driving dimension controls the station of an opening
center along its host. A measured dimension reports geometry. Adding a
dimension to a drawing never installs a solver rule.

## Evaluation and ownership

One placement may have one driver. A rule may refer to an opening on the same
wall. The evaluator resolves upstream rules first and rejects cycles, unknown
placements, competing drivers and mismatched hosts before publishing a change.
At most 256 rules and 256 driven placements can exist in a graph. A spacing
group has 2–256 distinct placements in the supplied order. The editor lists
them from wall start to wall end.

For a fixed offset, add signed metres to zero, the wall axis length, or another
opening's station. The positive direction runs from wall start to wall end.
For equal clearance, subtract the sum of the widths and the two additional
margins from the axis length. Divide the remainder by the number of openings
plus one. Leave one such gap between adjacent cuts and one at each end in
addition to the requested margin. A nonpositive or sub-tolerance gap fails.
The projected cut must also clear both trimmed faces, tees and other openings.

A rule's key is the driven placement or the first member of the group. Edits
may adjust an offset, anchor or margins. Changing rule kind or group membership
requires explicit release. Release preserves current stations. Release
dependent rules before detaching or deleting a driver. The model checks locks
on the host, driven placements and referenced driver. A direct edit, prepared
edit and reload all validate the resulting graph. Unrelated edits preserve
valid station roundoff when the solved value stays the same.

The native command prepares wall solids, placements, rule metadata and
annotation changes together. Rejection leaves the prior graph, geometry and
history intact. In a batch, a release and replacement can be committed as
one history item.

## Persistence

A graph with rules uses document schema 37. Its SKUPDOC v2 container stays
at epoch 1 with encoding `json-v37`, both `wall-graph-v1` and `wall-rules-v1`,
the wall node allocator floor, and all other features required by the model.
The graph's `rules` array is mandatory and nonempty in schema 37. Records
are sorted by numeric key. IDs are canonical decimal strings. Measurements
are finite JSON numbers in metres.

| Kind | Required fields in addition to id, kind and wall |
| --- | --- |
| `fixed-offset` | `anchor` is `start`, `end` or `opening`. `driver` is the opening ID or `"0"` for an endpoint. `offset` is signed. |
| `equal-spacing` | `members` preserves opening order. `startMargin` and `endMargin` are nonnegative. |

Reload checks solved stations, opening poses, topology roles and native solids.
A contradictory file is refused. Releasing the last rule restores schema 36
on the next write of the graph. Documents without a graph retain their prior
schema selection.

## External commands and reports

The full file batch accepts `wall.rule.fixed` with `placement`, `wall`, `anchor`,
`offset` and a `driver` only for an opening anchor. Use `wall.rule.spacing` with
`wall`, `members`, `startMargin` and `endMargin`. Use `wall.rule.release` with
`rule` equal to the stored key. Read the current rules from
`document.describe` under `data.wallGraph.rules`.

Compact Automate and desktop Propose support `wall.slide`, `wall.opening.set`
and `layout.distribute` through `model.modify`. Discover examples with
`tools.describe`. Resolve every edit target using `model.find` in the same
connection. Distribution accepts a world frame or a context handle. Scope is
checked again for affected geometry. Compact Automate and Propose both
require unlocked explicit targets, including distribution frames, and
unlocked carriers of a sliding divider. Locked targets and dependent
geometry return `LOCKED_ENTITY`. Only the window's human reviewer can
publish a desktop proposal. File Automate requires separate commit, save and
artifact permissions. The embedded assistant retains its existing grants.

The explicit `architecture` metric reads the complete authored plan. General
body filters and grouping apply to the other metrics. Omitting metrics or
requesting `all` preserves the earlier report format. A binding list restricts
the returned rows of that kind, with an empty list selecting none and a
missing list selecting all. Relationships and counts still describe the
whole plan. Missing pinned IDs produce `broken_reference` warnings. A
suppressed room produces a plan warning with the affected wall IDs and
`unsupported_hole`, `ambiguous_boundary` or `invalid_graph`. Schedules
belong to the local store under the document identity. Saving a model never
embeds the schedule store.

A surviving unambiguous anchor follows its native projection. Retired and
ambiguous wall geometry anchors preserve the last point for review.
Labels on a removed component member preserve the position immediately before
deletion, including motion of its parent. Sheet preflight reports
`itemBroken` and `annotationBroken` independently of view acceptance. Updated
geometry leaves a changed drawing view pending explicit acceptance or a
one-export changed-view override. Broken views still block publication.
