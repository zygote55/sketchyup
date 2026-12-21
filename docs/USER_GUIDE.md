# SketchyUp user guide

To work on a file with Cursor CLI, use the [MCP connection guide](MCP_CONNECTION.md).
See [Local desktop access](MCP_DESKTOP.md) to grant or revoke inspection for a single open window.

This guide describes SketchyUp 1.16.1. Check the [support matrix](SUPPORT_MATRIX.md)
before choosing an exchange format or relying on a platform configuration, and the
[release notes](RELEASE_NOTES.md) for upgrade notes and known limitations.

For connected walls, driving dimensions and architectural quantities, see [Edit two rooms with a shared wall](WALL_PLAN.md).

## Build a measured solid

Start a new model and focus the viewport. The following keyboard workflow is
covered by the [measured construction fixture](https://github.com/zygote55/sketchyup/blob/6a5a7d1cd43df585bf940facf83b08f138e1f1a9/docs/verification/R084d-keyboard-modeling.md).
These are default shortcuts; saved custom bindings take precedence.

1. Press **R** for Rectangle. Use **F6** to reach Measurements, type `[0,0,0]`,
   and press Enter to set the first corner.
2. In Measurements enter `2m,3m` and press Enter. The rectangle has area **6 m²**.
3. Press **Ctrl+K**, search for the new face, select its result and press Enter.
   Press **P** for Push/Pull, then enter `4m` in Measurements.
4. Inspect the resulting body in Entity info: its envelope is **2 × 3 × 4 m**
   and its volume is **24 m³**. **Ctrl+Z** undoes the extrusion;
   **Ctrl+Shift+Z** restores it. Save with **Ctrl+S**.

Push/pull works on a body of up to 800,000 faces or vertices, the one-body limit, with no
smaller context limit (R117). A push that would take a body over that limit, or that would leave
two coplanar faces overlapping, is refused by name and changes nothing.

Explicit suffixes override the model's display units. Comma-decimal locales use
semicolons between coordinate/dimension values. The numeric keypad's decimal key
always types your locale's decimal separator, whatever its keycap shows, in
Measurements and in numeric fields such as Entity info; the main keyboard's `.`
and `,` are unchanged. Invalid input stays selected
with an explanation. Enter completes accepted numeric input and returns focus
to modeling; Escape cancels the active operation.

**File → Document units** chooses metres, millimetres or feet and inches, and a
display **Precision**. Each precision choice shows a sample in the selected
units. **Full** is the default. It shows the exact trimmed values used before
this setting existed. A fixed precision shows that many decimal places, keeping
trailing zeros (`1.20 m`). For feet and inches it applies to the inches
(`4' 0.6"`). Areas and volumes use the same number of decimals. Changing units
resets precision to Full. Precision changes only what is displayed; geometry,
typed values and editable fields keep their exact values. It is saved with the
model and can be undone. Decimal imperial entry works with any units: `2.5in`,
`1.25ft`, `1.5'` and `3' 4.5"`, or a bare `2.5` (feet) in a feet-and-inches model.

## Align and space placements

Select whole objects and choose **Edit → Align placements…**. Choose a frame, an
axis, and the minimum edge, center or maximum edge. Choose the anchor whose
edge or center will set the position for the other objects. The frame defaults
to the current editing context. You can also select an enclosing context or
the world axes. Once you choose a fixed anchor or end placement, its local
axes become available in the frame list.

For three or more objects, **Edit → Distribute equal gaps…** keeps your
chosen low and high end placements fixed. It spaces the other objects in
order of their original minimum coordinate, using the placement ID to break
ties. Extents use the geometry's coordinates in the chosen frame and include
hidden geometry and descendants. Each move follows the chosen frame axis.
A span too small for the selected widths, a locked object or a hosted
attachment refuses the entire edit. Each successful layout can be undone in
one step.

Scripts use `layout.align` and `layout.distribute` with a frame context ID or
`"0"` for world axes. See the [generated tool reference](TOOL_REFERENCE.md)
for parameters.

## Check solid clearances

In the **Outliner**, select 2–32 whole objects in the active editing context
and choose **Edit → Check clearance…**. Read each pair's classification,
distance and intersection volume. The measurements use the model's units and
display precision. Contact uses the tolerance shown above the list. The
classification can be **Separated**, **Contact**, **Interference**,
**Containment** or **Indeterminate**.

Use **Previous page** and **Next page** to browse the findings. Select a row to
highlight its two objects in the viewport. **A** has a solid outline and **B**
has a dashed outline. If the dialog covers the objects, move it aside to
inspect them. The check preserves the model and its selection. If the model,
selection or workspace changes, run **Check clearance…** again.

Clearance works on supported closed solid bodies. Open shells, group containers
and geometry that exceeds the work limits can produce **Indeterminate**. Open
a group before selecting the individual bodies inside it. The check examines
up to 128 pairs, and later pairs are reported as **Indeterminate** when that
limit is reached. Select fewer bodies to check those pairs.

## Navigate and adapt the interface

**F6 / Shift+F6** cycles window regions. **Ctrl+K** finds commands, objects and
recent files. **Ctrl+Shift+T** toggles the Model panel; in its text controls,
**Ctrl+Alt+Shift+T** creates 3D text. These two actions have different shortcuts.
Outliner supports keyboard navigation, renaming, visibility/locking actions and
undo. Entity info exposes host-computed measurements for the current selection.

Drag the left edge of the sidebar to make it wider or narrower; with the Tray and
Assistant side by side, the handle between them shares width between the two.
**Ctrl+Alt+]** and **Ctrl+Alt+[** (View → Widen sidebar / Narrow sidebar) do the same
in 40 px steps, and double-clicking a handle or View → Reset sidebar width restores the
default. The sidebar keeps at least 240 px, leaves the viewport at least 400 px, and
remembers its width in both Model and Sheets and on the next launch.

In a window narrower than 1100 px (a tiled half screen, for example) the sidebar
collapses to a strip of icons at the right edge: Info, Outliner, Materials, Tags,
History, Assistant and **More panels** (all Model panel tabs). Click an icon, or use
its View command or shortcut (**Ctrl+J** for the Assistant, **Ctrl+Shift+T** for More
panels), to open that panel in a sheet over the viewport; keyboard focus moves into it.
**Esc**, clicking the open panel's icon again or clicking the viewport closes the sheet
and returns focus to where it was. Drag the sheet's left edge to resize it; it shares
its width with the 1100–1500 px side panel. The menu bar becomes one **Menu** button
with the same menus (Alt+F and the other menu keys still open them), and every
shortcut keeps working. Widening the window past 1100 px restores the docked sidebar
on the same tab at its remembered width.

Below 800 px the tool rail shows one group of tools at a time. Its first item is a group
button ("Draw ⌄"); open it (click, or **Enter**, **Space** or **Down** when it has
focus) to choose Select, Draw, Modify, Measure or Camera. Choosing a group shows its
tools and does not change the active tool, and picking a tool by shortcut (**L** for
Line, for example) or from command search switches the rail to that tool's group.
Widening the window past 800 px shows the whole rail again with the same active tool.

Use **View → Interface text size** for 75–200% text independently of display
scaling. Light, Dark and System themes are under View. Navigation preferences
include trackpad gestures, field of view and reduced motion. The
[text-size](decisions/0151-interface-text-size.md) and
[keyboard Outliner](https://github.com/zygote55/sketchyup/blob/6a5a7d1cd43df585bf940facf83b08f138e1f1a9/docs/verification/R084k-keyboard-outliner.md) records identify
the exact checked workflows and their limits.

Find **Keyboard shortcuts** with Ctrl+K. Filter the command list, select an action,
enter the new sequence and choose **Assign**, then **Save**. Conflict messages
explain unavailable combinations. Cancel preserves existing bindings; Reset
defaults is a draft until saved. See [shortcut behavior](decisions/0149-native-shortcut-editor.md).

## Accessibility and keyboard use

This section records what was tested. It is not a conformance claim; accessibility
acceptance is still open (see the [support matrix](SUPPORT_MATRIX.md#runtime-and-services)).
Shortcuts are defaults; saved custom bindings take precedence.

**Without a pointer.**

- **Regions:** F6 / Shift+F6 cycles the Commands button, tool rail, viewport,
  model panel, assistant (when shown) and Measurements.
- **Tool rail:** the rail is one Tab stop that lands on the active tool. Up/Down (or
  Left/Right) move between tools and wrap, Home and End go to the ends, and Enter or
  Space chooses the focused tool. Tools that do not fit are under the last button,
  **More tools**, which opens a menu of them.
- **Commands and objects:** Ctrl+K searches commands, objects, recent files and
  faces typed as `face 1/2` (body/face). Choosing an object selects it.
- **Exact modeling:** choose a drawing tool by its letter and type digits in the viewport;
  they move to Measurements. `[x,y,z]` sets an absolute point, Enter commits and
  Escape cancels. With a first point, Right, Left and Up lock the red, green or blue
  axis, and a typed length then follows it ([fixture](https://github.com/zygote55/sketchyup/blob/4d71fcd0d5eedc612827b644d86cdaaab4bcd98e/docs/verification/R084d-keyboard-modeling.md)).
- **Selecting:** with the Select tool (Space) and viewport focus, Tab / Shift+Tab
  steps through visible entities, Ctrl+A selects all eligible geometry, Enter opens
  the selected group or component and Escape leaves or clears.
- **Outliner:** F6 to the model panel, then arrows or Home choose an entity; F2
  renames, Space hides/shows, Ctrl+Shift+L locks, Enter opens a group, Escape leaves it
  and Ctrl+Z / Ctrl+Shift+Z undo and redo ([workflow](https://github.com/zygote55/sketchyup/blob/4d71fcd0d5eedc612827b644d86cdaaab4bcd98e/docs/verification/R084k-keyboard-outliner.md)).
- **Model panel tabs:** inside a panel page, Ctrl+Tab and Ctrl+Shift+Tab switch tabs
  and move focus into the new page; from the tab bar (Shift+Tab from the page), Left
  and Right switch tabs. Every tab also has a View menu and Ctrl+K command, such as
  **Entity info** or **Outliner**, that shows the panel and focuses that page
  ([record](https://github.com/zygote55/sketchyup/blob/15bcf724be7b17545ca5b8ff562995bca455f9f6/docs/verification/R084s-keyboard-panel-tabs.md)).
- **Exact values:** Entity info (the **Info** tab) shows the selection's bounds, area
  and volume. The AT-SPI check read 8 × 6 × 0.15 m, 100.2 m² and 7.2 m³ for the demo
  slab ([bridge](https://github.com/zygote55/sketchyup/blob/4d71fcd0d5eedc612827b644d86cdaaab4bcd98e/docs/verification/R084l-linux-accessibility-bridge.md)).
- **Shortcuts:** Edit → Keyboard shortcuts…, or Ctrl+K, as described above.
- **Appearance:** View → Interface text size… (75–200%), View → Theme (System, Light,
  Dark) and View → Reduced camera motion. Measured text, selected-text, button, hint
  and breadcrumb-link contrast exceeds 4.5:1 in both themes; this is not a check of
  every state or dialog.
- **Focus:** every focusable control (text fields, buttons, combo and spin boxes,
  check boxes, lists, trees, tabs, the tool rail and the assistant panel) draws a
  1 px accent ring when it has keyboard focus, in both themes; the viewport draws
  a 2 px accent border.

**The 3D viewport.** The viewport is a rendered canvas. Assistive technology finds
it as "3D model viewport" and can read its selection summary, a count such as
"1 face, 2 edges" or "No selection", which updates when the selection changes. While
an assistant preview is focused it describes that preview's world bounds instead. The
canvas exposes no geometry, positions or hover targets, so a screen reader cannot
read the model from it. Names and measurements come from the panels: the
**Selection summary** label (its description adds the selected entity's name,
editing context and face area), the Outliner and Entity info. No interactive
screen-reader session has been run (waived for 1.0, 1.1 and 1.2, [ADR 0161](decisions/0161-m9-hardware-evidence-waiver.md)),
so how a particular reader announces a change is unverified.

Some interactions remain pointer-first:

| Interaction | Keyboard alternative |
| --- | --- |
| Orbit, pan, zoom (drag, wheel, trackpad) | None for orbit, pan or zoom. **1** / **2** / **3** set perspective, top and front, and the View menu or Ctrl+K offers Right, Back, Left, Bottom and Isometric. **Shift+Z** fits the model. Camera → Walk (W A S D or arrows, Q / E height, Esc exits) and Look around (arrows) move the eye. |
| Picking by click or window drag | Tab selection, Ctrl+A, the Outliner and Ctrl+K as above. No keyboard rectangle selection. |
| Snapping to an existing endpoint, midpoint or edge | None. Enter the coordinates instead. Tab cycles inference candidates and Down locks parallel/perpendicular, but both depend on the pointer hovering the geometry. |
| Push/pull by dragging | Select a face, press **P** and type the distance. |
| Move, Rotate, Scale | Measurements accepts `[x,y,z]` pivots, displacements, angles and factors, but no keyboard-only test covers these tools. |
| Follow Me, Intersect, Solid tools, Face orientation | Select the inputs, then press Enter. Not individually tested without a pointer. |
| Paint tool | Clicking a face is required, and Paint disables Measurements. Edit → Set original face color… colors the selection. |
| Freehand | None. Line with typed coordinates draws polylines, not strokes. |

**Known gaps (M9).** These are the support matrix's limits: dialogs, keyboard
layouts and interactive screen-reader workflows are not established.
Tab traversal is checked for the Drawing plane, Keyboard shortcuts, Commands and
Assistant preferences dialogs ([record](https://github.com/zygote55/sketchyup/blob/4d71fcd0d5eedc612827b644d86cdaaab4bcd98e/docs/verification/R084p-dialog-keyboard.md)), not every
dialog. Physical keyboard layouts and input methods are untested, and no Orca,
speech or braille session has been validated. These physical checks, and the physical
checks for displays (a 150% output, hotplug on X11, suspend/resume) and Intel graphics,
were not run for 1.0, 1.1 or 1.2 ([ADR 0161](decisions/0161-m9-hardware-evidence-waiver.md)); AMD discrete-GPU
results are recorded (R082.ii).

## Save, recover and migrate

Save named `.sketchyup` documents explicitly. Longer native opens/saves show a
progress dialog while file work continues. If edits arrive during a save, status
reports that newer edits remain unsaved; save again to record them. See the
[file-operation contract](decisions/0158-responsive-native-file-operations.md).
A successful replacement keeps the
previous valid file as `.sketchyup.bak`. Automatic recovery normally runs every
30 seconds and keeps separate copies. File → Recovery settings changes the
interval; File → Save recovery now retries after a reported failure.

File → Recover work lets you open a verified recovery copy, open the last saved
file, or discard selected recovery data. Recovered work first saves to a new
path. The status distinguishes a verified recovery copy from newer in-memory
edits. See [recovery semantics](decisions/0016-native-recovery.md).

The current document schema is **26**, inside container version **2**; a model
with documentation sheets is schema **27** (see [Documentation sheets](#documentation-sheets)),
and a model with configurable components is schema **28** (see
[Configurable components](#configurable-components)). The CLI
can validate an older file and migrate it to a new destination without replacing
the original:

```
sketchyup-cli --validate-native old.sketchyup
sketchyup-cli --migrate-native old.sketchyup --output migrated.sketchyup
```

The destination must be new. Unknown future formats reject explicitly. See the
[native format contract](decisions/0108-public-native-format.md).

## Documentation sheets

Sheets are new in SketchyUp 1.1.0
([ADR 0163](decisions/0163-documentation-sheets.md) for the records and
[ADR 0164](decisions/0164-sheet-layout-interface.md) for the interface). A sheet
is a drawing page with views of the model's scenes, dimensions, labels, text and
a title block. Editing a page never changes the model. File → Export sheets…
writes the pages to a PDF and File → Print… prints them, both at actual size.

1. **Save the scenes you want to draw.** A plan is a Top orthographic scene, an
   elevation a Front, Back, Left or Right orthographic scene; a perspective
   scene gives an illustration that is not to scale.
2. **Switch to Sheets** with the **Model | Sheets** switch in the header, View →
   Sheets workspace, or **Ctrl+Alt+S**. Press it again to return to Model.
3. **Create a page** with **+ Page** below the canvas or **Ctrl+Shift+N**. A new
   page is A3 landscape. Ctrl+PgUp and Ctrl+PgDn change pages; the Pages
   section of the Tray lists them, and F2 there renames one.
4. **Add a title block** with Insert → Title block. It sits in the bottom-right
   corner of the margin. Select it, press Enter and type the project, then Tab to
   the drawing title; Enter finishes. Date and revision are in Entity info, with
   the page's sheet number. The page number and the scale fill in by themselves.
   Later pages made with + Page copy the current page's title block.
5. **Place a view.** Press **W**. The Tray shows **New model view**: choose a
   scene and a scale, then drag a frame on the page, or point and type a size
   such as `200,150` (millimetres) and press Enter. Move a view by dragging it or
   with the arrow keys (1 mm; Shift for 10 mm), crop it with its handles, and
   type `1:100` while it is selected to change its scale. Enter opens edit-view
   to pan and zoom what the frame shows; Done or Esc leaves it.
6. **Dimension.** Press **D**, click two model points in one view, then click
   (or type) the offset. The value is measured from the model at the view's
   scale. With nothing selected, Entity info sets the page's dimension unit and
   decimals; the default is whole millimetres without a unit.
7. **Label and text.** Press **K**, click a model point in a view (or anywhere
   on the paper), then click where the text goes and type; Esc finishes. Press
   **X** and click to add text. Enter edits a selected text in place.
8. **Accept changes.** When the model changes, affected views show an amber
   **⟳ Changed** chip; dimensions already show the new values. Select a view and
   press **U** to accept it, or choose **Accept all** in the References section
   or the Page menu. A view whose scene was deleted is **Broken**: its card offers
   **Choose scene…**, which relinks it and keeps its frame and scale.
9. **Reattach.** A missing model point turns a dimension or label red.
   **[Missing reference]** means the old target is gone. **[Ambiguous reference]**
   means the edit left more than one possible interpretation of the original
   reference. Inserting, removing or reordering doors can change the ends of a
   floor edge even when the edge keeps its ID. Check the intended span before
   accepting a replacement. Select the broken item and choose **Reattach** in
   Entity info. Press Enter to accept the proposed point or click another point.
   For wall geometry and labels on deleted components, the search starts at
   the last resolved model point. If you move a door and then delete it, the
   red mark stays where the door was just before deletion. Undo restores the
   live link. If the view cannot project the point, the mark uses its saved
   paper position until the view is repaired.
10. **Export a PDF.** Choose File → **Export sheets…** (in Model too, once the
    model has pages). Pick **All**, the **Current page** or a **Range** such as
    `A-101–A-301` (sheet numbers, or page positions such as `1, 3–4`), and the
    file with **Choose…**. **Checked before publishing** lists what the export
    will do, and updates as you change the options or the model:
    - a **broken view** blocks the export. **Go to view** closes the dialog and
      selects it; or tick "Export it as an empty, labelled frame";
    - **changed views** block it too. **Review and accept** selects the first
      one, so you can look at it and press **U**; or tick "Export them as they
      are now", and the export report names them;
    - a **font that is not installed** names its replacement; **Choose another
      font** selects the text and its Font field;
    - the measured scales, and the perspective or rendered views, which are drawn
      as images at 300 dpi.

    **Export PDF** works once nothing blocks. It writes a new file and never
    replaces one; if it fails, nothing is written. Each page is its own paper size,
    text stays real (it can be selected and searched), and lines stay vector. The
    report that follows lists the file, the pages and any views exported as they
    are now or as empty frames. **Show the reconciliation report (JSON)** shows
    the full record, which is also attached to the PDF as
    `sheet-export-report.json`.
11. **Print.** File → **Print…** in Sheets runs the same checks. **Choose…** next
    to the printer opens the system print dialog for the printer, the paper and
    the pages. Every page prints at 100% from the paper's top-left corner and is
    never scaled to fit, so measurements on paper match the scale. A page larger
    than the paper is cut off at its edge, and the dialog warns before you print;
    choose larger paper to print it whole. Set the printer itself to print at
    actual size if it offers its own scaling.

Every page operation is one undo step in the same history as model edits, so
Ctrl+Z in Sheets can step back into a model edit; the History section shows
what the next undo is.
Without a pointer, the Pages tree selects views and items, Tab cycles them on the
canvas, typed values in Measurements place and move them, and Entity info edits
every value.

**Files with sheets and SketchyUp 1.0.x.** A model with no pages is still saved as
schema **26**, which SketchyUp 1.0.x opens. Adding a page saves it as schema
**27**. SketchyUp 1.0.x refuses a schema-27 file with "Unsupported container
field" and leaves it unchanged; it does not open the model without its sheets.
Deleting every page saves the model as schema 26 again. To share a model with
someone on 1.0.x, save a copy, delete its pages, and save the copy. Schema 27 is
fixed from 1.1.0, the first release that writes it; files with sheets from a
development build before 1.1.0 may need to be re-created.

## Configurable components

Configurable components are new in SketchyUp 1.2.0
([ADR 0165](decisions/0165-constrained-component-parameters.md) for the parameters and
formulas, [ADR 0166](decisions/0166-configurable-component-interface.md) for the
interface). A component definition can have named **parameters**, such as a width or a
shelf count, and **drivers** that tie them to its parts. Each placement keeps its own
values, and its geometry is regenerated from the definition. At the default values a
placement shows exactly the definition's own geometry. A wider Tray helps here: drag
the sidebar's edge or press **Ctrl+Alt+]** (see
[Navigate and adapt the interface](#navigate-and-adapt-the-interface)).

**Change a placement's values.** Select one placement of a configurable component.
**Parameters · this placement** in the Tray's Info tab lists its values; the header
counts the overridden ones. Each row says where its value comes from ("Override ·
default 900 mm", "Default", "Derived · width - 60 mm", "From *parent*") and its bounds.
Type a value as in the Measurements box (`1.2m`, `1200`, `3'11"`; the document unit when
none is given). It is checked as you type and applied with Enter or when focus leaves
the field; Esc restores the stored value. A value outside its bounds is refused with a
sentence such as "2.6 m is above the maximum, 2.4 m. Nothing was changed."; it is never
clamped. **↺** next to an overridden value, or **Ctrl+Backspace** in an unchanged field,
resets that value; **Reset all** resets them all. Each change is one Undo step. With the
Select tool, the Measurements box shows and sets the parameter you last focused; reach
it with F6, Tab or a click, because digits typed in the canvas are view shortcuts.
Derived values and the values of a nested placement are read-only.

**Author the definition.** Open the component (Enter, double-click, Edit → Edit selected
context or **Edit definition…**). The banner says you are editing the shared definition
at its default values, and **Close definition** (Esc) leaves. The Info tab then adds:

- **Parameters · definition**: **+ Parameter** adds one, choosing its type (length,
  area, angle, number, count, yes/no or choice) and whether it is an input with a
  default or a derived formula. Select a row to edit its label, name, default or
  formula, bounds, step and options; Enter applies and Esc cancels. F2 renames, Delete
  removes (refused while a formula or driver still uses it), Alt+Up and Alt+Down
  reorder. Changing a default reshapes the definition and keeps each placement's own
  values.
- **Drivers**: select a part inside the definition and press **Shift+D** (Add driver,
  also in the Component menu and as **+ Driver**). Only the kinds that part accepts are
  offered: **Stretch** (the points past a plane move by the change in value),
  **Position**, **Rotation**, **Visibility**, **Repeat** (copies along an axis, up to
  1,000) and **Child parameter** (a nested component's value). Each axis shows its
  colour and its letter. For a stretch, drag the dashed plane in the viewport (it snaps
  to the part's points; Alt turns snapping off) or type **Plane at**; the form counts
  the points that will move. Enter or **Add** applies.
- **Formula fields** accept the definition's parameter names, numbers with `mm`, `cm`,
  `m`, `in`, `ft`, `deg` or `rad`, arithmetic, comparisons, `and`, `or`, `not`, and
  functions such as `if`, `min`, `max`, `clamp`, `round` and `sqrt`. They are checked as
  you type; an error marks the character and says what is wrong, and a missing unit
  offers a fix ("Use 120 mm"). The model keeps the last valid formula until you fix it.
- **The Preview strip** under the banner takes other values and shows the regenerated
  shape as a ghost. Nothing changes until you apply a value elsewhere; **Back to
  defaults** clears it.

A change to a default, formula or driver regenerates every placement in the same edit
and keeps the open context, the selection and materials. If you edit a part that a
driver acts on, an amber strip says the driver now starts from a changed shape:
**Rebind** accepts the new shape and **Undo** reverts the edit. The Drivers list keeps
the **Changed** state until you rebind. Painting a part changes no shape, so its drivers
stay bound.

**A placement that has its own values.** Opening a placement whose values differ from
the defaults asks how to continue:

- **Edit definition at defaults** (the default) resets the placement for as long as the
  definition is open, so you edit the shared shape, and restores its values when you
  close it. If you changed nothing, closing leaves no History entry; otherwise there are
  two ("Edit *Definition* at defaults" and "Restore *placement* values"). A value the
  changed definition no longer accepts is left out, and the status bar names it.
- **Make unique and edit** makes a copy of the definition for this placement alone,
  with its current values as the copy's defaults, and opens the copy.
- **Cancel** (Esc) changes nothing.

A nested placement whose values come from its parent offers only Make unique and edit.

**Place an assembly.** The **Components** tab in the Tray (View → Components) lists
six assemblies that ship with SketchyUp: interior door, casement window, dining table,
bookshelf, base cabinet and straight stair. Choose one (arrow keys and Enter, or a
click), set its values in the form (**Use defaults** resets them), and click to place
it; the status bar says what to click, and Esc cancels. Click a wall face to place a
door or window: it snaps to the face under the pointer, moving in whole millimetres, its
opening is cut in the same step, and changing its width later re-cuts the opening. With
a face already selected, Enter places it at the face's centre. The Measurements box
places by typing instead: `[x,y,z]` for furniture, or, for a door or window on the
selected (or hovered) face, an anchor `[x,y,z]` in the wall's own coordinates or one
inset length. Typing again right after placing moves it within the same step. Placing an assembly that is already in the model
reuses its definition, so every door is one definition with its own values. The
assemblies are MIT-licensed project content with no third-party models, textures or
fonts.

**Limits.** Formulas are one-way: editing geometry never changes a parameter, and a
formula reads only its own definition's parameters. SketchUp Dynamic Components are not
converted into parameters; their attributes are read as read-only properties of a `.skp` import (see
[Importing .skp files](#importing-skp-files)). In 1.16 the [assistant](#use-the-assistant) can preview a parameter override
for one placement. MCP clients and the transaction APIs also support definition editing (`component_parameter.*` operations and
`component_parameters.*` queries in the [tool reference](TOOL_REFERENCE.md)).

**Files with parameters and older releases.** A model with no configurable component is
saved as schema **26**, or **27** with sheets, which SketchyUp 1.1.x opens. Adding a
parameter saves it as schema **28**. SketchyUp 1.1.x and 1.0.x refuse a schema-28 file
with "Unsupported container field" and leave it unchanged. Removing every parameter and
driver saves the model as schema 26 or 27 again. Schema 28 is fixed from 1.2.0, the first
release that writes it; files with parameters from a development build before 1.2.0 may
need to be re-created.

## Use the assistant

Open **View → Assistant** or press **Ctrl+J**. Preferences offers the implemented
OpenAI connections and an experimental numeric-loopback Ollama adapter. The
supported provider for 1.16.1 is OpenAI. Choose **Continue with
ChatGPT** to sign in with a ChatGPT plan (the subscription that includes Codex;
SketchyUp does not use the Codex tool or its credentials). The local adapter is
experimental and is not a 1.0 requirement ([provider scope](decisions/0160-provider-scope-for-1-0.md)).
Choose an explicit model from the configured connection. Credential setup uses the OS
credential facility; ordinary modeling and saving work without a provider.

**New in 1.16.0.** The assistant can request counts,
areas and solid volumes from the model or a private preview. Upgrading
from 1.15 requires a new OpenAI consent decision. The provider may receive
quantities even when you have no selection attached. Loading a tool group
does not grant permission to delete objects or edit shared definitions.

For a configurable component, check **Preview one placement override**
before sending. Parameter values may go to the provider. Identify the
placement in your request, for example “Change the cabinet farther east
to three shelves and leave the other cabinet alone.” Check the proposed
values and both placements. This permission lasts for one request and
always requires **Apply**, even if you selected **Apply directly**.
**Discard** leaves the model unchanged. You can undo an applied change.

Review the context disclosure before sending a model. **Preview first** shows
proposed changes and host-measured information. Check the target objects and
dimensions, then Apply or Discard. Applying is one undoable edit. A manual edit
makes an older proposal stale. An unknown commit outcome must be reconciled
before further editing or saving.

Model prose is not the measurement oracle. The [agent guide](AI_MODELING.md),
[tool reference](TOOL_REFERENCE.md) and [frozen provider corpus](https://github.com/zygote55/sketchyup/blob/6a5a7d1cd43df585bf940facf83b08f138e1f1a9/docs/verification/R086a-frozen-provider-corpus.md)
describe the supported commands and evaluation boundary. Use the sheet editor for drawing sheets and Entity info for definition
defaults. The built-in assistant cannot publish files or change schedules. The retained local
CPU profile is experimental, with no quality guarantee, automatic model download
or cloud fallback.

**Remove unused definitions, materials and assets (scripting and MCP).** A scripted model that
places a part several times leaves the earlier attempts behind. `component.delete_definition`
removes one component definition that nothing places, nests or identifies as a library assembly.
If something still uses it, the command refuses and names the placements, the definitions that
nest it, or the assembly. Its result lists `nowUnused`, the definitions that the removal left
unused; they stay until you delete them too. `document.purge_unused` removes every unused
definition, material and asset in one undo step. Set `dryRun` to `true` to see the same lists
without changing the model:

```json
{"command": "component.delete_definition", "definition": "12"}
{"command": "document.purge_unused", "dryRun": true}
```

**Large scripted edits (scripting and MCP).** A transaction stages its whole edit in memory, within a
1 GiB staging budget (128 MiB before R115). An edit that moves or rewrites very many dense bodies at once can
still exceed it, and the transaction is refused with "Proposal exceeds the retained staging budget"; nothing
changes. Split a bulk scripted edit into several transactions, and check each commit before you send the next.
A component definition is limited to 800,000 faces, vertices or wires and 2,400,000 edges (R115), and the undo
budget is 4 GiB, so one edit to a definition at that size fits it.

## Exchange and present a model

Use File import/export commands for GLB/glTF, OBJ/MTL, STL or the documented 2D
DXF subset. `.skp` files import too, as described in [Importing .skp files](#importing-skp-files). Review conversion notices before relying on geometry, units, axes,
materials or hierarchy. Imported content becomes an unsaved native model; Save
chooses its native destination. Keep multi-file OBJ/MTL/image packages together.
Use the [format matrix](SUPPORT_MATRIX.md#exchange-boundaries) for losses and limits.

**Export limits.** A GLB export writes up to 4,800,000 visible modelling faces, with a binary of up to 2 GiB and a
manifest of up to 1.5 GiB (R115; 600,000 faces and a 192 MiB manifest before). The exports, renders and library inserts
that take a read snapshot share one budget of 4 GiB of document data (512 MiB before R115). A model over the budget is
refused by name, and nothing is written. A model with per-face colours or texture mappings can exceed it at the model limits; it still opens and saves,
and its exports refuse ([release notes](RELEASE_NOTES.md#180), D-100).

**Format limits.** An export takes the model's limits: up to 4,800,000 faces and 7,200,000 edges, placements
included, in OBJ, STL (binary and ASCII), GLB and, for a planar model, DXF. An import takes the document's
limits for distinct geometry: up to 2,400,000 faces, vertices and wires and 7,200,000 edges. A file over a limit
is refused by name, with the count and the limit, and nothing is created. A GLB export writes up to 14,400,000
triangles, because a face with different front and back appearances writes its triangles twice. A glTF mesh used by
one node imports as that node's group, with its bodies inside it and no component definition, so a GLB that
SketchyUp exported from a model of more than 4,096 bodies imports again (R119, D-108). A glTF mesh used by several
nodes is one component definition, charged once as distinct geometry and again for each placement. A file with more
than 4,096 such meshes is refused by name, with the count, and nothing is created.

A mesh over 800,000 faces or vertices (one body) imports as several bodies, named "Name (2)", "Name (3)" and so on,
rather than being refused. The import report lists the splits under `bodySplits`. Shading does not carry
across a split: the faces on either side share no vertices, so an edge on the split is not smooth. A DXF
polyline is split the same way, and a DXF file has at most 10,000 entities, one body each.

STEP export writes at most 512 MiB (R115; 256 MiB before). A model of distinct geometry that writes more is
refused by name. Before R115, R113 measured 150,000 distinct faces at 167 MB, and 300,000 distinct faces above
256 MiB, which were refused ([D-102](verification/R089a-defect-triage.md), [R113](PR_ROADMAP.md#r113)); the result
at 512 MiB is in [R115](verification/R115-raised-limits.md). Instances of one definition share its geometry in a
STEP file, so a model placed many times exports at its distinct size. Before R115, IFC export wrote 300,000
distinct faces (15 MB) and the placed model at 600,000 faces (30 MB).

**File → Export measured PDF/SVG** exports an orthographic drawing with explicit
page size and scale. Technical lines produce vector geometry; current appearance
is identified as raster content. Print at actual size to preserve the requested
scale. The editing model and camera remain unchanged.

**Camera → Render** uses an optional installed Blender executable and an immutable
captured model. Results identify their source revision. Save image as writes the
PNG separately from model Save. Jobs supports cancellation, retained results and
explicit retries. Open scene in Blender produces a one-way `.blend` handoff.
Scene animation exports a bounded PNG sequence and timing manifest; it does not
encode a movie or resume an interrupted sequence automatically.

## IFC import and export

IFC support covers the building subset of three schemas for import, and IFC4 for export. Both
directions are limited to what the report states: read the report for every file. The
[format matrix](SUPPORT_MATRIX.md#exchange-boundaries) has the claimed schemas and directions.

**File → Import IFC…** reads an `.ifc` file of schema `IFC2X3`, `IFC4` (IFC4 ADD2 TC1) or
`IFC4X3_ADD2` (IFC 4.3.2.0). It keeps the spatial structure (project, site, building, storey and
space), the elements that have a body, their properties and quantities, materials and colours, and
the object classification with its URI. The result is a new unsaved model; the source file is not
changed, and the whole import is one undo step. Before the import starts, the dialog states the
unit, the spaces choice, the georeference choice and the maximum deviation.

- **Units.** A file must declare a length unit: a metre with an SI prefix, an inch, a foot, a yard or a
  US survey foot. A furlong is refused. A file without a length unit is refused unless you choose one
  in the dialog (or pass `--length-unit`); the choice is reported.
- **Georeference.** A map conversion with no rotation sets the site origin, and the report says so.
  A rotated conversion keeps the project axes, unless the georeference choice in the dialog (or
  `sketchyup-cli --import-ifc ... --ifc-georef grid`) turns the model to the map grid. A map unit that
  is not the metre (US survey feet, for example), several conversions and several model contexts are
  reported and not georeferenced.
  A world coordinate system that is not the identity refuses the file.
- **Limits.** A file over 1 GiB, or with more than 16,000,000 entities, is refused with the limit
  named (R115; 128 MiB and 2,000,000 before). A model over the document limits (2,400,000 unique vertices or faces, 80,000
  bodies, from R115) imports partly, and the report names the elements left out. A model of about 10,000 bodies imports in about 12 s; that is an accepted limit (2026-10-28), unchanged in 1.5.0. Geometry more than 1,000,000 m from the
  origin is refused.
- **Not imported.** Advanced breps, NURBS, CSG, swept solids, revolutions and parametric profiles may
  produce geometry, but they are not claimed; check the report. IFC 4.3 infrastructure (alignments,
  linear placement, rail, road, bridge and tunnel) is reported, not imported. Elements whose placement
  cannot be composed, and elements in a cycle, are not imported and are located in the report.
- **What the report names.** The report counts every entity as converted to geometry, kept as
  structure and metadata, or omitted. The command line's report lists the omitted entities by IFC
  class, and the elements not imported by class and reason. For example, `IfcGrid` and `IfcRelNests`
  are counted as omitted, and `IfcAnnotation` and `IfcVirtualElement` are not imported, with the reason
  `unsupportedClass`.
- **Loss.** Geometry arrives as meshes: planar faces are merged where they are flat, and curved or
  tessellated surfaces keep their facets. Openings the library could not cut are shown hidden, on
  the tag `IFC Opening`, and the report says so. Relationships are kept where the report says so: the
  spatial tree, groups, systems and zones, materials, layers and classification. Everything else is
  counted as omitted. Check the report before you rely on imported dimensions or materials.

**File → Export IFC…** writes an IFC4 (IFC4 ADD2 TC1) file of the open model. No other IFC schema is
written, and the file is not a buildingSMART certified view: it declares no view definition. It passes the buildingSMART rules run locally and `ifcopenshell.validate`; it has not been checked by buildingSMART's hosted validation service.

- **What is written.** The spatial structure (project, site, building, storey and space), groups as
  assemblies, bodies as tessellated face sets, materials and colours, properties, and hidden state.
  A site origin is written as the map conversion only when its label is an authority code such as
  `EPSG:32760`; otherwise the export says the georeference is not written.
- **What is not written.** The dialog lists each kind before anything is written. Terrain, reference
  images, guides, loose edges, curves, annotations, sections, scenes, sheets, component parameters and
  textures are not written. Native history and topology do not appear in IFC.
- **Loss.** Importing the exported file gives back the same bodies, with vertices within 1e-9 m, the
  same hierarchy and the same properties. Face counts can differ by a few faces on a second import.
  No other program's reading is promised.
- **The file is new.** Export never replaces an existing file; choose a new name.

## STEP import and export

**File → Import STEP…** reads a STEP file into a new, unsaved model, and **File → Export STEP…**
writes the open model to a new STEP file. The source file is never modified, and an export never
replaces an existing file: a name that already exists is refused before anything is written. The
command line does the same work: `sketchyup-cli --import-step FILE.step --output MODEL.sketchyup`
imports (without `--output` it only checks the file and prints the report), and
`sketchyup-cli --input MODEL.sketchyup --export-step FILE.step --step-schema ap203` exports (AP214 is
the default). Both run through the optional `sketchyup-ifc` package. Without it, the menu item says
the helper is not installed, and nothing is read or written.

**Schemas.** Import reads AP203 and AP214. AP242 is read on a best-effort basis: the geometry the
translator reads comes across, and the product and GD&T content it does not read is counted in the
report and not imported. Export writes AP214 (the default) and AP203. AP242 is never written; a
request for it is refused.

**Units.** A unit is never guessed. A file that declares its length unit is converted, and the
report names the unit and the factor. A file that declares no unit is refused unless you choose one
(the Unit field of the import dialog, or `--step-length-unit` with mm, cm, m, in or ft). An export
writes millimetres and says so in its report.

**What comes across.**

- Both ways: the assembly structure as groups; names (a name longer than 2,048 bytes is cut, with a
  notice on import); flat colours; layers as the layer name; and hidden parts, which stay hidden.
- Import: a product that is repeated becomes one component with several placed instances. A layer
  becomes the `step.Layer` property on each body, and a body the file hides comes in hidden. A
  product with no colour takes the default grey, with a notice. Each body records the file's digest
  and schema, so it can be traced back to its source.
- Export: elements that share a mesh, a name, a layer and a visibility become one part with several
  occurrences. A face whose boundary does not close is written one triangle at a time, and the
  report counts it.
- Not carried either way: a layer's own on/off switch (the bodies on it keep their own hidden
  state), material names and opacity, textures, guides, text, dimensions, sections, scenes, sheets,
  edges and curves that are not part of a face, and the site origin with its coordinate system. The
  export report lists what was not written, with counts where the count is known.

**Loss of editability.** Imported B-rep faces become planar faces. Each solid is tessellated into a
mesh of flat faces, not B-splines or parametric surfaces. A curved (NURBS or B-spline) surface cannot
be edited as a curve in SketchyUp: you edit the flat faces it becomes, as you edit any mesh. An
export writes the mesh only, so the original NURBS or parametric definition is not kept in the round
trip. The import dialog and the import report say the same.

**Limits.** Import refuses a file over 1 GiB before the helper starts (R115; 128 MiB before). The helper may run
for 120 seconds by default (`--step-deadline` changes that, up to an hour). Import converts at most 10,000,000
triangles in total and 1,600,000 per element (R115; 1,000,000 and 100,000 before). A document holds at most
2,400,000 faces of unique geometry, and a curved surface becomes one face per triangle; the bodies that would go
over the limits are left out and reported as not imported. An export writes into a 512 MiB file and is refused
above it (R115; 256 MiB before). The export helper keeps its 4 GiB address-space cap.

The measured sizes below are from R113, before R115. They show the bound's effect, and the R115 result at 512 MiB
is in [R115](verification/R115-raised-limits.md). About 2.4 KB per triangle face for a model of triangle faces, and about
0.9 KB per triangle for large flat faces. In R113 a model of closed spheres measured about 1.1 KB per triangle (167 MB
for 150,000 triangles), and a model of 300,000 distinct triangles wrote more than 256 MiB and was refused. The export
dialog's size note appears above 200,000 triangles, before a model of triangle faces reaches the limit.

**Speed and crashes.** In 1.5.0, importing a 100-sphere model with a new native file takes about 10.2 s (10.17 s measured) against a 10 s budget, and about 6.9 s without a file. Exporting a 90,954-face model takes about 10 s (9.96 s measured) against a 5 s budget. The owner accepted both misses as limits (2026-10-28). A STEP file whose tessellation crashes the helper or overruns its limits is restarted without the part it stopped on, up to three times, and the import names that part. A file that a sandbox kill stops, or that stops before tessellation, is still refused whole, and the model is unchanged. A file over 2,000,000 entities is refused before any transfer.

**Fixes in this release (PRs #510 and #511).** A bad solid's surfaces are no longer imported into another part's body. Problems are located in the import report, PMI and GD&T are counted and reported, and parts nested too deeply are counted.

## Importing .skp files

**File → Import .skp file…** opens a SketchUp model as a new, unsaved SketchyUp model. Choose
the file; there are no options to set. The file is read by a separate helper process,
`sketchyup-skp-worker`, with a progress sheet and Cancel. A file that cannot be imported is refused
and nothing is created. The report lists what came across, what did not and anything that needs
your attention; **Show .skp import report…** shows it again. The .skp file itself is never
changed, and Save chooses where the new model goes.

On the command line, `sketchyup-cli --import-skp FILE.skp` validates the file and prints the report
as JSON. Add `--output NEW.sketchyup` to write a native file, and `--skp-deadline SECONDS` (1 to 3600,
default 120) to allow the helper more or less time.

### Versions

| SketchUp that saved the file | Import |
|---|---|
| 2024 | **Supported.** One 2024 model was tested. Other 2021-and-later versions use the same container and are untested. Files from SketchUp 2025 and later are read and labelled "newer than tested" in the report |
| 2013 to 2020 | **Best effort**, labelled as such in the report, and tested only with synthetic files. These files use an older container that the reader handles less completely. Some of them cannot be read: one cause is a text label the reader fails on (OpenSKP issue 442), and the cause of the 2017 to 2020 failures is not yet known. A file it cannot read is refused with the advice below; it is never imported in part |
| Before 2013 | **Refused:** "This SketchUp file is from before 2013. Save it from SketchUp 2021 or later and try again." |

If a file is refused, save it again from SketchUp 2021 or later and import that copy.

### What comes across

- Faces with their holes, with the same outline and orientation as in SketchUp, and their front and
  back materials.
- Edges with their hidden, soft and smooth flags. A loose edge comes across as a wire.
- Components and their instances. Instances of one component share one definition, so editing the
  component changes every instance.
- Layers, as tags of the same name. Hidden layers stay hidden. The default layer (Layer0) becomes
  the Untagged tag.
- Materials with their colour and opacity, and their textures. A texture image in PNG or JPEG form is
  kept; any other image format is converted to PNG. Textures are tested with synthetic PNG files only.
- The names of components, groups, instances and materials.
- Attributes, as properties named `skp.<dictionary>.<key>`. Only text, number and yes/no values come
  across.
- Dynamic Component attributes (the `dynamic_attributes` dictionary), at instance and definition level,
  as read-only properties. A length is stored in metres. These are tested on synthetic files written by OpenSKP's writer; no SketchUp file with Dynamic Components has been tested. A definition's values reach each of its
  placements, and a placement's own value for the same key wins. Formulas and the `onClick` script come
  across as text: they are shown, never evaluated or run.

Geometry is converted from inches to metres. The file's unit setting is shown in the report, and it
does not change the size of the model.

### What does not come across

- **Groups** come across as components that are used once. The file format does not mark a group in
  the data the reader gets, so the result is a component, not a native group.
- **Scenes, styles, section planes, text, dimensions, guides (construction lines and points) and the
  camera** are not imported. The report counts what was left out.
- **Dynamic-component formulas and behaviour** are not run. A component with `Copies` comes across as one
  placement. The report counts each formula, each `onClick` script and each placement with `Copies`.
- **Live Components.** The import makes no call to any Trimble service, and a Live Component's
  configuration is not available offline. The file does not mark a Live Component, so the report does not
  identify one. Its geometry and attributes come across like any other component's.
- **A face the native model refuses** is left out and counted in the report under "Faces the native
  model refuses". These are faces that are not flat, that cross themselves, that collapse, or whose
  outline touches itself.
- **Attributes** that are not text, number or yes/no values, or that are over the property limits.
- **Export.** SketchyUp does not write .skp files.

### Limits

- The file: 2 GiB at most (R115; 256 MiB before). A larger file is refused before the helper starts.
- The helper: 8 GiB of address space (R115; 4 GiB before), 480 seconds of CPU time, 8 GiB of output, and the time
  allowance above. A package over 2 GiB is refused. A helper that goes over one of these limits stops, and nothing is created.
- The model: one body of up to 800,000 faces or vertices and 2,400,000 edges (R115). A file's mesh over that
  continues in the next body (named "Name (2)", and so on) and is reported under `bodySplits`, as described
  under [Format limits](#exchange-and-present-a-model); shading does not carry across the split. One component
  of up to 800,000 faces, vertices or wires and 2,400,000 edges. A component over those limits is left out and
  reported, and the rest of the model comes across. The document also takes at most 80,000 distinct (R115; 10,000 before)
  geometry records, 2,400,000 faces, vertices and wires and 7,200,000 edges of distinct geometry (a component
  counts once), 4,800,000 faces after placement and 1,024 materials, and 4,096 component definitions besides
  its root (1,024 before R117). Definitions beyond the 4,096th are left out and counted in the notices
  ("definitionLimit"), and so are the placements of them.
- Textures: an image over 8,192 by 8,192 pixels is not imported, and the report says so (R115; 4,096 before).
- Nesting: components nested more than 64 levels deep are left out and reported.

**Fixes in this release (R102.f, PR #513).** A helper run with its output on `/dev/null` is no longer ended by its own sandbox. A large file is hashed in linear time, so it no longer risks the helper's 120 second deadline. The "newer than tested" label applies to files from SketchUp 2025 and later.

### Trademarks

SketchUp is a trademark of Trimble Inc. SketchyUp is not affiliated with or endorsed by Trimble Inc.
The reader is OpenSKP, an independent open-source implementation (MIT licence) that was built by
studying the file format. It is not affiliated with or endorsed by Trimble either, so some files may
not import exactly as they look in SketchUp.

Dynamic Components and Live Components are Trimble's terms. SketchyUp is not affiliated with or endorsed by
Trimble for them either.

**File → Asset catalogs…** lists the `.sketchycat` catalogs in the catalogs folder, and any catalog
you open with **Open catalog file…**. Pick entries and **Insert** places them at the model's origin,
as one undo step. An entry that cannot be inserted says why: a template opens as a new model, and no
command does that yet; an entry whose texture is missing or does not match its checksum is refused,
and nothing from that catalog is inserted with it. A refused insert opens a report that names the
entry and the dependency. **Choose folder…** changes the folder the dialog lists, and the choice is
remembered. The MCP server and the command line still read only the default catalogs folder.
**File → Export asset catalog…** writes the components, materials and style you choose to a new
`.sketchycat` file. An existing file is never replaced, and the model is not changed.

## Getting models from online libraries

SketchyUp does not connect to any online model library. It does not search one, sign in to one or
download from one. To use a model from a library, download the file yourself in a browser, then
import it. The import makes a new, unsaved model, and the downloaded file is never changed.

### The 3D Warehouse website

The 3D Warehouse website is run by Trimble Inc. SketchyUp is not affiliated with or endorsed by
Trimble Inc. The 3D Warehouse website is named here only to say where to find models.

1. Open the model's page on the 3D Warehouse website in your browser. Sign in to your own account if
   the download needs it. The Download Policy on the 3D Warehouse website sets a daily download limit for
   each plan.
   SketchyUp does not set it, and it does not count your downloads.
2. If the page offers a choice of formats, choose one in the table below. The download may arrive as
   a ZIP archive.
3. If it is a ZIP archive, extract it first, in your file manager. SketchyUp refuses a ZIP archive and
   does not extract it for you. Then import the model file inside it.
4. Import the file from the File menu entry for its type.

| File | In this version |
|---|---|
| `.skp` | Imported with a conversion report, from File › Import .skp file…. The versions it reads are in [the .skp section](#importing-skp-files). |
| `.glb`, `.gltf` | Imported with a conversion report, from File › Import GLB/glTF… |
| `.obj`, `.stl`, `.dxf`, `.ifc`, `.step` | Imported with their own reports, from their File › Import entries. |
| `.zip` | Refused, with the advice to extract the archive and import the file inside it. |
| `.dae` (COLLADA) | Refused, with the reason. Where the page offers a newer `.skp` version of the model, download that instead. |
| `.usdz`, `.fbx` | Refused, with the reason. Where the source offers a glTF or GLB version of the model, download that instead. |

Every import shows a report. A `.skp` report gives the format version and container, the file's
SHA-256, the units, the counts of what came across, the notices, and a plain line for a file read
best effort. A glTF or GLB report gives the triangle, instance and camera counts, the unit and axis
conversion, what was kept, and a notice for each loss. Nothing is dropped without a notice.

**Trademarks.** SketchUp is a trademark of Trimble Inc. SketchyUp is not affiliated with or endorsed
by Trimble Inc. The 3D Warehouse website is named in this section only to say where to find models.

### Licences and credit

- Each model has its own licence. Models on the 3D Warehouse website are licensed under the General
  Model License, which its Terms of Use set out. The Terms we read did not require credit to the uploader. They do
  forbid claiming to own a model you did not create, and removing its copyright or trademark notices.
  Keep those notices in the file.
- The Terms bar selling a model on its own or as a stand-alone item, and gathering models into a
  collection for redistribution.
- Read the Terms of Use on the 3D Warehouse website before you publish or sell work that uses a model.
  This section is not legal advice.

### Poly Haven and Sketchfab

Some sites offer glTF or GLB files, for example Poly Haven and Sketchfab. Check the format on each
asset's page. Each asset has its own licence, shown on its page. That licence governs the asset's use,
and SketchyUp does not grant one. Poly Haven and Sketchfab are named here only to say where to find
glTF and GLB files. SketchyUp is not affiliated with or endorsed by Poly Haven or Sketchfab, and it
does not connect to either site.

### What this is not

This is not a service integration. SketchyUp sends no request to an online library for this, and it
does not search, sign in, download or keep a copy. Only the downloads you make in your browser leave
your computer. The import reads the file on your computer, and no network request is made for it.

## Terrain and site tools

**File → Import terrain…** adds a terrain to the open model from a DXF with contours
(LWPOLYLINE with elevation, 2D and 3D POLYLINE, LINE) or a CSV, TXT, XYZ or PTS point file. Choose
the units first: Import stays disabled until you do (a DXF that declares its units offers them).
Give each layer or description code a role (contour, breakline, boundary, hole, ground points or
ignore) with the Role list under the table; for point files choose a column preset or a meaning
per column above the sample rows. The site coordinates block shows the source extents, the
proposed origin (the data centre rounded to 100 m, editable while the model has no site
origin), the conversion formula and the local extents. The preview on the right shows the
sources or the triangulated surface; drag or use the arrow keys to pan, + and − to zoom and
Shift+Z to fit. **Show report** lists refusals, merges and notices; choose a location to zoom to
it, and copy or save the report. A refused import changes nothing. Import is one undoable edit,
and the first terrain also sets the model's site origin.

**Working with a terrain.** Select a terrain to see its **Terrain** section in the Info tab:
name, triangles and tiles, source file and digest, sources by role, elevation range, generator
and the flat triangles the triangulation left. **Terrain settings…** changes the boundary mode,
maximum edge length, flat-triangle flips and Steiner fill, shows the result of the change before
you apply it, and applies it as one undoable edit. If a terrain's tiles no longer match the mesh
generated from its sources, an amber **Changed since generated** chip offers **Regenerate**
(one undoable edit; it asks first when paint on individual tiles would be lost). **Explode
terrain…** shows what it does to the 2,400,000-face modelling budget and the 250,000-triangle
terrain budget; Cancel is the default, and Explode is unavailable when the faces would not fit.
To make a terrain from drawn contours, select their edges or curves, right-click in the view (or
press the Menu key or Shift+F10) and choose **Create terrain from selection**; edges inside
groups work too. Constant-height edges become contours and others breaklines; a refusal or any
notices open the report. When the selection includes a closed loop or lies under more than one
tag, a roles step opens first: it lists each tag (Untagged included) with Automatic (contours
and breaklines by height, as above), Contour, Breakline, Boundary, Hole or Ignore, in the same
role table as File → Import terrain…. A boundary must be one closed loop and holes closed
loops; problems are named by tag and count, and Create is enabled once the command's own check
passes. Other selections create the terrain in one click. Modelling tools such as Push/pull, Offset and the drawing tools show a
not-allowed cursor over a terrain, and the status bar offers **Explode terrain…**; Select,
Paint, tags, hiding and locking, and moving the whole terrain work as usual. The **Terrain** menu
(between Draw and Camera) holds the terrain tools and, under the selected terrain's name,
Terrain settings…, Regenerate terrain, **Reset edits…** (asks first; the terrain is rebuilt from
its sources as one undoable edit) and Explode terrain…, then Create terrain from selection.
Right-clicking a terrain offers its tools, Terrain settings… and Explode terrain…. All terrain
actions are also in command search (Ctrl+K).

**Sculpt and smooth a terrain.** Choose **Terrain → Sculpt** (**Shift+S**), **Smooth**, or the
rail's **Terrain** slot after Tape, which starts the last terrain tool used. A strip across the top
of the view holds the tool switcher and the options: **Brush** or **Region**, **Radius**,
**Falloff** (smooth, linear or constant), **Amount** for Sculpt, or **Strength** (0.05–1) and
**Passes** (1–8) for Smooth. Its fields take the Measurements box's syntax and units (`350cm`,
`12'6"`); **F6** moves between the view, the strip and the Measurements box, and Escape in a field
returns to the view. The brush lies on the surface at the pointer: a solid ring at the radius, a
dashed ring at half strength, a dot on every vertex that will move (larger and darker where it
moves more) and a label with the amount, the radius, the number of vertices and the tiles. A brush
that catches no vertex turns amber and dashed and says so; **]** enlarges it and **[** shrinks it
(10 % a press). **Press and drag** paints a stroke at the strip's Amount: each vertex moves once,
by its distance to the whole stroke. The changed surface is shown in place, outlined by a black and
white band, and **releasing** applies it as one undoable edit ("Sculpt terrain"); **Escape**
before releasing withdraws it and changes nothing. **Ctrl** lowers and **Shift** smooths while
held. A **click** without a drag anchors the brush instead: move the pointer up or down to set the
amount, then click or type it. With Smooth, a click smooths one spot. After an edit the
Measurements box reads **Amount** (or **Strength**): typing a new value revises the same edit, as
long as nothing else changed the model. With **Region** scope, a face or closed loop that is
selected when the tool starts is the region; otherwise click points on the terrain and close the
polygon on its first point. The dashed outline outside it is the **Falloff width**. A click on the
terrain or Enter applies it. Pads (stamped building platforms) never move, and their vertices get
no dots. Without a pointer, type `[x, y]` (model metres) or `@E, N` (site coordinates) in the
Measurements box to place the brush, then the amount (or strength) and Enter; in Region scope,
type the points one by one and the first point again to close. Over anything but a terrain the
cursor is not-allowed and the status bar says to point at a terrain; with no terrain in the model
it says how to import one.

**Edit contours.** Choose **Terrain → Edit contours** (or **Contours** in the strip). The
terrain's source contours are drawn solid, breaklines dash-dot and spot points as small crosses,
while the display contour lines fade. Hovering a source highlights it and names it ("Contour
105.00 m · source 17"); when several lie under the pointer, **Tab** chooses another. Click a source
to select it: its vertices get square handles and its segments round handles at their middles, and
the strip shows its **Role** (Contour or Breakline) and **Elevation**. **Drag a square handle** to
move a vertex (a contour keeps its elevation) or a **round one** to insert a vertex there; the
re-triangulated surface is shown in place, outlined by a black and white band, and releasing
applies it as one undoable edit ("Edit contour"). A move that would cross another source, leave the
terrain's outline or enter a pad is refused at the pointer instead: the moved part turns red and
dashed, an × marks the first conflict, a label says what it crosses ("Crosses contour 106.00 m ·
Release to cancel, or move back"), and the status bar gives the place in site coordinates; releasing
then changes nothing. With a source selected, **type a number** to set its elevation, press
**Delete** to remove the focused vertex and **Shift+Delete** (or **Remove**) to remove the source.
**Add contour**, **Add breakline** and **Add spot** draw new sources on the terrain as the Line tool
does: click points, press **Enter** to finish (click a contour's first point to close it, and
**Backspace** removes the last point). A new contour takes its first point's elevation unless you
type one first; a spot point takes the elevation you type, or the surface's when you press Enter.
**Promote** turns the display contour under the pointer into a source contour at its level, which
is how a terrain made from points becomes editable. A pad's outline and daylight line, and a draped
line, belong to their change: select them to see which, and change them in Terrain edits. Without
a pointer, type `[x, y]` or `@E, N` to select the source nearest that position, **Tab** between its
handles, and type a position to move the focused one.

**Stamp a building pad.** Select a horizontal face, a group or component (its lowest horizontal face
is used) or a closed loop of edges, and choose **Terrain → Stamp pad** (**Pad** in the strip); or
start the tool, point at a face, group or component, whose footprint is highlighted, and click.
The strip names the footprint. The pad starts at the footprint's height less the **Pad offset**
(0 m at first; type a slab build-up such as `15cm` once and it is remembered). Move the pointer up
or down, or type the pad's elevation, and press **Enter** or click to stamp it as one undoable
edit ("Stamp pad"). The preview shows the graded surface in place: **cut** tinted brown with a
diagonal hatch, **fill** teal with dots (the strip's legend names both), the pad flat and light,
the slope rays as thin lines and the dashed **Daylight** line where the slopes meet the ground.
**Daylight** grading (the default) takes **Cut** and **Fill** slopes as rise:run (`1:2`; `0.5` and
`26.6°` also work) and a **Max distance** (100 m); **Fixed width** takes a **Width** instead. A pad
that cannot be stamped (a slope ray that leaves the terrain or finds no ground within the maximum
distance, a slope that overlaps another pad) is marked in red with an × and its place, and Enter
does nothing until you change it. Right after stamping, typing a new elevation (`106.2`) or slope
(`1:3`, `26.6°`) revises the same edit. Without a pointer, type the footprint's position as
`[x, y]` or `@E, N`, then its elevation.

**Drape lines and paths.** Select edges, curves or faces (in groups too, above or below the terrain)
and choose **Terrain → Drape**, or right-click and choose **Drape onto terrain**. Point at the
terrain: the lines are shown lying on the surface, a painted face's region in its material when
**Paint regions with their material** is on, and parts outside the terrain red and dashed, counted
in the strip ("1 edge clipped"). Click the terrain or press **Enter** to drape, as one undoable edit
("Drape on terrain"). **Imprint** (the default) leaves the terrain's shape unchanged and adds the
lines to it as breaklines, so later sculpting and pads respect them, and paints the regions on every
rebuild; afterwards the terrain is selected. **Overlay** instead makes ordinary geometry in a new
group in the open context, lifted by **Lift** (0.01 m), and selects that group. The tool then
returns to Select.

**Terrain edits.** With a terrain selected, the **Terrain edits** section follows the Terrain section
on the Info tab. It lists the terrain's changes in the order they apply, each with its kind, its
title ("Pad · Building A"), its key values ("106.00 m · daylight, cut 1:2, fill 1:2") and its number;
the header counts them and the caption gives the use ("5 of 4,096 changes"). Selecting a change
outlines its region in the view with a label; double-click or Enter frames it. **Remove** (or
Delete) removes the change and replays the ones after it; **Edit pad…** changes a pad's elevation (or
its offset below the footprint), grading, slopes or width; **Restamp** re-reads a pad's footprint
from its building (unavailable, with the reason, when the building is gone or the pad was stamped
from edges or a polygon); **Reset edits…** asks first and rebuilds the terrain from its sources.
Each is one undoable edit, replayed in the background while the status bar shows its progress
("Replaying 3 changes · 64 %") with **Cancel**, which leaves the model as it was. A change that no
longer applies after a replay stays in the list, marked **⚠ Skipped** with the reason, until you
remove it or undo the replay. The notices of the last change or replay (changes skipped, paint
removed from rebuilt tiles, sources clipped) show under the list with **Show report**, which opens
the full report.

**Terrain display.** A new terrain uses the **Terrain** material and draws as one smooth
surface: the seams between its tiles and its interior edges are not drawn (Show hidden geometry
shows them dashed). Under **Display** in its Terrain section, **Show contour lines** draws
contours at the **Interval** (metres; every fifth line, a multiple of five intervals, is a
heavier index line), and **Shading** colours the surface by its material or by ten **Elevation
bands** from green through sand to brown. Contour lines are display only: they are not
geometry, and selection and snapping ignore them. Each change is one undoable edit that does not
mark the terrain as changed since generated. An interval that would need more than 500,000 line
segments draws none and says so.

**Site coordinates.** **File → Site settings…** shows the site origin (the easting, northing and
elevation of the model origin, in metres), its CRS label and where it came from (the source file
and its SHA-256). The first terrain import sets the origin; without one, the dialog explains this
and offers **Set origin…**. **Re-anchor…** moves the origin: all geometry moves by the
difference, so every site coordinate stays the same, as one undoable edit. It is unavailable
while a top-level entity is locked or when geometry would pass the ±1,000 km model limit, and
the dialog says which. With a site origin, Entity info adds a **Site** row (the origin, or an
edge's two endpoints with their model coordinates), and in the Measurements box a leading `@`
types an absolute site position for any tool that takes a point: `@512310, 5234510, 100`
(without Z the point lies on the drawing plane). The viewport marks the site origin with a
labelled crosshair while a terrain is selected or Site settings is open; **View → Site origin**
shows it all the time, and the choice is remembered.

**Site coordinates in DXF.** With a site origin, **File → Export 2D DXF…** offers **Write site
coordinates** (off by default; disabled without an origin). It adds the origin back to X
(easting) and Y (northing) in the chosen unit, so coordinates match the survey; Z is not written.
On the command line use `--dxf-site-coordinates`. STL, OBJ and the other exports keep model
coordinates, and their reports say so.

**Command line, MCP and the assistant.** `sketchyup-cli --import-terrain FILE` imports a terrain
into `--input` (or a new model) and, with `--output`, writes a new native file. Options include `--terrain-units` (required for point
files), `--origin E,N[,Z]`, `--terrain-crs`, `--terrain-roles` and the point-file options; on a
terminal it shows the check's stages on stderr. A DXF or point file can be up to 64 MiB. A GeoTIFF elevation file has its own steps, in [Terrain from a downloaded elevation file](#terrain-from-a-downloaded-elevation-file). Automation sessions and MCP expose every site and
terrain command and query, among them `terrain.import`, `terrain.create_from_edges`,
`terrain.sculpt`, `terrain.edit_source`, `terrain.stamp_pad`, `terrain.drape` and
`terrain.describe` (see the [tool reference](TOOL_REFERENCE.md)). The in-app assistant can read a
terrain but not change one: it sees only `site.describe`, `terrain.describe` and
`terrain.elevation_at`.

## Terrain from a downloaded elevation file

SketchyUp can make a terrain from an elevation file that you download yourself: a GeoTIFF of USGS 3DEP or
Copernicus GLO-30 data. SketchyUp never fetches elevation data, and it sends no request to get one. You
download the file in your browser, then import it. The import reads the file and never changes it. It adds
a terrain to the open model as one undoable edit, and if the model has no site origin, it sets one.

Provider names on this page only describe the data. SketchyUp is not affiliated with or endorsed by the
U.S. Geological Survey (USGS), the European Union, the European Space Agency (ESA), DLR or Airbus.

### Where to download

Download the GeoTIFF file for the product you want. Choose GeoTIFF as the file type wherever the page
offers a choice. The import dialog's **Open the user guide** button opens this guide in a read-only window
of its own, at this section. The window opens no browser and makes no network request.

| Product | Post size | Horizontal datum | Where to go |
|---|---|---|---|
| USGS 3DEP, 1/3 arc-second | About 10 m | NAD83 | The [1/3 arc-second DEM record](https://www.sciencebase.gov/catalog/item/4f70aa9fe4b058caae3f8de5) on ScienceBase, which says the DEM is tiled in GeoTIFF format. Download from [The National Map downloader](https://apps.nationalmap.gov/downloader). |
| USGS 3DEP, 1 arc-second | About 30 m | NAD83 | [The National Map downloader](https://apps.nationalmap.gov/downloader). |
| Copernicus GLO-30 | 30 m | WGS84 | The [COP-DEM collection page](https://dataspace.copernicus.eu/explore-data/data-collections/copernicus-contributing-missions/collections-description/COP-DEM) of the Copernicus Data Space Ecosystem. Its products are COP-DEM_GLO-30-DGED and COP-DEM_GLO-30-DTED. Downloading needs a registered account. |

GLO-30 is a surface model. Its heights include buildings and trees. The licence calls it a Digital Surface
Model.

A one-degree 1/3 arc-second tile is about 434 MiB, and a one-degree 1 arc-second tile about 52 MiB. The import reads only the
window you choose, but it reads the whole file once to compute the file's SHA-256, which is stored with the
terrain.

### Import in the desktop app

**File → Import terrain…** (or Ctrl+K, then "Import terrain") opens the chooser. Its terrain filter includes
**GeoTIFF elevation (\*.tif, \*.tiff)**, and a `.tif` or `.tiff` file opens the dialog with GeoTIFF
elevation selected. The dialog has these settings:

1. **Product.** Choose **USGS 3DEP** or **Copernicus GLO-30**. The file does not say which it is, so the
   dialog reads its post size. A file whose posts fit one product selects it, and the caption says why. A
   file at 1 arc-second in both directions fits both products, so neither is selected until you choose.
2. **Window.** Choose **Around the site origin**, **Centre and size**, or **Corners**. Around the site origin
   is the default when the site has a geographic location: a 1,000 m square centred on the origin. A model
   with no site origin starts with a 1,000 m square centred on the file, and the import sets the origin. Centre
   and corners take UTM metres, or latitude and longitude, which are converted into the window's zone. **Zone**
   sets the one UTM zone for the window and the grid. **Fit to the file** sets the window to the file's extent
   in that zone.
3. **Spacing.** Whole metres. The default is the file's nominal post size.
4. **Vertical reference.** See [Choose the vertical reference](#choose-the-vertical-reference).

The grid line under the preview gives the post count, the spacing, whether the grid was decimated, the
triangles, and the room left in the model. Import is off until the vertical reference is chosen and any
mismatch is resolved. Enter imports when Import is on, and Esc cancels a read that is running.

After the import, the status line names the file and says that Undo removes the terrain. **Show report**
lists the notices and the refusals. Copy the report or save it as text or JSON. The report is not stored in
the model.

### Import on the command line

```
sketchyup-cli --import-terrain USGS_1_n35w119.tif --dem-source 3dep \
  --dem-window 361789.4,3818118.4,362789.4,3819118.4 --dem-zone 11N \
  --dem-vertical NAVD88 --output window-1km.sketchyup
```

- `--dem-source` is `3dep` (USGS 3DEP) or `glo30` (Copernicus GLO-30).
- `--dem-window` is `E0,N0,E1,N1`, the window's corners in UTM metres.
- `--dem-zone` is the UTM zone of the window and the grid, from 1 to 60 with N or S, such as `30N`.
- `--dem-spacing` is the grid spacing in metres. It is optional and defaults to the file's nominal post size.
- `--dem-vertical` is `NAVD88`, `EGM2008` or `EGM96`.
- `--dem-vertical-offset` and `--dem-vertical-note` give an offset and its reason. Both are needed to
  mix references (see below).

A `.tif` or `.tiff` file is read as a GeoTIFF. `--terrain-format geotiff` sets the format explicitly. The
`--dem` options need a GeoTIFF source. `--input`, `--origin` and `--output` work as they do for the other
terrain formats.

### Choose the vertical reference

Neither product's files name a vertical reference, so you choose one. Choose NAVD88 for 3DEP over the
conterminous United States, EGM2008 for GLO-30, or EGM96. Nothing is chosen for you. The sources read do
not cover other areas, so check the reference for your place. If a file does name a
reference, the dialog shows it as read from the file, and a different choice is refused.

A site has its own vertical reference, from its geographic location. If that reference differs from the
terrain's, the dialog opens a mismatch block. Import then waits for an offset and a note:

- The **offset** is the number of metres to add to the file's heights. It must not be zero.
- The **note** says why the heights are offset. It is required.

SketchyUp adds no geoid model. Enter the difference at this place from a source you trust. To change the
site's reference instead, use **Site settings**.

A site with no geographic location has nothing to compare, so the dialog says that the zone and the vertical
reference are not checked. A site whose elevation names no vertical reference accepts the import with a
notice that the terrain's reference is recorded, not checked.

### Windows, spacing and decimation

- The window lies in one UTM zone. A file that crosses a zone edge imports in one zone only, and the preview
  shows the part of the file inside that zone's 6° band.
- Every post of the grid must lie inside the file. A window that leaves the file is refused, and the refusal
  counts the posts outside it.
- The spacing is in whole metres. It can be coarser than the file's posts, but not finer. A finer spacing
  would only interpolate between posts, so the dialog refuses it before any read.
- A model's terrains together may have at most 250,000 triangles. If a window's grid would pass the limit, the
  import decimates it to the smallest whole-metre spacing that fits the room left in the model. An amber notice
  gives the new spacing, for example "Too many triangles at 31 m, so the spacing is 34 m." No posts are dropped
  without a notice.
- A whole 1° by 1° tile at 1 arc-second, at 35° N, is decimated to posts about 285 m apart. **Fit to the file**
  sets the whole tile, and the grid line shows the spacing used.
- On the developer's machine, a 1 km window from the 1 arc-second tile took 0.16 s, including the file's SHA-256.

### Voids

Some files have no-data posts. The 3DEP tiles tested mark them with -999999. A window that includes a no-data
post is refused. SketchyUp does not fill the gap, because a fill would invent heights. The refusal counts the
posts that depend on no-data posts, and the dialog shows where they are, so that you can move the window clear
of them.

### What is refused

A file or a window that falls outside what this version reads is refused. Each refusal says first that nothing
was imported and the model is unchanged, then gives the reason and what to do next.

- A file that is not a GeoTIFF, or is a BigTIFF.
- A file compressed with anything other than none, LZW or Deflate. JPEG, PackBits, ZSTD, WebP and LERC are
  refused. The USGS tiles are LZW-compressed and the GLO-30 files are Deflate-compressed. Both are read.
- A file with more than one full-resolution image. Overview images inside a file are skipped, and a 3DEP tile
  holds three of them. A second full-resolution image, or a transparency mask, is refused.
- A file with more than one band, or with 64-bit or unsigned samples. Heights must be 16-bit integers or 32-bit
  floats.
- A file in projected coordinates, or with a rotated raster. The coordinates must be geographic: WGS84, or
  NAD83 read as a labelled approximation. OSGB36 and ETRS89 are refused, because this version has no
  transformation for them.
- Heights in units other than metres, or a vertical code this version does not know.
- Posts of other sizes. 3DEP is read at 1/3 or 1 arc-second, and GLO-30 at 1 arc-second north to south and 1
  or 1.5 arc-seconds east to west.
- A file with no map position.
- A damaged or cut-short file. Download it again, and compare its size with the source's listing.
- A window outside the file, a window with fewer than two posts across, a window in the Norway or Svalbard
  zone exceptions, or a window outside 80° S to 84° N.
- A vertical reference that is not chosen, or a mismatch without a non-zero offset and a note.
- A grid that no spacing can fit in the room left in the model.
- Other formats. DTED, BIL, ASCII grids, LAZ and COPC point clouds, LandXML, GeoJSON and LAS are not imported.

### Credits

Each source asks for its credit, and SketchyUp writes the credit into the exports that carry the terrain.

- **USGS 3DEP.** The USGS asks for credit in the form "Credit: U.S. Geological Survey". The USGS credits page
  says that USGS-authored or produced data and information are in the U.S. Public Domain. The 3DEP program
  page says that all 3DEP products are free of charge and without use restrictions. Neither page says that
  every 3DEP product is in the public domain.
- **Copernicus GLO-30.** The licence requires this notice for adapted or modified data. The import resamples
  and crops the file, so this notice applies:
  "produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018
  provided under COPERNICUS by the European Union and ESA; all rights reserved."
  The licence also requires this sentence on distribution or communication to the public:
  "The organisations in charge of the Copernicus programme by law or by delegation do not incur any liability
  for any use of the Copernicus WorldDEM-30."

Where the terrain appears in an export, the notice is written into it. The GLB file records the notice in its
`asset.copyright`. The OBJ file has it in comment lines, and the IFC file in a property set on the site. The
presentation batch manifest lists it. The STL format has no place for a notice, so the STL export report
carries it instead. On a perspective sheet view, a still, an animation frame or a presentation frame, a
visible credit line is written only when the terrain is in the camera's view. A to-scale sheet view or a
measured drawing keeps its own rule and writes the line for each terrain that reaches its frame.

A required notice cannot be removed from an export that carries its data. You can add text beside it, but you
cannot delete the GLO-30 notice. The USGS credit is requested rather than required, and SketchyUp writes it the
same way.

Read the licence before you publish or sell work that uses the data. This section is not legal advice.

### Non-affiliation

SketchyUp is not affiliated with or endorsed by the U.S. Geological Survey, the European Union, ESA, DLR or
Airbus. Their names here only say where the data come from. The Copernicus licence asks you not to give the
impression that your work is officially endorsed by the Copernicus programme or its providers.

## Orthophoto from a downloaded image file

An orthophoto is a map-accurate picture of the ground, such as an aerial photograph corrected to a map
projection. SketchyUp places one as a georeferenced reference image: a flat picture in the model, set in
place by the map coordinates of its corners. You bring the file yourself. SketchyUp does not fetch an image,
and it makes no network request to read one.

In 1.6.0 the image shows in the viewport only. It is not drawn in renders, exports or presentation frames,
and its credit line reaches none of them. The image lies flat at the elevation you give it. It is not
draped onto terrain.

### Files it reads

- **A PNG or JPEG with a world file.** The world file has the image's name and one of these extensions:
  `.pngw` or `.pgw` for a PNG, `.jpgw` or `.jgw` for a JPEG, or `.wld` for either. The image must have 8 bits
  a channel. The world file holds six numbers, one to a line, and must describe a north-up image: no rotation
  or shear, and no flip. If more than one world file matches, the first in that order is used, and the report
  names the others as ignored.
- **A GeoTIFF.** An 8-bit RGB file, or an 8-bit RGBA file with unassociated alpha. It must be a classic TIFF
  (not BigTIFF) with one full-resolution image, and its map position must be in WGS84 UTM or NAD83 UTM. Its
  pixels may be uncompressed, LZW or Deflate. A GeoTIFF compressed with JPEG is refused by name.

### Zone, datum and credit

- **Zone.** A world file takes the zone of the site's geographic record. A site with no record needs a zone:
  choose one in the dialog (1 to 60, with N or S), or give `--reference-zone` on the command line. When the
  site has no record, the zone is not checked against it, and the dialog says so. A GeoTIFF names its own zone,
  so a zone you choose for it is not used.
- **Zone limits.** An image cannot cross zones, so a GeoTIFF in a zone other than the site's record is
  refused. Each corner must lie within 3° of the zone's central meridian and between 80° S and 84° N. The
  Norway and Svalbard zone exceptions are refused by name.
- **Datum.** For a world file, choose WGS84 or NAD83. A GeoTIFF's datum comes from the file. NAD83 is a
  labelled approximation: its positions are taken as WGS84, and the image keeps the NAD83 label. Sources
  disagree on the difference between the two, from about a metre upward, so positions are approximate.
- **Credit.** Optional, at most 256 bytes. The credit is stored with the image and appears in the import
  report. In 1.6.0 no export or frame carries it.

### Place the image in the desktop app

1. Choose **View → Reference images**, then **Import reference image…**.
2. Choose the file. A PNG or JPEG with a world file, or a GeoTIFF, opens **Place georeferenced image**. A PNG
   or JPEG without a world file opens the plain **Place reference image** dialog, as before.
3. The dialog reads the file in the background and shows its progress. A read cannot be stopped part way.
   **Cancel**, or Esc, closes the dialog at once and imports nothing.
4. Check the settings. **Name** is the first setting, and it starts as the file's name without its extension.
   **Zone** appears when you must choose one. **Datum** is yours to choose for a world file, and it is read
   from the file for a GeoTIFF. **Elevation** is in metres and starts at the site origin's elevation.
   **Corners** gives the north-west and south-east corners in UTM metres and in degrees.
5. **Origin** says whether the model's origin is kept or set. A model with no site origin gets one at the
   image's centre, rounded to 100 m, and the import also writes the site's geographic record, with the image's
   file name and SHA-256 as its provenance. A model that already has an origin keeps it, and an existing
   record is never overwritten.
6. Choose **Import**. The image is placed as one undoable edit. **Undo** removes it, with its asset and any
   origin the import set.

**Show report** opens the report beneath the settings, with **Copy report** and **Save report…**, which saves
it as text or JSON. The report lists the source, the size, the pixel size, the zone and datum, the corners,
the elevation, the origin, the credit and every notice.

If the file cannot be placed, the dialog shows a banner that says nothing was imported and the model is
unchanged. The banner gives the reason and one numbered next step, and Import stays off. A problem with the
file itself greys out the settings, and **Choose another file…** opens the chooser again. A problem with the
zone, the elevation or the credit leaves the settings open, so you can correct them.

### Place the image from the command line

```
sketchyup-cli --import-reference-image orthophoto.tif --input site.sketchyup \
  --output site-with-image.sketchyup
```

- `--input` names the model to add the image to. Without it, the image goes into a new model.
- `--output` writes the result as a new native file. Without it, nothing is written, and the command prints
  the result as JSON.
- `--reference-zone 30N` gives the zone of a world-file image when the site has no geographic record. A
  GeoTIFF's zone comes from the file, so this option is not used for one, and the report says so.
- `--reference-datum` is `WGS84` or `NAD83`, for a world-file image. A GeoTIFF's datum comes from the file.
- `--reference-credit` is the credit line, at most 256 bytes.
- `--reference-elevation` is the image's elevation in site metres. It defaults to the site origin's elevation.

A refused image stops the command with status 1. Its error is JSON on standard error, with the code
`INPUT_ERROR` and the reason, and `refusalCode` in its details.

### Size limits

- At most 8192 × 8192 pixels (R115; 4096 × 4096 before). A georeferenced image is at most 4096 × 4096 pixels.
- At most 64 MiB as stored (R115; 16 MiB before). A PNG or JPEG is stored as its own bytes, so the file must be 64 MiB or
  less. A GeoTIFF is stored as a PNG of its pixels, and that PNG must be 64 MiB or less. A larger image is refused. It
  is not resampled: crop or reduce it in an image editor, then import it again. A large photograph may be larger
  than 64 MiB as a PNG.
- A GeoTIFF file over 128 MiB is not read.
- Each side of the placed image covers at most 1,000 km.
- Only north-up images are read.

### Refusals

Each refusal says first that nothing was imported and the model is unchanged. Then it gives the reason and one
next step. The refusals cover:

- a file that is not a PNG, JPEG or TIFF;
- a world file that rotates or flips the image, or does not hold six numbers;
- a GeoTIFF with no map position, a coordinate system other than WGS84 or NAD83 UTM, units other than metres,
  pixels other than 8-bit RGB or RGBA, planar layout or premultiplied alpha, or JPEG compression;
- a GeoTIFF in a zone other than the site's record, a corner outside its zone's band, or a corner in the
  Norway or Svalbard exception;
- a file that is damaged, cut short, or too large in pixels or bytes;
- an elevation that is not a number of metres in range, or a credit longer than 256 bytes.

### Older versions

A model with a georeferenced image is saved in native format schema 35, and SketchyUp 1.5.0 and older refuse
to open it. If you may need the model in an older version, keep a copy of it from before the import.

## Quantities, reports and schedules

**View → Quantities** opens the Quantities section of the Tray and puts the focus on **Group by**. It
shows the totals for the whole model: contexts, instances and definitions, the area, the solid volume,
and the solids whose volume could not be checked. Each total carries its unit and the revision of the
model it was computed from. The count runs off the interface, so the section stays usable while a large
model is counted. **Cancel** stops a count and keeps the last complete result, labelled with its own
revision.

**Grouping and filters.** Group by None, Kind, Tag, Material or Definition. **Include hidden** (the
default) counts hidden groups, hidden bodies and content on hidden tags; **Visible only** leaves them out.
A material filter limits the area rows only, because counts and volumes ignore it. **Selection only**
counts the selected bodies and is available while something is selected.

**Solids that are not counted in volume.** A body that is not a closed solid has an area, which is
counted, but no volume. Each such body is listed under its reason, such as "Not a solid: open boundary",
and the volume total says how many bodies it leaves out. Terrain has an area but no volume.

**Export.** **Export CSV…** and **Export JSON…** write the report to a new file. An existing file is never
replaced. The CSV is the file of record. Its first lines are `#` lines that state the document and its
revision, the units, the precision, the metrics, the grouping and the filters. The JSON carries the same
figures. A report over 256 MiB is refused, and nothing is written.

**Schedules.** **Save as schedule…** keeps the current grouping and filters under a name, for the open
model only. Schedules are stored on this computer, not in the model file, so saving one does not change
the model. Run a schedule from the list, rename it or delete it. A schedule saved for one model is refused
for another, and a schedule does not use the selection. It keeps the precision it was saved with.

**Command line.** `sketchyup-cli --input MODEL.sketchyup --report OUT.csv` writes a report. Add
`--metrics counts,areas,volumes` (or `all`), `--group-by tag`, `--visible`, `--precision full` (or a number
of decimals) and `--format csv` or `json`. `--report OUT.csv --schedule NAME` runs a saved schedule;
`--save-schedule NAME` saves the flags as a schedule; `--list-schedules` and `--delete-schedule NAME`
manage them. The command line never changes the model and never replaces a file.

**What is not counted.** Sheets, views and items are listed in the file's metadata, not in any total. The
1.16 assistant can read ordinary report results. Use Quantities for architectural
metrics and saved schedules. See the [support matrix](SUPPORT_MATRIX.md#exchange-boundaries) for limits.

## Presentation batches

**Camera → Presentations…** keeps camera paths and render presets in the model. A camera path is two to 32 saved scenes that have cameras, played in order, with frames per second (1 to 60) and transition and hold times in seconds. The dialog shows how many frames the path plans, and refuses a path that would plan more than 240 frames. A render preset holds the width, height, samples, engine and seed. Both save with the model and undo.

**Export presentation batch…** (on the Render sheet, or **Export batch…** in the Presentations dialog) renders a path through up to four presets into a new folder you name. Before Start, the dialog checks the Blender executable, the video encoder and the disk. Each frame is a PNG with a record beside it. Turn on **Write video** for one MP4 per preset, written after every frame is verified. If the Blender has no H.264 encoder, the dialog offers MPEG-4 Part 2 in MP4 as an explicit choice; clear **Write video** to keep the frames without a video.

**Burn source credits into frames** is on by default, and the dialog checks it each time it opens. When it is on, a frame whose camera view contains an elevation terrain from a downloaded GeoTIFF carries that terrain's source notice as its top stamp. A frame whose view does not contain the terrain has no stamp. When the box is off, no frame has a stamp, and the video made from the frames has none either. The test does not check whether something blocks the view, so a terrain behind a building still counts. The batch manifest lists the notices of the terrain its scenes show, whether or not the box is checked. Each frame's record lists the notices in its view. Resume keeps the choice the batch started with. Stills, animation frames and perspective sheet views follow the same in-view rule, with no checkbox: each credits a terrain only when the terrain is in the camera's view.

**Jobs** lists each batch as one row, with a row for each preset. **Cancel batch** stops it at the next frame and keeps the finished frames. **Resume** continues at the first unfinished frame. **Show results…** opens the stills and any video, and **Resume: encode video** writes a video that was not written, from the frames already kept. Closing the application while a batch runs asks first: **Stop batch and close** keeps the finished frames and leaves the batch to resume later.

**Command line.** `sketchyup-cli --input MODEL.sketchyup --export-presentation REQUEST.json` runs a batch without the desktop. The request names the saved scenes, the presets, the new output folder and whether to write video; `--describe-command export-presentation` lists the fields. Ctrl+C cancels at the next frame and exits with status 130.

**Limits.** A batch needs the optional Blender 5.2 LTS and runs one Blender worker at a time. On a 3,700-body test model, each 1024 × 768 frame at 32 samples took about 13 seconds on the CPU; a full batch of 240 frames for each of four presets (960 frames) is projected at about 3.4 hours at the mean frame time, from a measured 48-frame run. The owner accepted that projection; the full run was not made. A batch writes at most 2 GiB. A terrain has its own limit of 250,000 triangles, and a terrain of that size renders and batches in 1.5.0. The GLB export refuses more than 600,000 visible modelling faces (100,000 before 1.8.0), and the render snapshot still refuses more than 20,000 bodies; a 20,000-body capture renders, but it prepares in about 1.7 s, over the 1 s per-frame budget. A capture of 10,000 placements is refused by name. Camera paths and batch output are in the 1.4.0 group, released only through the M10 gate; the [support matrix](SUPPORT_MATRIX.md#exchange-boundaries) gives the claimed limits.

## Custom styles and asset catalogs

**Edge stroke.** The **Edge stroke** section of the Styles tab (View → Model styles) draws edges with its own width (1 to 8 px), opacity (1 to 100 %), dash (Solid, Dashed, Dotted or Dash-dot) and texture. Turning it on copies the profile width, and while it is on, **Colors and details…** dims Profile width. A texture that the model does not hold is drawn hatched in the warning colour, and the status bar shows "⚠ Edge texture missing · Show in Styles". No other colour or texture is drawn in its place.

**Style library.** The **Style library** section lists the style files in the styles folder, or in the folder you choose with **Choose folder…**. **Apply to model** applies the selected style in one undo step. **Save to library…** writes a new file and never replaces one. **File → Import style…** applies a style file to the model or saves it to the library, and **File → Export style…** writes the model's style to a new file. A style holds the display settings, the edge stroke and its texture. It holds no geometry, materials, tags or components.

**Textured materials.** The **Textured** group of the **New material** dialog has fifteen presets: nine from Poly Haven (CC0) and six generated by SketchyUp. Creating one adds its texture to the model and sets the material's real-world tile size, which the dialog shows under **Set size**.

**Textures in the viewport.** The viewport shows every texture in a model. When the textures at full size would need more than 1 GiB of memory, the largest are shown at half their width and height, or a quarter, and the viewport's text notice says so. A purple placeholder appears only when a texture's file cannot be read, or when the textures do not fit even at the smallest size. A view with reduced textures cannot be exported as a PNG, as a drawing view, as a measured drawing or as a library thumbnail: hide some textured faces, then export again. The stored file and the OBJ, STL, glTF and GLB exports keep the full-size textures; an export can still refuse a model by its own limits.

**Asset catalogs.** A catalog is one `.sketchycat` file that holds components, materials and styles with their textures, its licence and its version. **File → Asset catalogs…** lists the catalogs in the catalog folder and any file you open. Select entries and choose **Insert** to add them at the model's origin, in one undo step. **Insert** is off while a selected entry cannot be inserted, and a line says which one and why; deselect it to insert the others. An entry that needs a texture the catalog does not hold, or whose texture does not match its recorded checksum, is refused, and the report names the entry and the missing item. Nothing is replaced with a default. **File → Export asset catalog…** writes the model's components, materials and style to a new catalog file.

**Command line.** `sketchyup-cli --input MODEL.sketchyup --export-style NEW.sketchystyle` writes a style, and `--import-style FILE.sketchystyle --output NEW.sketchyup` applies one to a copy of a model. `--list-catalog FILE.sketchycat` lists a catalog, `--import-catalog FILE.sketchycat --entries NAME --output NEW.sketchyup` inserts entries into a copy, and `--export-catalog NEW.sketchycat --catalog-component ID --catalog-style` writes one. `--export-catalog NAME --to-library` writes the catalog into the catalog folder under that name. Every command writes a new file, and none replaces one.

**Older releases.** An edge stroke saves the file as format 31, and a sized material as format 33. SketchyUp 1.3.x and 1.2.x refuse both with "Unsupported container field". To save a file that those releases must open, turn off the edge stroke and clear the material sizes first; the file then saves in the lowest format its content needs.

**Limits.** A catalog file is at most 1,040 MiB, and a texture at most 64 MiB (R115). A catalog holds at most 128 entries and 256 assets. A catalog insert shows a progress sheet after one second, and **Cancel** stops it before its edit is composed. Once the insert has been composed, Cancel comes too late and the insert is kept. The Styles dialog's gaps are fixed in 1.5.0 for the asset catalog and the Styles tab: **Save report…** writes the report as text, the usage bar is solid, hatched and cross-hatched with a legend, and a refusal opens with "Nothing was saved." or "Nothing was applied." The IFC import, IFC export and STEP export reports keep a colour-only bar. Catalog components are placed at the model's origin, and a template in a catalog cannot be opened as a model yet. Custom styles and asset catalogs are in the 1.4.0 group, released only through the M10 gate; the [support matrix](SUPPORT_MATRIX.md#exchange-boundaries) gives the claimed limits.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| A modeling shortcut does nothing | Focus the viewport; check saved shortcuts and the active command. Text fields retain their own typing behavior. |
| Textures look lower-resolution, or a texture shows a purple placeholder | The viewport's text notice names the cause. Reduced textures are a memory choice (see Textures in the viewport). A placeholder means the file cannot be read, or the textures do not fit even at the smallest size. |
| Assistant is unavailable | Open its Preferences and inspect connection/model status. Manual editing and Save remain available. Never put credentials into a model or a support report. |
| Apply is unavailable after an edit | The proposal is stale; start a fresh preview on the current model. |
| Commit outcome is unknown | Use Reconcile; do not assume success or repeat a mutation blindly. |
| Recovery status reports a write failure | Save a named file if possible and use Save recovery now after resolving the reported storage problem. |
| An interchange file rejects | Read the conversion report and check the explicit supported subset, units and resource bounds. |
| Blender is missing or rejects a device | Select an installed compatible executable and recheck its devices. Native editing does not depend on Blender. |

When reporting a problem, include the build/source version, Qt/display backend,
the operation and its visible error. A small synthetic reproducer is preferable
to a private model. Raw provider exchanges and credentials are not public support
artifacts.
