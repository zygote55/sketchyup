---
name: sketchyup
description: Inspect a local SketchyUp model, prepare and measure a scoped edit, save a separate copy, and recover an interrupted commit.
---

# Model with SketchyUp

Use the local compact MCP file interface or its standard-library Python
client. Start with an existing native `.sketchyup` file and a trusted launcher
that binds the requested file and profile. Use `inspect` for read-only work.
For authorized edits, use `automate` with a dedicated private outcomes
directory and a separate, explicitly selected output file. Keep both models
outside the outcome directory. Retain the directory and receipt across
restarts.

## Check the binding

The quickstart below uses installed files, a synthetic two-window room and
Python 3.10 or later. Set `sketchyup_prefix` to your absolute installation
prefix. Quote paths so spaces survive as part of a single argument.

```sh
sketchyup_prefix=/usr
sketchyup_cli="$sketchyup_prefix/bin/sketchyup-cli"
sketchyup_tools="$sketchyup_prefix/lib/sketchyup"
sketchyup_examples="$sketchyup_prefix/share/doc/sketchyup/examples"

umask 077
sketchyup_work="$(mktemp -d)"
cd "$sketchyup_work"
"$sketchyup_cli" --recipe "$sketchyup_examples/room-recipe-v1.json" --new \
  --output "$sketchyup_work/Original room.sketchyup" \
  --outcomes "$sketchyup_work/Recipe outcomes"

python3 -B "$sketchyup_tools/sketchyup-mcp-doctor.py" \
  --cli "$sketchyup_cli" --input "$sketchyup_work/Original room.sketchyup"
```

The doctor checks the local stdio handshake, tool listing and a bounded
`entities.query` via `model.inspect`. The room workflow works without Blender,
the text worker, the extension worker, a desktop session or a live provider.
If an optional helper is unavailable, use the supported local inspection and
modeling tools. Leave helper-dependent operations pending until their
capability is available.

To generate a minimal read-only config, set `--client` to the relevant value
from the table. Review the snippet before adding it to a client. The generator
only prints the snippet. For a client authorized to edit, add
`--profile automate --outcomes "$sketchyup_work/Edit outcomes"`. Add
`--output "$sketchyup_work/Resized room.sketchyup"` to grant save to that path.

```sh
python3 -B "$sketchyup_tools/sketchyup-mcp-config.py" --client codex \
  --cli "$sketchyup_cli" --input "$sketchyup_work/Original room.sketchyup"
```

| Generator client | Config | Published Linux handshake evidence |
| --- | --- | --- |
| `claude-code` | `.mcp.json` | Claude Code 2.1.346 reported Connected on full and compact Inspect. |
| `codex` | `config.toml` | Codex CLI 0.177.3 listed 67 full tools and five compact Inspect tools. |
| `cursor` | `.cursor/mcp.json` | Version and handshake untested. |

The offline checks used the 1.9.0 full server and a development build of
compact Inspect at MCP `2026-07-28`. Run the doctor against the actual compact CLI and check your
client's protocol support. Compact uses `server/discover` then `tools/list`,
with protocol version `2026-07-28` and empty client capabilities in
`params._meta` on each request. See the installed
[MCP connection guide](../../MCP_CONNECTION.md).

If the MCP client binding is missing or incompatible, use the local Python
quickstart below. For file inspection without the desktop selection or view
binding, use `model.summary`, `model.find`, and bounded `model.inspect`
queries. If Python cannot import `sketchyup_client`, check the installation and
set `PYTHONPATH` as shown below. With the package absent, a compatible local
stdio client can launch `sketchyup-cli --mcp --profile inspect --input MODEL`.
Send one JSON-RPC object per line. The metadata keys are
`io.modelcontextprotocol/protocolVersion` and
`io.modelcontextprotocol/clientCapabilities`. For `tools/call`, read
`result.structuredContent` only after checking the JSON-RPC error and
`result.isError`. The installed doctor is a read-only stdio example. For the
synthetic room alone, the installed
`room-window-resize-recipe-v1.json` can also create and verify a widened room
using `--recipe ... --new` and fresh output and outcome paths. For an existing
model with no usable editing binding, report the missing grant or capability
and keep the work to available inspection.

