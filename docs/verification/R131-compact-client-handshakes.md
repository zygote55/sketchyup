# R131 offline inspect-profile handshakes

On 2026-12-13, Claude Code 2.1.346 reported Connected and exited 0. Codex
CLI 0.177.3 returned five tools through `mcpServerStatus/list`. Both sent
`server/discover` and `tools/list` using MCP `2026-07-28`. Both requests
succeeded, discovery advertised that version, and both lists contained
`model.find`, `model.inspect`, `model.summary`, `tools.describe`, and
`tools.search`.

The isolated development build still reports 1.9.0. Its binary SHA-256 was
`0f42ba39d6dfabe9f0fc77affbabe1305e526850262b6e68a1b7bc46b8d82e27`.

## Reproduction

Follow the [R123 sandbox, recorder, and client commands](R123-client-handshakes.md#offline-reproduction).
Copy `build/cli-only/sketchyup-cli` and `examples/m5-room-before.sketchyup` into
the private temporary root and mount the copies read-only at the paths below.
Before launching clients, confirm a distinct network namespace where the sole
interface is inactive loopback. Verify that the host home and `/run` are absent.
Use this recorder command
without creating outcomes directories.

```sh
/clients/sketchyup-cli --mcp --profile inspect --input /test/inputs/m5-room-before.sketchyup
```

Compare the recorded tool names with Codex's status response. Verify the model
digest is unchanged and delete the temporary root.
