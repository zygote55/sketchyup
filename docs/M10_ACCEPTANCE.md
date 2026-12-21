# M10 Extended release acceptance

This procedure defines the gate for one Extended release; it is not an acceptance
result. M10 delivers Extended workflows "in separately gated releases"
([BUILD_PLAN.md](BUILD_PLAN.md#5-milestones-and-dependencies)), so each Extended row,
or a named group of rows, is accepted on its own release candidate with its own
record. The first is scope row F01, documentation sheets ([SCOPE.md](SCOPE.md)),
released as SketchyUp 1.1.0. Its record is `docs/verification/F01-1.1.0.md`. The second
is scope row F02, configurable components, released as SketchyUp 1.2.0 on 2026-10-17. Its record
is `docs/verification/F02-1.2.0.md`. The third is scope row F03, terrain and site tools, released as
SketchyUp 1.3.0 on 2026-10-22. Its record is `docs/verification/F03-1.3.0.md`. The fourth is
a named group of rows, the 1.4.0 group: scope rows F04 (IFC and STEP exchange), F05 (camera paths and
batch presentations), F06 (custom styles and asset catalogs) and F07 (quantities, reports and schedules);
the `.skp` import of C01, import only ([ADR 0176](decisions/0176-skp-import.md)), on the narrowed claim of owner decision 11 (2026-10-28); the delivered parts of C03 (R104.a) and C04 (R105.a), as owner decision 12 records (2026-10-28); the offline coordinates
of C06, R107.a only ([ADR 0181](decisions/0181-maps-geolocation-feasibility.md)); and the helper process
sandbox, R109 ([ADR 0183](decisions/0183-helper-process-sandbox.md)). It is one release, SketchyUp 1.4.0,
with one record, `docs/verification/G-1.4.0.md`, written at its release candidate. It was released as
SketchyUp 1.4.0 on 2026-10-29. The fifth is SketchyUp 1.5.0, which follows the same gate and is set out in
[The 1.5.0 release](#the-150-release) below. Its record is `docs/verification/G-1.5.0.md`, written at its
release candidate. It was released as SketchyUp 1.5.0 on 2026-10-31. The sixth is SketchyUp 1.6.0, which follows
the same gate and is set out in [The 1.6.0 release](#the-160-release) below. Its record is
`docs/verification/G-1.6.0.md`, written at its release candidate. It was released as SketchyUp 1.6.0 on 2026-10-31.

The gate builds on the accepted 1.0 gate ([M9 acceptance](M9_ACCEPTANCE.md),
[record](verification/M9.md)). It does not re-audit M0–M9. It shows that the
release candidate (RC) still passes every automated release check, that the Extended
row meets its acceptance text, and that the upgrade and format promises of
[ADR 0162](decisions/0162-release-versioning.md) hold against the previous release.
Every roadmap entry for the row must merge, with the CI verdict green at each merged
head (the fast tier, [ADR 0170](decisions/0170-ci-tiers.md)), before the record is
accepted; the full tier must then pass at the RC (below). For F01 those are [R090](PR_ROADMAP.md#r090),
[R091](PR_ROADMAP.md#r091) and [R092](PR_ROADMAP.md#r092); for F02,
[R093](PR_ROADMAP.md#r093) and [R094](PR_ROADMAP.md#r094); for F03,
[R095](PR_ROADMAP.md#r095) and [R096](PR_ROADMAP.md#r096). For the 1.4.0 group, those are
[R097](PR_ROADMAP.md#r097) and [R098](PR_ROADMAP.md#r098) (F04), [R099](PR_ROADMAP.md#r099) (F05),
[R100](PR_ROADMAP.md#r100) (F06), [R101](PR_ROADMAP.md#r101) (F07), [R102](PR_ROADMAP.md#r102) (C01), [R104](PR_ROADMAP.md#r104) (only R104.a, for C03), [R105](PR_ROADMAP.md#r105) (only R105.a, for C04),
[R107](PR_ROADMAP.md#r107) (only R107.a, for C06) and [R109](PR_ROADMAP.md#r109). An Extended row counts as
delivered only once its record is accepted. The group counts as delivered only once the 1.4.0 record is
accepted, and that record accepts or does not accept each of its rows. The IFC record, R097.f, and the
STEP record, R098.d, are not accepted on their own.

## Release-candidate freeze

Name one commit on `main` as the RC. Its version is set from its single source
(`project(SketchyUp VERSION x.y.0)` and `pkgver`, `pkgrel=1`;
`scripts/release-version.sh` passes). Build its source archive with
`scripts/package-source.sh` and the Arch package from that archive in the pinned
image. Record the commit, the archive SHA-256, the package name and version, the
package SHA-256 and the image digest. All release evidence is taken against that
commit and those artifacts. Evidence from earlier revisions, including the records
linked below, is supporting only; it does not show that the RC passes.

The record lists which checks were re-run at the RC and which earlier evidence is
relied on unchanged, with the reason. A later change to source, fixtures, corpus,
build image or packaged files invalidates every check that depends on it. Re-run
those checks, or name a new RC. A provider product or prompt change also requires a
new corpus version and a complete new evaluation, as R086.a states.

The release tag (`v1.1.0` for F01, `v1.2.0` for F02, `v1.3.0` for F03, `v1.4.0` for the 1.4.0 group, `v1.5.0` for 1.5.0, `v1.6.0` for 1.6.0) points at the RC commit itself. Records written
after the RC, such as verification records and the release record, are evidence
about the RC, not part of its artifacts, so adding them does not invalidate it. The
installed documentation (user guide, support matrix), the release notes and the
changelog are therefore fixed before the RC is named, and the regenerated provider
corpus `inputSha256` values for the new writer string are part of the RC.

## Owner waiver of hardware evidence

[ADR 0161](decisions/0161-m9-hardware-evidence-waiver.md) applies to Extended
releases the same way it applied to 1.0. The physical and hardware checks it waives
(Intel campaigns, the sharing-off memory control, X11 output hotplug,
suspend/resume, a physical 150% output, physical pointer capture, input methods,
D-020 on Hyprland, automatic X11 output placement, an interactive Orca session and
the manual walkthrough on the installed RC) stay **untested**, not passed, and the
owner covers them in daily use. Everything below is required at the RC, including
every automated check.

## Owner trim of the local walkthrough

On 2026-10-15 the owner decided, at the 1.1.0 RC, that the local walkthrough does not
repeat what CI runs. The rule applies to every later M10 release:

- CI at the exact RC commit is the evidence for every step the workflow runs with the
  same invocation: the `ctest` presets and opt-in consumers, the native lines, the
  sanitize job, Blender interoperability and the CI package acceptance. Those steps are
  not repeated locally. A CI step that did not pass at the RC, or ran with a different
  invocation, is not covered and runs locally.
- The local walkthrough runs only what CI does not run: the release artifacts, the clean
  machines, the native cells that are not CI lines, and the row's own detail checks.
  When the sanitize job passed in CI, the local sanitized build is skipped.
- The release record lists which steps CI covered and which ran locally. Anything neither
  ran is stated as not run. It is not claimed to pass.

The 1.1.0 package shipped the text of this file without the trim, because the installed
documents are fixed at the RC. The 1.1.0 record
([F01-1.1.0](verification/F01-1.1.0.md)) applies the rule.

## Required evidence at the RC

| Area | Required at the RC | Frozen inputs and supporting evidence |
| --- | --- | --- |
| CI | The full tier ([ADR 0170](decisions/0170-ci-tiers.md); run it with `gh workflow run native.yml --ref <branch> -f tier=full`, or it runs on the `v*` tag and `release/*` branches) passes at the RC commit, every job: the development build and checks, the six native test jobs (X11 and Wayland at 1× and 2×, audit and accessibility, and fractional scaling with the Blender worker and M5), Blender interoperability, sanitized builds, the Qt 6.8 reference compile (compile only, no tests), and Arch package acceptance (which includes the real previous-release check below). Releases up to 1.1.0 ran the same lines as four jobs | `.github/workflows/native.yml` |
| Regression and sanitizer suites | `ctest --preset dev` and `ctest --preset sanitize` pass on the RC, without suppressed application findings, with the opt-in `*_real` consumers that CI runs | [M9 walkthrough](M9_ACCEPTANCE.md#combined-release-candidate-walkthrough) |
| Native matrix | Every native suite in `native.yml`, with its exact invocation, on X11 and Wayland at 1× and 2×: the row's suites (for F01 `sheet_workspace_input_tests`, `sheet_layout_input_tests`, `sheet_annotation_input_tests`, `sheet_acceptance_input_tests`, `sheet_export_input_tests` and `visible_focus_input_tests --workspace=sheets`; for F02 `sidebar_resize_input_tests`, `component_parameter_input_tests`, `component_authoring_input_tests`, `component_parameter_state_input_tests`, `variant_instancing_input_tests`, `assembly_library_input_tests` and `component_acceptance_input_tests`; for F03 `terrain_import_dialog_tests`, `terrain_desktop_tests`, `terrain_site_desktop_tests` and `terrain_edit_input_tests`; for the 1.4.0 group `ifc_import_dialog_tests`, `ifc_export_dialog_tests`, `step_import_dialog_tests`, `step_export_dialog_tests`, `skp_import_dialog_tests`, `quantities_input_tests`, `presentation_input_tests`, `presentation_batch_input_tests`, `render_input_tests` and `style_catalog_input_tests`, with `material_input_tests` for the textured presets) and every existing suite, the AT-SPI bridge test, keyboard reachability and the all-dialog keyboard audit. The fractional 1.5× cells that CI runs also pass | Isolated Xvfb and Weston sessions with software rendering; they do not prove physical display, GPU or compositor behavior |
| Package acceptance | `packaging/arch/verify-package.sh` passes in the pinned image: install, desktop launch, MIME, recipes, GLB, reopen, the installed migrations, preferences and removal, with the upgrade from the previous release (for 1.1.0-1, from 1.0.1-1; for 1.2.0-1, from 1.1.1-1; for 1.3.0-1, from 1.2.0-1; for 1.4.0-1, from 1.3.0-1). With `SKETCHYUP_PRIOR_RELEASE_PACKAGE` set to the published previous release (SHA-256 pinned in the script), its CLI refuses every retained fixture newer than it reads, unchanged, and accepts a sheet-free document saved by the RC package. For 1.2.0 the installed package also contains the six assembly bundles in `/usr/share/sketchyup/assemblies`, each byte-identical to a rebuild from its packaged source with the packaged CLI, and removal deletes the folder. For 1.3.0 the published 1.2.0-1 reads schema 28 and no retained fixture is newer, so `check()` carries the format window: `terrain_io` requires the 1.2.0-1 CLI to refuse a schema-29 (terrain) file unchanged, and `component_parameter_io` requires it to open schema-28 files unchanged. For 1.4.0 the published 1.3.0-1 CLI reads schema 29 and refuses schemas 30 to 33 (presentation-v1, edge-styles-v1, geographic-site-v1 and material-texture-size-v1), so `check()` requires it to refuse each of those files unchanged, and `terrain_io` requires it to open the schema-29 file unchanged | [Packaging README](../packaging/arch/README.md), [ADR 0163](decisions/0163-documentation-sheets.md) and [ADR 0165](decisions/0165-constrained-component-parameters.md) and [ADR 0168](decisions/0168-terrain-import-and-surfaces.md) (downgrade window) |
| Clean machines | The RC package installs and opens migrated documents (`scripts/verify-installed-migrations.py`) on a clean machine from the pinned image and on a fresh current Arch image. A Qt 6.8 reference machine is optional (the full tier's `qt68` job already compiles every target on Qt 6.8.0, but runs no tests); the record states whether it ran, and the support matrix's Qt range claims only what ran | [R087.u](verification/R087u-clean-machine-packages.md) |
| Provider corpus | The owner approves a run of the supported provider profile against the frozen corpus at the RC (the corpus `inputSha256` values match the RC's writer). It is scored by `scripts/score-provider-release.py` from a named review; the thresholds and blocking rules of [M9 acceptance](M9_ACCEPTANCE.md) row R086 apply. The offline provider tests pass in `ctest` | Corpus v6 (from 1.4.0: the v5 tasks, prompts, limits and instructions, with the tool surface re-pinned to add the three presentation queries, R099.c); corpus v5 (from 1.3.0: the v4 tasks, prompts, limits and instructions, with the tool lists that add the three terrain queries; [ADR 0168, R095.g notes](decisions/0168-terrain-import-and-surfaces.md#implementation-notes-r095g)), [corpus v4](verification/R086e-corpus-v4.md) (1.2.0, native 15-minute task limit; [v2](verification/R086by-corpus-v2.md) for 1.1.x; [v3](verification/R086d-corpus-v3.md) is superseded without a live result), [ADR 0160](decisions/0160-provider-scope-for-1-0.md) |
| Row acceptance | The row's acceptance text in [SCOPE.md](SCOPE.md) passes as a whole on the RC. For F01: multi-page sheets, title blocks, scaled linked views, dimensions, annotations, print/PDF and model-update propagation with regression fixtures. For F02: editable parameters, constrained formulas, an attribute inspector and reusable architectural and furniture assemblies, with compatibility defined separately from SketchUp Dynamic and Live Components. For F03: contour triangulation, terrain sculpting, drape and stamp, and site coordinates with large-coordinate precision tests. For the 1.4.0 group: the acceptance text of each row in [SCOPE.md](SCOPE.md) for F04 to F07, C01 (import only) and C06 (offline coordinates only), and R109's helper sandbox. Each roadmap entry's Verify line has a passing record, and the record re-runs the row's suites at the RC | For F01: [R090.e](verification/R090e-drawing-sheets.md), [R091.h](verification/R091h-sheet-layout.md) and the R092 acceptance record; [ADR 0163](decisions/0163-documentation-sheets.md), [ADR 0164](decisions/0164-sheet-layout-interface.md). For F02: [R093.e](verification/R093e-component-parameters.md), [R094.g](verification/R094g-variant-instancing.md) and the R094.h acceptance record; [ADR 0165](decisions/0165-constrained-component-parameters.md), [ADR 0166](decisions/0166-configurable-component-interface.md). For F03: [R095.f](verification/R095f-terrain.md) and [R096.g](verification/R096g-terrain-editing.md); [ADR 0168](decisions/0168-terrain-import-and-surfaces.md), [ADR 0169](decisions/0169-terrain-editing-drape-stamp.md). For the 1.4.0 group: [R099.e](verification/R099e-presentation.md), [R100.g](verification/R100g-custom-styles-assets.md) and [R101.f](verification/R101f-quantities-reports.md) (accepted), and the IFC and STEP records [R097.f](verification/R097f-ifc-exchange.md) (with R097.g) and [R098.d](verification/R098d-step-exchange.md) (with R098.h), accepted by the 1.4.0 record; [ADR 0171](decisions/0171-ifc-exchange-subset.md), [ADR 0172](decisions/0172-step-exchange-subset.md), [ADR 0173](decisions/0173-camera-paths-batch-output.md), [ADR 0174](decisions/0174-custom-styles-asset-authoring.md), [ADR 0175](decisions/0175-quantities-reports-schedules.md), [ADR 0176](decisions/0176-skp-import.md), [ADR 0181](decisions/0181-maps-geolocation-feasibility.md) and [ADR 0183](decisions/0183-helper-process-sandbox.md) |
| Triage | A triage of every open defect at the RC shows that none is release-blocking. New defects found by the gate are added to the list | [Open-defect list](verification/R089a-defect-triage.md) |
| Documentation | The release notes record the actual version, package, format, API and provider versions, the upgrade and rollback notes and the known limitations. The support matrix declares the release, its package and the delivered row with its limits, and claims no other Extended row. The user guide describes the row's workflow | [Release notes](RELEASE_NOTES.md), [support matrix](SUPPORT_MATRIX.md), [user guide](USER_GUIDE.md) |

## Release record

`docs/verification/<row>-<version>.md` (for F01, `docs/verification/F01-1.1.0.md`; for F02,
`docs/verification/F02-1.2.0.md`; for F03, `docs/verification/F03-1.3.0.md`; for the 1.4.0 group,
`docs/verification/G-1.4.0.md`), with a machine-readable summary, records:

- the RC commit, artifacts and hashes, and the image digest;
- the PRs per roadmap entry, and CI at the RC;
- tool, platform and Qt versions, and the result of each check above, with the
  commands and evidence hashes;
- which checks were re-run at the RC and which earlier evidence is relied on, with
  the reason, and which steps CI covered, which ran locally and which did not run (see
  the owner trim above);
- the provider model, configuration, latency and cost (or the R086.a reason it is
  unreported);
- the triage result, the unresolved limits and the checks waived by ADR 0161.

No credential or private provider artifact belongs in public evidence. The owner
approves the tag and the release after the record is accepted.

## The 1.5.0 release

SketchyUp 1.5.0 is one release with one record, `docs/verification/G-1.5.0.md`, written at its release
candidate, and it was released on 2026-10-31. It follows the gate above, with the differences below. It is not a new Extended row. It
carries three things:

- the 1.5 follow-ups of the 1.4.0 owner decisions: R098.i (STEP restart-and-exclude), R098.j (STEP
  speed), R098.k (the STEP entity cap), R099.f (render limits for terrains and large captures), R100.h (the
  Styles dialog gaps) and R100.i (catalog import progress and Cancel);
- the GeoTIFF elevation import of R107.b, as a part of C06: R107.b1, R107.b1.1, R107.b1.2, R107.b3 and
  R107.b4, at document schema 34 (`terrain-dem-v1`);
- the source credits of R107.c (R107.c1 in the data exports, R107.c2 on visible sheets, drawings and frames),
  the documentation of R107.e, and the defect fixes D-068 to D-075 (and D-076 to D-081, numbered at the RC1 triage) from the [open-defect triage](verification/R089a-defect-triage.md).

SCOPE C06 stays Investigate until R107.d is accepted ([ADR 0181](decisions/0181-maps-geolocation-feasibility.md)
§11). R107.b2 (orthophoto placement) and R107.d (geocoding) are not in 1.5.0. The buildingSMART hosted
validation of the IFC export is the owner's own task and is not a gate here.

**Roadmap entries and records 1.5.0 rests on.** [R098](PR_ROADMAP.md#r098) (its section 13 to 15 in
[R098d](verification/R098d-step-exchange.md)), [R099](PR_ROADMAP.md#r099) (section 12 of
[R099e](verification/R099e-presentation.md)), [R100](PR_ROADMAP.md#r100) (the R100.h and R100.i rows in
[R100g](verification/R100g-custom-styles-assets.md)), [R107](PR_ROADMAP.md#r107) (the ADR 0181 implementation
notes for R107.b1 to R107.e), and the defect triage [R089a](verification/R089a-defect-triage.md). The
prior release is the 1.4.0 record, [G-1.4.0](verification/G-1.4.0.md). Every merged head of those entries
must have a green CI verdict (the fast tier) before the record is accepted.

**What the 1.5.0 release record must show, in addition to the required evidence above:**

| Area | Required for 1.5.0 |
| --- | --- |
| RC | Named on `main` after this preparation merges, with `release-version.sh` printing `1.5.0`, `pkgver` 1.5.0 and `pkgrel` 1. The record gives the commit, the source-archive and package SHA-256 values and the image digest |
| CI | The full tier passes at the RC (`full-ci` label, `gh workflow run native.yml --ref <branch> -f tier=full`, or the `v*` tag). Its Arch package acceptance uses the published 1.4.0-1 as the prior release (`SKETCHYUP_PRIOR_RELEASE_PACKAGE`, SHA-256 `0d3dd150…`, pinned in `verify-package.sh` and `native.yml`) |
| Downgrade window | The released 1.4.0 CLI refuses the schema-34 GeoTIFF terrain, `tests/fixtures/terrain-dem-v34.sketchyup`, and leaves it unchanged (`terrain_io`), and opens the schema-27 to 33 fixtures unchanged. The release notes say that a document with a GeoTIFF terrain does not open in 1.4.0 |
| Split-package rollback | With `sketchyup-ifc` 1.5.0-1 installed, `pacman -U` of the 1.4.0-1 package is refused, so the record shows the documented steps (remove `sketchyup-ifc` first, then install `sketchyup-1.4.0-1`) run on a machine with both packages installed (D-071's lesson) |
| Corpus | The owner approves a fresh live run of the supported provider profile against corpus v6 at the RC. The 1.4.0 approval does not carry over. The offline checks (`provider_release_corpus`, `assistant_tool_surface`) pass in CI at the RC. The corpus `inputSha256` values match the RC's writer |
| Clean machines | The RC package installs and opens migrated documents on a clean machine, as for 1.4.0 ([R087.u](verification/R087u-clean-machine-packages.md)) |
| Accepted misses | The STEP speed budgets missed at 1.4.0 (import with a native file 10.17 s against 10 s; export 9.96 s against 5 s, from R098.j) stay accepted limits, and the record says so. The render limits of R099.f stay as measured (a 10,000-placement capture is refused by name; a 19,998-body capture prepares over the 1 s budget) |
| Triage | Every open defect at the RC is not release-blocking. D-068 to D-075 are fixed (and D-076 to D-081, numbered at the RC1 triage), and the triage count is recorded at the RC |
| Documentation | The release notes, the support matrix, the user guide, the changelog (its date set at the tag), SCOPE, the roadmap entry and ADR 0162's notes match the record. The changelog's date is set when the tag is made |

## The 1.6.0 release

SketchyUp 1.6.0 is one release with one record, `docs/verification/G-1.6.0.md`, written at its release candidate, and it was released on 2026-10-31 from RC2 (RC1 was replaced, D-088).
It follows the gate above, with the differences below. It is not a new Extended row. It carries:

- the georeferenced orthophoto as a reference image, R107.b2 (R107.b2.1 for the engine and CLI, and R107.b2.2 for the
  desktop dialog), at document schema 35 (`reference-geo-v1`). It is viewport only in 1.6.0;
- the frame credit in the camera view, R107.c3 and R107.c3.1, with the batch's **Burn source credits into frames** box;
- the user guide viewer and the guide text of R107.e2;
- the CI flake work of the 1.6.0 scope (PRs #547 and #548). No flake was fixed by evidence: D-019 became a Limitation,
  D-007's focus race was removed from ten dialog waits, D-040 is further mitigated, and D-006, D-008, D-031 and D-034 are
  diagnosable ([open-defect triage](verification/R089a-defect-triage.md)).

SCOPE C06 stays Investigate until R107.d is accepted ([ADR 0181](decisions/0181-maps-geolocation-feasibility.md) §11).
R107.d (geocoding) is held and is not in 1.6.0. The buildingSMART hosted validation of the IFC export is the owner's own
task and is not a gate here.

**Roadmap entries and records 1.6.0 rests on.** [R107](PR_ROADMAP.md#r107) (the ADR 0181 implementation notes for
R107.b2.1, R107.b2.2, R107.c3, R107.c3.1, R107.e2 (viewer) and R107.e2 (guide text), and the 1.6.0 design section), the
roadmap entry "1.6.0 CI flake fixes" in [PR_ROADMAP.md](PR_ROADMAP.md), and the defect triage
[R089a](verification/R089a-defect-triage.md). The prior release is the 1.5.0 record, [G-1.5.0](verification/G-1.5.0.md).
Every merged head of those entries must have a green CI verdict (the fast tier) before the record is accepted.

**What the 1.6.0 release record must show, in addition to the required evidence above:**

| Area | Required for 1.6.0 |
| --- | --- |
| RC | Named on `main` after the preparation merges, with `release-version.sh` printing `1.6.0`, `pkgver` 1.6.0 and `pkgrel` 1. The record gives the commit, the source-archive and package SHA-256 values and the image digest |
| CI | The full tier passes at the RC (`full-ci` label, `gh workflow run native.yml --ref <branch> -f tier=full`, or the `v*` tag). Its Arch package acceptance uses the published 1.5.0-1 as the prior release (`SKETCHYUP_PRIOR_RELEASE_PACKAGE`, SHA-256 `92c36696…`, pinned in `verify-package.sh` and `native.yml`) |
| Downgrade window | The released 1.5.0 CLI refuses the schema-35 reference image, `tests/fixtures/reference-geo-v35.sketchyup`, with `{"code":"INVALID_OPERATION","error":"Invalid required features","status":"failed"}` and exit status 1, and leaves the file unchanged (`native_format`, and `verify-package.sh` for every retained fixture newer than the released reader). It opens the schema-27 to 34 fixtures unchanged. The release notes say that a document with a georeferenced image does not open in 1.5.0 |
| Split-package rollback | With `sketchyup-ifc` 1.6.0-1 installed, `pacman -U` of the 1.5.0-1 package is refused, so the record shows the documented steps (remove `sketchyup-ifc` first, then install `sketchyup-1.5.0-1`) run on a machine with both packages installed (D-071's lesson). `verify-package.sh` does not install or read the prior `sketchyup-ifc` package, so its SHA-256 is not pinned there |
| Corpus | The owner approves a fresh live run of the supported provider profile against corpus v6 at the RC. The 1.5.0 approval does not carry over. The offline checks (`provider_release_corpus`, `assistant_tool_surface`) pass in CI at the RC. The corpus `inputSha256` values match the RC's writer, `SketchyUp/1.6.0` |
| Orthophoto | The desktop import suites pass on X11 and on Wayland at 1× and 2× (`reference_image_input_tests`, and the `reference-georeference` case of `native_accessibility_audit`), and the CLI suites `reference_image_commands`, `reference_image_io`, `geotiff` and `world_file` pass in the pinned image |
| Frame credit | The in-view suites pass with the real Blender in the CI image (`presentation_export`, `presentation_export_real`, `blender_job --real`, `presentation_batch_input_tests`, `presentation_store` and `presentation_cli`). The record states the cost of the view test against the per-frame budget of R099.f, measured, or says that it was not measured |
| Clean machines | The RC package installs and opens migrated documents on a clean machine, as for 1.5.0 ([R087.u](verification/R087u-clean-machine-packages.md)) |
| Accepted misses | No new budget miss is recorded for the 1.6.0 items. The STEP speed budgets and the render limits accepted at 1.5.0 carry over as accepted limits, and the record says so. Any budget miss the RC shows is recorded as a miss, and the owner decides it |
| Triage | Every open defect at the RC is not release-blocking. The triage holds 22 open defects (0 release-blocking, 0 Major, 7 Minor and 15 Limitation) at the 1.6.0 preparation, and the record gives the count at the RC |
| Documentation | The release notes, the support matrix, the user guide, the changelog (its date set at the tag), SCOPE, the roadmap entry and ADR 0162's notes match the record. The changelog's date is set when the tag is made |

## The 1.6.1 release

SketchyUp 1.6.1 is a patch release of 1.6.0. It is one release with one record, `docs/verification/G-1.6.1.md`, written at
its release candidate, and it was released on 2026-11-01 from RC1, in the form of the 1.1.1 patch record ([F01.a](verification/F01a-1.1.1-patch.md)). It follows the gate
above, with the differences below. It carries:

- the durable outcome store's budget for MCP and assistant commits: D-089 (Major, the budget counts the stored containers, not
  the in-memory model) and D-086 (Limitation, the budget is 2 × the largest container + 16 MiB, 268,812,472 bytes)
  ([ADR 0023](decisions/0023-durable-outcomes.md#implementation-notes-d-089-and-d-086), [PR #560](https://github.com/zygote55/sketchyup/pull/560));
- no feature, format or schema change. The highest schema stays 35, and 1.6.1 reads and writes what 1.6.0 does. The downgrade
  window is to 1.6.0-1, which reads every file 1.6.1 writes.

**Roadmap entries and records 1.6.1 rests on.** The roadmap entry "1.6.1 release" in [PR_ROADMAP.md](PR_ROADMAP.md), the
implementation notes of [ADR 0023](decisions/0023-durable-outcomes.md#implementation-notes-d-089-and-d-086) for D-089 and
D-086, the defect triage rows D-089 and D-086 in [R089a](verification/R089a-defect-triage.md), and the prior release record
[G-1.6.0](verification/G-1.6.0.md). Every merged head of those entries must have a green CI verdict (the fast tier) before the
record is accepted.

**What the 1.6.1 release record must show, in addition to the required evidence above:**

| Area | Required for 1.6.1 |
| --- | --- |
| RC | Cut by the parent after the preparation PR merges, on the release branch it creates. `release-version.sh` prints `1.6.1`, `pkgver` is 1.6.1 and `pkgrel` is 1. The record gives the commit, the source-archive and package SHA-256 values and the image digest |
| CI | The full tier passes at the RC (`full-ci` label, or `gh workflow run native.yml --ref <branch> -f tier=full`). Its Arch package acceptance uses the published 1.6.0-1 as the prior release (`SKETCHYUP_PRIOR_RELEASE_PACKAGE`, SHA-256 `f701d61f…`, pinned in `verify-package.sh` and `native.yml`). The split package's prior, `sketchyup-ifc-1.6.0-1` (SHA-256 `4f9d8f2f…`, in the 1.6.0 `SHA256SUMS`), is not pinned, because no script reads it |
| Downgrade window | The published 1.6.0-1 CLI opens, unchanged, `tests/fixtures/reference-geo-v35.sketchyup` (`native_format`) and the schema-35 reference-image save that the RC package writes (`verify-package.sh`), and accepts its sheet-free save. Its `--format-capabilities` reads up to schema 35, so no retained fixture is newer than it. The record gives the exit status and the unchanged bytes |
| Split-package rollback | With `sketchyup` and `sketchyup-ifc` 1.6.1-1 installed, `pacman -U` of `sketchyup-1.6.0-1` is refused by the dependency on `sketchyup=1.6.1` and changes nothing. The documented steps (remove `sketchyup-ifc` first, then install `sketchyup-1.6.0-1`) run on a machine with both packages installed, as D-071 requires. The record gives the pacman output |
| Corpus | The corpus content (prompts, limits, instructions and the tool surface) is unchanged from 1.6.0 (v6); only the eight `inputSha256` values in each manifest changed, for the 1.6.1 writer. The offline checks (`provider_release_corpus`, `assistant_tool_surface`) pass in CI at the RC. The owner decides whether the 1.6.0 live run (R086.j, 24 of 24) carries over, or whether a fresh live run is needed; the record states the decision and its reason. No live run is assumed |
| Commits | The outcome-store and transaction suites pass in CI. The record states whether a commit of a container at the 120.2 MiB bound was measured, and its peak memory. If it was not measured, the release notes keep saying so |
| Clean machines | The RC package installs over 1.6.0-1, and opens migrated documents, on the pinned and fresh machines, as for 1.6.0 ([R087.u](verification/R087u-clean-machine-packages.md)) |
| Accepted misses | No new budget miss is recorded for the 1.6.1 items. The STEP speed budgets, the render limits, the IFC import of about 10,000 bodies and the view test's cost carry over from 1.6.0 as accepted or unmeasured limits, and the record says so. Any budget miss the RC shows is recorded as a miss, and the owner decides it |
| Triage | The triage holds 23 open defects (0 release-blocking, 0 Major, 8 Minor and 15 Limitation) after the D-089 and D-086 fixes. D-087 stays open. The record gives the count at the RC |
| Documentation | The release notes (their 1.6.1 section), the support matrix, the user guide, the changelog (its "1.6.1 — unreleased" heading set to the date at the tag), SCOPE (unchanged: it has no outcome-budget statement), the roadmap entry "1.6.1 release" and ADR 0162's notes match the record |

## The 1.7.0 release

SketchyUp 1.7.0 is a minor release of 1.6.1. It is one release with one record, `docs/verification/G-1.7.0.md`, written at its
release candidate, and it was released on 2026-11-02 from RC1, in the form of the 1.6.1 record. It follows the gate above, with the differences below. It carries:

- the raised unique geometry limits (R110): 300,000 vertices, faces and wires and 900,000 edges per document; a component
  definition of at most 200,000 vertices, faces and wires and 600,000 edges; a 96 MiB model and a 256 MiB file; a 192 MiB
  undo history; the durable outcome budget of 403,030,200 bytes; and the modeled worst-case memory ceiling of 3.75 GiB
  ([ADR 0005](decisions/0005-document-protocol.md#raised-unique-geometry-limits-r110-170), [PR #565](https://github.com/zygote55/sketchyup/pull/565));
- the two scripting commands that remove unused definitions, materials and assets, `component.delete_definition` and
  `document.purge_unused` (R111, [ADR 0005](decisions/0005-document-protocol.md#removing-unused-definitions-r111), [PR #564](https://github.com/zygote55/sketchyup/pull/564));
- no schema change. The highest schema stays 35. A file over the 1.6.1 limits does not open in 1.6.1. The downgrade window is
  1.6.1-1, which reads every file 1.7.0 writes within the 1.6.1 limits.

**Roadmap entries and records 1.7.0 rests on.** The roadmap entry "1.7.0 release" and its rows R110 and R111 in
[PR_ROADMAP.md](PR_ROADMAP.md); the memory evidence [R082w v3](verification/R082w-memory-budget-v3.md) for the raised limits;
the implementation notes of [ADR 0005](decisions/0005-document-protocol.md#implementation-notes-r110) (R110), its R110.a
notes (the component definition limit) and the R111 section; the defect triage rows D-090 to D-093 in
[R089a](verification/R089a-defect-triage.md), which record the limits that remain open; and the prior release record
[G-1.6.1](verification/G-1.6.1.md). Every merged head of those entries must have a green CI verdict (the fast tier) before the
record is accepted.

**What the 1.7.0 release record must show, in addition to the required evidence above:**

| Area | Required for 1.7.0 |
| --- | --- |
| RC | Cut by the parent after the preparation PR merges, on the release branch it creates. `release-version.sh` prints `1.7.0`, `pkgver` is 1.7.0 and `pkgrel` is 1. The record gives the commit, the source-archive and package SHA-256 values and the image digest |
| CI | The full tier passes at the RC (`full-ci` label, or `gh workflow run native.yml --ref <branch> -f tier=full`). Its Arch package acceptance uses the published 1.6.1-1 as the prior release (`SKETCHYUP_PRIOR_RELEASE_PACKAGE`, SHA-256 `414e7851…`, pinned in `verify-package.sh` and `native.yml`). The split package's prior, `sketchyup-ifc-1.6.1-1` (SHA-256 `c665a849…`, in the 1.6.1 `SHA256SUMS`), is not pinned, because no script reads it |
| Downgrade window | The published 1.6.1-1 CLI, in `verify-package.sh`: (a) opens, unchanged, the schema-35 reference-image save that the RC package writes, and accepts its sheet-free save; (b) refuses, and leaves unchanged, a model of 153,000 unique vertices that the RC package writes at check time, with the exact text the 1.6.1 CLI prints. The record gives the exit status, the unchanged bytes and that text. The check for a document chunk over 32 MiB is recorded as done or not done, with the reason |
| Split-package rollback | With `sketchyup` and `sketchyup-ifc` 1.7.0-1 installed, `pacman -U` of `sketchyup-1.6.1-1` is refused by the dependency on `sketchyup=1.7.0` and changes nothing. The documented steps (remove `sketchyup-ifc` first, then install `sketchyup-1.6.1-1`) run on a machine with both packages installed, as D-071 requires. The record gives the pacman output |
| Corpus | The corpus content (prompts, limits, instructions and the assistant tool surfaces, which the v6 manifest pins as eight trial entries with five distinct `toolsSha256` values, while `tests/assistant-tool-surface-baseline.json` lists six surfaces) is unchanged from 1.6.1 (v6); only the eight `inputSha256` values in each manifest change, for the 1.7.0 writer. The offline checks (`provider_release_corpus`, `assistant_tool_surface`) pass in CI at the RC. A live provider run of the supported profile against corpus v6 is made at the RC, and the record states its result. The owner decides whether any earlier run carries over; the record states the decision and its reason |
| Limits | `unique_limits_acceptance` and `purge_unused` pass in the sanitized run of the pinned image, with the peak RSS and time against the 4 GiB container cap. The record states the modeled worst case (3.58 GiB, 3.72 GiB with the hardware delta) against the 3.75 GiB ceiling, and that the evidence is software only (D-091) |
| Clean machines | The RC package installs over 1.6.1-1, and opens migrated documents, on the pinned and fresh machines, as for 1.6.1 ([R087.u](verification/R087u-clean-machine-packages.md)) |
| Accepted misses | No budget miss is recorded for the 1.7.0 items. The staging budget (D-090) and the hardware evidence at the raised limits (D-091) are recorded as open limits, not misses. The STEP speed budgets, the render limits, the IFC import of about 10,000 bodies and the view test's cost carry over from 1.6.1 as accepted or unmeasured limits, and the record says so. Any budget miss the RC shows is recorded as a miss, and the owner decides it |
| Triage | The triage holds 27 open defects (0 release-blocking, 0 Major, 8 Minor and 19 Limitation) after the D-090 to D-093 rows. D-087 stays open. The record gives the count at the RC |
| Documentation | The release notes (their 1.7.0 section), the support matrix, the user guide, the changelog (its "1.7.0 — unreleased" heading set to the date at the tag), SCOPE (unchanged unless the RC finds a statement to change), the roadmap entry "1.7.0 release" and ADR 0162's notes match the record |

## The 1.8.0 release

SketchyUp 1.8.0 is a minor release of 1.7.0. It is one release with one record, `docs/verification/G-1.8.0.md`, written at its
release candidate, and it was released on 2026-11-07 from RC1, in the form of the 1.7.0 record. It follows the gate above, with the differences below. It carries:

- the raised read-snapshot and GLB limits (R112): a read-snapshot budget of 512 MiB (from 256 MiB), one constant for every
  export, render and insert that takes a snapshot; a GLB visible-face cap of 600,000 (from 100,000); a GLB manifest bound of
  192 MiB (from 128 MiB); and the capability fields `readSnapshotBytes` and `glbVisibleFaces`. The owner raised the modelled
  memory ceiling from 3.75 GiB to 8 GiB on 2026-11-06 ([ADR 0005, R112](decisions/0005-document-protocol.md#r112-snapshot-and-glb-limits-180),
  [ADR 0032](decisions/0032-glb-snapshots.md#r112-note-caps), [PR #575](https://github.com/zygote55/sketchyup/pull/575));
- the fixes D-094 (the Select tool's hint, [#569](https://github.com/zygote55/sketchyup/pull/569)) and D-095 and D-096 (a missing
  entity fails with `NOT_FOUND` that names it, instead of `INVALID_OPERATION` with the text `map::at`; [#571](https://github.com/zygote55/sketchyup/pull/571),
  [#573](https://github.com/zygote55/sketchyup/pull/573)), which change an error code that callers see;
- the documentation of the README rewrite and the documentation index ([#570](https://github.com/zygote55/sketchyup/pull/570), [#572](https://github.com/zygote55/sketchyup/pull/572));
- no schema change. The highest schema stays 35. The downgrade window is 1.7.0-1, which opens every file 1.8.0 writes, but
  refuses the exports and catalog imports of a model over its old limits.

**Roadmap entries and records 1.8.0 rests on.** The roadmap entry "1.8.0 release" and its row R112 in
[PR_ROADMAP.md](PR_ROADMAP.md); the memory evidence [R082w v4](verification/R082w-memory-budget-v4.md) for the raised limits and
the 8 GiB ceiling; the implementation notes and the R112 section of [ADR 0005](decisions/0005-document-protocol.md#r112-snapshot-and-glb-limits-180)
and the R112 note of [ADR 0032](decisions/0032-glb-snapshots.md#r112-note-caps); the defect triage rows D-094 to D-100 in
[R089a](verification/R089a-defect-triage.md), which record the fixes and the limits that stay open (D-099 and D-100); and the
prior release record [G-1.7.0](verification/G-1.7.0.md). Every merged head of those entries must have a green CI verdict (the
fast tier) before the record is accepted.

**What the 1.8.0 release record must show, in addition to the required evidence above:**

| Area | Required for 1.8.0 |
| --- | --- |
| RC | Cut by the parent after the preparation PR merges, on the release branch it creates. `release-version.sh` prints `1.8.0`, `pkgver` is 1.8.0 and `pkgrel` is 1. The record gives the commit, the source-archive and package SHA-256 values and the image digest |
| CI | The full tier passes at the RC (`full-ci` label, or `gh workflow run native.yml --ref <branch> -f tier=full`). Its Arch package acceptance uses the published 1.7.0-1 as the prior release (`SKETCHYUP_PRIOR_RELEASE_PACKAGE`, SHA-256 `8b51842e…`, pinned in `verify-package.sh` and `native.yml`). The split package's prior, `sketchyup-ifc-1.7.0-1` (SHA-256 `938bb054…`, in the 1.7.0 `SHA256SUMS`), is not pinned, because no script reads it |
| Downgrade window | The published 1.7.0-1 CLI, in `verify-package.sh`: (a) opens, unchanged and valid, the 153,000-vertex model that the RC package writes at check time, which 1.7.0 accepts within its 300,000-vertex limit; (b) opens, unchanged, the schema-35 reference-image save and accepts its sheet-free save; (c) refuses, with its own message and exit status 1, the GLB export of a model of 153,000 visible faces (17 placements of a 9,000-sided prism) that 1.8.0 exports, and creates no directory and changes no byte of the file. The record gives the exit statuses, the unchanged bytes and the text `GLB has too many visible faces`. A check that 1.7.0 refuses a model over its 256 MiB read-snapshot budget is recorded as not done, with the reason: by estimate from the R112 figures, a model that charges over 256 MiB needs about 260,000 or more charged face copies, and 1.7.0's visible-face cap refuses such a model first unless most of its bodies are hidden; no cheap model of that kind was built |
| Split-package rollback | With `sketchyup` and `sketchyup-ifc` 1.8.0-1 installed, `pacman -U` of `sketchyup-1.7.0-1` is refused by the dependency on `sketchyup=1.8.0` and changes nothing. The documented steps (remove `sketchyup-ifc` first, then install `sketchyup-1.7.0-1`) run on a machine with both packages installed, as D-071 requires. The record gives the pacman output |
| Corpus | The corpus content (prompts, limits, instructions and the assistant tool surfaces, which the v6 manifest pins as eight trial entries with five distinct `toolsSha256` values) is unchanged from 1.7.0 (v6); only the eight `inputSha256` values in each manifest change, for the 1.8.0 writer. The offline checks (`provider_release_corpus`, `provider_release_score` and `assistant_tool_surface`) pass in CI at the RC. A live provider run of the supported profile against corpus v6 is made at the RC, and the record states its result. The owner decides whether any earlier run carries over; the record states the decision and its reason |
| Limits | `unique_limits_acceptance`, `snapshot_glb_limits_acceptance` and the export suites pass in the sanitized run of the pinned image, with the peak RSS and time against the 4 GiB container cap. The record states the modelled worst case (3.99 GiB with a GLB export on a loaded viewport) against the 8 GiB ceiling, that the desktop viewport was modelled and not measured, that the 4 GiB job cap is unchanged with about 14 MiB of margin, and that the evidence is software only (D-091). The parent runs one private acceptance model through the RC package and reports aggregated figures only; no model is named in the record |
| Clean machines | The RC package installs over 1.7.0-1, and opens migrated documents, on the pinned and fresh machines, as for 1.7.0 ([R087.u](verification/R087u-clean-machine-packages.md)) |
| Accepted misses | No budget miss is recorded for the 1.8.0 items. A model with per-face colours or textures can exceed the 512 MiB budget (D-100): it opens and saves, and its exports refuse by name, which the release notes state as a limitation, not a miss. The staging budget (D-090), the hardware evidence at the raised limits (D-091), `.skp` definitions over the component limit (D-092) and the inline parse memory (D-093) stay open as limits. The STEP speed budgets, the render limits, the IFC import of about 10,000 bodies and the view test's cost carry over from 1.6.0 as accepted or unmeasured limits, and the record says so. Any budget miss the RC shows is recorded as a miss, and the owner decides it |
| Error codes | The `NOT_FOUND` tests of the command, history, scene-input and automation suites pass at the RC. The record gives one example of each code, before and after, from the installed packages (1.7.0 `INVALID_OPERATION` with `map::at`; 1.8.0 `NOT_FOUND` naming the entity) |
| Triage | The triage holds 29 open defects (0 release-blocking, 0 Major, 8 Minor and 21 Limitation) after the D-094 to D-100 rows. D-087 stays open. The record gives the count at the RC. The gate added D-101, so the count at the RC was 30, not 29 |
| Documentation | The release notes (their 1.8.0 section), the support matrix, the user guide, the changelog (its "1.8.0 — unreleased" heading set to the date at the tag), SCOPE (unchanged: it has no limit statement), the roadmap entry "1.8.0 release" and ADR 0162's notes match the record |

## The 1.9.0 release

SketchyUp 1.9.0 is a minor release of 1.8.0. It is one release with one record, `docs/verification/G-1.9.0.md`, written at its release candidate in the form of the 1.8.0 record. It was released on 2026-11-10 from RC1. It follows the gate above, with the differences below. It carries:

- the raised model limits, set from behaviour measured on real hardware and not from a memory ceiling (R114 on the GPU PC, and R115: unique and materialized limits about eight times 1.8.0's, a document of 4,096 component definitions, a 4 GiB undo and read-snapshot budget, a 2 GiB native file, a 768 MiB model chunk and a GLB visible-face cap of 4,800,000; [ADR 0005, R115](decisions/0005-document-protocol.md#implementation-notes-r115), [ADR 0005, R114](decisions/0005-document-protocol.md#implementation-notes-r114-measured-limits));
- the file formats at the document limits (R113, [PR #582](https://github.com/zygote55/sketchyup/pull/582)), the edit path and push/pull on large bodies (R117, [PR #584](https://github.com/zygote55/sketchyup/pull/584)), the viewport textures past the decoded budget (R118, [PR #586](https://github.com/zygote55/sketchyup/pull/586)), and glTF meshes used by one node imported as groups (R119, [PR #587](https://github.com/zygote55/sketchyup/pull/587));
- the measurements that set the limits: R114 ([PR #583](https://github.com/zygote55/sketchyup/pull/583)) and the GPU PC acceptance of R115 ([PR #585](https://github.com/zygote55/sketchyup/pull/585));
- two defects found by the preparation and fixed in it: D-111 (the capability output's `componentDefinitions`, which read 1,024) and D-112 (the Blender worker's GLB bound, which was R113's 1,800,000 triangles);
- the documentation correction of [PR #581](https://github.com/zygote55/sketchyup/pull/581) (the memory ceilings are not product limits);
- no document schema change. The highest schema stays 35. The downgrade window is 1.8.0-1, which opens every file 1.9.0 writes within the 1.8.0 limits, and refuses with its own message a file over them, changing nothing.

**Roadmap entries and records 1.9.0 rests on.** The roadmap entry "1.9.0 release" and its rows R113 to R119 in [PR_ROADMAP.md](PR_ROADMAP.md); the records [R113](verification/R113-format-limits.md), [R114](verification/R114-hardware-limits.md), [R115](verification/R115-raised-limits.md), [R117](verification/R117-edit-path.md), [R118](verification/R118-viewport-textures.md) and [R119](verification/R119-gltf-meshes.md); the implementation notes and the R112 to R117 sections of [ADR 0005](decisions/0005-document-protocol.md), and the R112 note of [ADR 0032](decisions/0032-glb-snapshots.md#r112-note-caps); the defect triage rows D-099 to D-112 in [R089a](verification/R089a-defect-triage.md), which record the fixes and the limits that stay open; and the prior release record [G-1.8.0](verification/G-1.8.0.md). Every merged head of those entries must have a green CI verdict (the fast tier) before the record is accepted.

**What the 1.9.0 release record must show, in addition to the required evidence above:**

| Area | Required for 1.9.0 |
| --- | --- |
| RC | Cut by the parent after the preparation PR merges, on the release branch it creates. `release-version.sh` prints `1.9.0`, `pkgver` is 1.9.0 and `pkgrel` is 1. The record gives the commit, the source-archive and package SHA-256 values and the image digest |
| CI | The full tier passes at the RC (`full-ci` label, or `gh workflow run native.yml --ref <branch> -f tier=full`). Its Arch package acceptance uses the published 1.8.0-1 as the prior release (`SKETCHYUP_PRIOR_RELEASE_PACKAGE`, SHA-256 `d44e2f66…`, pinned in `verify-package.sh` and `native.yml`). The split package's prior, `sketchyup-ifc-1.8.0-1` (SHA-256 `296e95c1…`, in the 1.8.0 `SHA256SUMS`), is not pinned, because no script reads it |
| Downgrade window | The published 1.8.0-1 CLI, in `verify-package.sh`: (a) opens, unchanged and valid, the 153,000-vertex model that the RC package writes at check time, within its 300,000-vertex limit; (b) opens, unchanged, the 17-placement prism model (153,034 visible faces, 598,212 triangles) and exports its GLB; (c) opens, unchanged, the schema-35 reference-image save; (d) refuses, with its own message and exit status 1, and changes no byte of the file, each of: a model of 1,025 component definitions (`Too many component records`), a model of 306,000 unique vertices (`Document load exceeds document unique geometry limits: vertices would be 306,000 of 300,000`) and a model of 612,000 materialized vertices (`Document load exceeds document placement limits: vertices would be 612,000 of 600,000 (placement #67 of definition 'Prism' #1)`). The record gives the exit statuses, the unchanged bytes and these texts as the 1.8.0 CLI prints them |
| Split-package rollback | With `sketchyup` and `sketchyup-ifc` 1.9.0-1 installed, `pacman -U` of `sketchyup-1.8.0-1` is refused by the dependency on `sketchyup=1.9.0` and changes nothing. The documented steps (remove `sketchyup-ifc` first, then install `sketchyup-1.8.0-1`) run on a machine with both packages installed, as D-071 requires. The record gives the pacman output |
| Corpus | The corpus content (prompts, limits, instructions and the assistant tool surfaces, which the v6 manifest pins as eight trial entries) is unchanged from 1.8.0 (v6). Only the eight `inputSha256` values in each manifest change, for the 1.9.0 writer. The offline checks (`provider_release_corpus`, `provider_release_score` and `assistant_tool_surface`) pass in CI at the RC. A live provider run of the supported profile against corpus v6 is made at the RC, and the record states its result. The owner decides whether any earlier run carries over; the record states the decision and its reason |
| At-limit acceptance (GPU PC, through the RC build) | The parent runs on the GPU PC, through the RC build, the cases of `limits_r115_acceptance` (the R115 brief's cases 1 to 8: the unique, materialized, one-body, model-chunk and texture cases; the exports, including the Blender import of the GLB that did not run in R115; the imports, including `import-gltf` for D-108; and the STEP case for D-103), with `unique_limits_acceptance_tests`, `snapshot_glb_limits_acceptance_tests` and `format_limits_acceptance_tests`. The R118 512 MiB texture case (D-105) runs there too, and must show no placeholder. The record gives the figures for each case and every case not run. CI checks the new limits by counts, because these programs are manual. **Waived by the owner on 2026-11-10:** none of these cases ran at the RC ([G-1.9.0](verification/G-1.9.0.md)); the figures that exist are R115's GPU PC run on the merged code and R114. |
| Limits | No budget miss is recorded yet. The record states each measured figure against its limit, the 4 GiB budgets' margins, and the peak memory of each case. The record states that the 8 GiB ceiling of earlier records is not a product limit (2026-11-07). The evidence is the AMD GPU only (D-091); other hardware is not measured |
| Clean machines | The RC package installs over 1.8.0-1, and opens migrated documents, on the pinned and fresh machines, as for 1.8.0 ([R087.u](verification/R087u-clean-machine-packages.md)) |
| Accepted misses | Any budget miss the RC shows is recorded as a miss, and the owner decides it. The limits that stay open, and that the release notes state as limitations, are D-099 (UV storage), D-100 (coloured and textured models at the materialized limit, not exported at 4 GiB), D-101 (a sanitized transaction deadline), D-103 (STEP at 512 MiB), D-107 (creating definitions), D-109 (slow large edits), D-110 (raster exports of reduced textures) and D-087 |
| Error codes | The codes are those of 1.8.0. A refused limit keeps its code and names the limit. The record gives the three refusal texts above from the installed 1.8.0-1 CLI, and one example from 1.9.0 |
| Triage | The triage holds 35 open defects at the 1.9.0 preparation (0 release-blocking, 1 Major, 10 Minor and 24 Limitation). D-105 (Major) and D-108 (Minor) are fixed in code and close at the RC's GPU PC run; the record gives the count at the RC. The count at the RC was 33 (0 release-blocking, 0 Major, 9 Minor and 24 Limitation), not 35. The owner waived the GPU PC run that was to close D-105 and D-108, on 2026-11-10 ([G-1.9.0](verification/G-1.9.0.md)) |
| Documentation | The release notes (their 1.9.0 section), the support matrix, the user guide, the changelog (its "1.9.0 — unreleased" heading set to the date at the tag), SCOPE, the roadmap entry "1.9.0 release" and ADR 0162's notes match the record |

## Proposed 1.9.1 patch (A09)

Complete [R120](PR_ROADMAP.md#r120), [R121](PR_ROADMAP.md#r121),
[R122](PR_ROADMAP.md#r122) and [R123](PR_ROADMAP.md#r123) before freezing
an A09 candidate. The patch keeps the existing API v1 schemas, transaction
contract and native format (schema 35). The owner selected a separate patch
on 2026-12-13. Keep 1.10 minor API and schema changes isolated from `main`
until the patch branch is cut and frozen. Follow the
[roadmap freeze policy](PR_ROADMAP.md#post-190-roadmap) and
[ADR 0162](decisions/0162-release-versioning.md). Release approval remains
open. If a candidate is named, record its commit, artifact
hashes, merged-head and full-tier CI, package upgrade and format checks, and
the A09 results and remaining limits in a separate verification record.

### Pinned inputs and historical comparisons

- Use the [shipped room recipe](../examples/room-recipe-v1.json), the
  [schema-34 DEM fixture](../tests/fixtures/terrain-dem-v34.sketchyup) and
  the audit's generated unused swatch in private temporary work, model and
  outcome paths. Run the [offline replay](../scripts/verify-automation-audit.py)
  with `python3 scripts/verify-automation-audit.py --cli /path/to/installed/sketchyup-cli --root .`
  from the candidate checkout. Record the binary version and hash, normalized
  results and actual wire sizes. The replay reports the preflight and filter
  outcomes and discovery comparison. Use the checks below to judge them.
- Use the exact first-line `tools/list` request from the
  [1.9.0 audit](verification/R120-automation-audit.md#headless-mcp-discovery)
  (ID 3, protocol `2026-07-28`, 171 bytes including LF). The historical
  response was 242,040 bytes including LF, with 67 tools, 56 fallback
  descriptions and zero output schemas. Use the pinned response digest to
  identify the historical capture. At the candidate, measure the raw reply
  before parsing, check the tool surface against the registry and account for
  differences. The reported server version can change the raw digest, and
  improved diagnostics can change error reply lengths. Record fallback and
  output-schema counts as observations.
- Keep [corpus v6](../tests/provider-release-corpus-v6.json) as the historical
  evaluation control. For the candidate's offline checks, reproduce the
  generated inputs twice with `provider_trial --describe`. The frozen
  `resize` and `advanced` inputs retain the original first placement name.
  At the same writer version, all input hashes must match. At a version bump,
  confirm that only writer-related bytes changed before updating `inputSha256`
  consistently across the v1–v6 manifests. Preserve prompts, limits, scoring
  rules, instructions and assistant tool hashes. Exercise adoption and resize
  on a copy of the [legacy room](../examples/m5-room-before.sketchyup) and
  verify the original remains byte-identical.

### Offline candidate walkthrough

1. **CLI and shared transactions.** Create a fresh room. Use a recursive
   entity search to find exactly one `Window A` and one `Window B` before
   and after reload. Verify shared definition identity and slot metadata.
   A shared member edit must propagate to both placements without changing
   their names. An instance-only edit must preserve the sibling. Resolve the current
   revision from the document and use body IDs as keys.
   On the legacy copy, adopt and resize the placement named `Recipe window`
   and verify it retains that name.
2. **Preflight limits.** In `--script`, inspect the audit's four XYZ metre
   points and verify the extents. Dry-run `document.purge_unused` and check
   that it reports the unused swatch. Verify unchanged input bytes and
   revision. Through `--session` and `--mcp`, record the preflight and terrain
   filter results and verify that an unfiltered recursive query finds the
   terrain. In 1.9.0 both preflights failed in edit staging
   (`INVALID_OPERATION`) and `kind: "terrain"` was rejected
   (`INVALID_REQUEST`). Check that refusals leave the draft untouched and
   document the workarounds for any remaining limits pending
   [R124](PR_ROADMAP.md#r124) and [R125](PR_ROADMAP.md#r125).
3. **Bad edit and recovery.** For a 1400 m width, definition scope, numeric
   body ID, unknown command and extra field, check that the existing v1
   `INVALID_REQUEST` code and response shape are preserved. The messages
   identify the command index, field path and relevant allowed values or
   bounds without echoing arbitrary input. Also check that a missing nested
   query target identifies its path. Each refusal leaves the draft untouched.
   Correct each request on that same draft. In session and MCP, inspect a
   staged 1.4 m instance resize while the live window stays at 1.2 m. Abort
   one draft, then preview and commit a fresh one. Check a single revision
   advance, `STALE_REVISION` for the old revision and the same receipt on
   duplicate commit. Save and validate a separate copy, then reopen with the
   same private outcomes. Check both window dimensions and replay the original
   `requestId` and `payloadHash` for the same receipt. Verify the input
   files remain byte-identical.
4. **External MCP and client matrix.** Replay the published agent and CLI
   guide examples against the clean installed candidate. Use local stdio,
   `server/discover` and `tools/list` with per-request metadata, private
   outcomes and the save/reconnect sequence. Check the synthetic controls
   described by [ADR 0028](decisions/0028-local-mcp.md). Legacy `initialize`
   returns `-32602`, `initialize` with current metadata returns `-32601` and
   discovery advertises `2026-07-28`. The `headless` preset builds the core
   only. Record real client versions, methods, protocol and outcomes with
   isolated config and networking disabled. The
   [early 1.9.0 matrix](verification/R123-client-handshakes.md) measured
   discovery and listing for Claude Code 2.1.346 and Codex CLI 0.177.3.
   Cursor was unavailable and untested. Mark any client unavailable for
   candidate replay as untested and scope claims to the exchanges observed.
5. **Registry and embedded assistant.** Run the roadmap's
   [focused suites and schema check](PR_ROADMAP.md#post-190-roadmap) on a
   test-enabled desktop build, including schema generation in `--check`
   mode for CLI and app and `tool_reference_drift`. Verify the generated
   public schemas against 1.9.0. Run `assistant_tool_surface` against
   [the byte-pinned 1.9.0 fixture](../tests/assistant-tool-surface-baseline.json)
   and run `provider_release_corpus` and `provider_release_score` offline.
   These checks cover the embedded assistant independently of the external
   MCP catalog and client handshakes. A09's offline checks require no live
   provider. Any live evaluation requires fresh owner approval.

## Proposed 1.10 file agent (A10 and A11)

Use the file automation checkout. Record the exact build, CLI hash, operating
system, client versions and [matched results](verification/R156-file-agent.md)
for each candidate. The installed starting point is
`share/doc/sketchyup/skills/sketchyup/SKILL.md`.

1. From a fresh CLI-only install with no display or provider, run the
   connection doctor against an existing model. Confirm Inspect exposes only
   the five read tools. Try a nested edit, a foreign target and a mismatched
   cursor. Verify the source and any prior outcome store stay byte-identical.
2. Repeat the two-window workflow with the installed Python client, a new
   outcomes directory and an explicit copy destination. Verify the original
   file, the resized placement, its clear opening and the untouched sibling.
   Drop a commit reply, reopen using the recorded identity, and confirm a
   matching outcome and a single undo operation. Confirm that omission of the
   output path removes the save grant.
3. Run the frozen suite on both profiles and check all three repetitions.
   Record discovery, lazy schema traffic, retries and timing separately. Verify
   all six embedded assistant pins, offline corpus replay, desktop inspection,
   full MCP examples and generated contract drift. Record any unavailable
   host features. Obtain owner approval before a live evaluation.

## Proposed 1.11 layout and clearance (F08)

Use the separate layout checkout and follow the
[manual and scripted checks](verification/F08-layout-clearance.md). Verify
the cabinet gaps in a rotated frame and compare with the script using
`layout.distribute`. Exercise pair highlighting at normal and double scale.
An unsupported solid must remain indeterminate, and a failed clearance
assertion must leave the prior draft intact. Recheck undo, selection, shared
definitions, template bindings, schema drift and prior-reader compatibility.

<a id="1150-candidate"></a>

## The 1.15.0 release

[SketchyUp 1.15.0 passed these checks and shipped on 20 December 2026](verification/G-1.15.0.md).
The [provider evaluation](verification/R086o-rc1150-remote-evaluation.md) used the same commit as the published tag.

The integration branch combines the file-agent, layout, preview, proposal and
connected-plan milestones with F10. The separate A12 surface remains outside
this candidate. Keep the previous release at 1.9.0 for package and reader
comparisons. The general release-candidate freeze and evidence requirements
above apply.

1. Run the [F09](verification/F09-wall-plan.md) and
   [F10](verification/F10-linked-plan.md) workflows. Require explicit review,
   a single undoable change, exact native and agent agreement, and no mutation
   from the impossible door edit. Check quantities, the associative dimension,
   broken labels, PDF reconciliation, and X11 and Wayland at both scales.
2. Verify the installed example and schema-36 script against the released
   1.9.0 CLI. Require refusal with unchanged bytes for both new schemas.
   Check that the old reader still opens the schema-35 control. Verify the
   upgrade, rollback and migrations on the pinned and fresh systems.
3. Record the main commit, full CI, package hashes, defect triage and supported
   provider result at that commit. Corpus v6 keeps its tasks and tool surface.
   Regenerate only the writer-dependent input hashes. A local development
   run cannot substitute for the release record.

<a id="1160-candidate"></a>

## The 1.16.0 release

[SketchyUp 1.16.0 shipped on 21 December 2026](verification/G-1.16.0.md).
The [v7 evaluation](verification/R086p-rc1160-remote-evaluation.md)
passed all 21 live trials and three offline controls at the tagged commit.
The checks below applied to that candidate.

Freeze the integrated commit, manifests and examples on main before
qualification. Apply the common release gates above. In particular,

1. Run the [embedded assistant checks](verification/R136-embedded-assistant.md)
   including both tool snapshots and both replay profiles. Verify the panel
   on X11 and Wayland at 1× and 2×. A lock or expiry must leave no stale
   review controls. A placement override always needs manual approval.
2. Obtain fresh owner approval for the supported live provider run on the
   frozen v7 corpus. Score all eight tasks three times, including the
   unavailable endpoint control. Keep the previous v6 result historical.
   The offline supplement and the separate R156 client measurements cannot
   establish provider quality for this release.
3. Require full CI on the release commit, package installation and upgrade
   from 1.15.0, native reader compatibility through schema 37, rollback,
   migration, defect triage and a release record before publication.

## The 1.16.1 release

[SketchyUp 1.16.1](verification/G-1.16.1.md) shipped on 21 December 2026.
The patch adds the [R153 file adapter](PR_ROADMAP.md#r153) and maintenance
fixes. Full CI ran on the frozen merge commit. Both Arch environments
passed fresh installation, upgrade from 1.16.0, rollback and removal.
The owner authorized a [fresh v7 evaluation](verification/R086q-rc1161-remote-evaluation.md)
of the embedded assistant. All 21 live trials and three offline controls
passed. The owner excluded the separate [R156 live comparison](PR_ROADMAP.md#r156).
