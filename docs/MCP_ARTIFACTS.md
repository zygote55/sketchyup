# Review a room edit and export verified artifacts over MCP

Widen Window A from 1.2 m to 1.4 m in the two-window room. Preserve Window B
at 1.2 m and keep its definition. The same edit can be reviewed in an open
desktop window or in a file session. The file workflow can then save a native
copy and publish an artifact from the committed revision.

| Access | Review and publication |
| --- | --- |
| Inspect | Measure the live model. Desktop viewport thumbnails and file preview images each require an image grant. |
| Propose | Stage and seal a draft in the bound desktop window. The owner chooses **Apply** or **Discard** in the Assistant panel. |
| Automate | Stage, review, and commit a file draft with a private outcome store. Saving a native copy, rendering images, and exporting an artifact each require a separate launch grant. |

## Verify with an installed CLI

From the source checkout, use a staged installation containing
`bin/sketchyup-cli`. The test creates its own two-window room, two drawing
sheets, private outcome storage, and temporary destinations. It talks directly
to the CLI over stdio and uses no real MCP client settings, provider, network,
or Blender.

```sh
python3 -B tests/compact_artifacts_test.py \
  --cli /absolute/install/bin/sketchyup-cli --root "$PWD"
```

For the CTest entry, run the following against the configured build directory.

```sh
ctest --test-dir /absolute/build -R '^compact_artifacts$' --output-on-failure
```

