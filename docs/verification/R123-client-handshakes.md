# R120/R123 installed-client MCP handshake evidence

On 2026-12-13, two installed Linux clients completed local stdio MCP discovery
and tool listing against `~/.local/bin/sketchyup-cli` 1.9.0
(SHA-256 `7b1fde1a1a94e46b176233652cec6e2efd1c1009b3161673cc707226fce98ce1`).
This early check covers the [R123 client matrix](../PR_ROADMAP.md#r123) and
provides real-client evidence alongside the [R120 offline probes](../PR_ROADMAP.md#r120).

| Installed client | Local entry point | Observed MCP exchange and client outcome |
| --- | --- | --- |
| Claude Code 2.1.346 | `claude mcp get sketchyup` after temporary local registration | Sent `server/discover` with MCP `2026-07-28`. SketchyUp returned success and advertised `2026-07-28`. The client sent `tools/list` at the same version and got success. Health reported Connected and the command exited 0. |
| Codex CLI 0.177.3 | Stdio `codex app-server`, then `mcpServerStatus/list` for `sketchyup` | Sent `server/discover` with MCP `2026-07-28`. SketchyUp returned success and advertised `2026-07-28`. The client sent `tools/list` at the same version and got success. The status response contained 67 tools for `sketchyup`. |
| Cursor, version unknown | None | Untested. No Cursor executable was found on PATH or in the checked system and per-user install locations. |

The recorded SketchyUp exchanges from both clients began with
`server/discover`. Codex's app-server driver used `initialize` to start its
separate local app-server connection. The observations cover handshake and
tool listing for the listed builds, entry points and server binary.

## Offline reproduction

Use a new private temporary root for each replay, outside the repository.
Resolve `<claude-binary>` to the installed executable and
`<codex-native-binary>` to the actual native executable behind the mise shim.
The Codex replay used the installed Node 26.13.0 package's
`@openai/codex-linux-x64/vendor/x86_64-unknown-linux-musl/bin/codex`. Verify the
three binaries with `--version` inside the isolation. Replace the placeholders
below with absolute paths before running the sandbox.

```sh
root='<private-temp-root>'
cli_bin='<sketchyup-cli-binary>'
claude_bin='<claude-binary>'
codex_bin='<codex-native-binary>'
mkdir -m 700 "$root"/{home,config,cache,data,state,runtime,tmp,work,codex,claude}
env -i PATH=/clients:/usr/bin:/bin \
  unshare --user --map-root-user --net bwrap \
  --unshare-pid --unshare-ipc --new-session --die-with-parent \
  --ro-bind /usr /usr --symlink usr/bin /bin --symlink usr/lib /lib \
  --symlink usr/lib64 /lib64 --dev /dev --proc /proc --tmpfs /tmp \
  --ro-bind "$cli_bin" /clients/sketchyup-cli \
  --ro-bind "$claude_bin" /clients/claude --ro-bind "$codex_bin" /clients/codex \
  --bind "$root" /test --chdir /test/work \
  --setenv LANG C.UTF-8 --setenv HOME /test/home --setenv TMPDIR /test/tmp \
  --setenv XDG_CONFIG_HOME /test/config --setenv XDG_CACHE_HOME /test/cache \
  --setenv XDG_DATA_HOME /test/data --setenv XDG_STATE_HOME /test/state \
  --setenv XDG_RUNTIME_DIR /test/runtime --setenv CODEX_HOME /test/codex \
  --setenv CLAUDE_CONFIG_DIR /test/claude --setenv DISABLE_TELEMETRY 1 \
  --setenv DISABLE_AUTOUPDATER 1 --setenv DISABLE_NONESSENTIAL_MODEL_CALLS 1 \
  --setenv CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC 1 -- /bin/bash
```

The sandbox showed only inactive loopback and had no mount of the host home
or repository. Runs used `umask 077` and no prompts, inference or API calls.

Place a line-transparent stdio recorder at `$root/proxy.py` so it is available
as `/test/proxy.py`. It accepts a case name (`claude`, `codex` or `control`),
creates `/test/work/<case>/outcomes` with mode 0700, and launches this subprocess
with piped stdin/stdout and stderr discarded.

```sh
case_dir='/test/work/<case>'
/clients/sketchyup-cli --mcp --new --output "$case_dir/model.sketchyup" \
  --outcomes "$case_dir/outcomes"
```

Forward client-to-server and server-to-client newline-delimited messages
unchanged and flush after each line. Close server stdin on client EOF. Inspect
each message in memory. For reproduction, retain only the method names
`initialize`, `server/discover` and `tools/list`, recording any other method
as `other`. Record the direction,
the date-formatted protocol version from
`params._meta["io.modelcontextprotocol/protocolVersion"]` or legacy
`params.protocolVersion`, and the server's success or numeric error code.
For discovery success, also record the date from `result.supportedVersions`.
Discard raw messages and client diagnostics after extracting the health or
status summary.

**Claude Code.** Run the following in the fresh sandbox. Registration affects
only the temporary configuration. A preliminary attempt to pass
`--mcp-config` and `--strict-mcp-config` directly to `mcp get` found no named
server and produced no exchange. The temporary local registration below
produced the observed handshake.

```sh
claude mcp add-json --scope local sketchyup \
  '{"type":"stdio","command":"/usr/bin/python3","args":["/test/proxy.py","claude"]}'
timeout 15s claude mcp get sketchyup </dev/null
```

**Codex.** Launch the following with pipes from a local JSON-lines driver.

```sh
codex app-server --listen stdio:// \
  -c 'mcp_servers.sketchyup.command="/usr/bin/python3"' \
  -c 'mcp_servers.sketchyup.args=["/test/proxy.py","codex"]' \
  -c 'mcp_servers.sketchyup.startup_timeout_sec=5'
```

Send the following to the app server's stdin. Wait for the reply to request 1
before sending the other two lines. Read the response to request 2, count
`result.data[].tools` for the entry named `sketchyup`, then close stdin.

```jsonl
{"id":1,"method":"initialize","params":{"clientInfo":{"name":"offline-compat-check","version":"1"}}}
{"method":"initialized","params":{}}
{"id":2,"method":"mcpServerStatus/list","params":{"serverName":"sketchyup","detail":"toolsAndAuthOnly"}}
```

## Synthetic server-only control

In a fresh sandbox, send the following lines to
`python3 /test/proxy.py control >/dev/null` and read its summary. These are
handwritten requests sent to the same installed server binary.

```jsonl
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"synthetic-control","version":"1"}}}
{"jsonrpc":"2.0","id":2,"method":"initialize","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}}}
{"jsonrpc":"2.0","id":3,"method":"server/discover","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}}}
```

The legacy `initialize` request returned `-32602` (invalid params). Adding the
required metadata to an `initialize` request reached dispatch and returned
`-32601` (method not found). `server/discover` with that metadata succeeded
and advertised `2026-07-28`, matching [ADR 0028](../decisions/0028-local-mcp.md).
