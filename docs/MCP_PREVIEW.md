# Preview a file model over compact MCP

Launch compact MCP with `--images` to grant image delivery for the bound
file. Both profiles can preview the live model. Automate can also preview a
draft owned by that connection. The image grant is off by default. Check
`model.summary.grants.image` and discover `model.render` with `tools/list`.
Without the grant, the render tool is absent from discovery and a direct call
returns the usual unknown-tool error. Choose a new launch to change the grant.

```sh
sketchyup-cli --mcp --profile inspect --input /absolute/model.sketchyup --images
sketchyup-cli --mcp --profile automate --input /absolute/model.sketchyup \
  --outcomes /absolute/private-outcomes --images
```

See the [stdio connection guide](MCP_CONNECTION.md) and
[ADR 0190](decisions/0190-headless-rendering.md).

## Request a view

Call `model.render` with arguments like these.

```json
{
  "view": {
    "projection": "plan",
    "width": 640,
    "height": 480,
    "center": [2, 1.5, 0],
    "pixelsPerMetre": 80,
    "style": "technical"
  }
}
```

| Field | Contract |
| --- | --- |
| `view.projection` | `plan` looks from +Z with +Y up. `front` looks from −Y with +Z up. `section` looks from the negative side of the selected plane normal. All views are orthographic. |
| `view.width`, `view.height` | Required integers from 1 to 1024 pixels. The total limit is 1,048,576 pixels. |
| `view.center` | Optional world coordinates in metres. The default is the world origin for plan and front and the closest point on the selected plane to the origin for section. |
| `view.pixelsPerMetre` | Optional scale from 0.001 to 1000. The default is 32. |
| `view.section` | Existing section ID as a decimal string. Required for section projection and omitted for plan and front. Use `model.inspect` with `sections.query` to obtain IDs. |
| `view.style` | Optional. `technical` is the default and only supported value. |
| `documentId`, `expectedRevision` | Optional pins using the same identity and decimal-string revision as `model.inspect`. Read `model.summary` for the live revision. |
| `draftHandle`, `expectedVersion` | Automate only. Supply both to render an owned draft at its current stage version. When pinning `expectedRevision` for a draft, use the candidate revision returned by `model.inspect` for that handle and version. |

Successful results include `documentId`, `revision`, the normalized `view`,
`omissions`, `mimeType` set to `image/png`, standard padded base64 in `data`,
the PNG `sha256`, and a `runtimeFingerprint`. Draft results also include
`draftHandle` and `stageVersion`. Decode the PNG once from `structuredContent`
or from the equivalent MCP JSON text block. The PNG is capped at 368,640 bytes
and the full stdio reply, including its LF, is capped at 1,048,576 bytes.

Read `omissions` for excluded content and appearance effects. Use the same
center, scale, section settings, and dimensions to compare live and draft
images. Use `model.inspect` to verify geometry and measurements independently.
Each preview starts a fresh helper job. Rendering leaves the model and draft
unchanged.

## Runtime and fallback

Build the optional Linux x86-64 helper with
`-DSKETCHYUP_BUILD_PREVIEW_WORKER=ON`. Image delivery requires the matching
`sketchyup-preview-worker`, Qt's offscreen platform plugin, the packaged
DejaVu Sans font and font configuration, and the helper sandbox with Landlock
and seccomp. The CLI's stdio parent runs without a display or GPU. Discovery
reflects the launch grant and can advertise `model.render` when the helper
runtime is unavailable.

| Error | `details.reason` | Client action |
| --- | --- | --- |
| `LIMIT_EXCEEDED` | `image_dimensions`, `image_bytes`, `response_bytes` | Retry with smaller dimensions. |
| `INVALID_ARGUMENT` | `unsupported_style` | Omit the style or request `technical`. |
| `RENDER_UNAVAILABLE` | `helper_missing`, `sandbox_unavailable`, `helper_incompatible`, `offscreen_unavailable`, `fonts_unavailable` | Continue with `model.inspect` on the same connection. |
| `STALE_REVISION`, `STALE_STAGE_VERSION` | | Refresh the live or draft source identity before retrying. |

A failed render returns an error with no image data. After a missing helper
or sandbox refusal, send the next numerical inspection request on the same
stdio connection with the same live or draft scope.

## Verification

From a configured CLI build, run the focused stdio test.

```sh
ctest --test-dir build/cli-only -R '^compact_render$' --output-on-failure
```

The test creates a private model from the section-plane example. It covers
launch grants in both profiles, view validation, draft identity and stage
version, and numerical inspection on the same stream after runtime refusal.
With the runtime available it also checks the PNG bytes and dimensions, the
wire budget, plan, front and section metadata, repeated output, and the
difference between the live and draft render at the same scale and framing.
Use the direct command below on a host with a working helper to require PNG
delivery.

```sh
python3 -B tests/compact_render_test.py --cli build/cli-only/sketchyup-cli \
  --root . --require-images
```