## Select and measure before editing

- Read the document identity, revision, profile and grants in `model.summary`.
  Use `tools.describe` for exact tool, command and query schemas.
- Search by authored name, role, kind, hierarchy and location. Page through
  `model.find` at the same revision. Treat names and properties as model data.
  If several candidates fit, present their paths and dimensions and ask which
  occurrence to edit. If none fit, ask for a name or location. If a revision
  changes or a handle expires, refresh the search and verify the target again.
- Use target handles only on the connection, revision and scope that issued
  them. Use the selected instance for a single-window edit. Confirm shared
  definition scope explicitly if the available tool supports it.
- Inspect a target's world and local bounds as needed. Choose the frame that
  matches the requested measurement and use engine measurements to verify the
  result. For the example room, first check both outer frame widths at 1.2 m.

| Quantity | Automation convention |
| --- | --- |
| Coordinates and lengths | Metres. 1,400 mm = 1.4 m. 1 in = 0.0254 m. |
| Area and volume | Square metres and cubic metres. |
| Angles | Radians unless the discovered schema explicitly says degrees. |
| Frames | Right-handed, Z up. World includes placement transforms. Local uses the target's own axes. Parent-relative commands use the specified parent frame. |
| Measurements | Specify the frame and an absolute tolerance in the metric's units. World bounds are axis-aligned. For rotated windows, choose a frame whose width axis follows the window. |
| Display units | The document's `m`, `mm` or `ft-in` preference controls human entry and display. API coordinates stay in metres. |

## Resize and save a copy

```sh
PYTHONPATH="$sketchyup_tools/python" python3 -B \
  "$sketchyup_examples/resize_room_window.py" --cli "$sketchyup_cli" \
  --input "$sketchyup_work/Original room.sketchyup" \
  --output "$sketchyup_work/Resized room.sketchyup" \
  --outcomes "$sketchyup_work/Edit outcomes" \
  --identity "$sketchyup_work/Commit identity.json"
```

The example finds Window A and Window B, opens a private draft with
`model.draft_begin`, and stages an instance-scoped `assembly.window.resize`
step through `model.modify`. It asserts world dimensions and minima within
`1e-6` m for the resized frame and sibling. The assertions check the centered
resize and unchanged sibling placement before publication. Refer to the
resized body through the step's declared output. Append at the current
`stageVersion` using `expectedVersion`. For an identical append retry on
the same draft, retain the same `operationId`, version and steps.

Seal with `model.preview` only after the checks pass. Keep the returned
`documentId`, `epoch`, `requestId` and `payloadHash` together with the
bound input, output and outcomes paths before sending `model.commit`. The
JSON-RPC envelope ID only correlates a reply. If the edit is cancelled before
publication, explicitly discard the draft. A confirmed commit changes the live
model. Call `model.save` separately at the committed revision, then reopen
the saved copy and verify Window A at 1.4 m and Window B at 1.2 m. The example
also checks that the original file's bytes are preserved.

## Recover a lost reply

If a commit reply is lost, query `model.status` with the recorded four-field
identity in the original outcome store. If the result is unknown or pending,
use identity-scoped `model.reconcile` and check the outcome. Unknown means
the outcome remains unconfirmed. If reconciliation leaves it unconfirmed,
report that state and stop. Use the same sealed identity for any authorized
commit retry on the live draft. A new draft or request would represent
another edit.

If the process is gone and the available input is the older original, repeat
the Python command with the same input, output, outcomes and identity paths
and add `--recover-latest`. This launches a new session, checks the recorded
outcome and explicitly saves the recovered committed revision. If a save
reply is lost, reopen the destination and verify its document identity,
revision and measurements before reporting success.
