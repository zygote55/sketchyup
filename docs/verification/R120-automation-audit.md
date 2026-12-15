# R120 offline automation audit baseline

Captured with `~/.local/bin/sketchyup-cli` (`sketchyup-cli 1.9.0`, binary SHA-256
`7b1fde1a1a94e46b176233652cec6e2efd1c1009b3161673cc707226fce98ce1`). The source
reference is the local `v1.9.0` tag at `a1e7e170896fb4d15d80c5f30e7947888e6c39e8`.
The audit used local processes with a private temporary working directory,
home, outcome stores and model files. The measurements provide historical
evidence for [R120](../PR_ROADMAP.md#r120). The separate
[installed-client matrix](R123-client-handshakes.md) covers discovery and tool
listing. This audit did not exercise desktop interaction or live providers.

## Headless MCP discovery

Send this exact compact request with one trailing LF as the first line to
`--mcp --new --output capture.sketchyup --outcomes capture-outcomes`:

```json
{"jsonrpc":"2.0","id":3,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}}}
```

The request is **171 bytes** and the raw response is **242,040 bytes**, both
including the LF. The response SHA-256 is
`28de577613ebb514ac8d02c30cdb9733dc286368f8f2e131ba98b6344537009e`.
Count the full JSON-RPC response before parsing or reserializing. It has ID `3`,
`resultType: "complete"`, `cacheScope: "private"`, `ttlMs: 0`, and server info
`sketchyup` version `1.9.0`. It contains **67 tools**, **56** descriptions equal
to `<name>: shared versioned SketchyUp operation`, and **zero** `outputSchema`
fields. The catalog fits one page, with no `nextCursor`. There are zero mandatory
startup calls for this exchange.

```sh
(
  set -eu
  cli=${SKETCHYUP_CLI:-$(command -v sketchyup-cli)}
  audit_dir=$(mktemp -d)
  trap 'rm -rf -- "$audit_dir"' EXIT
  cd "$audit_dir"
  printf '%s\n' '{"jsonrpc":"2.0","id":3,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}}}' > request.jsonl
  env -i HOME="$audit_dir" XDG_CONFIG_HOME="$audit_dir/config" \
    XDG_CACHE_HOME="$audit_dir/cache" XDG_DATA_HOME="$audit_dir/data" \
    LANG=C.UTF-8 "$cli" --mcp --new \
    --output capture.sketchyup --outcomes capture-outcomes < request.jsonl > response.jsonl
  wc -c request.jsonl response.jsonl
  sha256sum response.jsonl
)
```

| Additional stdio probe | Request / response bytes with LF | Observed result |
| --- | ---: | --- |
| ID `1`, `initialize` with legacy `protocolVersion: "2025-11-25"`, `capabilities: {}` and `clientInfo: {"name":"r120-probe","version":"1"}` | 156 / 134 | `-32602`, `Every request requires protocol version and client capabilities metadata` |
| ID `2`, `initialize` with the same `_meta` as ID `3` | 171 / 80 | `-32601`, `Unknown MCP method` |
| ID `4`, `server/discover` with the same `_meta` | 176 / 605 | Complete result, `supportedVersions: ["2026-07-28"]`, server info, capabilities and instructions |
| ID `5`, `server/discover` with `_meta` version `2025-11-25` | 176 / 155 | `-32022`, `Unsupported MCP protocol version`, with requested and supported versions |
| ID `6`, `tools/list` with `params: {}` | 59 / 134 | `-32602`, metadata required |
| ID `7`, `tools/list` with the same `_meta` and `cursor: "next"` | 187 / 119 | `-32602`, nonempty cursor unsupported |

`--mcp-capabilities` reported a 67,584-byte request limit, 1,048,576-byte response
limit, request depth 64, up to eight subscriptions, and a tool rate of two per
second with burst 120. The process emitted only JSON-RPC on stdout, with empty
stderr and exit status `0` after EOF in these protocol probes.

## Model observations

The [automated replay](../../scripts/verify-automation-audit.py) can be run
from the repository root with
`python3 scripts/verify-automation-audit.py --cli "$(command -v sketchyup-cli)" --root .`.
The observations below come from an independent installed-process capture.

Create the room with [the shipped room recipe](../../examples/room-recipe-v1.json).
Use `--script` with a one-command JSON array to add an unassigned swatch
(`material.create`, name `R120 unused swatch`, color `[0.2,0.4,0.6]`), saving to a
new input file at revision `"2"`. Run each preflight alone through `--script`
without an output path and through `transaction.apply` at stage version `0` in
both `--session` and `--mcp`. Send compact JSON lines using the session
`{"id":"…","request":{…}}` envelope or MCP `tools/call` with `_meta` from ID `3`.
Carry the document ID and current revision from `session.describe`.

### Observed 1.9.0 limitations

| Probe | Normalized observation |
| --- | --- |
| `terrain.inspect_source`, `format: "points"`, `columns: "XYZ"`, `units: "m"` | The script returned `inspected` at revision `"2"` for base64 of `512300 4189200 10\n512310 4189200 11\n512300 4189210 12\n512310 4189210 13\n`. Source bounds were `[512300,4189200,10]` to `[512310,4189210,13]`, with proposed origin easting `512300`, northing `4189200`, elevation `0`. Staging returned `INVALID_OPERATION` with `terrain.inspect_source has no history entry`. |
| `document.purge_unused`, `dryRun: true` | The script returned `committed` at the same revision `"2"`, reporting only the unused swatch and no candidate definitions or assets. Staging returned `INVALID_OPERATION` with `A prepared operation must produce exactly one composed edit`. |
| `entities.query` against the [DEM fixture](../../tests/fixtures/terrain-dem-v34.sketchyup) | The `kind: "terrain"` filter returned `INVALID_REQUEST` with `Unknown parameter value`. The recursive query without that filter returned `Terrain` with `ownerKind: "terrain"` and `Terrain tile 1` with `ownerKind: "geometry"`. `terrain.describe` using the root body ID reported one tile. |
| Recursive room label search | `nameContains` matched zero `Window A`, one `Window B`, and one `Recipe window`. |
| Five bad `assembly.window.resize` commands | Setting `width` to `1400` m, setting `scope` to `"definition"`, using a numeric `body` ID, setting `command` to `"assembly.window.unknown"`, or adding `extra: true` each returned `INVALID_REQUEST` with `Parameter must match exactly one supported schema`. The draft still had stage version `0` and zero commands. |

For example, one compact run measured request/response sizes of `426/115`
bytes over session versus `615/396` over MCP for staged terrain inspection,
and `285/131` versus `474/428` for staged purge. Each count includes the LF
and the actual transport envelope. These diagnostics, filter and label results,
and catalog description/schema counts describe the installed baseline for
comparison with the planned improvements.

### Verified edit and save behavior

In both transports, apply `assembly.window.resize` with `scope: "instance"`,
`width: 1.4` and the string body ID from the `Recipe window` row. The corrected
command applied on the same draft after the failed probes. Draft inspection
measured a width of 1.4 m at proposed revision `"3"`. Aborting preserved live
revision `"2"` and width 1.2 m.

Reapplying in a fresh draft, previewing and committing advanced the revision
once to `"3"`. A begin at revision `"2"` returned `STALE_REVISION`. A duplicate
commit with the preview's original `requestId` and `payloadHash` returned the
same receipt at revision `"3"`, including after saving and reopening in a new
process using the same outcomes. Both saved copies reopened with local bounds
dimensions `[1.4,0.1,1]` m for the resized window and `[1.2,0.1,1]` m for its
sibling. The resize report recorded `madeUnique: true` and 0.08 m member
thickness. The saved copies were byte-identical to each other. SHA-256 checks
confirmed the room and DEM inputs stayed byte-identical to their starting files.
Session streams with failed requests exited `1` at EOF after responding to
subsequent requests. The corresponding MCP streams exited `0`.

## Embedded assistant surface

These are the provider-facing compact tool-array `toolsSha256` values from
[the checked-in fixture](../../tests/assistant-tool-surface-baseline.json). A
local `git diff v1.9.0 -- tests/assistant-tool-surface-baseline.json` was empty.

| Surface | SHA-256 |
| --- | --- |
| `advanced` | `fda5918a962773a9e1d53685dab17718dd66eeadaca4d8830553475cd33d97a4` |
| `every-command-with-clarification` | `3536083de49b56cb4293ed5333a9f7e11d004a2c687ff7ac9abbf472aee702dc` |
| `inspection-only` | `a57d3354be1055764621ae426cab8b1b8bc0a16f06d2a4a59423b4f825720d2d` |
| `resize` | `29a9cd6586513d69754d9222a3388c1c8c6477ea861f750c56f5943ff9f596db` |
| `room` | `eb55643cfcd16d8ef69b8f3576180a79b558bb261ad92c90442dc7b2d89f68f7` |
| `site` | `831745458a44d8713c153625ca9727e8ed22822e1b1212faaeaa7a6616ff2d14` |

## Independent build check

Before the R121 and R122 fixes, a fresh Debug build with
`SKETCHYUP_BUILD_DESKTOP=OFF`, `SKETCHYUP_BUILD_CLI=ON` and `BUILD_TESTING=ON`
passed `automation_audit`, `assistant_tool_surface` and `tool_reference_drift`.
The compiled assistant test checked all six surfaces against the fixture.
Running the audit against the temporary installation and the installed 1.9.0
binary produced byte-identical JSON reports. For related conformance coverage see
the existing `mcp`, `automation_session`, `transaction_dispatch`, `inspection`,
`model_recipes`, `terrain_import`, `purge_unused`, `shipped_recipes`, and
`tool_reference_drift` tests listed in the [roadmap](../PR_ROADMAP.md#r120).
