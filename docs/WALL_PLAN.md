# Edit two rooms with a shared wall

Use the 1.15 development build for driving dimensions. Keep a separate copy
for older readers. Connected walls require schema 36, and adding a driving
dimension requires schema 37.

## Draw the plan

Open **Draw → Wall plan…** at the model root. In **Draw**, click two points or
enter coordinates. Use **Apply** after each preview. Each application adds one
Undo step. Close the dialog to return to the 3D view.

1. Make a rectangle in metres with corners (0, 0), (10, 0), (10, 6), (0, 6).
   Use 0.2 m centered walls. Click near an existing endpoint to reuse its node.
   Close the last wall on the first node. Two independent points at the same
   coordinates do not create a join.
2. Start a divider on the bottom wall's axis at (4, 0) and end it on the top
   wall's axis at (4, 6). With numeric input, choose a tee at 4 m on the bottom
   carrier and 6 m on the top carrier. The carriers run in opposite directions.
3. Check the Outliner. The two rooms measure **22.04 m²** and **33.64 m²**.
   Their finished depth is 5.8 m. Each room uses its own side of the divider.

## Add an opening and move the divider

Start with a free, unlocked root component that has a rectangular cutting
profile. The interior door and casement window from the bundled assemblies work.
In **Openings**, choose the component, the divider, its side and the opening type.
Station measures to the center from the wall's start. Sill measures up from the
floor. Apply each placement separately.

| Type | Side | Station | Sill | Width | Height |
| --- | --- | ---: | ---: | ---: | ---: |
| Door | Right | 1.5 m | 0 m | 0.9 m | 2.1 m |
| Window | Left | 4 m | 0.8 m | 1 m | 1.2 m |

To resize, select the same placement and change its dimensions. Compatible
width and height inputs update on that placement. Other instances retain their
settings. A door requires a width input and must fit the resulting rigid profile.
A fixed window profile can scale in its own plane. **Detach component** closes
the cut and leaves the component where it was. **Delete component** also removes
the placement.

In **Edit wall**, choose the divider and **Slide divider**. Enter **−1 m**
toward its left. The northbound divider moves east to x = 5 m. Both cuts and
their components move with it. Each room now measures **27.84 m²**. Undo and
Redo restore both sides together. Save and reopen to check the result.

**Move endpoint** preserves the join. **Detach endpoint** requires a new free
position clear of the former neighbor. Open ends appear in the diagnostics.
An opening may not touch another opening, a trimmed end or a tee.

## Link opening positions

In **Draw → Wall plan… → Driving dimensions**, choose the divider. For
**Fixed offset**, place the door 1.5 m from **Wall start**. Apply. Select
the window, use **Opening center**, and choose the door as its driver. Set
the signed offset to +2.5 m and apply again. The window center is now 4 m
from the start. A negative offset from **Wall end** measures back into the wall.

To try **Equal clear spacing**, release the window link and then the door
link. Use Space to check the openings in wall order. With zero extra margins
on a 6 m axis the 0.9 m door and 1 m window leave three gaps of about 1.367 m.
The preview checks the actual trimmed ends and tee junctions. **Release link**
on any group member leaves all its current positions in place. Use **Openings**
to edit stations manually again. Adding a dimension to a sheet only measures
the result.

## Repeat the measured revision

Open a copy of `examples/architecture-plan.sketchyup`. The two rooms, fixed
offsets, furniture and accepted **Revision Plan** sheet are already set up.

1. Slide **Shared Divider** by −1 m as above. Both room areas become 27.84 m².
   The door and window move with their host. A 6 m door would cross a wall end.
   Try that width in the preview and check that the existing cuts remain intact.
2. Select **West Bench**, **Middle Cabinet** and **East Chest**. Choose
   **Edit → Distribute equal gaps…**. Use world X, starting at the bench and
   ending at the chest. The middle cabinet moves 0.125 m east. Each adjacent
   clear gap is 0.375 m. Use **Edit → Check clearance…** to inspect the pairs.
3. In **View → Quantities**, enable **Include architectural quantities**.
   The divider has two openings and a net volume of 2.862 m³. Save a schedule
   with **Pin current room, wall and opening IDs** to track those records.
   Wait for the current quantities to finish before saving. Pinned schedules
   warn about missing IDs and list their filters in JSON and CSV. Unpinned
   schedules follow the current set. Check **Quantity warnings** before
   adding room areas together. A disconnected wall inside a room can prevent
   the room from being measured.
4. On sheet **A-151**, review the revised plan at 1:50. The room width has
   changed from 3800 to 4800 mm. Check the links and accept the changed view
   before normal export. Exporting it as-is records a warning in the PDF
   and leaves acceptance unchanged.

The name-based `examples/architecture-revision.json` supplies the measured
steps to the [automated walkthrough](verification/F10-linked-plan.md). The
runner resolves names against the open model. For a file report alone, run

```sh
sketchyup-cli --input examples/architecture-plan.sketchyup --report plan.json --metrics architecture
sketchyup-cli --input examples/architecture-plan.sketchyup --report plan.csv --metrics architecture
```

Report measurements use the selected document units. Room footprints and
opening stations in the low-level inspection responses use metres. See
[ADR 0191](decisions/0191-driving-dimensions.md) for rule commands, schedule
bindings, and compact client permissions.

## Repeat with the CLI

Run from the source root with the development CLI on PATH. These examples
start from an empty document and show the wall motions without components.

```sh
sketchyup-cli --script examples/wall-plan.json --output initial.sketchyup
sketchyup-cli --input initial.sketchyup --inspect document.describe
sketchyup-cli --input initial.sketchyup --inspect entities.query
sketchyup-cli --input initial.sketchyup --script examples/wall-slide.json --output moved.sketchyup
sketchyup-cli --input moved.sketchyup --inspect document.describe
```

Use the actual IDs in your file. In `entities.query`, `ref.body` identifies a
wall or a placement. The `wall` field gives its directed endpoints, and
`wallOpening` gives a placement's binding. Commands use decimal ID strings and
metres. See the [command reference](TOOL_REFERENCE.md) for `wall.create`,
`wall.move_node`, `wall.detach_end`, `wall.slide`, `wall.opening.set`,
`wall.opening.detach` and `wall.opening.delete`.

In `document.describe`, `data.wallGraph.rooms` gives the ordered XY footprint,
level, net area in square metres and directed wall spans. Openings leave the
room boundary continuous. Use the room ID for comparison across moves. Names
are generated. A split or merge changes the affected boundaries.

## Limits

One plan supports 64 straight walls, 128 nodes and 256 rectangular openings at
a common elevation and height. Corners and tees are supported. Crossing walls,
collinear splices and multiple levels are outside this version. A disconnected
island inside a room produces a diagnostic and suppresses the affected area.
Ordinary solids do not create rooms. The geometry and persistence rules are in
[ADR 0187](decisions/0187-wall-graph.md).
