# F09 connected plan verification

This record covers local development of R160 and R146–R148. It establishes the
geometry, persistence and two-room editing prerequisites for R149. The scope is
one level with straight walls, corners, tees and rectangular openings. See [F10](F10-linked-plan.md) for driving dimensions, linked sheets and the
three-way comparison. Release qualification follows the separate M10 procedure.

## Reproduce the checks

Use a Linux development build with testing, the desktop and CLI enabled. Run
these commands from the source root, setting `b` to its build directory.

```sh
cmake --build "$b" --target sketchyup sketchyup-cli sketchyup_assemblies \
  wall_plan_tests wall_graph_io_tests wall_openings_tests wall_projection_tests \
  wall_rooms_tests wall_transaction_tests command_tests wall_input_tests \
  wall_labels_tests desktop_inspection_tests
SKETCHYUP_FULL_VALIDATION_ORACLE=1 ctest --test-dir "$b" --output-on-failure -R '^wall_'
"$b/wall_plan_tests" --write-example two-rooms.sketchyup
"$b/sketchyup-cli" --input two-rooms.sketchyup --inspect document.describe
python3 -B tests/wall_graph_spike/check_real_reader.py \
  --fixture-writer "$b/wall_graph_io_tests" --current-cli "$b/sketchyup-cli" \
  --prior-cli "$prior_a" --prior-cli "$prior_b"
```

Use fresh output paths. The prior executables must be trusted schema-35 builds.
For GUI tests, run `wall_input_tests`, `wall_labels_tests` and
`desktop_inspection_tests` from the repository root on both X11 and Wayland,
setting `QT_SCALE_FACTOR` to 1 and 2 in turn.

## Observations

- The [two-room example](../WALL_PLAN.md) produces two distinct finished loops.
  Their areas change from 22.04 and 33.64 m² to 27.84 m² each after a 1 m
  divider move. The same two room IDs survive the move and reload. Vertex
  measurements of the stored wall faces and a separate footprint area calculation
  agree. Both directed boundaries name the same wall with opposite sides.
- The native fixture imports the bundled interior door and casement window.
  Sliding the divider moves both placements, preserves a separate door instance
  and the painted carrier, and takes one Undo. The CLI fixture builds a second
  case with no components. The mixed batch also resizes the door to 1.2 × 2.2 m.
  An invalid command at the end publishes no copy and leaves the input intact.
- Projection and opening tests cover angled and reversed joins, clipping at
  tees, multiple cuts, floor split and merge lineage, stable appearance, anchors,
  overlap refusal, locks and Undo/Redo. The room suite checks gaps, islands,
  splits, merges and ordinary geometry. Independent splits on both sides of a
  moving divider remain distinct. Inscribed footprints retain an overlap
  relationship even when all vertices lie on the prior boundary.
- File inspection exposes graph bindings and room footprints. The embedded
  assistant sees ordinary entity summaries. Its schema checks, context test and
  refusal test passed without changing the pinned tool surface.
- The transaction fixture exercises process death on both sides of checkpoint
  replacement, retry after a write failure and recovered Undo/Redo. The file
  suite covers autosave, allocator floors, saved history, malformed checksummed
  inputs, graph-free byte parity and all 16 combinations of prior additive features.
- The new reader accepts genuine schema-36 raw JSON and containers. Two older
  CLI installations accepted the legacy controls and refused both graph inputs
  during inspection and validation. Input digests stayed unchanged.
- Qt 6.8.2 tests passed with software rendering under Xvfb and nested Weston
  at both scales. They cover pointer and numeric input, preview refusal,
  temporary locks, selection, stale state, edit history, room labels and export
  isolation. The assistant preview fixture passed in all four combinations.
  A separate shortcut check failed once when closing the floating assistant on
  Wayland at 2× and passed on a fresh compositor. Physical GPU behavior was
  outside this run.
- The staged installation ran both example scripts and the fresh-process CLI
  test with the bundled assemblies. Both assembly suites passed. All ten API
  artifacts and both tool-reference outputs matched live discovery.

The focused wall command run uses the existing catalog harness and its seven
wall commands. The unfiltered command suite hit an unavailable Landlock
sandbox in an unrelated text case on this host. No sandbox policy was relaxed.
