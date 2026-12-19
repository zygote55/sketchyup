# 0187 — Connected wall graph and native format

The bounded R160 geometry and format decision is implemented in the isolated
F09 build. The [two-room verification](../verification/F09-wall-plan.md) covers
the proposed 1.14 workflow and the connected-plan prerequisite for 1.15.
Linked constraints and documentation remain F10 work.

[R160](../PR_ROADMAP.md#r160) precedes the [connected-plan implementation](../BUILD_PLAN.md#post-190-plan).
Its dependencies are the hosted host/attachment pipeline ([R059](../PR_ROADMAP.md#r059)
and [ADR 0054](0054-hosted-components.md)), the native format contract
([R073](../PR_ROADMAP.md#r073) and [ADR 0108](0108-public-native-format.md)), and
component parameters ([R093](../PR_ROADMAP.md#r093) and [ADR 0165](0165-constrained-component-parameters.md)).

## Authoritative records

Start with one document-root wall graph in the native XY plane, with a finite base
elevation in metres and one positive common height. Each straight wall is an
ordered pair of endpoint node IDs with one positive thickness and a justification
of `center`, `left` or `right`. Looking from start to end, left is +Z crossed with
the unit direction. Center offsets are half thickness on each side. Left and
right justification put all material on the named side of the axis. Direction
is persistent. Swapping endpoints requires explicitly remapping side and station
references to retain the same physical result.

A point node stores XY and is referenced by one endpoint (free) or two endpoints
(L). A tee node is referenced by one stem endpoint and stores the through-wall
ID and station in metres from its ordered start. Its XY is evaluated on that
axis. A through wall retains a single identity and a single solid, even with
tees on its side. A tee station can slide along its carrier. Resolve tee dependencies
in topological order and refuse cycles. For a normal move of a divider with two
tees, intersect the translated divider axis with both carrier axes and update
both stations atomically. Refuse a move when either intersection is ambiguous,
outside its usable range, or invalidates a downstream join or opening.

Use the native body ID as the wall ID. Node IDs have their own monotonic
allocator and survive moves. A detach explicitly names a wall endpoint and a new
free location. For a shared point node allocate a free node for the departing
endpoint and leave the surviving node in place. For a tee convert the stem's
node to a free point. Rebuild the disconnected end as a square cap and require
positive material clearance. A coincident replacement endpoint would still
have material contact and is refused. Undo restores graph references, node
positions and the affected wall bodies in one edit, with allocator floors
remaining monotonic.

A wall body is the native geometry projection and owns ordinary appearance.
Use stable semantic roles for the base prism's two ends, two sides, floor, top
and their edges and vertices. Keep a native ID when its role and correspondence
survive, and supply explicit lineage when topology changes. Keep the wall ID,
body-level appearance and unaffected body records across a join edit. Retire
role IDs with no surviving correspondence. Block generic edits to owned
vertices, topology or transforms. An explicit future bake can release graph
ownership and preserve visible geometry, subject to link and attachment checks.

## Geometry and failure policy

- At a free end, cap perpendicular to the axis. At an L, consider both incident
  rays pointing away from their common node. Intersect the left finished side of
  each ray with the right finished side of the other. Both prisms use the same
  miter segment and each has a closed shell.
- At a T, intersect the stem's finished sides with the approached finished side
  of the carrier. The two resulting points must be strictly inside that
  carrier's trimmed side. The through-wall outline and IDs need no split at a
  tee. The join is contact between two bodies, with disjoint material interiors.
- Use the kernel's `1e-7 m` tolerance for computed contact and point-on-axis
  checks. Require `4e-7 m` minimum clearance at unrelated bodies, along trimmed
  side extents and around strictly interior holes. These are kernel margins.
  Product snapping and usability clearances require separate settings. The
  solver requires at least 15° from parallel or antiparallel and caps join reach
  at four times the greater incident thickness. These bounds apply at authoring time and on load. Refuse edges that collapse or invert, invalid winding,
  crossings, overlap, ambiguous contacts, zero-length axes, nonfinite or
  out-of-bounds geometry, and unsupported incidence. Reversed axis directions
  still use their stored left and right offsets. A straight collinear splice
  and a four-way crossing have no join rule in this slice.
- Build and check the full affected candidate before publishing. Check both
  incidence and material intersections. Check each resulting prism/solid with
  native topology and shell validation, and retain a bounded work budget for
  pair/contact checks and cuts. Failed operations publish no graph, body,
  appearance, placement, history or allocator changes. A joined plan contains
  closed per-wall shells with coincident contact faces. Model-wide shell
  welding, internal face visibility/selection and downstream exports need
  their own fixtures.

## Hosted openings and rooms

Bind a rectangular opening to a wall ID, directed side, axis station, sill,
width and height. The station is measured along the wall's axis from its start
to the rectangle center. Resolve the finished host face and the opening frame
from the graph. Evaluate compatible R093 overrides and validate the full
opening against both wall ends, other openings, host locks, join geometry and
remaining material before publishing. Graph walls own their cuts. Reuse the native glue profile and
face-placement solver on an uncut finished face, then generate all retained
reveals, rims and floor notches together. An ordinary R059 attachment cannot
also own the wall or a graph opening. Other R059 hosts retain their rules.

Bindings reference independent document-root placements. The width and height
of a rectangular opening drive matching length inputs on that instance when
available. Door width requires such an input. A door sits at zero sill and
the evaluated profile must fit without scaling. Windows require a positive
sill and can scale in-plane. Explicit detach heals the wall and retains the
placement. Delete heals it and removes the placement. Surviving floor spans
keep appearance and IDs by their start cap or the preceding door's high jamb.
A split transfers appearance to the new span. A merge retains the surviving
span's appearance. The edit supplies descendant maps to native anchor resolution.

Room boundaries follow finished inside faces. A divider belongs to one wall
record and contributes its opposite faces to adjacent rooms. A portal
interrupts wall material while the room boundary convention remains continuous
across the opening. Store room identity against an ordered cycle of directed
wall-side spans, matching by stable wall and incidence identities as stations
and points move. Refuse automatic identity choice on ambiguous split or merge.
The graph persists the incidence used to derive room IDs. Display names,
net areas, XY footprints and boundary spans are regenerated on demand.
Open ends, ambiguous boundaries and unsupported holes have diagnostics.
The engine reports split and merge relationships separately from stable IDs.

## Native format migration

Use `sketchyup-document-v36` for graphs without driving dimensions.
[ADR 0191](0191-driving-dimensions.md) extends this encoding for graphs with rules. Keep SKUPDOC container version
2, epoch 1, metres, Z-up, chunk rules and checksums. Build on the schema-31
root, body and container conventions. A wall graph adds `wall-graph-v1`
independently of the schema-32 through schema-35 additions
(`geographic-site-v1`, `material-texture-size-v1`, `terrain-dem-v1` and
`reference-geo-v1`). Each addition appears when its corresponding content is
present. A wall graph selects root version 36 and the `json-v36` document
chunk encoding. Graph-free documents continue through the existing writer at
the lowest version their content needs. Only explicit wall authoring introduces
graph data.

The v36 root requires `wallGraph` with
`{elevation, height, nextNodeId, nodes, walls, openings}`. Encode nodes as
`{id, kind:"point", x, y}` or
`{id, kind:"tee", carrier, station}`, walls as
`{id, start, end, thickness, justification, roles}` and openings as
`{id, wall, side, kind, station, sill, width, height}`. An opening ID is its
placement root. The opening array may be empty. Bound the graph at 128 nodes,
64 walls and 256 openings. Each wall's `roles` object maps `vertices`, `edges`
and `faces` to separate role-name-to-ID tables with one name per entity.
Limit keys to 128 UTF-8 bytes, tables to 8,192 entries each and the graph to
32,768 entries in total. IDs, references and the node
allocator are canonical positive decimal strings in the native ID range.
Coordinates and dimensions are finite native numbers. Sort all three arrays by
numeric ID. Require a nonempty wall table, unique IDs, exactly one live root
geometry body for each wall ID, all nodes referenced, and valid incidence,
placement and geometry. The node allocator floor must exceed every live node
ID. Allocation must detect exhaustion before incrementing.

Keep standard body records for graph-owned bodies to retain native IDs,
appearance and other native references. Treat their geometry as a checked
materialization. On load, resolve the graph, regenerate the expected shape and
validate correspondence with stored body geometry and transform before admitting
the document. Retain the existing file, manifest, model, raw JSON, asset and
geometry limits. Bound node, wall and binding counts before allocating graph
tables. Check references and dependency cycles before projecting geometry.
Apply checked work budgets to dependency resolution, affected-body projection,
pair/contact checks and hosted cuts. Reject over-budget inputs and edits
without publishing any partial result. Define and test the numerical limits
in the implementation.

The raw JSON decoder validates the version, root and body fields, graph
invariants, and stored projection directly. A v36 root requires a nonempty
graph, and a root below v36 rejects graph data. Apply the existing raw JSON
asset storage and migration rules. The container reader additionally validates
its manifest. Removing the recognized additive tokens from a graph container
must yield the exact schema-31 feature set. Check chunk encodings, ranges and
checksums, and require the manifest's full feature set to match validated
content and its selected root version. Include `nextWallNodeId` among the
manifest's allocator floors exactly when the graph feature is present, and
require it to equal `wallGraph.nextNodeId`. Reject unknown features and
disagreements among the manifest, chunk and root.

Later independent features can compose on the same schema-31 conventions with
their own tokens and validation rules. Select the highest version required by
the content. In a later schema, require `wallGraph` when the wall graph feature
is present. For raw JSON at that version, detect the graph by its root record
and apply the same graph rules. Keep these combinations explicit in the parser
and test matrix. [ADR 0162](0162-release-versioning.md)

`--format-capabilities` advertises the new public schema, current writer
maximum and supported read versions while retaining container version 2.
`--inspect-native` and `--validate-native` both validate the input and report
its actual document version and, for a container, its required features and
chunks. `migrationNeeded` is true for accepted raw JSON or when an accepted
container's schema differs from the current writer's selection for its content.
A canonical graph container and a canonical graph-free older container both
report false. Inspecting and validating leave the source bytes alone. Explicit
copy migration retains its existing behavior. Require older readers to refuse
genuine graph containers and raw graph JSON without changing their inputs.

When the graph becomes empty, downgrade through the existing writer only after
all graph-owned links and node references have been removed. The node allocator
may restart after reopening that graph-free file. Preserve its high-water mark
through undo/redo in the live session. Recovery must preserve the floor when a
recoverable edit can restore or refer to a node. The authoritative opening records live in
the graph. Room polygons carry no separate allocator or cached geometry.

## Historical feasibility results

The following results describe the original isolated spike. For the implemented
native workflow use the [F09 checks](../verification/F09-wall-plan.md).

Run the [C++ spike](../../tests/wall_graph_spike/run.sh) against existing Linux
build archives from the same source revision. Use the directory of the existing
build if it differs from `build/dev`. The optional reader probe takes the
absolute path to a trusted schema-35 executable through `SKETCHYUP_PRIOR_CLI`
or a CLI path as its positional argument. With neither supplied it skips.
Both runs use temporary output. [Reader probe](../../tests/wall_graph_spike/check_prior_reader.py)

```sh
bash tests/wall_graph_spike/run.sh build/dev
SKETCHYUP_PRIOR_CLI="$HOME/.local/bin/sketchyup-cli" \
  python3 tests/wall_graph_spike/check_prior_reader.py
```

| Fixture | Measured result |
| --- | --- |
| Mixed-justification angled L | Common seam endpoints (−0.4, −0.2) and (0.15, 0.2) m. Valid solid volumes 4.95 and 1.845 m³. |
| Angled T | Stem cap endpoints (2.15, 0.2) and (1.9, 0.2) m on the left-justified carrier. Valid volumes 2.4 and 1.695 m³. |
| Chained tees | Sliding the upstream station moved the downstream tee from (2.9, 1.2) to (3.21442, 1.31894) m. The initial stem volume was 1.08 m³. Reversing both asymmetric axes and remapping stations preserved the footprints. |
| L-corner move and detach | Moving the shared node changed the volumes to 5.10019 and 1.41524 m³. Detach produced 4.94773 and 0.509117 m³ with 0.867157 m clearance. Each edit updated both walls and retained role IDs and appearance through Undo/Redo. |
| Two-room plan | Five solids total 22.68 m³. Stems meet both carriers at their inner finished faces. One 1 m divider move changes clear areas from 22.04 and 33.64 m² to 27.84 m² each. Native history advances one entry, and the four perimeter body records, including assigned material, retain identity. |
| Detach | Lower tee becomes a free end with 0.25 m clearance. Divider volume drops from 3.48 to 3.33 m³. One native Undo restores the bodies. |
| Through opening and rigid move | R059 creates four reveals for a 1 × 1.2 m window through 0.2 m of wall. Material falls from 3.48 to 3.24 m³. The placement and a native rim vertex each move 1 m. The attachment and cut IDs survive. Native Undo/Redo restores both states. |
| Dedicated hosted reshape | Detaching the lower end shortens the cut divider from 3.24 to 3.09 m³. The opening keeps its station from the new start, moving the component and aligned rim 0.35 m. The prism, rim, reveals, placement and edges retain their IDs. Body and reveal materials, rim edge appearance and perimeter body records survive. One native Undo/Redo restores the old and new states. |
| Floor notch | `cutHostedOpening` refuses a floor-touching door with `OPENING_PROFILE`. A separate core solid subtraction below the floor leaves one valid shell of 2.862 m³ with both the window and 0.9 × 2.1 m notch. |
| Invalid geometry and edits | Acute joins, collapsed joins and axes, an off-carrier tee, a tee over the trimmed side end, undeclared contact, crossing and a window overlap are refused. Generic cut-host replacement still returns `HOST_CHANGED`. The dedicated draft returns `OPENING_PROFILE` when the anchor fits but the window crosses the new end. Native publication returns `HOST_ALIGNMENT` if the edit omits the new component pose. The refusals preserve bodies, attachments, revision and redo. |
| Reader probe | The installed 1.9.0 CLI and the existing local 1.9.0 build both advertise schema 35 and accept retained v26 and v35 containers with `migrationNeeded: false` and retained v3 raw JSON with `migrationNeeded: true`. Both inspection and validation refuse all three synthetic inputs with exit 1. Every input copy stays byte-identical. |

The C++ fixture uses native extrusion, topology and solid measurement,
`Document::apply` and history, component glue and R059 attachment expansion,
through cuts and solid subtraction. The graph solver is fixture code, with
pairwise convex footprint tests and planar inputs. It resolves tee stations in
dependency order and checks 45 geometry refusals, including cyclic dependencies.
Its Undo/Redo operates on native
bodies and hosted state. The rigid move keeps the existing cut surface when the
recomputed local prism agrees within tolerance.

The probe adds `wall-graph-v1`, `nextWallNodeId` and the `json-v36` encoding
label to the v26 manifest and leaves the v26 payload and checksums intact. Both
readers report “Unsupported container field” for the combined mutation. Adding
only `wall-graph-v1` to the v35 manifest isolates the token and produces
“Invalid required features.” Changing only the version of the retained raw v3
JSON to 36 produces “Unsupported document format, version, units or coordinate
system.” These malformed synthetic inputs cover current refusal paths. Refusal
of genuine wall-graph output remains a persistence gate.

The dedicated reshape validates the old materialization against its stored
uncut surface. R059 derives the new cut, attachment and pose on a private
document. The fixture maps the new rim and reveals by source corner and edge
keys, then submits the retained IDs and new uncut surface in one composed edit.
Native publication validates that the re-keyed cut and component pose agree
with the new hosted records. Native history covers geometry and hosted state.

### Mixed door and window on a divider

The [mixed divider fixture](../../tests/wall_graph_spike/spike.cpp) keeps
the R059 window attached and drives a fixture-built floor notch from an R093
door instance. A single native edit moves the divider sideways by 1 m,
shortens it by 0.35 m at the lower tee and widens the door from 0.90 to
1.20 m. Both finished faces have the requested clear width. The wall remains
one closed shell and its volume falls from 2.862 to 2.586 m³. A second door
keeps its 0.90 m default.

Repeated preparation produces the same geometry and poses. Native publication
resolves a jamb label against the complete edit. Undo and Redo restore its
anchor, the two openings, the instance override, floor and reveal identities,
and assigned appearance. The fixture rejects jamb contact, 0.05 m of overlap
with the window and 0.10 m of encroachment past the trimmed tee cap before
publication. A separate malformed pose reaches native publication and fails
with `HOST_ALIGNMENT`. The failures preserve the prior state and redo history.

R059 rejects the floor-touching profile with `OPENING_PROFILE`. Only the
window has a native cutting attachment. The fixture assumes a single changing
wall, fixed thickness and justification, and unchanged topology. Correspondence
for the notch depends on deterministic allocation order. It does not establish
stable source keys after prior ID retirement or changes to the opening set.

## Implementation boundaries

The native graph replaces the fixture-only notch and allocation-order shortcut
above. Its independent materialization check runs on restore and on affected
edits. Ordinary geometry cannot be parented to a wall. A saved graph carries
its allocator high-water mark, so undoing a node allocation may leave the
document dirty even when the visible plan is restored.

The current scope excludes curved and sloped walls, multi-level stacks, mixed
heights, arbitrary junctions, mesh-to-wall inference, general constraint solving
and unrestricted affine editing of wall assemblies. Each wall is a separate
closed shell. A joined plan does not imply model-wide welding.
