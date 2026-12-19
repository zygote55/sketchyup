# F10 linked plan verification

This record covers R149–R151 in the local 1.15 development build. It builds on
the [connected wall plan](F09-wall-plan.md). For the supported geometry,
interactive steps and limitations, see [Edit two rooms with a shared wall](../WALL_PLAN.md).
[ADR 0191](../decisions/0191-driving-dimensions.md) specifies rule ownership,
persistence and command scope. M10 release qualification remains separate.

## Repeat the revision

Open a copy of `examples/architecture-plan.sketchyup`.
The divider runs north. Sliding it by −1 m moves it east by 1 m. Distribute
the three pieces of furniture along world X with the two outer pieces fixed.
The measured recipe in `examples/architecture-revision.json` names each
target. The Automate runner resolves those names against the current model
and obtains edit handles before staging the revision. It uses the deterministic
task in `tests/agent_evaluation_v1/architecture_task.md` without a live provider.

| Measurement | Starting plan | Revised plan |
| --- | ---: | ---: |
| Divider X | 4 m | 5 m |
| West room net area | 22.04 m² | 27.84 m² |
| East room net area | 33.64 m² | 27.84 m² |
| Divider net volume | 2.862 m³ | 2.862 m³ |
| Divider openings | 2 | 2 |
| West room width on A-151 | 3800 mm | 4800 mm |
| Bench to cabinet clearance | 0.25 m | 0.375 m |
| Cabinet to chest clearance | 0.50 m | 0.375 m |

The 0.9 m door stays 1.5 m from the divider start. The window stays 2.5 m
beyond the door center. The middle cabinet moves 0.125 m. The outer pair
remains 1.75 m apart. A 6 m door would cross a wall end. Its refusal must
leave the earlier valid draft, committed model and outcome unchanged.

The native fixture combines both edits into one prepared edit. The desktop
test submits the same changes over the local Propose bridge and requires
keyboard Apply. A single Undo restores the starting state in both cases.
Redo and reload reproduce the edited state. The file test commits the private
draft, checks the save receipt and reopens the native copy. The tests compare
normalized measurements with the native fixture so generated IDs can differ.
When following the interactive guide, each separate Apply has its own Undo.

## Build and run

From the source root with Qt 6, CMake, Ninja and Python 3 available, run

```sh
b=build/f10
cmake -S . -B "$b" -G Ninja -DBUILD_TESTING=ON \
  -DSKETCHYUP_BUILD_CLI=ON -DSKETCHYUP_BUILD_DESKTOP=ON \
  -DSKETCHYUP_BUILD_IFC=OFF -DSKETCHYUP_BUILD_PREVIEW_WORKER=ON \
  -DSKETCHYUP_NATIVE_FIXTURES_IN_ALL=ON
cmake --build "$b" --parallel 2 --target sketchyup sketchyup-cli sketchyup_assemblies \
  wall_plan_tests wall_projection_tests wall_graph_io_tests wall_openings_tests \
  wall_rooms_tests wall_transaction_tests command_tests wall_rules_tests \
  wall_rules_io_tests wall_rule_transaction_tests wall_report_tests wall_sheet_tests \
  compact_architecture_tests architecture_workflow_tests architecture_desktop_tests \
  architecture_quantities_tests wall_rule_input_tests sketchyup-pdf-worker
SKETCHYUP_FULL_VALIDATION_ORACLE=1 ctest --test-dir "$b" --output-on-failure \
  -R '^(wall_.*|architecture_.*|compact_architecture)$'
```

The rule tests exercise fixed offsets, equal spacing, explicit release,
cycles, conflicting ownership, locks, impossible cuts and checkpoint recovery.
Schema 37 files with rules were also tested against schema 35 and 36 readers.
They refused the new files and left their bytes intact. Releasing the last
rule permits schema 36 again.

