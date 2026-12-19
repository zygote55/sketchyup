# A09 local diagnostics check

On 2026-12-13 the working tree based on `e872b691` was built in Debug mode
with the CLI and tests enabled, first without the desktop and then with the
desktop and temporary local Wayland and XCB build dependencies. The version remained
1.9.0. The [release acceptance procedure](../M10_ACCEPTANCE.md#proposed-191-patch-a09)
still applies to any future release candidate.

## Before and after

The [offline audit](../../scripts/verify-automation-audit.py) returned
byte-identical JSON on the installed 1.9.0 CLI and a separate installation
before the fixes. See the [baseline](R120-automation-audit.md) for the
request bytes, inputs and assistant hashes.

On the modified CLI, session and MCP retained `INVALID_REQUEST` for all five
invalid edits. The former identical messages now identify the following issues.

| Invalid input | Diagnostic |
| --- | --- |
| Width of 1400 metres | `/commands/0/width` permits 0.3 to 10 |
| Definition scope | `/commands/0/scope` requires `instance` |
| Numeric body ID | `/commands/0/body` requires a positive decimal string |
| Unknown command | `/commands/0/command` requires a supported name |
| Extra property | `/commands/0` contains an unknown parameter. The caller's field name is withheld. |

The transaction tests also checked a failure at the second command, a missing
`/request/target`, malformed discriminators and successful retries in the
unchanged draft. A string of length 2,049 in `entity.properties` reported
the 2,048-character limit at `/commands/0/values/value`. New rooms
returned `Window A` and `Window B`. Tests covered shared definition edits,
instance-only resize, reload, and adoption and resize of the legacy room.
The offline provider replay regenerated the original frozen inputs without
changes to the corpus manifests. The script-only preflight and terrain filter
limitations remain as documented in the [agent guide](../AI_MODELING.md#preflight-terrain-data-and-unused-resources).

## Verification and limits

- The focused CTest run passed 19 of 20 tests. It included the
  [17 offline controls](../../tests/agent_evaluation_v1/README.md), nine
  [scoring checks](../../tests/agent_evaluation_v1/test_oracle.py), the
  [automation audit](../../scripts/verify-automation-audit.py), transaction
  tests, recipes, offline corpus replay and scoring.
- Six temporary fault injections confirmed the audit rejected a JSON-RPC
  failure, an unexpected draft version after preflight, incorrect backend
  codes for resize and terrain filtering, a false label count and an
  unexpected catalog cursor.
- Both shell examples in the [connection walkthrough](../AI_MODELING.md#connect-edit-and-reopen-over-stdio)
  ran against a temporary installation. The saved copy reopened with window
  widths of 1.4 m and 1.2 m. The original bytes were unchanged.
- The MCP listing retained 67 tools and 242,040 bytes. All eight CLI and two
  desktop contracts matched the repository. The tool reference, six embedded assistant
  surfaces and native format checks passed.
- The existing `inspection` test stopped on the baseline and modified builds
  at text creation with `sandboxUnavailable: landlock (Operation not supported)`.
  The sandbox requirement remains enabled. This diagnostics check covered
  desktop discovery only. It did not exercise interactive desktop editing.
- The [real client matrix](R123-client-handshakes.md) covers the installed
  1.9.0 binary. The modified CLI was exercised directly over stdio. No live
  provider inference, release build or publication was performed.

## Follow-up on 2026-12-14

The diagnostics, external-read and layout inspection binaries all passed in
an offline Debian guest with Landlock and seccomp active. The guest used
absolute fontconfig paths and `FONTCONFIG_USE_MMAP=0`. The binaries and
sandbox rules were unchanged.
