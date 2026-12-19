# 0190 — Headless rendering for file automation

**Status. Proposed architecture for [R158](../PR_ROADMAP.md#r158).**
This decision sets the runtime and delivery contract for
[R137](../PR_ROADMAP.md#r137) and [R142](../PR_ROADMAP.md#r142), with the same
image wire limits for [R138](../PR_ROADMAP.md#r138).

## Runtime boundary

Today the CLI selects `QGuiApplication` with Qt's offscreen platform for
standalone `--export-view` and `--export-sheets`. The ordinary `--session` and
`--mcp` entry points use `QCoreApplication` and share the automation session.
R131's CLI-only packaging evidence distinguishes the Qt Core and Gui shared
libraries from the display, QPA plugin and fonts required for measured export.
The presence-only optional capability check distinguishes installed helpers
from verified readiness. The Blender showcase script and presentation jobs
are separate workflows.
[CLI entry point](../../src/automation/main.cpp),
[session](../../src/automation/session.cpp),
[optional capabilities](../../src/automation/optional_capabilities.cpp),
[R131](../PR_ROADMAP.md#r131),
[showcase script](../../scripts/render-showcase.sh).

Keep the session parent on `QCoreApplication` from startup through shutdown.
Run one job per invocation of an optional, version-matched installed helper.
Only the helper starts `QGuiApplication`. This contains Qt platform startup
aborts and keeps GUI and font initialization away from discovery, numerical
inspection, modeling, save and GLB export. The CLI may retain its Qt Gui shared
library dependency. Its package dependencies must resolve with the optional
offscreen plugin, fontconfig configuration and font data absent.

The helper uses Qt offscreen with software painting into `QImage` for previews
and `QPdfWriter` for sheets. Reuse R064 section clipping and R078 orthographic
projection. Use the R092 sheet preflight and PDF byte renderer, including its
scale, reconciliation and loss reporting. R142 refuses broken views and any
view requiring a raster source the helper cannot produce. Initial previews
cover plan, front and section with a built-in technical line style and flat
section fill. Return omission notices for excluded content, such as textures
or effects. Explicit unsupported styles return an error. The headless path
requires no desktop session, GPU context, Blender or provider.
[Section geometry](0072-section-geometry.md),
[measured export](../../src/io/measured_export.cpp),
[sheet export](../../src/io/sheet_export.cpp).

Use an allowlisted helper environment with `QT_QPA_PLATFORM=offscreen`,
`QT_QPA_PLATFORMTHEME=generic`, fixed locale, UTC and unit scale. Resolve the
helper and matching plugin from the installation. On Linux use a package-owned
fontconfig configuration restricted to a versioned font set including DejaVu
Sans, with private runtime and cache directories. Check that the expected font
faces load for both features before accepting work. Use deterministic
substitutions within the approved set where sheet preflight permits them and
report those substitutions and any glyph losses. Treat a missing or mismatched
baseline font set as unavailable. Inherit no display socket, user font or
plugin paths, provider settings or credentials.

## Launch authority and snapshot provenance

Apply [ADR 0185](0185-mcp-authorization.md) before creating a job, probing the
runtime or looking in a cache. File `Inspect` with an explicit image grant can
preview the bound live document or an eligible read snapshot. File `Automate`
with that grant can also preview its own eligible draft. The grant defaults
off. Desktop `Inspect` and `Propose` use the separately consented R138 capture
of the bound viewport. File sheet PDF and GLB require `Automate` and the
independent export grant with its launcher-bound format and destination.
The image grant governs image delivery. Save has its own grant and target.
Changing a file binding or grant requires a new launch. Desktop revocation
closes the binding. Requests, model assets and client capability declarations
carry no authority to select executables, paths or grants.
Project the new operations only through an explicitly authorized surface.
Existing legacy sessions retain their existing operations and acquire no
render or export authority from a default profile.

Resolve and validate document identity, owner, revision, snapshot stamp and
draft version where applicable on the owner thread. Freeze the approved input
before dispatch. Send only the bounded immutable geometry, sheet records and
approved asset bytes needed for that job. The helper receives no live model,
document path, outcome store or final artifact destination. Existing drafts,
including wall-graph-derived geometry, supply their evaluated snapshot through
the same boundary. Image work confers no seal, commit or save effect. Keep
numerical review usable independently of image availability.
[Compact modeling](0186-compact-modeling.md),
[wall graph](0187-wall-graph.md),
[desktop proposals](0188-desktop-proposals.md).

Bound preview caching to the originating connection, in memory only. Use a
canonical key that includes the binding generation, document and exact snapshot
identity and content digest, live revision or draft version and identity,
projection, camera and scale, section planes and clipping, visibility, style,
pixel dimensions and encoder settings. Include the helper/renderer protocol and
build, Qt and software raster/encoder versions, and a digest of the effective
font configuration and font bytes. Hash normalized settings and the canonical
render input, including permitted assets. Cache lookup requires a runtime
fingerprint derived from the verified installed dependency set. Cache insertion
also requires the helper to report the same effective fingerprint. Bypass the
cache if that identity cannot be established without probing on lookup.
Retain up to eight validated PNGs per connection and 1 MiB in total per
session, evicting least recently used entries. Drop entries when their owner,
binding, grant or source expires or is invalidated. Cache neither failures,
PDFs nor native viewport captures.

Successful image metadata identifies the source revision, draft version if
applicable, normalized view and effective dimensions, omissions, renderer/font
fingerprint and SHA-256 of the PNG. Recheck scope, eligibility and
camera when applicable before lookup and delivery. A result from an invalidated
source is stale even if its pixels happen to match. Repeat inputs should yield
identical PNG bytes within an identical runtime fingerprint. Cross-runtime
checks compare projection and dimensions independently of pixel hashes. For
before/after comparison, use the same camera, scale, clipping and output
dimensions for both calls.

## Size and fallback

- Return at most one lossless, sRGB PNG per response. Width and height must
  each be within 1–1024 pixels with at most 1,048,576 pixels. Enforce those
  bounds before allocation and again at the helper boundary. R138 fits the
  consented viewport inside both caps using its actual pixel size, preserving
  aspect ratio and avoiding upscaling. R137 refuses out-of-range dimensions
  and preserves the requested framing and scale.
- Cap compressed PNG bytes at 360 KiB (368,640 bytes). Standard padded
  base64 costs `4 * ceil(bytes / 3)`, up to 491,520 ASCII bytes. In the
  existing MCP projection, image data in both structured content and the
  equivalent JSON text can consume 983,040 bytes before JSON overhead.
  Reserve the remaining 65,536 bytes for metadata, escaping, result wrappers,
  request ID and framing. The complete compact UTF-8 reply, including the LF
  on stdio, must be at most 1,048,576 bytes. Apply the same complete-message
  limit to JSON sessions and native MCP replies. Count bytes after the actual
  wrapping and serialization, before enqueueing or writing.
  [ADR 0028](0028-local-mcp.md), [MCP result wrapper](../../src/automation/mcp.cpp),
  [session writer](../../src/automation/session.cpp).
- If the image or framed reply exceeds a cap, return a small
  `LIMIT_EXCEEDED` error with reason `image_bytes` or `response_bytes`.
  A dimensions refusal uses `image_dimensions`. The caller can make a new
  request with smaller dimensions. A failed request yields no image data,
  placeholder, partial base64, alternate format or file/URI fallback.
  Numerical summaries, measurements and diffs stay available separately.
- PDF bytes travel only over the private helper channel. Apply a 64 MiB job
  cap to the PDF writer's output sink and the parent's receiver. Refuse
  overflow with `LIMIT_EXCEEDED` and reason `pdf_bytes`. GLB and PDF publish artifacts
  only at their own authorized destinations. Successful replies contain
  bounded artifact identity, source revision, size, checksum and loss notices.
  Check that the receipt fits before publication. A PDF checksum identifies
  the produced bytes. Existing PDF timestamps can vary between exports.

Unadvertised operations retain normal unknown-tool behavior. Validate authority
on every backend path, including direct and nested calls. A disabled
renderer in an authorized scope returns `RENDER_DISABLED` with reason
`disabled`. Absent or incompatible prerequisites return
`RENDER_UNAVAILABLE` with a stable reason from `helper_missing`,
`helper_incompatible`, `offscreen_unavailable`, `fonts_unavailable` or
`sandbox_unavailable`. Use `RENDER_FAILED` with `helper_crash` or
`invalid_helper_reply` for execution failures. Use `RENDER_TIMEOUT`,
`RENDER_CANCELED` and `STALE_SOURCE` with reasons `deadline`,
`canceled` and `source_invalidated` respectively.
Every failure carries a bounded `code`, fixed `message` and
`details.reason` in the session's `ok: false` error envelope or the MCP
tool's `isError: true` result. Keep subprocess stderr, paths and model
content private. Successful modeling calls and their response contracts
remain independent of these feature states.

## Supervision and publication

Start the installed executable directly with a versioned private protocol.
Bound serialized input to 32 MiB and diagnostics to 16 KiB per job. Admit one
render job per session and return a busy error for another, with no pending
render queue. Apply [ADR 0183](0183-helper-process-sandbox.md) before decoding
job data. Use least-privilege filesystem access to the approved runtime, fonts,
private scratch and job descriptors, with process creation and network access
blocked. Enforce memory, CPU and file limits as well as a monotonic wall
deadline of 10 seconds for PNG and 60 seconds for PDF, including startup.
Keep protocol input responsive to cancellation and disconnect while the
helper runs. Validate completion and publication on the owner thread.

Require a compatible startup handshake and one complete bounded result from
a cleanly exited child. Use framed startup phases to distinguish a Qt abort
during offscreen initialization from a later job crash. Check framing,
declared lengths, format, dimensions
where applicable and checksum before use. The helper writes only to private
channels isolated from session stdout. Cancel on request cancellation, EOF,
revocation, source invalidation or timeout. Terminate the job, escalate to
kill within 250 ms if needed and reap it. Cover parent death and close
descriptors and remove private scratch on all managed exits. Prefer
descriptor-backed temporary storage so an abrupt parent exit cannot leave
render artifacts at the destination. Do not retry automatically or cache a
failed job.

For export, check launch scope, supported format, source and preflight before
rendering. The parent owns private staging and final publication. Recheck the
verified current revision, cancellation and bound destination immediately
before atomic no-replace publication in the destination filesystem. Refuse a
changed parent directory, symlink or existing target. Discard unpublished
bytes on refusal or failure. Publication is the effect boundary. A later
cancellation or lost response preserves the completed artifact and any earlier
model commit. Export has no model-save effect.
[R142](../PR_ROADMAP.md#r142).

## Verification and support

- Extend the R131 clean installed CLI smoke test. With displays unset and the
  offscreen plugin, font configuration and fonts genuinely absent, verify
  discovery, inspection, measurements and existing JSON/MCP modeling and
  transaction flows, including save and GLB where separately authorized.
  Check that discovery and the connection doctor spawn no render helper.
  Verify the deterministic refusal for authorized preview and PDF, then issue
  another modeling request on the same stream.
- With the optional helper installed, exercise plan, front and section
  projection against known geometry and measured scale, plus PDF preflight,
  page sizes, page count and report. Test repeat PNG hashes and cache misses
  on source, draft, camera, style, renderer and font changes. Race revocation
  and source replacement against cache hits and completion. Compare numerical
  geometry independently of the image.
- Exercise both sides of every image and wire cap, including high-entropy
  PNGs, base64 padding, maximal IDs, escaped Unicode metadata and both MCP
  result representations. Assert byte counts on the emitted bytes. Exercise
  high-DPI capture, stale viewport and slow reader handling under R138.
- Inject missing helper, plugin and fonts independently. Inject startup abort,
  sandbox refusal, truncated or malformed output, oversized output, timeout,
  cancellation, EOF and parent death. Verify process cleanup, stream recovery,
  unchanged model state and no partial publication. Race destination
  replacement and cancellation against the final no-replace step.
- Record the tested Linux package, architecture, kernel/sandbox, Qt and
  plugin versions, font digest, dependency variants and client versions.
  Extend the R131 presence/readiness reporting without probing by default.
  Claim preview and PDF support only for the configurations exercised in an
  installed build. R131's connection evidence establishes the JSON baseline.
  Render support requires its own evidence under R137 and R142.
  [Support matrix](../SUPPORT_MATRIX.md).