The report tests compare room, wall and opening measurements across the
shared engine, inspection, JSON and CSV. Detaching a pinned window leaves
the component in the model and reports a broken opening reference. A free
wall island inside a room leaves a plan warning in the panel and both
export formats. Empty binding lists remain distinct from omitted filters.
The compact tests also resize a door through both file commit and desktop
Apply and check lock refusals on the placement and its carrier. Linked
dimensions follow surviving wall and jamb identities. Ambiguous or missing
wall geometry anchors keep their last resolved point and require review.
The `wall_sheet` test also attaches a label directly to a component member,
moves its parent one metre and deletes it. Both the broken leader and the
Reattach search retain the 20 mm shift at 1:50. The test covers a free
component and a wall opening, Undo, Redo and container reload.

Run the following on an active X11 desktop, then repeat with
`QT_QPA_PLATFORM=wayland` on a Wayland desktop. Local checks covered both
backends at scale factors 1 and 2 using Qt 6.8.2.

```sh
export QT_QPA_PLATFORM=xcb
for scale in 1 2; do
  for test in wall_rule_input architecture_quantities architecture_desktop; do
    QT_SCALE_FACTOR="$scale" "$b/${test}_tests" || exit 1
  done
done
```

## Check sheet publication

The accepted 1:50 view on Revision Plan (A-151) becomes stale after the move.
Ordinary publication blocks until the user accepts the view. An explicit
`allowChanged: true` exports the current geometry and records the outstanding
review in the PDF reconciliation attachment. Acceptance stays unchanged.

```sh
python3 -B tests/agent_evaluation_v1/architecture_run.py \
  --cli "$b/sketchyup-cli" --fixture "$b/architecture_workflow_tests" \
  --source examples/architecture-plan.sketchyup \
  --recipe examples/architecture-revision.json --require-pdf
```

This check needs the optional worker on Linux x86-64 with Landlock ABI 3 or
later, seccomp, the offscreen Qt plugin and the bundled font runtime. It
passed in an offline Debian 13 guest. The PDF had one page, matched the
receipt digest and identified the changed view. A second export to the same
path preserved the original bytes. Use `--grant-sheet-pdf` in place of
`--require-pdf` to allow a structured runtime refusal, or omit both to
exercise the numerical workflow without granting export.

## Candidate checks on 2026-12-15

These are pre-merge results for the 1.15.0 writer on Debian 13, Qt 6.8.2,
Linux x86-64. They support the [M10 candidate checklist](../M10_ACCEPTANCE.md#1150-candidate).
The release commit and official package artifacts have yet to be frozen.

| Check | Evidence |
| --- | --- |
| Focused CTest run | 70 passed with the full validation oracle, including offline provider replay, scoring, the tool surface, the two Poppler consumers and catalog fixtures. |
| Native displays | All nine fixtures below passed under Xvfb and nested Weston at scale factors 1 and 2, using software GL. |
| Installed CLI | 38 historical fixture migrations passed. The ten API schemas and both reference artifacts matched their generators. The file workflow matched the manual revision after reopen. |
| Released reader | The published 1.9.0-1 CLI from the package pinned in the Arch verifier ran with its matching Qt and glibc. It read the schema-35 control and rejected 36 and 37 without changing input bytes. The native format, sheet and component I/O suites also passed with this reader. |
| Sandbox | The host returned `sandbox_unavailable`. In the offline Landlock guest the real helper and strict PDF workflow succeeded. Poppler reported one A3 page, read 4800 and extracted the same reconciliation JSON as the guest. |

The native matrix covered `wall_input_tests`, `wall_labels_tests`,
`wall_rule_input_tests`, `architecture_quantities_tests`,
`architecture_desktop_tests`, `mcp_consent_tests`,
`native_proposal_mcp_tests`, `proposal_input_tests` and
`desktop_room_proposal_tests`. The workflow runs these in the four desktop
jobs. The live provider trial is reserved for the frozen RC.
