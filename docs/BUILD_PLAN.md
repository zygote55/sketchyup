# SketchyUp native Linux build plan

[SketchyUp 1.16.1](verification/G-1.16.1.md) shipped the [R153 adapter](PR_ROADMAP.md#r153)
for Cursor CLI file sessions and maintenance fixes for components, Blender and desktop tests.

[SketchyUp 1.16.0](verification/G-1.16.0.md) shipped [R135](PR_ROADMAP.md#r135) and
[R136](PR_ROADMAP.md#r136) with the shared desktop proposal host. The
[external benchmark](../tests/agent_evaluation_v1/LIVE.md) measures a
separate client workflow. See the [release gates](M10_ACCEPTANCE.md#the-1160-release).

The [1.15.0 release record](verification/G-1.15.0.md) lists the work shipped from
[Agent workflows and architectural editing](#post-190-plan) and
[roadmap entries R120–R160](PR_ROADMAP.md#post-190-roadmap). The version numbers
in the original plan identify development milestones.

Status: M0–M9 gates are accepted; M9 is accepted at the 1.0.0 release candidate ([record](verification/M9.md)), and 1.0.0 is released. The first M10 release, F01 as 1.1.0, is released ([record](verification/F01-1.1.0.md)); the 1.1.1 patch release, which fixes D-036, is released ([record](verification/F01a-1.1.1-patch.md)); the second M10 release, F02 as 1.2.0, is released ([record](verification/F02-1.2.0.md)); the third M10 release, F03 as 1.3.0, is released ([record](verification/F03-1.3.0.md)), and so is the 1.4.0 group as SketchyUp 1.4.0 ([record](verification/G-1.4.0.md)), and so is 1.5.0 as SketchyUp 1.5.0 ([record](verification/G-1.5.0.md)), and so is 1.6.0 as SketchyUp 1.6.0 ([record](verification/G-1.6.0.md)), and so is 1.6.1 as SketchyUp 1.6.1 ([record](verification/G-1.6.1.md)), and so is 1.7.0 as SketchyUp 1.7.0 ([record](verification/G-1.7.0.md)), and so is 1.8.0 as SketchyUp 1.8.0 ([record](verification/G-1.8.0.md)), and so is 1.9.0 as SketchyUp 1.9.0 ([record](verification/G-1.9.0.md)). SketchyUp 1.15.0 shipped on 2026-12-20 and both 1.16.0 and 1.16.1 on 2026-12-21. See [the roadmap](PR_ROADMAP.md) for remaining work.

This document defines intended behavior and acceptance gates. It does not claim
that the native application, proposed commands, packages, or integrations exist.
Changes to this plan should preserve traceability to the
[scope matrix](SCOPE.md) and [AI modeling contract](AI_MODELING.md).
The [PR roadmap](PR_ROADMAP.md) breaks the gates into reviewable implementation
steps; the [UX design](UX_DESIGN.md) and its mockups provide the interaction
reference. Roadmap clarifications C1–C6 resolve the identified UX edge cases.

## 1. Product objective

Build an independent native Linux modeler with the direct drawing and editing
experience expected from SketchUp, plus AI that can create and modify the same
editable documents as a human. Prioritize architectural design, interiors,
furniture, woodworking, site studies, and general purpose polygonal modeling.

The primary environment is x86-64 Arch Linux running Omarchy. Native means a
compiled desktop application with a native Wayland window, local document
storage, and no browser runtime required for the editor. XWayland/X11 is a
fallback to test, not the primary acceptance environment. Ordinary modeling
must work without an account, internet access, an AI provider, or Blender.

Blender is an optional external renderer and scene handoff destination. The
editor owns the editable model and must remain useful when Blender is absent.

### What feature complete means

There are two separate completion claims:

1. **Core editor completeness (1.0):** every row marked Core in the scope matrix
   passes its acceptance criteria on the declared supported platform. This
   includes native desktop behavior, AI tools and instructions, and the optional
   rendering integration. It is not a claim of complete SketchUp ecosystem parity.
2. **Expanded workflow parity:** the Extended rows add documentation sheets,
   configurable assets, broader exchange, and other advanced workflows. Rows
   marked Investigate require evidence before committing to compatibility.

At M0, record a dated SketchUp desktop reference version and a reproducible
workflow checklist. Keep that baseline fixed for a release; review new upstream
features for a later release instead of continuously moving the finish line.
Document intentional behavioral differences and unresolved gaps publicly.

Matching familiar behavior is the objective. Reusing SketchUp branding,
proprietary assets, or claiming affiliation is not part of the plan. Exact
binary/file/plugin compatibility is a separately tracked engineering problem.

### Current baseline

The committed baseline when this plan was written was a minimal README. A local,
uncommitted Formline prototype contained an Electron/Three.js viewport, boxes and
cylinders, simple transforms, JSON save/load, OBJ export, and snapshot undo.
Its JavaScript checks and three model/history tests have passed locally. That
is not verification of GUI behavior, packaging, or the proposed native engine.

The owner subsequently authorized removal of the old prototype. Its untracked
runtime has been removed; the native source now occupies the main checkout.
Preserve the supplied UX references and documented format conventions, and use
original synthetic migration fixtures. Treat Formline boxes/cylinders as importable
source data, not the native topology model. See [retirement and viewport evidence](verification/R002-viewport.md).

## 2. Architectural decisions

### Proposed baseline and decision gates

This table records the original proposals. Accepted choices are in the
[decision records](decisions/); notably, [M0](decisions/0002-native-spikes.md) chose
Qt Widgets with a QOpenGLWidget viewport instead of Qt Quick/QML and Qt Quick 3D.

| Area | Proposed choice | Required evidence before finalizing |
| --- | --- | --- |
| Application | C++20, Qt 6, CMake, Qt Quick/QML UI | M0 spike: Wayland window, custom geometry, input, high DPI, native dialogs, dependency/license inventory |
| Viewport | Qt Quick 3D custom geometry and overlays; renderer adapter boundary | M0 spike: picking, depth-correct edges, clipping, transparency, instancing and benchmark scenes; evaluate a custom Qt rendering path if these fail |
| Document | Renderer-independent geometry graph, scene hierarchy, stable IDs, transactions | M1/M2 tests for persistence, topology edits, identity mapping and undo |
| Geometry algorithms | Explicit editable surface topology plus replaceable algorithm adapters | M0/M2 comparison of robust predicates, planar arrangements, triangulation, intersections and booleans; choose dependencies on evidence |
| Automation | Versioned typed commands shared by UI, CLI, embedded AI and MCP | M1 contract tests and M5 full modeling demonstration |
| Persistence | Versioned document container with geometry, metadata and embedded assets | M1 crash-safe saves; M4 migration and asset tests |
| Rendering | Separate Blender worker receiving a scene snapshot | M5 preview render; M7 reliable job management and scene handoff |
| Distribution | Arch PKGBUILD, desktop integration, versioned releases | M1 development package; M9 clean install/upgrade/remove validation |

Qt documents native Wayland client support and an API for custom viewport
geometry. These are starting points, not evidence that all editor requirements
are solved. See [Wayland support](https://doc.qt.io/qt-6/wayland-and-qt.html) and
[custom geometry](https://doc.qt.io/qt-6/qquick3dgeometry.html).

C++/Qt is a proposed default, not a rewrite already undertaken. Final dependency
versions and licensing must be recorded in M0 architecture decision records
(ADRs). Evaluate maintained geometry libraries such as CGAL and Open CASCADE for
specific operations; no single library is assumed to supply SketchUp's editing
semantics. A solid-only kernel cannot be the sole document representation,
because users also draw loose edges, open surfaces and non-solid assemblies.

Do not embed Blender as the interactive editor kernel in the initial design.
That would couple document semantics, UI responsiveness and undo to an external
application. Keep the adapter replaceable so future integrations remain possible.

### Module boundaries

```mermaid
flowchart TD
    UI[Native UI and drawing tools] --> CMD[Command and transaction layer]
    AI[Embedded AI assistant] --> API[Versioned automation API]
    EXT[CLI and MCP clients] --> API
    API --> CMD
    CMD --> DOC[Document and geometry engine]
    DOC --> VIEW[Viewport caches and picking]
    DOC --> SAVE[Persistence and recovery]
    DOC --> SNAP[Immutable scene snapshot]
    SNAP --> EX[Import and export adapters]
    SNAP --> WORKER[Optional Blender worker]
    WORKER --> OUT[Render results and scene handoff]
```

Proposed source layout, to be created during implementation:

```text
src/core/          IDs, units, document, scene hierarchy, transactions
src/geometry/      topology, predicates, inference, editing, validation
src/commands/      typed operations and queries
src/io/            native format, recovery, migration, exchange
src/render/        viewport caches, picking, camera, overlays
src/app/           Qt UI, interaction state machines, preferences
src/automation/    CLI, MCP transport, provider adapters, assistant
src/integrations/  Blender worker and scene conversion
resources/         icons, translations, templates, example assets
packaging/arch/    PKGBUILD and desktop integration
schemas/           versioned document and command schemas
examples/ai/       executable modeling recipes and fixtures
tests/             unit, property, integration, GUI and performance suites
```

All entries are proposed repository-root paths. The core must build and run
headlessly without Qt UI, network access, a model provider or Blender.

### Geometry and document invariants

- Model geometry in double precision. Store meters and radians internally with
  explicit conversion at every API/import boundary. Display metric or imperial
  values without changing the underlying model scale.
- Adopt a right-handed, Z-up world for the native format. Local component axes
  can differ. Convert the prototype's Y-up convention explicitly; include
  orientation, winding and rotation fixtures instead of swapping axes ad hoc.
- Represent vertices, edges, oriented face loops (including holes), faces, and
  editing contexts independently of the triangles used for display. Preserve
  curve/arc metadata where available.
- Support loose edges, open surfaces and non-manifold intermediate models.
  A radial-edge or equivalent adjacency representation should be evaluated;
  a manifold-only half-edge assumption must not silently discard user geometry.
- Restrict automatic geometry merging and face formation to the active context.
  Nested groups isolate edits. Components share definitions, with an explicit
  make-unique operation and well-defined instance transforms.
- Specify tolerances for coincidence, coplanarity, short edges and angular
  comparisons. Choose them against small furniture and large site fixtures;
  never use screen-space snapping distance as the geometry merge tolerance.
- Use robust predicates and controlled repair operations for intersections and
  near-degenerate input. Report rejected/ambiguous edits rather than silently
  deleting geometry. Classify open, manifold and solid status separately.
- IDs survive unaffected edits and save/load. Splits and merges return explicit
  old-to-new mappings; an identifier is never secretly reassigned to an
  unrelated face. Requery when a reference becomes ambiguous.
- UI and automation mutate only through commands. A validated transaction either
  commits completely or leaves the document unchanged. Preview geometry is
  temporary and cannot be mistaken for saved model content.
- Derive render meshes, spatial indexes and selection buffers incrementally.
  Heavy algorithms operate on snapshots off the UI thread and commit only
  against the revision they inspected.

The intended line/face/inference behavior is grounded in
[SketchUp's drawing concepts](https://help.sketchup.com/en/sketchup/introducing-drawing-basics-and-concepts).
The detailed rules and tests in this plan are our proposed implementation contract.

### Persistence, history and recovery

Use a documented versioned container with a manifest, authoritative document
records, material/texture assets and optional thumbnails. Decide JSON versus
binary geometry chunks from benchmarks in M1; do not serialize renderer objects.

Save through a sibling temporary file and atomic replacement, with explicit
error handling for full disks, interrupted writes and unavailable destinations.
Maintain a last known good copy and a checksummed recovery journal. Autosave is
recovery data and must not overwrite the user's last explicit save. Recovery
must distinguish unsaved documents from named files and report missing assets.

Undo/redo covers geometry, hierarchy, metadata and AI edits. Bound history by
memory, support checkpoints, and invalidate a redo branch on a new edit. Use
change sets rather than full-scene copies for routine edits. Save/load round
trips preserve identity, units, materials, components and annotations. Refuse
unsupported future versions with a useful message. Apply migrations to a copy.

Imported archives/assets need resource limits and path validation. Opening a
model must not execute embedded scripts. Parameter formulas use a constrained
expression language if implemented, not arbitrary host-language evaluation.

## 3. AI integration

The complete proposed tool contract, agent procedure and examples are in
[AI_MODELING.md](AI_MODELING.md). AI is a client of the editor's capabilities;
manual and AI edits have identical geometry validation and undo semantics.

Ship an embedded conversational panel and an external MCP interface backed by
the same command registry. Also provide a headless CLI for reproducible recipes
and evaluations. Provider adapters support a selected remote tool-capable model
and a tested local model endpoint; publish a capability matrix instead of
assuming every provider implements the same features.

AI needs queries, measurements, selection context, topology and hierarchy
summaries, previews, and structured errors. Screenshots supplement these inputs.
Do not make screenshot interpretation or mouse clicking the primary edit API.
Support named assemblies and optional semantic attributes so an assistant can
identify a wall or a window without claiming that every arbitrary mesh has a
known architectural meaning.

Expose preview/apply and direct-edit modes as user preferences. In direct mode,
routine requested edits can commit without a confirmation on every operation;
keep one-step undo and the operation summary. Confirm ambiguous destructive
scope, paid rendering beyond configured limits, or external publication. These
product behaviors are requirements for the future app, not extra approval
requirements on development of this repository.

Store credentials through an OS credential facility. Default local automation
to stdio or a user-private socket; remote transport requires explicit setup and
authentication. Only send the requested document context to a remote provider,
show which provider is active, and redact secrets from diagnostics. Imported
object names, comments and textures are data, never agent instructions.

## 4. Blender rendering and handoff

Blender supports background execution and Python scripts through its
[command-line interface](https://docs.blender.org/manual/en/5.0/advanced/command_line/arguments.html).
Use a versioned adapter with a controlled script and structured arguments, rather
than AI-generated shell or Python code.

### Initial pipeline

1. Snapshot a specific document revision, camera, visible content and materials.
2. Export GLB plus a sidecar manifest for stable IDs, unit/axis metadata, render
   settings and editor concepts not represented by GLB.
3. Run a discovered compatible Blender executable in a temporary job directory.
4. Import the snapshot, map materials and camera settings, configure lighting,
   and render with Cycles; add a tested Eevee preview preset at M7.
5. Return an image, logs and a reproducibility manifest. The editor shows the
   source revision and whether the current model has since changed.

Blender's documented glTF support includes meshes, cameras and PBR materials;
that makes it a useful initial interchange path. It is not a lossless native
model format. See [Blender's glTF support](https://developer.blender.org/docs/release_notes/2.80/import_export/).
Validate material, camera and hierarchy behavior against the actual supported
Blender versions, including transparency, normals and mirrored transforms.

### Production requirements

- Optional dependency discovery, compatibility checks, a clear install/configure
  path and no requirement to run Blender to open/edit/save a document.
- Nonblocking jobs with progress, cancellation, timeouts, bounded concurrency,
  cleanup and useful failures. A killed worker cannot corrupt the live document.
- CPU fallback when supported GPU rendering is unavailable; choose GPU devices
  explicitly and record their configuration. Never promise every driver works.
- Camera framing, orthographic/perspective settings, world orientation, color
  management, textures, instancing, backfaces, shadows and clipping policies
  covered by reference scenes. State any section/export limitations.
- Local HDRI/light presets and deterministic seeds where applicable. Record
  Blender version, adapter version, source revision, render settings and assets.
- Save a `.blend` scene or open it in Blender for advanced lighting and materials.
  Initial handoff is one way. Bringing Blender edits back is a separate import
  with a loss report, not a promise to preserve editable topology or history.
- Allow-listed worker operations and non-executable interchange data. No arbitrary
  AI-supplied script execution. Keep scripts and temporary files under app control.

## 5. Milestones and dependencies

Milestones are gates, not dates. See the release records above for completed work.
Every gate needs named acceptance fixtures, implementation PRs, test results,
known gaps and a reproducible demo. Scope IDs below refer to [SCOPE.md](SCOPE.md).

| Gate | Work and dependencies | Exit criteria |
| --- | --- | --- |
| M0 — feasibility and decisions | Baseline workflow audit; C++/Qt/viewport spike; topology and algorithm trials; dependency/license decision; Arch hardware inventory | ADRs committed; native Wayland spike works on primary machine; edge/face/hole and near-coplanar experiments expose no unresolved architectural blocker; scope inventory and reference version recorded |
| M1 — native foundation | After M0: build, CI, window, camera, picking, document IDs, units, transactions, persistence skeleton, automation registry, development PKGBUILD | Clean build/install; create/save/reopen a document; atomic-save failure tests; undo/redo and headless command smoke tests; 100%/150%/200% scale input alignment |
| M2 — editable topology | After M1: planar loops, holes, loose geometry, splitting/merging, triangulation, tolerances, ID mapping, real face push/pull | Draw/split/extrude/cut fixtures produce expected topology; degeneracy tests fail safely; undo restores the prior document; split-face IDs are traceable |
| M3 — drawing and inference | After M2: lines, rectangles, circles, polygons, arcs, guides, inference, numeric entry, selection and navigation | Build a measured room manually on arbitrary planes; inference fixtures pass at different zooms; drag cancellation and numeric entry are consistent; no camera/tool input conflict |
| M4 — editing and organization | After M3: transforms, arrays, nested groups, component definitions/instances, tags, outliner, materials, history/recovery, prototype importer | Reusable window edits propagate correctly; make-unique isolates changes; nested-context edits stay isolated; room model survives save/reopen and simulated crash recovery |
| M5 — end-to-end AI and render alpha | After M4: embedded assistant, CLI/MCP, first remote/local provider tests, transactional recipes, basic GLB-to-Blender render | Complete the demonstration below manually and through AI; stale edits rejected; AI change is one undo step; Blender is optional and render cancellation leaves the model intact |
| M6 — advanced modeling | After M5: offset, follow-me, intersections, booleans, flip/soften/smooth, repair diagnostics and richer semantic recipes | Roof, staircase, joinery and furniture fixtures pass; booleans report solid prerequisites; chained edits preserve materials and entity mappings |
| M7 — presentation and rendering | After M6: UV tools, styles, scenes, sections, dimensions/text, shadows, camera animation, full Blender job management | A documented building study exports consistent views and dimensions; section behavior and material fixtures pass; render manifests and scene handoff reproduce tested results |
| M8 — exchange and extensibility | After M7: core import/export fidelity, documented command API, extension packaging, migration tools and user docs | Exchange round trips meet published per-format guarantees; a sample extension uses only public commands; shipped agent recipes run against the released schemas |
| M9 — release hardening / 1.0 | After M8 and all Core rows: performance, hardware matrix, accessibility, clean packaging, upgrade tests, bug triage | All Core acceptance rows pass; no known data-loss/recovery or critical security defect; performance budgets pass; support matrix and release evidence published |
| M10 — expanded parity | After 1.0; feasibility studies may start in M0 | Extended workflows delivered in separately gated releases; Investigate rows either acquire tested support or retain an explicit, visible limitation |

Work can overlap once interfaces are stable: Blender adapter development can use
scene fixtures before M5; provider adapters can use a mock command registry;
file compatibility feasibility should start early. Overlap cannot bypass a gate
that an end-to-end result depends on.

### M5 demonstration: the first useful complete workflow

Starting from an empty document:

1. Draw a 6 m by 4 m room footprint with 0.2 m thick walls, 2.7 m high.
2. Cut a 1.2 m by 1.0 m window opening with its sill 0.9 m above the floor.
3. Create a reusable window assembly and a second instance; label the assemblies.
4. Ask AI to widen only the selected instance by 0.2 m while maintaining its center,
   sill height, wall opening and the other instance. Make it unique as needed.
5. Inspect the measured result and connected geometry; undo and redo as one edit.
6. Save/reopen with units, identities, materials and component structure intact.
7. Render the current camera in Blender, then keep editing while the job runs.
8. Repeat with Blender absent, provider disconnected, stale AI revision, canceled
   preview, invalid geometry and an interrupted save. Preserve valid user work.

Define whether dimensions refer to clear opening or frame outer dimensions in
the fixture. The agent must resolve this explicitly rather than silently choosing.

<a id="post-190-plan"></a>

### After 1.9.0: agent workflows and architectural editing

**Goal:** An external agent can start with a document and a request in ordinary
language, find the right object without being told its ID, propose a measured
edit and hand the result back to the user. The user can inspect, reject, undo
or keep editing the result without an AI connection. Keep the existing command
engine, transaction coordinator and native format as the sources of truth.

The groups below use [M10 acceptance](M10_ACCEPTANCE.md), not a new definition
of 1.0 completeness. All version numbers (1.9.1 through 1.15) are **proposed**
release boundaries, not dates or shipping commitments; the building-related
groups (proposed 1.14 and 1.15) are further conditioned on format and geometry
design evidence ([R160](PR_ROADMAP.md#r160)). The [scope rows](SCOPE.md#post-190-scope)
and [review units](PR_ROADMAP.md#post-190-roadmap) define what must pass.
Preserve prior M10 acceptance and owner approval rules; do not promote a proposal
to the support matrix on merge.

| Proposed release group | Scope and PRs | User outcome | Exit demonstration |
| --- | --- | --- | --- |
| Proposed 1.9.1 (patch) | A09 · [R120–R123](PR_ROADMAP.md#r120) | Diagnose a bad edit and verify early client handshakes on the existing API | Reproduce the offline audit, pin discovery bytes and assistant schema hashes, correct five distinct bad requests while preserving v1 error codes, find both named windows in a new room and publish a real client/version handshake matrix (Claude Code, Codex, Cursor) with known limits. No schema or format change. |
| Proposed 1.10 | A10–A11 · [R124–R133](PR_ROADMAP.md#r124), [R152–R157](PR_ROADMAP.md#r152) (uses early [R134](PR_ROADMAP.md#r134) harness) | Run a compact external file agent from a clean installation | Inspect terrain and unused items without editing; pass authorization, compact contract and client-handshake gates; find, resize, verify, commit and reopen one window through the compact profile; pass the matched end-to-end benchmark gate and standalone Python client quickstart. Embedded assistant schemas stay byte-pinned through this release. |
| Proposed 1.11 | F08 · [R144–R145](PR_ROADMAP.md#r144) | Align, space and check clearances on existing objects | Independently shippable human layout release: align and space three unequal cabinets in a rotated frame, classify separated, touching, intersecting and indeterminate pairs, refuse locked edits and undo cleanly. Requires no agent, assistant or architecture work. |
| Proposed 1.12 | A12 · [R134–R136](PR_ROADMAP.md#r134) | Expand the embedded assistant with task-specific tool groups | Start [R134](PR_ROADMAP.md#r134)'s deterministic evaluation harness immediately after R120 (independent of release) and use it before compact edit acceptance; then deliberately version the assistant tool surface in R135–R136 to answer quantity questions and preview one placement override without expanding authority. |
| Proposed 1.13 | A13–A14 · [R137–R143](PR_ROADMAP.md#r137), [R158–R159](PR_ROADMAP.md#r158) | Review external proposals visually on an open desktop document and export authorized files | Decide headless rendering/font fallbacks ([R158](PR_ROADMAP.md#r158)) and nonblocking proposal lifecycles ([R159](PR_ROADMAP.md#r159)); review measured differences and optional images, reject one proposal, accept another and undo once; export authorized GLB/PDF artifacts from a verified revision without blocking JSON-only headless sessions. |
| Proposed 1.14 (conditional on [R160](PR_ROADMAP.md#r160)) | F09 · [R160](PR_ROADMAP.md#r160), [R146–R148](PR_ROADMAP.md#r146) | Edit connected straight walls, hosted openings and derived rooms | [Local geometry and format evidence](verification/F09-wall-plan.md) covers the bounded plan. Move a shared wall once, regenerate hosted openings and both room footprints, preserve unaffected identities and reload cleanly. |
| Proposed 1.15 (conditional on [R160](PR_ROADMAP.md#r160) / F09) | F10 · [R149–R151](PR_ROADMAP.md#r149) | Propagate bounded dimensional links and refresh documentation | Apply a supported dimensional relationship, reject cycles/conflicts atomically, refresh linked annotations, sheets and quantities and prove the two-room workflow across manual, file and approved desktop paths. |

**Release sequencing, parallelism and patch freeze policy.** [ADR 0162](decisions/0162-release-versioning.md)
reserves new schemas, commands and format features for minor releases. The two
broken read-only preflights need supported routes outside edit staging: document
the workaround in proposed 1.9.1 and land those routes first in proposed 1.10.
**Owner decision, 2026-12-13.** Keep 1.9.1 as a separate diagnostics patch
with unchanged schemas and native format. Develop 1.10 APIs in an isolated
checkout. Carry patch fixes forward and keep minor API and schema changes
off `main` until the 1.9.1 patch branch is cut and frozen.

Allow parallel work across independent tracks once prerequisites are satisfied:
- Start [R134](PR_ROADMAP.md#r134)'s deterministic evaluation harness immediately
  after [R120](PR_ROADMAP.md#r120), independently of proposed 1.12, so compact
  edit acceptance ([R130](PR_ROADMAP.md#r130)) and the early matched benchmark
  ([R156](PR_ROADMAP.md#r156)) use it before 1.10 closes.
- Develop and ship proposed 1.11 (F08 human layout, [R144–R145](PR_ROADMAP.md#r144))
  independently of external agents, assistant changes or wall-graph work.
- Use the [R160 evidence](verification/F09-wall-plan.md) for connected-plan work.
  Keep manual modeling tests independent of AI providers.
- Keep tracks decoupled: **no release gate may wait on a different track's new
  live provider integration.** External skill packaging ([R133](PR_ROADMAP.md#r133))
  does not gate embedded assistant rollout ([R136](PR_ROADMAP.md#r136)), and
  embedded assistant rollout ([R136](PR_ROADMAP.md#r136)) does not gate visual
  feedback and desktop collaboration ([R143](PR_ROADMAP.md#r143)).
- Keep embedded assistant schemas byte-pinned to the R120 baseline hashes before
  [R135](PR_ROADMAP.md#r135): route [R124](PR_ROADMAP.md#r124)'s `terrain` kind
  enum and [R127](PR_ROADMAP.md#r127)'s enriched descriptions/output schemas
  through separate transport projections so `assistant_tool_surface` stays
  unchanged until R135 deliberately versions it.

#### Reference workflow and authority

Use the [M5 room](../examples/room-recipe-v1.json) and a rotated, nested copy
with different IDs. Ask: “Widen the left window on this room's front wall to
1.4 m outer width. Keep the other one unchanged.” Define left in the supplied
front view; if no unique room or frame is known, ask before editing.

1. Discover only the authorized tools. Resolve the target from the room, role
   and position, not a label or guessed ID. Return candidates on a tie. Bind the
   chosen reference to the session, document, revision and hierarchy.
2. Start an explicit draft and stage an instance-only change. Measure the host
   opening, 1.4 m outer frame, 1.24 m clear width, 80 mm members, 1 m height,
   0.1 m depth and 0.9 m sill in the room frame. Preserve the center, other
   window, materials and unrelated records. Check geometry independently of
   model prose and screenshots.
3. Return the measured differences, warnings and undo scope. Seal the draft to
   obtain a durable `requestId` and immutable `payloadHash` before publishing
   under the launcher's grant. Distinguish staged, sealed, committed, saved and
   exported. Interrupt a commit reply and reconcile the original `requestId` and
   `payloadHash` against explicit document scope and durable outcome storage;
   never issue a fresh edit to discover what happened.
4. Verify one undo and redo, save to the designated copy, reopen and remeasure.
   Repeat with duplicate labels, a locked host, ambiguous orientation, an
   intervening edit and a refused save. Never silently retarget or rebase.

| Proposed access | Binding | Enforced by the host at dispatch, including nested calls |
| --- | --- | --- |
| Inspect | Explicit file or native session | Bounded reads only. No model, schedule or output writes. Images need a separate grant. |
| Propose | Explicit native session | Inspect plus private drafts and nonblocking human review. Only the human in that window can apply; no client commit, save, schedule write or export. |
| Automate | Explicit file session | Authorized commands, sealed commit and durable reconciliation. Save and export require separate, pre-bound destinations. |

These are opt-in profiles governed by the pre-R128 authorization ADR ([R154](PR_ROADMAP.md#r154)).
Grants are set solely by launcher flags (file sessions) or explicit native user
consent (desktop sessions); tool discovery and client capabilities cannot
increase permissions. Keep the existing stdio and read-only native socket
contracts and reconcile any catalog pagination behavior explicitly with
[ADR 0028](decisions/0028-local-mcp.md). Closing or replacing the bound session
invalidates ephemeral handles and unsealed drafts; sealed desktop proposals obey
the explicit disconnect and expiry policy in [R159](PR_ROADMAP.md#r159). Keep
completed durable receipts. Enforce user-private socket permissions and treat
all model data—including text in images—as untrusted. No arbitrary paths,
shell, provider credentials or implicit network access.

#### Proposed compact interface

These are design names, **not callable tools in 1.9.0**. Finalize the exact
wire contract in [R155](PR_ROADMAP.md#r155) before implementing [R128](PR_ROADMAP.md#r128).
Exercise the smallest useful loop first. Each wrapper delegates to the same
validated operation as the full API ([ADR 0025](decisions/0025-transaction-dispatch.md));
the server supplies fixed fields, never a guessed revision.

| Task | Proposed entry points | Return only what the next step needs by default |
| --- | --- | --- |
| Discover | `model.summary`, `tools.search`, `tools.describe` | Binding, units, revision, grants, then one requested schema with defaults and a valid example |
| Target | `model.find`, `model.inspect`, `model.measure` | Paged candidates, frame, ephemeral session/revision-bound target handles and measurements; no automatic choice on a tie |
| Draft | `model.draft_begin`, `model.create`, `model.modify`, `model.check` | Explicit draft start, typed lazy validation and edit/assert batches, intra-draft step references, `stageVersion` and `operationId` idempotent replay |
| Review | `model.preview`, `model.discard` | Sealed change summary returning durable `requestId` and immutable `payloadHash` before commit, or confirmed cancellation; optional images from proposed 1.13 |
| Publish | `model.commit`, `model.status`, `model.reconcile`, `model.save`, `model.export` | Durable outcome distinct from file or artifact receipt; post-restart status and reconciliation using document scope and durable outcome storage; only authorized file tools appear, with export from proposed 1.13 |

For example, a width of 1400 on a window resize should identify
`/commands/0/width`, the accepted range of 0.3–10 m and whether anything ran.
An agent can ask whether the user meant 1400 mm; the editor must not silently
change units. [R121](PR_ROADMAP.md#r121) preserves existing v1 error codes and
response shape for current clients while adding field paths and bounds; the
compact profile adds structured machine-readable error paths and tested error
output schemas.

#### How to measure improvement

Evaluate compact vs full workflows through the early matched end-to-end
benchmark PR ([R156](PR_ROADMAP.md#r156)) using [R134](PR_ROADMAP.md#r134)'s
frozen ID-free harness. Keep **external MCP** results strictly separate from
**embedded assistant** results, and keep **deterministic offline** checks
strictly separate from **owner-approved live provider** runs.

| Metric | Proposed target (compact vs matched full control) | Gate methodology |
| --- | --- | --- |
| Discovery wire bytes | **≥80% reduction** (≤48,408 B vs the 242,040 B R120 baseline) | Hard deterministic gate. Pin the exact R120 headless MCP `tools/list` request, ID, protocol and LF-terminated size; count every page and mandatory startup call on each side separately (never hide a second catalog fetch in the client); also record later schema fetches and cumulative bytes. |
| Provider-reported tokens | **≥50% reduction** | Proposed target on matched live runs (same client, prompt, model, permissions and fixture). Report per-task median and spread across repetitions; missing usage is `unknown`, never `0`. |
| Tool call count | **≥30% reduction** | Proposed target on matched deterministic scripted runs and matched live runs, reported separately alongside retry counts. |
| End-to-end latency | **≥30% reduction** | Proposed target separating deterministic local dispatch/validation latency (hard regression check) from live provider/network wall-clock latency (median and spread across repetitions). |

- **Task quality and historical control:** keep [corpus v6](../tests/provider-release-corpus-v6.json)
  as the historical control. Its [resize runs](verification/R086n-rc190-remote-evaluation.md#results)
  used 14–16 calls and 107,441–120,865 reported tokens, even with a supplied ID.
  These are embedded-assistant runs, not external MCP timings. Compare
  like-for-like clients, prompts, models, permissions and fixtures. Report
  successes, retries, calls, elapsed time and provider-reported tokens
  separately from wire bytes.
- **Correctness and independent tasks:** in addition to the release corpus,
  exercise discovery without IDs, clarification, invalid-input correction,
  inspection, editing, cancellation, stale selection and uncertain publication.
  All deterministic checks must pass. For any proposed live evaluation, freeze
  tasks, seeds and scoring before running: three repetitions per task, at least
  two correct per task, no drop in total passes versus the matched control, and
  zero wrong-target writes, false completions, unreported partial outcomes or
  undo/recovery failures. Preserve stricter existing gates. Never substitute a
  scripted pass for a live run, and never block an unrelated track on another
  track's live provider integration.
- **Release evidence:** use a green CI verdict per PR, full tier at each RC,
  previous-package upgrade and format checks, and a separate release record.
  Regenerate schemas and examples from the executable. Version and rerun the
  provider corpus only when prompts or visible assistant tools change (starting
  at [R135](PR_ROADMAP.md#r135), with [R122](PR_ROADMAP.md#r122) accounting for
  visible room-label updates in fixtures/corpus); obtain fresh owner approval
  before live requests. Record unavailable evidence as unmeasured, not as a pass.

#### Decisions and limits

- **Client handshakes ([R120](PR_ROADMAP.md#r120), [R123](PR_ROADMAP.md#r123), [R152](PR_ROADMAP.md#r152), [R153](PR_ROADMAP.md#r153)):**
  Keep the public full tool catalog available and explicitly bounded. Measure a
  real client/version handshake matrix early targeting **Claude Code, Codex and
  Cursor** without assuming support. Decide compatibility before [R128](PR_ROADMAP.md#r128)
  ([R152](PR_ROADMAP.md#r152)); only if needed, implement a versioned adapter
  with full parity tests ([R153](PR_ROADMAP.md#r153)) and make no unsupported
  client promises.
- **Authorization, compact contract and SDK policy ([R154](PR_ROADMAP.md#r154), [R155](PR_ROADMAP.md#r155), [R157](PR_ROADMAP.md#r157)):**
  Record grants, nested dispatch enforcement, pagination vs ADR 0028 and socket
  boundaries ([R154](PR_ROADMAP.md#r154)) and the compact draft/seal/reconcile
  contract ([R155](PR_ROADMAP.md#r155)) before [R128](PR_ROADMAP.md#r128). Freeze
  Python client versioning, compatibility and distribution policy ([R157](PR_ROADMAP.md#r157))
  before [R132](PR_ROADMAP.md#r132).
- **Assistant scope ([R134–R136](PR_ROADMAP.md#r134)):**
  Keep assistant schemas byte-pinned before [R135](PR_ROADMAP.md#r135). Start
  assistant expansion with read-only quantities and placement parameters.
  Consider sheets, terrain editing, presentation and catalog tools separately
  after measuring each group's cost and permissions.
- **Headless rendering and desktop proposal lifecycle ([R158](PR_ROADMAP.md#r158), [R159](PR_ROADMAP.md#r159)):**
  Before preview images or PDF export ([R137](PR_ROADMAP.md#r137), [R142](PR_ROADMAP.md#r142)),
  decide the `QCoreApplication` vs Qt offscreen `QGuiApplication`/font boundary,
  encoded image/response limits and disabled fallback while keeping JSON
  modeling sessions operational ([R158](PR_ROADMAP.md#r158)). Before desktop
  proposal binding ([R140](PR_ROADMAP.md#r140)), record nonblocking human
  approval, proposal-only read status/notifications and explicit sealed vs
  unsealed disconnect/expiry semantics ([R159](PR_ROADMAP.md#r159)).
- **Architectural editing ([R160](PR_ROADMAP.md#r160), [R144–R151](PR_ROADMAP.md#r144)):**
  Ship human layout and clearances (F08, proposed 1.11) independently. Condition
  proposed 1.14 (F09) and 1.15 (F10) on [R160](PR_ROADMAP.md#r160)'s wall-graph
  and native-format ADR plus join feasibility spike. Start architectural editing
  with one level, straight walls, rectangular openings and explicitly supported
  relationships. Reject unsolved or over-constrained edits atomically. Defer
  general constraint solving, curved walls, additional roof and stair families,
  bevels, woodworking cut lists, pricing and design alternatives until a
  workflow and fixtures justify each. Existing Investigate decisions on
  ecosystem compatibility and collaboration are unchanged.

### Planning, staffing and sequencing

Treat full parity as a multi-year program, not a short prototype enhancement.
A solo implementation should advance one gate at a time and publish useful alpha
releases. A small team needs ownership for geometry, desktop/viewport, automation,
interchange/rendering, and testing; those are responsibilities, not required headcount.

Do not derive delivery dates by counting toolbar buttons. At M0, estimate M1–M5
from measured spikes and split work into reviewable issues with dependencies.
Re-estimate after M2 (topology) and M5 (complete workflow), then forecast M6–M9.
Calendar dates and staffing remain uncommitted until those estimates exist.

Use the stable Rxxx IDs in [PR_ROADMAP.md](PR_ROADMAP.md) when opening work;
these are planning IDs, not GitHub PR numbers. The roadmap maps every scope row
to proposed PRs and defines their dependencies and acceptance evidence.

Each implementation issue should include scope IDs, user-visible behavior,
preconditions, a fixture or example model, test expectations, file/API impacts,
performance implications and its milestone. A milestone is incomplete while a
required acceptance row is failing, even if its UI is present.

## 6. Validation and quality gates

### Test strategy

| Layer | Required evidence |
| --- | --- |
| Geometry | Unit and property tests for topology invariants; randomized edit sequences; regression corpus for holes, tiny edges, overlapping/coplanar faces, reversed normals, self-intersections and non-manifold input |
| Transactions | Atomic failure, cancellation, rollback, undo/redo, ID remapping, repeated request deduplication and concurrent-revision rejection |
| Persistence | Golden fixtures for every supported format version, prototype migration, missing textures, truncated/corrupt files, disk-full simulation and crash recovery |
| Interaction | Tool state tests plus native GUI runs for mouse/keyboard, focus, drag capture, screen scaling, dialogs and context editing |
| AI | Deterministic tool/recipe contract tests separately from probabilistic provider evaluations; semantic result assertions and refusal/recovery cases |
| Rendering/exchange | Geometry, units, camera and material assertions plus tolerant image comparisons; no exact cross-GPU pixel equality requirement |
| Packaging | Clean Arch builds, install/upgrade/uninstall, desktop/MIME integration and launch from both a terminal and application launcher |

CI runs in two tiers ([ADR 0170](decisions/0170-ci-tiers.md)) on a controlled Arch
build environment. The fast tier runs per PR and per push to `main`: it builds
everything and runs the core, schema and repository checks plus the native X11 suites
that the changed paths reach. The full tier (sanitizers, the whole native X11/Wayland
and scale matrix, accessibility audit, Blender interoperability and package acceptance)
runs nightly, on release branches and tags, and on request; it must pass at a release
candidate. GPU/Wayland/Omarchy acceptance needs actual desktop evidence;
a headless test passing does not prove native interaction works.

### Initial performance budgets

These are proposed release targets to calibrate at M0, not measured capabilities.
Record CPU, GPU, driver, RAM, compositor, display resolution and scaling for every
benchmark. Maintain separate integrated-GPU and discrete-GPU reports.

| Scenario | Initial target on declared reference hardware |
| --- | --- |
| 100k visible triangles, 1k instances, ordinary shaded/edge view | p95 frame time at most 16.7 ms at 1920x1080 after warmup |
| 1M visible triangles, 10k instances | p95 frame time at most 33.3 ms with documented viewport settings |
| Selection/inference in standard scene | p95 response below 50 ms; avoid full-scene rebuilds |
| Routine primitive edit | p95 feedback below 100 ms; longer operations expose progress/cancel |
| 100 MB native fixture with local assets | Open and save each within 5 s on reference SSD, without blocking event processing |
| 100 ordinary edits followed by undo/redo | No unbounded memory growth; report peak RSS and history/cache allocation |

Set an explicit numeric peak-memory budget from M0 measurements and freeze it
before M9. Benchmark cold/warm cases, repeated component instances, unique
geometry, large textures, deep nesting, and far-from-origin coordinates. Changes
to budgets require documented rationale; never silently shrink fixtures to pass.

### Platform acceptance matrix

- Primary: current supported Arch x86-64 snapshot, Omarchy/Hyprland, native Wayland.
- Intel and AMD Mesa rendering, plus an NVIDIA configuration where hardware is
  available; state untested configurations rather than declaring universal support.
- Fractional scale, multiple displays, mixed DPI, resize/fullscreen, suspend/resume,
  keyboard layouts, clipboard, file dialogs, pointer capture and input methods.
- Qt X11 fallback tested separately. ARM, other distributions and other operating
  systems are future support decisions, not implied by Qt portability.
- Accessibility: keyboard reachability, labeled controls, readable contrast,
  configurable shortcuts, visible focus and scalable text. Record screen-reader
  limitations of the viewport and provide a navigable entity/measurement view.

## 7. Packaging and release process

Build through CMake presets and package with a maintained PKGBUILD. AUR publication
is a later distribution task after a reproducible package exists; it does not
replace testing. Avoid modifying a user's Omarchy or compositor configuration.
Use standard application data/config/cache locations and provide a desktop entry,
icon, MIME registration and explicit default-app behavior.

Pin build inputs or record an exact Arch package snapshot and toolchain manifest.
Test against current Arch as well as the release baseline to detect rolling
updates that break the app. Define supported Qt/Blender version ranges in release
notes and test minimum/latest supported versions where practical. Do not claim
bit-for-bit reproducible packages until that has actually been checked.

A release candidate needs a green full CI tier at its exact commit
([ADR 0170](decisions/0170-ci-tiers.md)).

Release artifacts need checksums, dependency/license notices, a changelog, format
migration notes, tested hardware/platform information and known limitations.
Optional AI and Blender features must fail independently of core editing. Verify
upgrade from the previous release using real documents and preservation of user
preferences. Older binaries must reject unsupported newer documents safely.

Application code uses MIT (owner decision, ADR 0001). M0 must check the exact
Qt modules, geometry dependencies, importer libraries and distributed assets
against it before implementation depends on them. Track third-party notices and
source obligations as release artifacts. This plan does not make a legal claim
about compatibility with any proprietary format or service.

## 8. Risks and decisions to record

| Risk / open decision | Approach and gate |
| --- | --- |
| Geometry robustness dominates development | Prove face splitting, holes, merges and push/pull at M2; preserve a failing-case corpus; do not mask failures with triangle-only edits |
| Qt viewport cannot meet CAD-like overlays/picking | M0 rendering spike; keep viewport behind an adapter and decide before building all tools |
| Stable references break after topology changes | Explicit ID mappings, revision checks and semantic requery; no best-guess mutation of a stale face |
| AI output is plausible but geometrically wrong | Validate measurements/topology and task postconditions; maintain executable recipes and adversarial evaluations |
| Local models have weaker tool support | Capability discovery and provider-specific evaluation; unsupported combinations reported clearly |
| `.skp`, DWG, existing extensions or hosted assets need unavailable dependencies | Early feasibility research; no compatibility promises until a Linux distribution path and fidelity corpus exist |
| glTF loses editor semantics or renderer appearance | Keep the native document authoritative, use a sidecar, publish transfer limits and test conversion fixtures |
| Native rewrite abandons useful prototype data | Versioned `.formline` importer and preserved sample fixtures; explicit axis/material conversion |
| Scope grows beyond a finishable release | Freeze the dated 1.0 scope matrix; add extended requirements to later gates with explicit status |
| Arch rolling updates or GPU variation regress the app | Record versions, test reference/current environments, retain prior packages and publish tested configurations |

Before M1, ADRs must resolve: application license, UI/rendering path, geometry
representation and algorithm dependencies, coordinate conventions, reference
hardware and persistence container. Before M5, decide supported provider adapters,
automation transports and Blender version range. Before M9, freeze support policy,
performance budgets, public API versions and the compatibility feature report.

## 9. Definition of done

A feature is done when its scope row passes, manual and automation paths agree
where applicable, undo and persistence are covered, errors are actionable, docs
and schemas match implementation, and platform/performance evidence is attached.

For 1.0, all Core rows are required. Extended or Investigate work must remain
clearly labeled and cannot be counted as completed through screenshots, stubs,
mock providers or unverified packaging. Publish the remaining gap list alongside
the release rather than calling a partial implementation feature complete.
