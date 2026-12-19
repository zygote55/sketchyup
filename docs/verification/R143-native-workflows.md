# R143 offline desktop and artifact verification

This record covers the isolated 1.13 development checkout based on the file
agent work. The separate placement and grouped embedded assistant changes
still need integration. The [desktop walkthrough](../MCP_WORKFLOWS.md) and
[artifact walkthrough](../MCP_ARTIFACTS.md) describe the user-facing paths.

## Build and focused checks

The Linux x86-64 build used Ninja, Qt 6.8.2 and Debug with debug symbols
disabled. The configuration and test selection can be repeated from this
checkout with the desktop test dependencies available.

```sh
cmake -S . -B build/review -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS_DEBUG=-g0 -DBUILD_TESTING=ON \
  -DSKETCHYUP_BUILD_CLI=ON -DSKETCHYUP_BUILD_DESKTOP=ON \
  -DSKETCHYUP_BUILD_PREVIEW_WORKER=ON -DSKETCHYUP_BUILD_IFC=OFF
cmake --build build/review
ctest --test-dir build/review --output-on-failure \
  -R '^(transaction_coordinator|pdf_worker.*|proposal_comparison|compact_export|preview_.*|mcp|compact_(artifacts|render|drafts|mcp|targets|steps)|native_proposal|agent_evaluation_matched_regressions_v1|agent_evaluation_matched_v1|python_client|external_inspection|mcp_generated_contract|mcp_connection_tools|optional_capabilities)$'
```

Of 23 focused checks, 21 passed locally. The two genuine helper checks
skipped because the host lacks Landlock. Both passed separately in an
offline Debian 13 guest with sandbox enforcement active. The installed
workflow on the host exercised numerical fallback, GLB publication, save
and reopen. A source archive was separately configured with the CLI-only
preset and checked with a Ninja dry run. It did not get a second full build.

## Native review

All eight programs below passed under X11 on Xvfb and Wayland on Weston,
each with Qt scale factors 1 and 2, for 32 successful runs. Wayland can
warn that waiting for an active window is unsupported. The tests also
exercise actual focus, keyboard activation and resulting model state.

- `desktop_room_proposal_tests` and `proposal_input_tests`
- `mcp_consent_tests` and `native_proposal_mcp_tests`
- `native_mcp_tests` and `desktop_inspection_tests`
- `assistant_panel_tests` and `assistant_preview_tests`

The room test used the command copied from the consent dialog. The client
could propose a change and disconnect. A person applying the displayed
proposal widened Window A to 1.4 m while Window B remained 1.2 m. Native
Undo restored the old model. An intervening edit retired a competing proposal.

## Sandboxed artifacts

The guest verified the staged binaries and runtime files by SHA-256.
Inspect with `--images` returned a 160 × 96 PNG of 871 bytes and accepted
numerical inspection on the same connection. Automate with a bound
`--grant-sheet-pdf` destination returned a one-page, 3,965-byte PDF.
The bytes matched the receipt. Repeating publication returned `FILE_EXISTS`.
The desktop, PNG and PDF workflows ran separately. A single combined
`--require-images --require-pdf` run remains unverified.

Publication requires a Linux filesystem supporting anonymous temporary
files and hard links. The numerical review path remains available without
rendering. No hosted model calls or release packaging sign-off were part
of these checks.
