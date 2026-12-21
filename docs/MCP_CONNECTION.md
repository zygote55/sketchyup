# Install the CLI and check a local MCP connection

Use the [paired room walkthrough](MCP_WORKFLOWS.md) to compare desktop approval with [file export](MCP_ARTIFACTS.md).

See [Local desktop access](MCP_DESKTOP.md) to grant or revoke inspection for a single open window.

See [File previews](MCP_PREVIEW.md) for the optional offscreen worker and
the separate image grant. Both are disabled by default.

Use the `cli-only` CMake preset for stdio MCP, file inspection, and other
command-line workflows on Linux. It builds the CLI, its packaged helpers and
the built-in assembly bundles. The test preset runs the focused MCP and
inspection checks. For the full test suite, build the default target in the
same build directory before running CTest there.

## Dependencies

| Scope | Requirements |
| --- | --- |
| Configure and build | CMake 3.25+, Ninja, a C++20 toolchain, Qt 6.8+ development components Core, Gui and Network, and OpenSSL 3 Crypto development files. Python 3 is required by the preset's test configuration. |
| CLI runtime | Qt 6 Core and Gui shared libraries and their system dependencies. MCP uses `QCoreApplication` and needs no display server, Qt platform plugin, or fonts. |
| Connection tools | Python 3.10+ and the standard library. |
| Optional features | Text generation needs the text worker and fonts. Extension operations use the extension worker. Blender is a separate dependency for Blender workflows. Explicit measured view and sheet export use `QGuiApplication` with the Qt offscreen plugin and fonts. |

Qt Network and OpenSSL are configure/build requirements for the product and test
targets declared with CLI enabled. On the tested executable the Qt libraries in
the dynamic dependency list were Core and Gui. Qt Base supplies the CMake Qt
components (for example, `qt6-base-dev` on Debian and `qt6-base` on Arch).
Debian also needs `libssl-dev` for the OpenSSL CMake dependency. The CLI preset
does not require the desktop, Qt Widgets, a Wayland compositor, or IfcOpenShell.

## Build and install

From the source root, install into a temporary prefix for a no-display smoke
test with the included sample model.

```sh
cmake --preset cli-only
cmake --build --preset cli-only
ctest --preset cli-only

mcp_prefix="$(mktemp -d)"
cmake --install build/cli-only --prefix "$mcp_prefix"
mcp_cli="$mcp_prefix/bin/sketchyup-cli"
mcp_model="$mcp_prefix/share/doc/sketchyup/examples/m5-room-before.sketchyup"
mcp_tools="$mcp_prefix/lib/sketchyup"

env -u DISPLAY -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM \
  "$mcp_tools/sketchyup-mcp-doctor.py" --cli "$mcp_cli" --input "$mcp_model"
```

The doctor launches a temporary `inspect` session with private home and XDG
directories and a minimal environment. It performs `server/discover`,
`tools/list`, `model.summary`, and the read-only `entities.query` through
`model.inspect`. A successful JSON report gives the protocol, profile, tool
count, query name, and optional helper presence. Presence of Blender, the text
worker, or the extension worker is checked without running the helper. Missing
optional helpers do not block model inspection. The doctor starts no client
application or provider and inspects no credentials.

The default MCP wire version is `2026-07-28`. For Cursor, append
`--mcp-adapter 2025-11-25` to the doctor command above. It checks
`initialize` and `notifications/initialized` before listing and calling tools.
The same option works with the file-backed CLI in full, Inspect and Automate
modes. It does not apply to a desktop socket or `--mcp-connect`.

The separate doctor option `--protocol-version 2025-11-25` tests refusal on
the default server. It returns `-32022` and the supported version. There is
no automatic fallback.
See [ADR 0184](decisions/0184-mcp-handshake-compatibility.md).

| Doctor status | Meaning and next action |
| --- | --- |
| 0 | Discovery, listing, and model inspection passed. |
| 2 | Invalid arguments. Supply absolute paths to an executable CLI and a readable native model. |
| 3 | Could not run the subprocess or open the model. Read the CLI diagnostic, check shared libraries, and confirm the binary accepts `--profile`. |
| 4 | Incompatible handshake. Use a client and CLI that speak the same advertised MCP version. |
| 5 | Unexpected MCP response or failed inspection. Check that the CLI emits JSON-RPC on stdout and supports the compact inspect tools. |
| 6 | The subprocess took more than 15 seconds. Try the installed sample model to distinguish startup problems from model size. |

## Print a client configuration

Run the generator with the absolute paths to an MCP-capable CLI and a local
model. Review the snippet before adding it to a client. The generator prints to
stdout and performs only local path checks.

```sh
"$mcp_tools/sketchyup-mcp-config.py" --client codex \
  --cli "$mcp_cli" --input "$mcp_model"
```

| `--client` | Output |
| --- | --- |
| `claude-code` | A stdio entry in the `mcpServers` JSON object for `.mcp.json`. [Claude Code MCP configuration](https://code.claude.com/docs/en/mcp) |
| `codex` | A `[mcp_servers.sketchyup]` TOML table for `config.toml`. [Codex MCP configuration](https://learn.chatgpt.com/docs/extend/mcp?surface=cli#configtoml-examples) |
| `cursor` | A `mcpServers` JSON object for `.cursor/mcp.json` with `--mcp-adapter 2025-11-25`. [Cursor MCP configuration](https://cursor.com/guides/coding-agent-mcp) |

The default `inspect` profile grants read-only access to the input model. Use
`--profile automate --outcomes /absolute/private-outcomes` to bind an explicit
outcome store for private automation. For save access,
add `--output /absolute/target.sketchyup` to bind a save destination. Choose a
separate output model when you want to preserve the input file. Keep the model
paths outside the outcome directory. Outcome storage and the output file are
created by the CLI when required by the session. The generator does not
create them.

## Tested hosts and clients

The CLI-only build and installed workflow tests passed on Debian 13 x86-64
with Qt 6.8.2 and Python 3.13.5. The checks covered paths with spaces and
Unicode, missing helpers, incorrect paths, malformed responses, protocol
refusal, duplicate object names and recovery after a dropped commit reply.

The following client checks used temporary client state and a network-disabled
namespace. Each tested build sent `server/discover` and `tools/list` using MCP
`2026-07-28`. These checks cover connection and discovery only.

| Client | Version | Full 1.9.0 | Development CLI with compact Inspect |
| --- | --- | --- | --- |
| Claude Code | 2.1.346 | Connected | Connected, five tools listed |
| Codex CLI | 0.177.3 | 67 tools listed | Five tools listed |
| Cursor | Unknown | Untested | Untested |

In a separate 1.16.1 check, Cursor CLI `2026.12.15-99da7c2` on Linux
listed 5 Inspect, 14 Automate and 72 full tools using the explicit adapter.
This covered CLI discovery only. The Cursor desktop editor was not tested.

For a complete offline edit and recovery exercise, see
the [modeling quickstart](skills/sketchyup/SKILL.md). The source repository
records client reproduction steps in `docs/verification/R123-client-handshakes.md`
and `docs/verification/R131-compact-client-handshakes.md`.
