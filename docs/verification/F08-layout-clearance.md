# Layout and clearance checks

Local development snapshot on 2026-12-13, based on `e872b691` in the
separate `t3/placement-alignment-spacing` checkout. The patch and file
automation branches do not include this runtime. This record covers
[R144](../PR_ROADMAP.md#r144) and [R145](../PR_ROADMAP.md#r145).

## Reproduce the checks

Use a desktop build with tests enabled. In that checkout run the following
after building the targets. Run the input suites under X11 and Wayland at
both normal and double scale with a working keyboard seat.

```sh
ctest --test-dir "$build" --output-on-failure \
  -R '^(placement_layout|clearance|measurement_assertions|commands|transaction_dispatch|assistant_tool_surface|native_assistant_session|inspection_session|tool_reference_drift|mcp|hosted_components|history_commands|transform_selection)$'
```

The focused run passed 12 of 13. The separate `transform_input_tests`,
`desktop_inspection_tests` and `native_mcp_tests` binaries each passed on
Xvfb and nested Weston at 1× and 2× using software rendering. The generated
CLI and desktop schemas matched the executables. The embedded assistant
baseline stayed unchanged.

## What to verify manually

1. Place three unequal cabinets in a rotated group. Fix the anchor, align
   their edges, then choose two fixed ends and distribute equal gaps. Inspect
   the gaps in group coordinates. Repeat the operation at exact fit and check
   that it creates no extra undo entry. Repeat with translated coordinates,
   equal minima and shared instances. An undersized span or a locked or
   hosted placement must leave the entire selection unchanged.
2. Select whole solids and use **Edit → Check clearance**. Step through
   multiple pages and select a pair. Check the solid and dashed outlines,
   model display units and textual classifications. Change the model or
   selection and confirm stale highlights disappear.
3. Query `geometry.clearance` on separate, touching, overlapping and
   contained solids, including mirrored geometry and cavities. Append a
   move that would violate `assert.clearance`. Verify the earlier draft
   still commits, with no partial paint, move or new geometry.

The bounded kernel accepts a single material component with optional cavities
and at most 256 triangles per operand. It reports indeterminate results for
unsupported geometry, ambiguous volume or exhausted budgets. Those results
cannot satisfy an assertion. The interface accepts 2–32 selected objects.

## Follow-up on 2026-12-14

The combined review found that the clearance dialog could retain old highlights
during a preview, modeling gesture or uncertain publication. The window now
invalidates the results and the viewport suppresses stale highlighting. The
rebuilt desktop inspection fixture passed under X11 and Wayland at both 1×
and 2×, including the preview and publication-fence cases.

The host lacks Landlock. In an offline Debian 13 guest with Landlock and
seccomp active, the inspection test passed with absolute fontconfig paths
and `FONTCONFIG_USE_MMAP=0`. The command suite passed the text cases but
was stopped during slow terrain stamping under emulation. The complete
command suite still needs a supported release host.
