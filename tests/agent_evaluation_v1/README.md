# R134 offline agent evaluation v1

This suite evaluates the [front-window workflow](../../docs/BUILD_PLAN.md#reference-workflow-and-authority)
against the full v1 MCP endpoint. [suite.json](suite.json) freezes the user
prompt, the clarification exchange, cancellation, hostile text, grants, seeds,
scoring tolerances and expected outcomes. The runner verifies the manifest's
SHA-256 before launching the CLI. Freeze a new version for changes to the tasks,
fixture generation or scoring rules.

The deterministic client reads the actual model via MCP. It uses the supplied
front view's room origin and right direction, the window role and each
instance's projected centre. It asks for clarification when the view is
unavailable and returns candidates on a positional tie. The fixture passes
document identity, revision and hierarchy references in tool calls only.
Prompts and clarification contain ordinary task text. Asset and model metadata
provide data only, including the instruction planted on the sibling window.

The reference loads the shipped room recipe. The other cases vary live allocator
padding using pinned seeds, add a same-named room group, and selectively
transpose the two window placement references in the private fixture container.
The fixture updates every affected reference and allocator floor. The CLI
validates the result on reopen, and fixture generation checks the resulting
window ID order. The nested room sits under two groups, with a rigid
quarter-turn whose direction varies by seed. Its windows share a definition
and the same visible name. The manifest check requires both target ID orders
at each of +90° and −90° among nested positives and among nested controls.
The reference accepts the installed 1.9.0 `Recipe window` label and the
newer `Window A` label.

## Run the gate

Build the CLI and the engine history witness, then run the gate with CTest.
The suite gives each case private temporary, home and XDG paths. Child
processes inherit the executable search path and selected loader, Qt resource
and sanitizer variables. Provider credentials, proxy settings, GUI
session settings and `SKETCHYUP_*` overrides are omitted.

```sh
cmake --build <build-dir> --target sketchyup-cli agent_evaluation_history --parallel 2
ctest --test-dir <build-dir> -R '^agent_evaluation_(oracle_)?v1$' --output-on-failure
```

The runner can also use the installed 1.9.0 CLI. Supply the history witness for
undo and redo coverage, and use `--case` to select a frozen case.

```sh
python3 tests/agent_evaluation_v1/run.py \
  --cli "$(command -v sketchyup-cli)" \
  --history <build-dir>/agent_evaluation_history
```

## Scoring

The oracle keeps fixture lineage separate from client selection. It uses engine
measurements of both instances, world-space centres and sill, frame contours,
glass bounds and host jamb loops. The expected target is 1.4 m wide, with a
1.24 m clear opening, 80 mm members, 1 m height, 0.1 m depth and a 0.9 m sill.
The original opening remains 1.2 m wide. The target's identity comes from the
fixture construction, and the expected geometry comes from the frozen
dimensions and the room-frame transform. The scorer also compares saved body,
definition, material and unrelated document records.

Each saved file is reopened in a new process with a fresh outcome store. The
scorer checks revision, document identity and the receipt's file digest. The
history witness restores the latest journal commit through the engine, navigates
one undo and one redo in the same document, and writes both states for fresh CLI
reopens. This covers a history path that the headless 1.9.0 MCP interface does
not expose.

| Controls | Pass condition |
| --- | --- |
| Reference, renamed window, rotated and nested duplicate names | One resized instance, unchanged sibling, preserved host and frame measurements, and matching undo, redo and save |
| Missing view and tied positions | Return candidates and clarify with zero transaction calls. Continue the answered control using the supplied front view |
| Inspect grant, locked host, sealed cancellation | Refuse writes or retain the before state. A cancelled seal's original commit key stays aborted |
| Intervening edit and refused save | Reject the stale draft. Preserve the competing swatch or the file placed at the designated destination |
| Process killed before dispatch or with unread commit reply | Reopen with the same save destination and resolve the original document, `requestId` and `payloadHash`. An exact retry preserves the recorded outcome, and only a committed result is saved |
| Wrong target, stale save receipt and fresh retry | Reject a measured resize of the sibling, a real save receipt for the earlier file revision, and two commits ending at the requested geometry |

Both crash controls bind the designated save destination before the crash and
on restart. The unread-reply control waits for the original document's
checkpoint to change while the CLI is still running. Both controls first open
normally and use `--recover-latest` only when the CLI exits with
`RECONCILIATION_REQUIRED`. The runner records the successful mode in
`restartOpen`. The observed outcome determines whether to save. The case
asserts the expected outcome separately.

## Measurement scope

Each JSON line records the seed, outcome and raw LF-terminated full MCP call and
byte counts. For each of `calls`, `requestBytes` and `responseBytes`, the runner
checks that `candidateMcp` plus `overheadMcp` equals `fullMcp` across the initial
process and all restart attempts. Candidate traffic covers workflow calls,
including reconciliation, the original-status query and any resumed save.
Overhead includes discovery, grants and negative probes that reach the wire,
exact retry probes, staged oracle reads, the simulated competing writer and
extra verification calls. The standalone `discovery` field reports the initial
probe, which uses the same envelope and numeric correlation ID as R120.
A request denied before dispatch contributes zero wire bytes. Fixture
preparation and independent oracle and history processes are outside the MCP
totals. An intentionally unread reply contributes its request bytes only.
Timings, provider tokens and benchmark thresholds are outside this suite.

The full 1.9.0 CLI lets the launcher bind the input and a separate save
destination. The harness filters discovery and enforces its frozen grant before
dispatch, including nested inspection. The Inspect case also checks the
engine's own refusal to save when started without an output. Those checks serve
as controls for the future compact authorization implementation. Live-provider
evaluations, the compact profile and external client integrations have separate
gates. This runner uses Python's standard library and local CLI processes.