The GLB and numerical comparison must pass in every run. The PNG and PDF
checks accept the documented runtime refusals and check that numerical reads
still work on the same connection. On a host with the installed offscreen
workers, add `--require-images --require-pdf` to the Python command to require
both outputs. See the [preview runtime requirements](MCP_PREVIEW.md#runtime-and-fallback).

A passing run checks both opening widths, the new instance definition, the
unchanged sibling, stale source and camera rejection when images are available,
and a reopen of the saved native copy. It also checks the GLB header and chunks,
the selected PDF page when available, and each published file's SHA-256 against
its receipt. The PDF fixture uses sheet `A-102` for export and sheet `A-101`
for a broken-view refusal when the PDF runtime is available.

## Create a room and review the edit

The following setup uses a fresh temporary directory and an installed CLI.

```sh
cli=/absolute/install/bin/sketchyup-cli
work=$(mktemp -d)
mkdir -m 700 "$work/home" "$work/runtime" "$work/tmp"
export HOME="$work/home" XDG_RUNTIME_DIR="$work/runtime" TMPDIR="$work/tmp"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data"
export XDG_CACHE_HOME="$work/cache" XDG_STATE_HOME="$work/state"
"$cli" --recipe examples/room-recipe-v1.json --new \
  --output "$work/room.sketchyup" --outcomes "$work/setup-outcomes"
```

For the file workflow, run one compact stdio server per launch. Add `--images`
to this Automate launch to review PNGs as well as measurements.

```sh
"$cli" --mcp --profile automate --input "$work/room.sketchyup" \
  --outcomes "$work/outcomes" --output "$work/room-copy.sketchyup" \
  --grant-glb "$work/room.glb"
```

Use a local MCP client or the test harness to send calls over the process's
stdio. The protocol and discovery sequence are in the
[connection guide](MCP_CONNECTION.md).

1. Read `model.summary` and use its `documentId` and `revision` to pin the
   live model. Use `model.find` with the names `Window A` and `Window B`, and
   filters `{"role":"window","kind":"component"}`. Supply `frame: {"space":"world"}` and
   `bounds: {"minimum":[-100,-100,-100],"maximum":[100,100,100],"relation":"intersects"}`
   for this fixture. Confirm both widths from
   the X extents of their bounds.
2. Call `model.draft_begin` with the live pins. Call `model.modify` with the
   resulting `draftHandle`, its `expectedVersion`, and a stable `operationId`.
   The step input is `assembly.window.resize` with
   `body: {"targetHandle":"<Window A handle>"}`, `scope: "instance"`, and
   `width: 1.4`. Take the new stage version from the append receipt.
3. Call `model.inspect` with `query: "proposal.compare"`, `draftHandle`,
   `expectedVersion`, and optional `arguments: {"offset":0,"limit":2}`.
   Follow `data.nextOffset` until it is absent. Use `data.beforeRevision`
   and `data.afterRevision` to identify the snapshots. The Window A
   opening measures 1.2 m before and 1.4 m after, with the height still
   1.0 m. Its instance points to a new definition. Window B and its opening
   retain their measurements and the previous definition.
4. With an image grant, call `model.render` on the pinned live model and then
   on the draft. Use the same front projection, center `[3,0,1.4]`, dimensions
   `240 × 144`, and scale `32` pixels per metre. The draft request takes
   `draftHandle`, `expectedVersion`, and, if pinned, the draft's
   `data.afterRevision` as `expectedRevision`. Pass each result's
   `documentId`, `revision`, and normalized `view` as
   `arguments.before` and `arguments.after` on `proposal.compare`. Include
   `draftHandle` and `stageVersion` in the after metadata. A valid pair
   returns `data.views.status: "matched"`. Keep the PNG data out of the
   comparison request. A stale pair returns `STALE_SOURCE`, and a
   different camera or scale returns `VIEW_MISMATCH`. When images are
   disabled or unavailable, omit both metadata objects and use the
   numerical comparison.
5. Seal the reviewed draft with `model.preview`. Record the returned
   `documentId`, `epoch`, `requestId`, and `payloadHash` before sending
   them to `model.commit`. Refresh `model.summary` for the committed live
   revision. With the separate `--output` grant, call `model.save` with
   that revision and reopen the native copy in Inspect. Check that Window A
   measures 1.4 m and Window B still measures 1.2 m.

For the desktop walkthrough, open the original room and select Window A.
Choose **View → Local MCP Inspect or Propose…**. With Inspect active, confirm
the two live widths and that the client cannot call the edit or export tools.
Revoke Inspect, start Propose, and use the copied local bridge command. Stage
the same target and resize, then call `model.compare` on the draft and
`model.preview` to seal it. In the Assistant panel, review the scope and
before/after dimensions. Choose **Discard** on the first proposal and verify
both live widths remain 1.2 m. Repeat and choose **Apply**. Confirm 1.4 m and
1.2 m, then undo once and confirm both are back at 1.2 m. To exercise
invalidation, repeat the proposal and make a live edit before applying. Start
a fresh proposal against the new live state. The
[desktop connection guide](MCP_DESKTOP.md) covers how to revoke the bridge.

## Publish one artifact per launch

Sheet PDF export blocks changed views by default. Set `allowChanged` to
`true` only after reviewing the changes. The export still reports changed
views and refuses broken dependencies.

Start Automate with either `--grant-glb FILE` or `--grant-sheet-pdf FILE`.
The parent directory must already exist. Use a new destination outside the
outcome store and separate from the input model and native save path. Existing
files and symlinks are refused. The granted format appears in
`model.summary.grants.export` and the format-specific `model.export` schema
is available through `tools/list` and `tools/describe`. The summary field is
a boolean. The input schema identifies the format.

For GLB, call `model.export` in the Automate session with these arguments
after refreshing the live revision. Replace both placeholders with values
from `model.summary`.

```json
{
  "format": "glb",
  "documentId": "<32-character document ID>",
  "expectedRevision": "<live revision>"
}
```

For PDF, launch a separate Automate server against a native model copy that
contains drawing sheets. Bind a new PDF destination and submit
`format: "sheet-pdf"` with the same live pins. Optionally include a
`pageRange` such as `"A-102"` or `"A-101..A-103"`. Omitting it selects all
sheets. The PDF helper runs sheet preflight and embeds the reconciliation
report. A broken view on a selected sheet can return `EXPORT_BLOCKED`.

```sh
"$cli" --mcp --profile automate --input "$work/room-with-sheets.sketchyup" \
  --outcomes "$work/pdf-outcomes" --grant-sheet-pdf "$work/room.pdf"
```

An export receipt records `documentId`, `revision`, `format`, `mimeType`,
`bytes`, `sha256`, `artifactId` in the form `sha256:<digest>`, and `losses`.
PDF receipts also include `pageCount`. Check the on-disk byte count and SHA-256
and retain the receipt with the artifact. The launcher path stays private.
The export request schema accepts no path field, and a second export to the
same destination returns `FILE_EXISTS`.

## Recover after a refusal or interrupted connection

- For `STALE_SOURCE`, read the live revision again, review it, and retry
  against that revision if it is still the intended source.
- For `RENDER_UNAVAILABLE`, use `details.reason` to identify the missing PDF
  helper, sandbox, offscreen platform, or font runtime. Continue to use
  numerical inspection on that connection. GLB can run under its own grant
  with the same revision.
- For `EXPORT_BLOCKED`, review the selected sheets and fix the blocking
  findings before authorizing another export. For `FILE_EXISTS`, verify the
  existing artifact or launch with a fresh destination. Refusals preserve
  the committed model and leave no partial artifact.
- If a commit reply was lost, use the original sealed identity with
  `model.status` or `model.reconcile`. To reopen the durable latest revision
  from its private outcome store, use `--recover-latest` with the original
  input and outcome directory, then confirm the committed revision before
  saving or exporting. See the [installed modeling walkthrough](AI_MODELING.md)
  for the recovery flow.
