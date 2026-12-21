# Pull request roadmap

M0–M9 are accepted. M10 has shipped through [1.16.1](verification/G-1.16.1.md).
The [post-1.9.0 plan](#post-190-roadmap) retains the original milestone numbers.
The [A12 assistant tools](verification/R136-embedded-assistant.md) shipped in 1.16.0. The [R153 adapter](#r153) shipped in 1.16.1 for Cursor CLI file sessions.

This is the execution breakdown of the [build plan](BUILD_PLAN.md),
[scope matrix](SCOPE.md), [UX design and mockups](UX_DESIGN.md), and
[AI contract](AI_MODELING.md). The docs planning PR is
[GitHub PR #1](https://github.com/zygote55/sketchyup/pull/1).
**R001 and subsequent IDs are roadmap identifiers, not existing GitHub PR numbers.**
Implementation evidence is linked below. Roadmap identifiers are never GitHub PR numbers; no milestone or released capability is implied by starting a row.

## How to execute this roadmap

1. Merge the planning documentation, then start R001. Carry the designer's source
   and mockups as the visual reference; implement the native application through
   the selected M0 architecture, not by promoting mockup HTML into the runtime.
2. Each entry is an intended review unit with scope, dependencies, work and
   acceptance evidence. Start its code branch from current `main`, or from an
   explicitly declared dependency branch while that prerequisite is under review.
   Never merge a dependent PR before its prerequisite.
3. In addition to listed dependencies, every M1–M9 entry requires the previous
   milestone gate to pass before it is accepted as delivered. Spikes and fixture
   work may overlap earlier. M10 entries require M9, then follow their individual
   dependencies; the optional tracks do not block unrelated ones.
4. Listed dependencies are the most relevant implementation inputs, not a demand
   to serialize unrelated work inside a milestone. Track names identify areas of
   ownership; actual people are assigned when opening a PR. These roles do not
   prescribe team size or create a staffing commitment.
5. Split an entry into `Rxxx.a`, `Rxxx.b`, etc. if it crosses an independently
   testable boundary or becomes too large to review. Record child dependencies,
   update scope coverage and keep the parent open until every required child
   passes. Investigation plus conditional implementation often needs this split.
6. Every runtime feature includes its command/query path, validation, applicable
   undo and persistence, and user-facing errors. A toolbar button, mock response,
   successful render or compiling stub does not close the underlying feature.
7. Use targeted checks for each change and attach native interaction evidence
   when needed. Do not defer basic usability, failure handling or geometry tests
   until M9; M9 broadens and revalidates evidence against the release candidate.
8. Track real PR URL, status, owner and fixture/evidence links as entries start.
   An unsupported compatibility investigation closes its research outcome only;
   its capability stays unsupported. Calendar estimates follow M0/M2/M5 evidence.
9. CI has two tiers ([ADR 0170](decisions/0170-ci-tiers.md)). A PR merges when the
   **CI verdict** check is green; that check covers the fast tier the PR's changed
   paths select. Label a risky PR `full-ci` to run the full tier on it. A release needs
   a green full tier at the release-candidate commit; the nightly full run on `main`
   catches regressions in between.

This roadmap contains 160 parent entries: 89 through the 1.0 gate,
30 from R090 through R119 and 41 proposed after 1.9.0. All 82 scope rows
are covered in the [traceability table](#scope-to-pr-coverage).

## Active implementation slices

Planning and M0 implementation PRs [#1](https://github.com/zygote55/sketchyup/pull/1),
[#2](https://github.com/zygote55/sketchyup/pull/2), [#3](https://github.com/zygote55/sketchyup/pull/3),
[#4](https://github.com/zygote55/sketchyup/pull/4), [#5](https://github.com/zygote55/sketchyup/pull/5),
[#6](https://github.com/zygote55/sketchyup/pull/6), [#7](https://github.com/zygote55/sketchyup/pull/7),
and [#8](https://github.com/zygote55/sketchyup/pull/8) are merged in dependency order.
The [M0 gate record](verification/M0.md) identifies accepted evidence and the
implementation/platform boundaries carried into later milestones.

R007/R008 foundation work is merged in [PR #9](https://github.com/zygote55/sketchyup/pull/9): pinned Arch builds, scene transforms,
properties, revision persistence and original-schema migration. See
[foundation evidence](verification/R007-R008-foundation.md).
R009/R010/R013 are in merged [PR #10](https://github.com/zygote55/sketchyup/pull/10).
R011 incremental viewport work is merged in [PR #11](https://github.com/zygote55/sketchyup/pull/11).
R012 durable container work is merged in [PR #12](https://github.com/zygote55/sketchyup/pull/12).
R014 is merged in [PR #13](https://github.com/zygote55/sketchyup/pull/13).
The [M1 gate record](verification/M1.md) passes. R015 persistent topology is
merged in [PR #14](https://github.com/zygote55/sketchyup/pull/14); R016 is merged in
[PR #15](https://github.com/zygote55/sketchyup/pull/15). R017 tessellation/picking
associations are merged in [PR #16](https://github.com/zygote55/sketchyup/pull/16).
R018 erase/healing and scoped cleanup are merged in [PR #17](https://github.com/zygote55/sketchyup/pull/17).
R019 face push/pull and through openings are merged in [PR #18](https://github.com/zygote55/sketchyup/pull/18).
R020 is merged in [PR #19](https://github.com/zygote55/sketchyup/pull/19), and the [M2 gate](verification/M2.md) passes.
R021 tool lifecycle and camera interleaving are merged in [PR #20](https://github.com/zygote55/sketchyup/pull/20).
R022 numeric input and guarded operation revision are merged in [PR #21](https://github.com/zygote55/sketchyup/pull/21).
R023 plane-aware drawing tools merged in [PR #22](https://github.com/zygote55/sketchyup/pull/22).
R024 curve records and native tools merged in PRs #23–24.
R025 indexed inference and R026 direction constraints are merged in PRs #25–26.
R027 guide records and persistence merged in [PR #27](https://github.com/zygote55/sketchyup/pull/27); native tools merged in [PR #28](https://github.com/zygote55/sketchyup/pull/28). R028 selection merged in PRs #29–30. R029 navigation merged in [PR #31](https://github.com/zygote55/sketchyup/pull/31); the [M3 checkpoint](verification/M3.md) passes.

M4 transforms, copy arrays, groups, shared components, tags/Outliner, entity Info
and materials (R030–R036) are merged in PRs #32–48. Formline and complete M4
persistence are merged in [PR #49](https://github.com/zygote55/sketchyup/pull/49).
Recovery storage is merged in [PR #50](https://github.com/zygote55/sketchyup/pull/50);
native scheduling/selection is merged in [PR #51](https://github.com/zygote55/sketchyup/pull/51).
The labeled history API merged in [PR #52](https://github.com/zygote55/sketchyup/pull/52);
native History controls merged in [PR #53](https://github.com/zygote55/sketchyup/pull/53).
Document unit data/API/persistence merged in [PR #54](https://github.com/zygote55/sketchyup/pull/54); native preferences merged in [PR #55](https://github.com/zygote55/sketchyup/pull/55).
The integrated [M4 workflow](verification/M4.md) passed local and CI verification and merged in [PR #56](https://github.com/zygote55/sketchyup/pull/56). M4 and M5 are complete; the [M5 gate](verification/M5.md) records provider, assistant, MCP and room/window acceptance. The [M6 gate](verification/M6.md) is complete, and the [M7 presentation checkpoint](verification/M7-accepted.md) is accepted, and the [M8 gate](verification/M8.md) is accepted. The [M9 gate](verification/M9.md) is accepted at the 1.0.0 release candidate.

Build/CLI/package scaffolding in these spikes is reusable by R007–R014, but does
not mark all M1 requirements delivered.

## Implementation clarifications for the supplied UX

The original mockup assets are reference illustrations. These clarifications are
requirements for the corresponding implementation PRs, including where a static
screen currently uses simplified wording.

| ID | Clarification | Required behavior |
| --- | --- | --- |
| C1 | Recovery claims | A full disk may also prevent journaling. Show the last verified recovery revision/time; say edits remain in memory when durability is unknown. Claim recovery protection only for verified durable data. |
| C2 | Lost commit response | Reconcile request/transaction ID against engine outcome before saying “Nothing was applied.” Distinguish pending, committed, aborted and unknown; retry with the same idempotency identity. |
| C3 | Explicit instance scope | “Only this instance” authorizes make-unique; report it and preserve siblings. Ask about definition scope only if the request is ambiguous or would affect additional instances. |
| C4 | Numeric re-entry | Replace the last eligible user operation as one undo item only while its amend token still matches the current content revision/context. Every successful revision increments content revision and invalidates staged AI previews; never undo an intervening edit to apply it. |
| C5 | Responsive layouts | Use logical pixels with unambiguous boundaries: width <800, 800≤width<1100, 1100≤width<1500, width≥1500. Verify at 640, 900, 1200 and 1600; hide/collapse job detail before Measurements. |
| C6 | Human-facing commands | Model operations share command handlers across UI/AI, but internal transaction/query plumbing need not appear as raw menu items. Expose public actions with labels, context, forms and shortcuts. |

Scope is still the full proposed inventory. These clarifications refine behavior;
they do not silently remove Core requirements. Original mockup screenshots are
not native runtime verification, and their sample entity counts are illustrative.

## Delivery gates and release checkpoints

Each gate includes every planned entry listed in its phase plus the exit criteria
in BUILD_PLAN.md. Keep an evidence record in `docs/verification/Mx.md` when the
phase actually completes: revision, PRs, fixtures, commands, platform versions,
manual outcomes, measured budgets and remaining issues. The M0 record exists; later gate records are added only after completion. A gate cannot pass with unresolved required acceptance failures.

| Gate | Planned PRs | Review focus | Release/checkpoint |
| --- | --- | --- | --- |
| M0 | [R001](#r001)–[R006](#r006) | Architecture, dependency/license decisions, native/geometry feasibility and UX contracts | Decision baseline; no product release |
| M1 | [R007](#r007)–[R014](#r014) | Native shell, command/document foundation, atomic save and installable development package | Internal native skeleton |
| M2 | [R015](#r015)–[R020](#r020) | Editable topology, face formation, holes, push/pull and invariant tests | Geometry checkpoint |
| M3 | [R021](#r021)–[R029](#r029) | Precise manual drawing, inference, selection and navigation | Manual drawing preview |
| M4 | [R030](#r030)–[R039](#r039) | Components, hierarchy, materials, persistence and recovery | Manual modeling preview |
| M5 | [R040](#r040)–[R051](#r051) | Real providers, staged AI, headless automation and optional Blender rendering | End-to-end room/window alpha |
| M6 | [R052](#r052)–[R060](#r060) | Advanced geometry, solids, repairs, hosted components and recipes | Advanced modeling alpha |
| M7 | [R061](#r061)–[R072](#r072) | Presentation, annotations, sections, rendering and scene handoff | Presentation alpha |
| M8 | [R073](#r073)–[R081](#r081) | Document/exchange formats, extensions, libraries and shipped AI instructions | Feature-complete Core beta candidate |
| M9 | [R082](#r082)–[R089](#r089) | All Core rows, platform/performance/provider/package evidence and no release-blocking defects | Native editor 1.0; ecosystem gaps disclosed |
| M10 | [R090](#r090)–[R119](#r119) | Separate Extended releases and conditional compatibility decisions | Expanded parity through 1.9.0; no unsupported compatibility claims |
| M10 · proposed | [R120](#r120)–[R160](#r160) | Automation reliability, compact file agent, human layout, embedded assistant, visual/desktop review and conditional connected plans | [Seven proposed release groups](BUILD_PLAN.md#post-190-plan) (proposed 1.9.1–1.15), each gated separately |

M5 deliberately uses inner/outer wall loops rather than requiring the M6 Offset
tool, and a supported recipe rather than the later generic hosted-component
system. The designer's mockup history is illustrative, not a dependency override.

## Dependency overview

```mermaid
flowchart LR
    M0[Decisions and spikes] --> M1[Native and document foundation]
    M1 --> M2[Topology]
    M2 --> M3[Drawing and inference]
    M3 --> M4[Editing and recovery]
    M4 --> AI[Commands, providers and assistant]
    M4 --> BR[Scene export and Blender worker]
    AI --> M5[Complete workflow alpha]
    BR --> M5
    M5 --> M6[Advanced modeling]
    M6 --> M7[Presentation and rendering]
    M7 --> M8[Exchange and extensibility]
    M8 --> M9[Hardening and 1.0]
    M9 --> M10[Expanded workflow tracks]
    M0 -. feasibility research .-> COMP[Conditional compatibility]
    M9 --> COMP
```

Within a gate, use the explicit Requires links below. Geometry and desktop work
meet at typed commands; AI and Blender work meet at immutable snapshots. Passing
one path is not evidence that the other path works.

## Proposed PRs

The suggested PR title is the heading after each stable roadmap ID. Every entry
starts **Planned** and is updated as work begins. “Verify” is its minimum acceptance evidence; shared invariants
and the linked scope requirements apply even when not repeated in the entry.

### M0 — Decisions and feasibility

<a id="r001"></a>

#### R001 — Freeze the reference workflows and decision register

**Status:** Verified (M0 scope; see gate record). **Evidence:** [R001](verification/R001.md). **Track:** Planning. **Scope:** N01, D01, A01. **UX:** —.

**Requires:** Planning documentation; milestone gate rule above.

**Build:** Record the dated SketchUp reference version, native-only definition, scope baseline, fixture naming scheme, hardware inventory and ADR template. Select the application license and review proposed dependency licenses. Inventory prototype assets without importing the uncommitted application wholesale.

**Verify:** Each decision has an owner role and evidence requirement; reference workflows map to scope IDs; prototype fixture provenance and licensing are recorded. This is a planning gate, not a claim of compatibility.

<a id="r002"></a>

#### R002 — Prove the native viewport and desktop integration

**Status:** Verified (M0 scope; see gate record). **Evidence:** [native spike](verification/native-spike.md), [viewport follow-up](verification/R002-viewport.md). **Track:** Desktop. **Scope:** N01, N03, N04. **UX:** §2, §3, §7.

**Requires:** [R001](#r001); milestone gate rule above.

**Build:** Build an isolated C++/Qt Wayland spike with custom geometry, depth-correct edges, clipping, instancing, picking, dialogs and theme tokens. Exercise pointer capture and mixed display scale. Decide the viewport adapter implementation from measurements.

**Verify:** Attach a reproducible Arch/Omarchy run and timing report for 100k/1M triangle fixtures; picking remains aligned at 100%, 150% and 200%. Unmet requirements have a chosen alternative before M1.

<a id="r003"></a>

#### R003 — Choose topology representation and geometry algorithms

**Status:** Verified (M0 scope; see gate record). **Evidence:** [native spike](verification/native-spike.md). **Track:** Geometry. **Scope:** G01, G02, E01, E07, E09. **UX:** —.

**Requires:** [R001](#r001); milestone gate rule above.

**Build:** Compare surface adjacency representations and algorithm libraries on loose edges, non-manifold junctions, planar arrangements, holes, near-coplanar intersections and extrusion. Decide precision, tolerance, curve metadata and dependency boundaries.

**Verify:** Commit fixture inputs and measured outcomes, including rejected cases. The selected approach supports open surface editing and traceable face splits, rather than requiring every document to be a solid.

<a id="r004"></a>

#### R004 — Specify the document, persistence and command contracts

**Status:** Verified (M0 scope; see gate record). **Evidence:** [native spike](verification/native-spike.md). **Track:** Core. **Scope:** D01, D02, D03, D04, A01, X06. **UX:** —.

**Requires:** [R003](#r003); milestone gate rule above.

**Build:** Specify IDs, Z-up coordinates, local transforms, revisions, transaction outcomes, history, format manifest and recovery journal. Compare container/chunk encodings on representative files and select one with migration/version rules.

**Verify:** ADRs include worked split/merge ID maps, save interruption behavior, commit reconciliation and serialization examples. Define the initial memory budget and benchmark procedure; later changes require recorded rationale.

<a id="r005"></a>

#### R005 — Investigate Linux SKP and DWG feasibility early

**Status:** Verified (M0 scope; see gate record). **Evidence:** [native spike](verification/native-spike.md). **Track:** Interchange. **Scope:** C01, C05. **UX:** —.

**Requires:** [R001](#r001); milestone gate rule above.

**Build:** Inventory available APIs/libraries, version/platform support, distribution requirements and sample files for SKP and DWG. Produce a support-or-gap decision, with possible supported conversion paths clearly separated from native support.

**Verify:** Evidence identifies a viable Linux delivery path or an explicit unresolved blocker for each format. A negative result does not block the Core editor; it blocks the corresponding compatibility delivery PR.

<a id="r006"></a>

#### R006 — Reconcile interaction contracts and responsive designs

**Status:** Verified (M0 scope; see gate record). **Evidence:** [interaction contracts](decisions/0006-interaction-contracts.md). **Track:** Desktop. **Scope:** N03, N04, N05, D03, D04, A03, A04. **UX:** §3–§4, §6, §8, §10.

**Requires:** [R002](#r002), [R004](#r004); milestone gate rule above.

**Build:** Adopt the supplied design and resolve C1–C6 below: truthful recovery/commit states, instance scope, replace-last-operation semantics, logical-pixel breakpoints, and user-facing command metadata. Specify 640/900/1200/1600 layouts and keyboard/trackpad behavior.

**Verify:** State diagrams and acceptance scenarios cover save failure, post-commit timeout, intervening edits and direct-mode instance changes. Review a 640 px tile and a wide split Tray/Assistant mockup; preserved original screenshots remain labeled references.

### M1 — Native foundation

<a id="r007"></a>

#### R007 — Establish the native build and headless CI

**Status:** Verified (foundation scope). **Evidence:** [foundation](verification/R007-R008-foundation.md). **Track:** Core. **Scope:** N01, N02. **UX:** —.

**Requires:** [R002](#r002), [R003](#r003), [R004](#r004); milestone gate rule above.

**Build:** Create the CMake/C++ layout, core library and Qt application targets, formatting policy, dependency manifest and CI compile/test jobs. Keep the core executable without the Qt UI or optional integrations.

**Verify:** A clean checkout builds on the pinned Arch environment; a headless core smoke test runs without a display, network provider or Blender. Publish exact toolchain/package versions.

<a id="r008"></a>

#### R008 — Implement document identity, units and scene records

**Status:** Verified (foundation scope). **Evidence:** [foundation](verification/R007-R008-foundation.md). **Track:** Core. **Scope:** D01, D02, O06. **UX:** —.

**Requires:** [R007](#r007); milestone gate rule above.

**Build:** Add document/entity IDs, revision counters, local/world transforms, double-precision canonical units and extensible property records. Provide an empty-document and primitive fixture for subsequent services.

**Verify:** IDs and values round trip through in-memory records; mirrored/nested transform and meter/radian conversion fixtures pass; IDs cannot be reused for unrelated entities.

<a id="r009"></a>

#### R009 — Implement typed commands and atomic history

**Status:** Verified (foundation scope). **Evidence:** [command and shell foundation](verification/R009-R013-actions.md). **Track:** Core. **Scope:** D03, A01. **UX:** —.

**Requires:** [R008](#r008); milestone gate rule above.

**Build:** Add command/query registration, schemas, preconditions, staged change sets, atomic commit/abort and bounded undo/redo. Separate content revision from view/selection state. Reserve idempotency and public-action metadata.

**Verify:** Failed commands leave the authoritative document unchanged; undo/redo and redo-branch invalidation pass; history respects its allocation budget and commands cannot bypass validation.

<a id="r010"></a>

#### R010 — Build the responsive native window and theme system

**Status:** Verified (foundation scope). **Evidence:** [command and shell foundation](verification/R009-R013-actions.md). **Track:** Desktop. **Scope:** N01, N03, N04, N05. **UX:** §2–§3, §7, §10.

**Requires:** [R007](#r007), [R006](#r006); milestone gate rule above.

**Build:** Implement the in-window top bar, tool rail, viewport slot, Tray/Assistant containers and status/Measurements regions. Add light/dark/system tokens, logical-pixel sizing and region focus navigation; hide unimplemented controls.

**Verify:** 640/900/1200/1600 width checks preserve Measurements and useful viewport space; 150% scaling and F6 focus order work; no compositor configuration is changed.

<a id="r011"></a>

#### R011 — Connect the document to viewport caches and navigation

**Status:** Verified in the [M1 gate](verification/M1.md). **Evidence:** [incremental viewport](verification/R011-incremental-viewport.md). **Track:** Desktop. **Scope:** N01, G09. **UX:** §3.1, §4.1.

**Requires:** [R010](#r010), [R008](#r008); milestone gate rule above.

**Build:** Implement render cache invalidation, camera orbit/pan/zoom/fit, world axes, grid, scene bounds and entity picking IDs. Use snapshot updates and correct resource ownership.

**Verify:** Synthetic document changes update only affected caches; picking matches visible IDs and mirrored transforms; resize/suspend recovery does not leak graphics resources.

<a id="r012"></a>

#### R012 — Implement native save/load and truthful save state

**Status:** Verified (foundation scope). **Evidence:** [durable container and save](verification/R012-durable-save.md). **Track:** Core. **Scope:** D02, D04. **UX:** §6.1–§6.2.

**Requires:** [R009](#r009), [R010](#r010); milestone gate rule above.

**Build:** Serialize the initial native format with atomic replacement, validation, resource limits and explicit save snapshots. Add native Open/Save/Save as, dirty state and Save/Discard/Cancel on close.

**Verify:** Interrupted writes preserve the prior file; disk-full failures remain visible; edits after a save snapshot leave the document Edited. Recovery is never claimed before journal durability exists.

<a id="r013"></a>

#### R013 — Connect menus, shortcuts and palette to public actions

**Status:** Verified (foundation scope). **Evidence:** [command and shell foundation](verification/R009-R013-actions.md). **Track:** Desktop. **Scope:** N03, N05, A01. **UX:** §3.2, §4.2.

**Requires:** [R009](#r009), [R010](#r010), [R011](#r011); milestone gate rule above.

**Build:** Add user-facing labels, shortcuts, context/enablement and parameter forms to command metadata. Build menus and Ctrl+K search from those actions, plus scene/entity/recent-document search interfaces.

**Verify:** Every available modeling action has a discoverable route; low-level transaction plumbing is not dumped into the palette. Focused text inputs retain normal typing and conflicting shortcuts are detected.

<a id="r014"></a>

#### R014 — Package the native development application for Arch

**Status:** Verified (development package scope). **Evidence:** [Arch package acceptance](verification/R014-package.md). **Track:** Release. **Scope:** N02. **UX:** —.

**Requires:** [R007](#r007), [R010](#r010), [R012](#r012); milestone gate rule above.

**Build:** Add PKGBUILD, desktop entry, icon, MIME integration and standard data/config/cache paths. Document a clean build and local install workflow using the supported dependency set.

**Verify:** Build/install/launch/remove in a disposable Arch environment; opening a document from the launcher works. No user desktop files or preferences are deleted on uninstall.

### M2 — Editable topology

<a id="r015"></a>

#### R015 — Implement editable surface topology and entity mappings

**Status:** Verified (topology records and propagated edge splits). **Evidence:** [persistent topology](verification/R015-topology.md). **Track:** Geometry. **Scope:** G01, D02, D03. **UX:** —.

**Requires:** [R008](#r008), [R009](#r009); milestone gate rule above.

**Build:** Add vertex, edge, oriented loop and face records with adjacency and editing contexts. Support wire/open/non-manifold structures; expose created/deleted/modified IDs and split/merge mappings.

**Verify:** Adjacency invariants and randomized record edits pass; persistence/undo preserve connectivity; a split cannot silently reuse the old ID for an unrelated face.

<a id="r016"></a>

#### R016 — Form and split planar faces from intersecting edges

**Status:** Verified (bounded planar insertion). **Evidence:** [finite arrangements](verification/R016-planar-faces.md). **Track:** Geometry. **Scope:** G01, G02. **UX:** —.

**Requires:** [R015](#r015); milestone gate rule above.

**Build:** Implement coplanar edge insertion, intersection splitting, loop extraction, automatic face formation and holes inside the active context. Define overlap/coincidence behavior using the chosen tolerance policy.

**Verify:** Closed, nested, crossing, coincident and nearly planar fixtures give expected loops/faces; invalid outlines yield structured diagnostics with no partial commit.

<a id="r017"></a>

#### R017 — Tessellate faces with holes into viewport caches

**Status:** Verified (derived caches and picking API). **Evidence:** [topology viewport](verification/R017-topology-viewport.md). **Track:** Geometry. **Scope:** G01, P02. **UX:** —.

**Requires:** [R016](#r016), [R011](#r011); milestone gate rule above.

**Build:** Derive triangles, normals, face/edge picking associations and bounds from authoritative face loops. Preserve face identities independently of triangle order.

**Verify:** Concave and multi-hole fixtures show no filled holes or picking mismatch; cache rebuilds and orientation changes preserve original face records.

<a id="r018"></a>

#### R018 — Implement erase, face healing and local cleanup

**Status:** Verified (core and command APIs). **Evidence:** [erase/heal and cleanup](verification/R018-erase-heal.md). **Track:** Geometry. **Scope:** G02, D03. **UX:** —.

**Requires:** [R016](#r016), [R017](#r017); milestone gate rule above.

**Build:** Define face versus edge erase, healing by redrawing valid boundaries and controlled coincident-edge cleanup. Keep cleanup scoped and reversible.

**Verify:** Deletion/healing fixtures verify affected adjacency and untouched neighbors; noncoplanar redraw never fabricates a face; undo restores the exact prior topology.

<a id="r019"></a>

#### R019 — Implement face push/pull and through openings

**Status:** Verified (bounded sweeps, command preview and desktop numeric input). **Evidence:** [push/pull](verification/R019-push-pull.md). **Track:** Geometry. **Scope:** E01, G01. **UX:** —.

**Requires:** [R018](#r018); milestone gate rule above.

**Build:** Extrude selected planar faces with inner loops, create connecting side faces, and handle push-to-opposite-face openings. Return topology mappings and preview results through the command layer.

**Verify:** Boxes, concave profiles, holed faces and wall openings pass dimension/volume/boundary checks; invalid self-intersection rejects safely; undo and redo restore expected IDs.

<a id="r020"></a>

#### R020 — Establish the geometry regression and fuzzing gate

**Status:** Verified. **Evidence:** [geometry regression gate](verification/R020-geometry-gate.md). **Track:** Quality. **Scope:** D06, G01, G02, E01, E09. **UX:** —.

**Requires:** [R019](#r019); milestone gate rule above.

**Build:** Collect small/large-scale, degenerate, reversed and non-manifold fixtures; add invariant/property tests and edit-sequence fuzzing. Set a reproducible tolerance report and minimized-failure process.

**Verify:** Seeded runs reproduce failures; invalid input produces bounded diagnostics; M2 evidence demonstrates split/extrude/cut/save/reopen/undo without topology corruption.

### M3 — Drawing and inference

<a id="r021"></a>

#### R021 — Implement tool lifecycle and camera interleaving

**Status:** Verified. **Evidence:** [tool lifecycle](verification/R021-tool-lifecycle.md). **Track:** Desktop. **Scope:** N03, G03, E01. **UX:** §4.1–§4.2.

**Requires:** [R013](#r013), [R011](#r011), [R019](#r019); milestone gate rule above.

**Build:** Create Ready/Anchored/Preview/Committed interaction states, click and drag input, pointer capture, cancellation and temporary camera gestures. Connect initial line/push-pull tools to engine commands.

**Verify:** Escape never dirties a canceled operation; camera movement preserves an anchored tool; focus loss, pointer cancellation and rejection leave a usable state.

<a id="r022"></a>

#### R022 — Implement numeric entry and guarded operation revision

**Status:** Verified. **Evidence:** [numeric entry and amendment](verification/R022-numeric-amend.md). **Track:** Desktop. **Scope:** D01, D03, G10. **UX:** §4.2–§4.3.

**Requires:** [R021](#r021); milestone gate rule above.

**Build:** Parse explicit/implicit units, fractions, locale-aware separators, coordinates, angles and tool-specific syntax. Revise the most recent eligible operation atomically without crossing an intervening content edit.

**Verify:** Keyboard-only coordinates and 12'6", 3/4", comma-decimal and invalid inputs pass. Re-entry replaces one undo item but increments the content revision; manual/AI intervening edits invalidate the amend token.

<a id="r023"></a>

#### R023 — Ship line, freehand, rectangle and polygon tools

**Status:** Merged in [PR #22](https://github.com/zygote55/sketchyup/pull/22). **Evidence:** [drawing tools](verification/R023-drawing-tools.md). **Track:** Desktop. **Scope:** G03, G04. **UX:** §4.1–§4.4.

**Requires:** [R022](#r022), [R016](#r016); milestone gate rule above.

**Build:** Add chained and disconnected lines, sampled freehand, regular polygons, axis-aligned and rotated rectangles on explicit/hovered planes. Keep tool-specific parameters in shared commands.

**Verify:** Typed and pointer construction produce equivalent geometry; rotated-plane and cancel fixtures pass; closed outlines form the same engine faces as automation.

<a id="r024"></a>

#### R024 — Ship circles, arc variants and pie tools

**Status:** Merged in [PR #23](https://github.com/zygote55/sketchyup/pull/23) and [PR #24](https://github.com/zygote55/sketchyup/pull/24); both child slices passed CI. **Track:** Geometry. **Scope:** G05. **UX:** §4.2–§4.4.

**Requires:** [R023](#r023); milestone gate rule above.

**Build:** Add circle and center/two-point/three-point arc records, pie sectors and configurable segmentation. Preserve radius/angle metadata while deriving editable edges.

**Verify:** Radius, angle, tangent and segment-count fixtures pass across arbitrary planes; invalid constraints explain failure without changing committed geometry.

- **R024.a — Curve records, commands and persistence:** [PR #23](https://github.com/zygote55/sketchyup/pull/23), merged; [evidence](verification/R024a-curve-records.md). Analytic circle/arc/pie parameters, derived edge associations, undo, inspection and version-4 migration.
- **R024.b — Native circle, arc and pie interaction:** [PR #24](https://github.com/zygote55/sketchyup/pull/24), merged; [evidence](verification/R024b-native-curves.md). Pointer phases, configurable segmentation, typed radius/angle/bulge, amendment, cancellation and native fixtures. Requires R024.a.

<a id="r025"></a>

#### R025 — Implement point and surface inference

**Status:** Complete. PR #25 merged after both CI jobs passed. **Evidence:** [indexed inference](verification/R025-inference.md). **Track:** Geometry. **Scope:** G06. **UX:** §4.4.

**Requires:** [R024](#r024), [R011](#r011); milestone gate rule above.

**Build:** Add spatially indexed endpoint, midpoint, center, intersection, on-edge and on-face candidates. Rank nearby candidates and expose selectable alternatives with marker shape/text.

**Verify:** Fixed logical-pixel acquisition works across zoom and DPI; screen snapping never changes geometry tolerances; dense-scene inference stays within the benchmark budget.

<a id="r026"></a>

#### R026 — Implement directional inference and locks

**Status:** Merged in [PR #26](https://github.com/zygote55/sketchyup/pull/26); both CI jobs passed. **Evidence:** [direction constraints and locks](verification/R026-directional-inference.md). **Track:** Geometry. **Scope:** G06, G07. **UX:** §4.2, §4.4.

**Requires:** [R025](#r025); milestone gate rule above.

**Build:** Add axis, parallel, perpendicular and tangent constraints, reference-point arming, plane/direction locks and candidate cycling. Model lock state independently of camera movement.

**Verify:** Recorded input paths select expected constraints at multiple zooms; Shift/arrows release predictably and ambiguous candidates remain inspectable.

<a id="r027"></a>

#### R027 — Implement tape, protractor and guide geometry

**Status:** Merged in PRs #27–28; both CI jobs passed for each slice. **Evidence:** [native guides](verification/R027b-native-guides.md). **Track:** Desktop. **Scope:** G07, D01. **UX:** §4.3–§4.4.

**Requires:** [R026](#r026), [R022](#r022); milestone gate rule above.

**Build:** Add guide points/lines, distance/angle tools, offset guide creation and explicit guide cleanup. Keep guides distinct from model edges and save them with the document.

**Verify:** The 0.9 m sill guide can be constructed and reused without accidental face formation; unit conversion, lock and undo cases pass.

- **R027.a — Guide records, commands and persistence:** Merged in [PR #27](https://github.com/zygote55/sketchyup/pull/27); both CI jobs passed. Separate guide points/lines, offsets, angles, measurement queries, cleanup, undo and version-5 migration. [Evidence](verification/R027a-guide-records.md).
- **R027.b — Native tape, protractor and guide inference:** Merged in [PR #28](https://github.com/zygote55/sketchyup/pull/28); both CI jobs passed. Pointer/numeric construction, guide display and acquisition, measurement-only mode, cleanup UI and the measured sill fixture. [Evidence](verification/R027b-native-guides.md). Requires R027.a.

<a id="r028"></a>

#### R028 — Implement full geometry selection behavior

**Status:** Verified; shared selection and native interaction are merged. **Track:** Desktop. **Scope:** G08, N05. **UX:** §4.5–§4.6.

**Requires:** [R025](#r025), [R013](#r013); milestone gate rule above.

**Build:** Add hover feedback, additive/toggle selection, left/right window selection, connected geometry, hidden-geometry mode and accessible selection summaries. Disambiguate face/group double-click behavior by entity type.

**Verify:** Selection IDs match visual feedback under occlusion and mixed geometry; keyboard traversal works; selections never bypass locked or inactive contexts.

- **R028.a — Typed selection state and deletion:** Merged in [PR #29](https://github.com/zygote55/sketchyup/pull/29); both CI jobs passed. Shared eligibility, boundary/connected expansion, keyboard order, session isolation and atomic typed deletion. [Evidence](verification/R028a-selection-model.md).
- **R028.b — Native selection interaction:** Merged in [PR #30](https://github.com/zygote55/sketchyup/pull/30); both CI jobs passed. Hover, modifiers, window/crossing selection, click expansion, keyboard traversal, hidden geometry, feedback and Outliner integration. [Evidence](verification/R028b-native-selection.md). Requires R028.a.

<a id="r029"></a>

#### R029 — Complete drawing navigation and push/pull UX

**Status:** Verified. **Evidence:** [navigation and push/pull](verification/R029-navigation-push-pull.md), [M3 checkpoint](verification/M3.md). **Track:** Desktop. **Scope:** G09, E01, N03. **UX:** §3.1, §4.1–§4.4.

**Requires:** [R028](#r028), [R027](#r027), [R021](#r021); milestone gate rule above.

**Build:** Add perspective/orthographic presets, FOV control, trackpad navigation, explicit orbit/pan tools and push/pull typed/repeat-distance/new-face behavior. Finalize context-sensitive modifier hints.

**Verify:** Build a measured room on arbitrary planes without tool/camera conflicts; middle-button-free input is usable; repeated push/pull and standard-view picking remain correct.

### M4 — Editing and organization

<a id="r030"></a>

#### R030 — Implement precise move, rotate, scale and flip

**Status:** Complete. Core/X11 and the M4 Wayland retest pass. **Track:** Geometry. **Scope:** E02, D03. **UX:** §4.2–§4.3.

**Requires:** [R028](#r028), [R022](#r022), [R015](#r015); milestone gate rule above.

**Build:** Transform vertices/edges/faces with defined connected-geometry behavior, pivots and local/world frames. Add copy mode and negative-scale/flip handling with identity mapping.

**Verify:** Rotated/mirrored and connected-face fixtures pass; transformed topology validates; numerical and interactive paths agree and one gesture is one undo step.

- **R030.a — Scoped transform/copy core:** Merged in [PR #32](https://github.com/zygote55/sketchyup/pull/32); both CI jobs passed. [Evidence](verification/R030a-scoped-transforms.md). Shared vertices, pivots, local/world frames, reflection, typed copy mappings and atomic validation.
- **R030.b — Native move/rotate/scale/flip:** Merged in [PR #33](https://github.com/zygote55/sketchyup/pull/33); both CI jobs passed. The carried Wayland retest passed in the M4 gate. [Evidence](verification/R030b-native-transforms.md). Pointer/numeric tools, copy mode, selection feedback and one-gesture undo. Requires R030.a.

<a id="r031"></a>

#### R031 — Implement linear and radial copy arrays

**Status:** Merged in [PR #34](https://github.com/zygote55/sketchyup/pull/34); both CI jobs passed. **Evidence:** [copy arrays](verification/R031-copy-arrays.md). **Track:** Geometry. **Scope:** E03. **UX:** §4.3.

**Requires:** [R030](#r030); milestone gate rule above.

**Build:** Add count/spacing/equal-division arrays, rotation copies and repeat entry using xN and /N syntax. Explicitly define copy count versus total instance count.

**Verify:** Counts, transforms and spacing are exact; invalid/huge counts fail before allocation; repeating numeric entry obeys the guarded amend contract.

<a id="r032"></a>

#### R032 — Implement groups and nested editing contexts

**Status:** Complete; all three implementation layers merged with passing CI. **Track:** Core. **Scope:** O01, G08. **UX:** §4.6, §5.

**Requires:** [R030](#r030), [R012](#r012); milestone gate rule above.

**Build:** Add create/open/close/explode groups, locking/hiding and context-local geometry merging. Connect dimming and clickable breadcrumbs; validate reparented transforms.

**Verify:** Edits cannot merge into inactive groups; nested escape navigation and save/undo work; locked descendants cannot be mutated indirectly.

Implementation split:

- **R032.a — Group records and hierarchy operations:** Merged in [PR #35](https://github.com/zygote55/sketchyup/pull/35); both CI jobs passed. Persistent typed groups,
  sibling grouping, world-preserving reparent/explode, authoritative locks and
  v1–v5 migration. [Evidence](verification/R032a-group-records.md).
- **R032.b — Native grouped editing:** Merged in [PR #36](https://github.com/zygote55/sketchyup/pull/36); both CI jobs passed. Raw selection grouping, protected picking,
  scoped drawing/inference, dimming, open/close/escape and breadcrumbs. Requires R032.a. [Evidence](verification/R032b-native-groups.md).
- **R032.c — Context geometry consolidation:** Merged in [PR #37](https://github.com/zygote55/sketchyup/pull/37); both CI jobs passed. Merge separate raw records in one active context
  and combine promoted geometry on explode while preserving appearance and identities.
  Requires R032.b; completes the R032 gate. [Evidence](verification/R032c-context-consolidation.md).

<a id="r033"></a>

#### R033 — Implement component definitions and instances

**Status:** Records and shared operations merged in [PR #38](https://github.com/zygote55/sketchyup/pull/38) and [PR #39](https://github.com/zygote55/sketchyup/pull/39), both CI jobs passed for each. Native scope workflow merged in [PR #40](https://github.com/zygote55/sketchyup/pull/40), with both CI jobs and local core, sanitizer and native X11/Wayland checks passing. R033 is complete. **Track:** Core. **Scope:** O02, E03. **UX:** §4.6, §5.

**Requires:** [R032](#r032), [R031](#r031); milestone gate rule above.

**Build:** Add shared definitions, instance transforms, insertion/local axes, replacement and make-unique. Show shared-definition scope in the viewport banner and mutation preconditions.

**Verify:** Definition edits propagate to all instances; make-unique isolates exactly one; mirror/scale/nesting and cyclic-definition rejection pass with undo/persistence.

Implementation split: R033.a records, transactions and persistence; R033.b shared mutation, instance operations and public commands; R033.c native context workflow and scope feedback. Each child requires its predecessor; R033 remains open until all pass. [Record decision](decisions/0007-component-records.md). [Foundation evidence](verification/R033a-component-records.md). [Operation evidence](verification/R033b-component-operations.md). [Native evidence](verification/R033c-native-components.md).

<a id="r034"></a>

#### R034 — Implement Outliner, tags and hierarchy operations

**Status:** Completed. Tag records and persistence merged in [PR #41](https://github.com/zygote55/sketchyup/pull/41); native Outliner/tag controls merged in [PR #42](https://github.com/zygote55/sketchyup/pull/42). Both CI jobs passed for each PR. **Track:** Desktop. **Scope:** O04, N05. **UX:** §5, §10.

**Requires:** [R033](#r033), [R010](#r010); milestone gate rule above.

**Build:** Add searchable hierarchy, bidirectional selection, rename/hide/lock, tag folders and drag/keyboard reparenting. Keep tagging separate from geometry ownership.

**Verify:** Keyboard operations match pointer actions; world transforms survive reparenting; visibility changes preserve topology and scene ownership.

Implementation split: R034.a tag records, visibility, public commands and persistence; R034.b searchable Outliner, tag controls and pointer/keyboard hierarchy operations. Both child PRs passed. [Record decision](decisions/0008-tag-records.md). [Foundation evidence](verification/R034a-tag-records.md). [Native evidence](verification/R034b-native-organization.md).

<a id="r035"></a>

#### R035 — Implement Entity info and measured properties

**Status:** Completed. Core measurements and conservative solid validation merged in [PR #43](https://github.com/zygote55/sketchyup/pull/43); native Info and unit-aware editing merged in [PR #44](https://github.com/zygote55/sketchyup/pull/44). Both CI jobs passed for each PR. **Track:** Core. **Scope:** O06, D01. **UX:** §5.

**Requires:** [R034](#r034), [R015](#r015); milestone gate rule above.

**Build:** Expose names, bounds, position, dimensions, length and area with explicit frames; support validated editable fields. Classify solids before showing volume and prepare semantic attributes for recipes.

**Verify:** Unit-aware edits update geometry rather than display-only numbers; bounds and areas match rotated/mirrored fixtures; invalid solids do not show a fabricated volume.

Implementation split: R035.a core measurements, solid classification and public commands; R035.b native fields and unit-aware editing. [Frame/volume decision](decisions/0009-entity-measurements.md). [Foundation evidence](verification/R035a-entity-measurements.md). [Native evidence](verification/R035b-native-entity-info.md).

<a id="r036"></a>

#### R036 — Implement materials and managed asset storage

**Status:** Complete. Material records, independent front/back assignments, lineage and schema-10 persistence pass 33 development and 27 sanitizer suites. Managed assets and packaged manifests pass 35 development and 28 sanitizer suites. Front/back opacity rendering, swatches, local presets, paint/sample and resource controls pass native checks on X11/Weston at scales 1 and 2. All four layers are merged in PRs #45–48. **Track:** Core. **Scope:** P01, D02. **UX:** §5, §6.4.

**Requires:** [R033](#r033), [R012](#r012); milestone gate rule above.

**Build:** Add color/opacity and front/back assignments, an asset manifest, missing-asset records and local swatches. Wire paint/sample actions and preserve material ownership through component edits.

**Verify:** Assignments survive split/transform/undo/save; copied documents resolve packaged assets; missing assets are explicit and imported paths cannot escape the container.

Implementation split: R036.a material records, assignments, public commands and persistence; R036.b managed assets and container manifests; R036.c front/back opacity rendering and picking; R036.d native swatches, resources and paint/sample. [Material decision](decisions/0010-material-records.md). [Foundation evidence](verification/R036a-material-records.md). [Asset decision](decisions/0011-managed-assets.md). [Asset evidence](verification/R036b-managed-assets.md). [Rendering evidence](verification/R036c-material-rendering.md). [Native controls evidence](verification/R036d-native-materials.md).

<a id="r037"></a>

#### R037 — Persist complete hierarchy and prototype geometry

**Status:** Complete. PR #49 passed both Native build runs and merged. Formline conversion and the complete M4 golden fixture pass 37 development suites; cylinder solid regressions pass 28 sanitizer suites. Import/report/save checks pass X11 and Weston at scales 1 and 2. [Format decision](decisions/0014-formline-import.md). [Evidence](verification/R037-formline-persistence.md). **Track:** Interchange. **Scope:** D02, X01. **UX:** §6.4.

**Requires:** [R036](#r036), [R035](#r035); milestone gate rule above.

**Build:** Extend native save/load to all M4 records and import Formline v1 boxes/cylinders as editable native geometry. Preserve colors, names and visibility with an explicit right-handed Y-up to Z-up transform.

**Verify:** Golden fixtures verify position, winding, rotations, units and component identity after relocation/save/reopen; corrupt legacy data rejects without altering the source file.

<a id="r038"></a>

#### R038 — Implement durable recovery and recovery UI

**Status:** Merged in PRs #50–51. R038.a adds checksummed checkpoint/journal storage, immutable capture, verified-prefix recovery, process locks and fault injection; 38 development and 28 sanitizer suites pass. [Storage evidence](verification/R038a-recovery-storage.md). R038.b adds background scheduling, configurable intervals, native recovery selection and headless access; 40 development suites and native X11/Weston at scales 1 and 2 pass. [Native evidence](verification/R038b-native-recovery.md). [Storage decision](decisions/0015-recovery-storage.md). **Track:** Core. **Scope:** D04, D02. **UX:** §6.1–§6.3.

**Requires:** [R037](#r037); milestone gate rule above.

**Build:** Add checksummed journaling/checkpoints, retained explicit-save copies, configurable recovery intervals and recovery selection UI. Track the last durable revision separately from in-memory changes.

**Verify:** Forced termination, disk-full and interrupted journal fixtures preserve the last good data; the UI only claims recovery for verified revisions and handles unsaved documents correctly.

<a id="r039"></a>

#### R039 — Expose history and integrated M4 editing workflows

**Status:** Complete. PRs #52–56 passed CI and merged; the M4 gate passes. R039.a implements bounded labels/task metadata and guarded history navigation; 42 development and 29 sanitizer suites plus native regressions pass; R039.b adds native History navigation, labeled menus and focus handling. R039.c adds per-document units with schema 12, atomic edits and save/recovery preservation; R039.d adds first-run/default units and native input/readout integration. R039.e verifies the integrated room, shared/unique windows and killed-writer recovery on X11/Weston and actual Hyprland. Local and CI validation pass; all dependencies are merged. [M4 evidence](verification/M4.md). [Units decision](decisions/0018-document-units.md). [Units evidence](verification/R039c-document-units.md). [Native units evidence](verification/R039d-native-units.md). [History decision](decisions/0017-labeled-history.md). [API evidence](verification/R039a-labeled-history.md). [Native evidence](verification/R039b-native-history.md). **Track:** Desktop. **Scope:** D03, N03, O01, O02. **UX:** §4.2, §5–§6.

**Requires:** [R038](#r038), [R034](#r034); milestone gate rule above.

**Build:** Add labeled history navigation and task metadata, model-first keyboard focus, new-document units and close/recovery flows. Record an M4 room with two reusable window assemblies.

**Verify:** Undo/redo via menus, shortcuts and History agree; close/save cancellation preserves edits; the room and component fixtures survive recovery without losing identity.

### M5 — AI and rendering alpha

<a id="r040"></a>

#### R040 — Publish bounded document inspection and measurement tools

**Status:** Complete. Bounded inspection, retained snapshots and native view capture merged in PRs [#57](https://github.com/zygote55/sketchyup/pull/57), [#58](https://github.com/zygote55/sketchyup/pull/58) and [#59](https://github.com/zygote55/sketchyup/pull/59) after local and CI verification. [Bounded-query evidence](verification/R040a-bounded-inspection.md), [snapshot evidence](verification/R040b-inspection-snapshots.md), [desktop evidence](verification/R040c-desktop-inspection.md). **Track:** Automation. **Scope:** A01, A02. **UX:** —.

**Requires:** [R035](#r035), [R037](#r037); milestone gate rule above.

**Build:** Expose capability discovery, context-aware IDs, hierarchy/topology queries, pagination, semantic attributes, measurements, snapshots and view capture. Generate versioned schemas from the registry.

**Verify:** A headless client identifies and measures the selected window without full-model dumps; local/world frames and visibility are explicit; limits and unknown capabilities fail predictably.

<a id="r041"></a>

#### R041 — Implement staged previews and commit reconciliation

**Status:** Complete. Private staging, durable co-recorded outcomes, publication/reconciliation and incremental transaction dispatch merged in PRs [#60](https://github.com/zygote55/sketchyup/pull/60)–[#63](https://github.com/zygote55/sketchyup/pull/63) after local, sanitizer and CI checks passed. [Dispatch evidence](verification/R041d-transaction-dispatch.md), [coordinator evidence](verification/R041c-transaction-coordinator.md), [outcome evidence](verification/R041b-durable-outcomes.md), [private proposal evidence](verification/R041a-private-staging.md). **Track:** Automation. **Scope:** A03, D03. **UX:** §8.2–§8.3.

**Requires:** [R040](#r040), [R009](#r009), [R039](#r039); milestone gate rule above.

**Build:** Add private transactions, staged queries/diffs, previews, revision compare-and-swap, durable outcome lookup, idempotent retries and bounded staging lifetime. Support committed/aborted/pending/unknown outcomes.

**Verify:** Intervening edits reject stale commits; retry never duplicates a committed task; lost responses after commit reconcile to the original undo entry. Cancellation before/after commit has distinct truthful outcomes.

<a id="r042"></a>

#### R042 — Add the headless automation CLI and recipe runner

**Status:** Complete. Persistent headless sessions and versioned recipes merged in PRs [#64](https://github.com/zygote55/sketchyup/pull/64) and [#65](https://github.com/zygote55/sketchyup/pull/65) after all local, targeted sanitizer and both CI runs passed. Explicit model/save scope, bounded I/O and shared transaction/inspection dispatch are exercised by the installed recipe, which creates, saves, reopens and measures its model without a display or provider. [Recipe evidence](verification/R042b-transaction-recipes.md), [session evidence](verification/R042a-headless-session.md). **Track:** Automation. **Scope:** A06, A07. **UX:** —.

**Requires:** [R041](#r041); milestone gate rule above.

**Build:** Provide explicit document targeting, schema discovery, bounded structured input/output and transaction execution without UI. Use the same core library and errors as the desktop.

**Verify:** A deterministic recipe creates, saves, reopens and measures a model with no display/provider; invalid input and stale document state return nonzero structured failures.

<a id="r043"></a>

#### R043 — Expose the shared tools through local MCP

**Status:** Complete. Headless MCP [PR #66](https://github.com/zygote55/sketchyup/pull/66) and native inspection [PR #67](https://github.com/zygote55/sketchyup/pull/67) merged after local regression, sanitizer, installed executable and both CI runs passed. Native selection/camera inspection uses a private socket and stdio bridge; staged transactions are available in the headless binding. [Native evidence](verification/R043b-native-mcp.md), [protocol evidence](verification/R043a-local-mcp.md), [native contract](decisions/0029-native-mcp.md). **Track:** Automation. **Scope:** A06, A01. **UX:** —.

**Requires:** [R042](#r042); milestone gate rule above.

**Build:** Add stdio transport, explicit session/document selection and bounded event subscriptions. Expose only registered capabilities; keep file destinations and model access scoped.

**Verify:** A test client discovers tools, inspects selection and completes one transaction; disconnect cleans up uncommitted staging; no arbitrary filesystem or shell access is exposed.

<a id="r044"></a>

#### R044 — Implement assistant orchestration and a remote provider

**Status:** Delivered in the [M5 gate](verification/M5.md). R044.a provider-neutral task orchestration is implemented over the real transaction/inspection engine, with scoped command authorization, preview-first Apply, bounded provider retries, cancellation and durable-outcome reconciliation. All 56 development suites and three targeted sanitizer suites pass. The engine merged in PR [#68](https://github.com/zygote55/sketchyup/pull/68) after both CI runs passed. The user explicitly selected **OpenAI** as the first remote provider. R044.b implements its bounded asynchronous Responses adapter and Linux Secret Service credential helper; protocol/credential fixtures pass against the real staging engine. Both CI runs passed and PR [#72](https://github.com/zygote55/sketchyup/pull/72) merged as `15ad1d6`. Native setup UI is implemented in R046.d; the user-connected ChatGPT-plan gpt-6-astra configuration now passes live measurement, room creation and resize workflows. The subscription connection and acceptance work merged with the complete M5 stack. [M5 evidence](verification/M5.md). [Adapter evidence](verification/R044b-openai-provider.md). [Engine evidence](verification/R044a-assistant-orchestration.md), [contract](decisions/0030-assistant-orchestration.md). **Track:** Automation. **Scope:** A04, A05, A08. **UX:** §8.2, §8.5.

**Requires:** [R041](#r041); milestone gate rule above.

**Build:** Build a provider-neutral tool loop with context selection, budgets, cancellation, retries and credential storage. Implement one explicitly chosen remote adapter and remote-context disclosure.

**Verify:** Provider fixtures cover tool/error translation, rate limits and timeouts; credentials are absent from documents/logs. A live recorded trial distinguishes tool execution from unsupported model claims.

<a id="r045"></a>

#### R045 — Implement and measure a local model configuration

**Status:** Delivered in the [M5 gate](verification/M5.md) as an experimental local profile. A bounded loopback Ollama adapter now shares the asynchronous lifecycle with OpenAI. Runtime/model capability checks, no-truncation controls and native-schema compatibility hints are implemented. All 61 development suites and both provider sanitizer suites pass. The corrected CPU corpus is recorded: all four live tasks hit the five-minute limit, with no measurement/modeling quality pass. The stopped-endpoint case and manual edit/save/reopen pass. This remains an experimental profile. Both CI runs passed and PR [#74](https://github.com/zygote55/sketchyup/pull/74) merged as `f7bb874`; the local quality failures remain disclosed. The implementation/measurement requirement is satisfied; the selected remote workflow supplies the live M5 modeling demonstration. [Evidence](verification/R045-local-provider.md), [contract](decisions/0036-local-provider.md). **Track:** Automation. **Scope:** A05. **UX:** §8.5.

**Requires:** [R044](#r044); milestone gate rule above.

**Build:** Add a local endpoint adapter and capability/hardware configuration. Reuse the same schemas and orchestration; record limits for images, context size and tool reliability.

**Verify:** Run the same initial task corpus locally; report model/version/hardware and failures. Manual modeling and saved documents remain available if the endpoint is stopped.

<a id="r046"></a>

#### R046 — Build the assistant panel and change preview UX

**Status:** Delivered in the [M5 gate](verification/M5.md). R046.a binds the existing native document and selection to the durable assistant transaction engine, preserving prior history, one-entry Apply, stale-preview rejection, temporary locks and uncertain-outcome reconciliation. All 62 enabled development suites and four focused sanitizer suites pass. R046.b adds opt-in structured clarification with bounded host answers and matching provider replay; full development and focused sanitizer checks pass. R046.c adds the immutable hatched geometry overlay and measured bounds labels; X11/Wayland DPR 1/2, native Intel, viewport regression and sanitizer checks pass. R046.d adds native setup/consent, per-request permissions, task activity, clarification, preview/direct controls, responsive layouts and uncertain-outcome fencing. Local native and sanitizer acceptance passes, and the live M5 gate passed. Clarification and the overlay merged in PRs [#76](https://github.com/zygote55/sketchyup/pull/76) and [#77](https://github.com/zygote55/sketchyup/pull/77), respectively, after both CI runs passed. The panel merged in PR [#78](https://github.com/zygote55/sketchyup/pull/78). R046.e adds the user-requested ChatGPT subscription connection: browser PKCE sign-in, verified identity, per-account OS session storage, rotation, model entitlement checks and completed-only streaming. Live ChatGPT sign-in and gpt-6-astra tool inference now pass; recorded authored-window preview/direct workflows pass. The manually authored component now passes through instance-only ordinary geometry edits. R046.e merged in PRs [#80](https://github.com/zygote55/sketchyup/pull/80) and [#81](https://github.com/zygote55/sketchyup/pull/81). [M5 evidence](verification/M5.md). [Live evidence](verification/R051b-live-acceptance.md). [Subscription evidence](verification/R046e-chatgpt-plan.md), [contract](decisions/0041-chatgpt-plan.md). The bridge merged in PR [#75](https://github.com/zygote55/sketchyup/pull/75) as `9be2d34` after both CI runs passed. [Panel evidence](verification/R046d-native-assistant-panel.md). [Preview evidence](verification/R046c-assistant-preview.md). [Clarification evidence](verification/R046b-assistant-clarification.md), [bridge evidence](verification/R046a-native-assistant-transactions.md), [contract](decisions/0037-native-assistant-transactions.md). **Track:** Desktop. **Scope:** A03, A04, N05. **UX:** §3.3, §8.

**Requires:** [R044](#r044), [R045](#r045), [R041](#r041), [R010](#r010); milestone gate rule above.

**Build:** Add provider/context chips, composer, plain-language activity, clarification cards, hatched diffs, Apply/Discard/Refine and direct-edit mode. Keep stable request/transaction identity through reconnects.

**Verify:** Preview and direct modes produce one undo entry; stale/unknown/failed/committed states display correctly. Keyboard operation and narrow/wide layouts pass with the native model still editable.

<a id="r047"></a>

#### R047 — Implement exact room and instance-only window recipes

**Status:** Complete. Exact room and instance-only window commands, bounded ordinary-command expansion and executable transaction recipes are implemented. All 57 development suites, both targeted sanitizer suites, installed recipes and an actual native Wayland open/render check pass. Both CI runs passed and PR [#69](https://github.com/zygote55/sketchyup/pull/69) merged as `ac57cdd`. [Evidence](verification/R047-room-window-recipes.md), [contract](decisions/0031-room-window-recipes.md). **Track:** Automation. **Scope:** A07, A08, O02. **UX:** §8.1–§8.4.

**Requires:** [R042](#r042), [R040](#r040), [R033](#r033), [R030](#r030); milestone gate rule above.

**Build:** Create executable recipes using existing face/transform operations and explicit opening/frame metadata. Build wall thickness with inner/outer loops so M5 does not depend on M6 Offset. Update a selected window and its opening without scaling frame thickness.

**Verify:** The M5 6×4 m room and 1.2→1.4 m window checks pass; center/sill/member thickness and sibling fingerprints remain unchanged. Make-unique follows explicit requested scope without redundant confirmation.

<a id="r048"></a>

#### R048 — Export immutable GLB snapshots for rendering

**Status:** Complete. Immutable GLB/manifest export, explicit camera/settings, hierarchy/shared meshes, managed asset embedding and bounded CLI publication are implemented. All 58 development suites, the exporter sanitizer suite, installed export checks, official Khronos validation and real Blender 5.2.1 imports pass. Both CI runs passed and the implementation merged. [Evidence](verification/R048-glb-snapshots.md), [subset contract](decisions/0032-glb-snapshots.md). **Track:** Interchange. **Scope:** X02, P08. **UX:** —.

**Requires:** [R036](#r036), [R040](#r040); milestone gate rule above.

**Build:** Export visible snapshot geometry, hierarchy, instances, simple materials and camera with unit/axis conversion and an ID/settings sidecar. Document the initial subset and unsupported features.

**Verify:** Known-size and mirrored-instance scenes import with matching dimensions/orientation; snapshot revision is stable while editing continues; packaged assets resolve without external source paths.

<a id="r049"></a>

#### R049 — Render a snapshot in an optional Blender worker

**Status:** Complete. The optional Blender 5.2 LTS worker, isolated job directories, explicit device selection, bounded cancellation/timeouts, one CPU retry and verified PNG publication are implemented. Lifecycle fixtures, targeted sanitizers and real CPU render/fallback/cancellation checks pass. The full development run also passes (59 passed, real-Blender opt-in skipped and tested separately). Both CI runs passed and the implementation merged. [Evidence](verification/R049-blender-worker.md), [contract](decisions/0033-blender-worker.md). **Track:** Rendering. **Scope:** P08. **UX:** —.

**Requires:** [R048](#r048); milestone gate rule above.

**Build:** Discover supported Blender versions and launch a controlled script/job directory to render a fixed Cycles preset. Add cancellation, timeouts, CPU fallback and a structured result manifest.

**Verify:** Absent Blender leaves editing usable; successful images report source revision/settings; failures and cancellation return actual outcomes and cannot mutate the document.

<a id="r050"></a>

#### R050 — Add Render setup, job progress and result tabs

**Status:** Complete. Native setup/device checks, current-camera capture, asynchronous preparation, job status/cancellation, result tabs, PNG saving and revision/session provenance are implemented. Actual Wayland rendering, X11/Wayland at DPR 1/2, native sanitizers, all 60 development suites, existing shell/inspection regressions and source-package/install checks pass. Both CI runs passed and PR [#73](https://github.com/zygote55/sketchyup/pull/73) merged as `c10a692`. [Evidence](verification/R050-native-render-ui.md), [contract](decisions/0035-native-render-ui.md). **Track:** Desktop. **Scope:** P08, N03. **UX:** §9.

**Requires:** [R049](#r049), [R010](#r010); milestone gate rule above.

**Build:** Add camera/resolution/device controls, optional setup, status chips, Stop/Cancel and an in-window result view with Save image and revision provenance. Basic progress is valid even before full M7 job management.

**Verify:** Modeling continues during rendering; absent executable, unsupported device, stale result and failed output have usable states. Success requires worker success and a verified output image.

<a id="r051"></a>

#### R051 — Validate and document the complete M5 alpha

**Status:** Complete. R051.a adds retained before/after room fixtures, an opt-in OpenAI/local corpus runner, a reproducible offline acceptance command, isolated native recordings and installed workflow instructions. R051.b verifies live ChatGPT-plan gpt-6-astra measurement, room creation and authored-window preview/direct→undo/redo→save/reopen→render. Initial resize corpus results are mixed; the manually authored component target is safely rejected because the recipe requires metadata. R051.c adds ordinary unique-instance edits and aligns draft lifetime with the remaining task budget. The manually authored target, native room creation and final repeated resize corpus now pass. M5 local live acceptance and both final CI runs pass; the stack is merged through [PR #82](https://github.com/zygote55/sketchyup/pull/82). [Gate record](verification/M5.md), [instance-edit evidence](verification/R051c-instance-edit.md). [Live evidence](verification/R051b-live-acceptance.md). [Procedure](M5_ACCEPTANCE.md), [preparation evidence](verification/R051a-alpha-acceptance.md). **Track:** Quality. **Scope:** A07, A08, P08, D04. **UX:** —.

**Requires:** [R046](#r046), [R047](#r047), [R043](#r043), [R050](#r050), [R038](#r038); milestone gate rule above.

**Build:** Turn the room/window demo into a reproducible manual, CLI and live-assistant acceptance suite. Include persisted fixtures, screen recordings, provider configuration and native package instructions.

**Verify:** Demonstrate draw/edit/AI/undo/save/reopen/render and all eight failure variants from the build plan, including post-commit response loss. Mock providers alone cannot close this gate.

### M6 — Advanced modeling

<a id="r052"></a>

#### R052 — Implement robust planar offset

**Status:** Verified; all three layers merged with passing CI. R052.a ([PR #83](https://github.com/zygote55/sketchyup/pull/83)) defines signed region offset, holes, splitting/collapse, bounded joins and precision using the existing Clipper2 dependency. [Contract](decisions/0043-planar-offset.md), [fixtures](verification/R052a-planar-offset.md). R052.b ([PR #84](https://github.com/zygote55/sketchyup/pull/84)) adds the shared boundary-insertion command, world/local distance, context/lineage preservation and preview/Undo/persistence tests ([evidence](verification/R052b-offset-command.md)); it depends on R052.a. R052.c ([PR #85](https://github.com/zygote55/sketchyup/pull/85)) adds native F/Offset controls, visible preview, numeric amendment and X11/Wayland interaction evidence ([native acceptance](verification/R052c-native-offset.md)); it depends on R052.b. R052.a, R052.b and native R052.c are merged. The M5 gate is accepted. **Track:** Geometry. **Scope:** E04. **UX:** §4, §11.

**Requires:** [R020](#r020), [R022](#r022); milestone gate rule above.

**Build:** Offset selected planar loops with holes and concavities; expose the same command to tool and AI clients. Define island removal and collapse behavior explicitly.

**Verify:** Convex/concave/holed and disappearing-region fixtures produce expected topology or actionable rejection; exact distance, previews and undo pass.

<a id="r053"></a>

#### R053 — Implement profile follow-me and sweep

**Status:** Verified. R053.a ([PR #86](https://github.com/zygote55/sketchyup/pull/86)) adds the immutable sweep kernel with defined frame transport, miter joins, cap/side/segment mappings and classified twist/intersection rejection. [Contract](decisions/0044-profile-sweep.md), [fixtures](verification/R053a-sweep-kernel.md). It depends on R052.c. R053.b ([PR #87](https://github.com/zygote55/sketchyup/pull/87)) adds the shared local/world command, preserved source selection, generated mappings, scoped instance edits and preview/Undo/persistence ([evidence](verification/R053b-sweep-command.md)); it depends on R053.a. R053.c ([PR #88](https://github.com/zygote55/sketchyup/pull/88)) adds native Follow Me (Shift+F), selected-path preview/Apply/cancel, retained profile/path selection and shared-component interaction ([native evidence](verification/R053c-native-sweep.md)); it depends on R053.b. All three layers are merged with passing exact-head CI and local acceptance. Closed holed profiles are explicitly unsupported pending multiple-shell validation. **Track:** Geometry. **Scope:** E05. **UX:** —.

**Requires:** [R052](#r052), [R024](#r024); milestone gate rule above.

**Build:** Sweep profiles along open/closed paths with defined frames and corner joins. Preserve source/profile selection and return generated face mappings.

**Verify:** Straight, curved and closed paths meet expected cross sections; twists/self-intersections are classified; cancel/undo restore the source geometry.

<a id="r054"></a>

#### R054 — Implement context-scoped geometry intersections

**Status:** Verified. R054.a ([PR #89](https://github.com/zygote55/sketchyup/pull/89)) adds immutable crossing/coplanar face intersection geometry, holes, contact edges, bounded normalization and precision rejection ([contract](decisions/0045-face-intersections.md), [fixtures](verification/R054a-face-intersections.md)). The branch follows R053.c in the review stack. R054.b ([PR #90](https://github.com/zygote55/sketchyup/pull/90)) adds selected/context/model reference modes, transformed target insertion, lineage and preview/Undo/persistence ([command evidence](verification/R054b-intersection-command.md)); it depends on R054.a. R054.c ([PR #91](https://github.com/zygote55/sketchyup/pull/91)) adds native Intersect (I), reference-scope controls, preview/Apply/cancel, descendant selection and component interaction ([native evidence](verification/R054c-native-intersections.md)); it depends on R054.b. All three layers are merged with passing exact-head CI and local display acceptance. **Track:** Geometry. **Scope:** E06. **UX:** —.

**Requires:** [R020](#r020), [R033](#r033); milestone gate rule above.

**Build:** Add selected/context/model intersection modes with broad-phase filtering and robust intersection insertion. Account for local transforms and group boundaries.

**Verify:** Coplanar and crossing fixtures create expected edges without merging unrelated contexts; mirrored/nested transforms and ID maps survive undo/save.

<a id="r055"></a>

#### R055 — Implement solid union, subtraction and intersection

**Status:** Verified. R055.a ([PR #92](https://github.com/zygote55/sketchyup/pull/92)) adds the immutable Manifold-backed adapter with native solid preconditions, polygon reconstruction, source-face provenance, bounded precision and disconnected outputs ([contract](decisions/0046-solid-booleans.md), [fixtures](verification/R055a-solid-booleans.md)); it depends on R054.c. R055.b ([PR #93](https://github.com/zygote55/sketchyup/pull/93)) adds the shared command with explicit operand retention, transformed placement, source material sides, generated provenance and scoped instance edits ([command evidence](verification/R055b-boolean-command.md)). R055.c ([PR #94](https://github.com/zygote55/sketchyup/pull/94)) adds native Solid Boolean (Shift+B), operation/retention controls, target/tool swap, visible preview, generated selection and X11/Wayland acceptance ([native evidence](verification/R055c-native-booleans.md)). All three layers and the following cavity/reflection fix in R056.b are merged with passing exact-head CI and local display acceptance. **Track:** Geometry. **Scope:** E07. **UX:** —.

**Requires:** [R054](#r054); milestone gate rule above.

**Build:** Classify solid prerequisites and route validated operands through the chosen boolean adapter. Preserve materials/provenance and defined operand consumption rules.

**Verify:** Disjoint, touching, overlapping and near-coplanar fixtures verify volumes and topology; invalid solids identify boundary defects before mutation.

<a id="r056"></a>

#### R056 — Complete trim, split and outer-shell tools

**Status:** Verified. R056.a ([PR #95](https://github.com/zygote55/sketchyup/pull/95)) adds bounded native shell containment, signed material-volume analysis and classified winding/contact rejection ([contract](decisions/0047-shell-containment.md), [evidence](verification/R056a-shell-containment.md)). It follows R055.c in the review stack. R056.b ([PR #96](https://github.com/zygote55/sketchyup/pull/96)) attaches cavity boundaries to material outputs, preserves provenance/materials, supports reused hollow operands and reports material volume ([cavity evidence](verification/R056b-cavity-booleans.md)). R056.c ([PR #97](https://github.com/zygote55/sketchyup/pull/97)) adds immutable Split regions and filled Outer Shell geometry with provenance and bounded containment ([contract](decisions/0048-split-outer-shell.md), [kernel evidence](verification/R056c-solid-operations.md)). R056.d ([PR #98](https://github.com/zygote55/sketchyup/pull/98)) adds shared Trim, Split and Outer Shell commands with explicit retention, region ownership, physical material sides and component-scoped receipts ([command evidence](verification/R056d-solid-commands.md)). R056.e ([PR #99](https://github.com/zygote55/sketchyup/pull/99)) adds native Solid tools (Shift+B), all six operation choices, clear Trim retention, selected result regions and shared-component workflows. Local X11/Wayland and sanitizer acceptance passes ([native evidence](verification/R056e-native-solid-tools.md)); All five R056 layers are merged with passing exact-head CI. **Track:** Geometry. **Scope:** E07. **UX:** —.

**Requires:** [R055](#r055); milestone gate rule above.

**Build:** Add remaining solid operations and UI/automation parameters, including explicit keep/delete-operand behavior and handling of multiple output solids.

**Verify:** Joinery and nested-shell fixtures distinguish trim/subtract/outer-shell semantics; resulting groups, materials and entity maps persist and undo correctly.

<a id="r057"></a>

#### R057 — Implement face orientation and edge display semantics

**Status:** Verified. R057.a ([PR #100](https://github.com/zygote55/sketchyup/pull/100)) adds bounded immutable face reversal and seed-based orientation, preserving native identities and rejecting non-manifold/conflicting connectivity ([contract](decisions/0049-face-orientation.md), [kernel evidence](verification/R057a-face-orientation.md)). R057.b ([PR #101](https://github.com/zygote55/sketchyup/pull/101)) adds shared Reverse/Orient commands with physical material-side preservation, component scope and preview/Undo/persistence ([command evidence](verification/R057b-orientation-commands.md)). R057.c ([PR #102](https://github.com/zygote55/sketchyup/pull/102)) adds native Face orientation (Shift+O), direction arrows, reference selection and physical-side framebuffer verification. Local X11/Wayland and sanitizer acceptance passes ([native evidence](verification/R057c-native-orientation.md)); R057.d ([PR #103](https://github.com/zygote55/sketchyup/pull/103)) adds paired GLB sides and a verified Cycles front/back shader transfer ([contract](decisions/0050-two-sided-export.md), [export evidence](verification/R057d-two-sided-export.md)). R057.e ([PR #104](https://github.com/zygote55/sketchyup/pull/104)) adds persistent edge flags, identity/lineage transfer, schema 13 and atomic conflict checks ([contract](decisions/0051-edge-appearance.md), [data evidence](verification/R057e-edge-appearance.md)). R057.f ([PR #105](https://github.com/zygote55/sketchyup/pull/105)) adds shared edge commands, component scope and inspection flags ([command evidence](verification/R057f-edge-commands.md)). R057.g ([PR #106](https://github.com/zygote55/sketchyup/pull/106)) adds shared smooth corner normals, viewport lighting and GLB/Cycles transfer ([contract](decisions/0052-smooth-shading.md), [shading evidence](verification/R057g-smooth-shading.md)). R057.h ([PR #107](https://github.com/zygote55/sketchyup/pull/107)) adds native edge actions, dashed hidden-geometry display and shared picking/inference policy ([native edge evidence](verification/R057h-native-edges.md)). All eight R057 layers are merged with passing exact-head CI. **Track:** Geometry. **Scope:** E08, P01. **UX:** —.

**Requires:** [R054](#r054), [R036](#r036); milestone gate rule above.

**Build:** Add reverse/orient faces, soften/smooth/hide/reveal edges and front/back material preservation. Keep topology separate from visual smoothing and tessellation.

**Verify:** Normals and material assignments agree in viewport/export after mirrored and connected edits; hidden geometry remains selectable through explicit modes.

<a id="r058"></a>

#### R058 — Build geometry diagnostics and explicit repair UI

**Status:** Verified. R058.a ([PR #108](https://github.com/zygote55/sketchyup/pull/108)) adds bounded read-only geometry findings, exact versus lower-bound counts, typed references and safe whole-shell reversal eligibility ([contract](decisions/0053-geometry-diagnostics.md), [kernel evidence](verification/R058a-geometry-diagnostics.md)). R058.b ([PR #109](https://github.com/zygote55/sketchyup/pull/109)) adds the guarded `geometry.diagnose` query to CLI, snapshots, MCP and assistant inspection, with a separate byte bound for deep reference paths ([inspection evidence](verification/R058b-diagnostic-inspection.md)). R058.c ([PR #110](https://github.com/zygote55/sketchyup/pull/110)) adds the shared native report sheet, selectable/framed references and guarded orientation previews with Undo ([native evidence](verification/R058c-native-diagnostics.md)). All three layers are merged with passing exact-head CI and local native acceptance. **Track:** Desktop. **Scope:** E09, D06. **UX:** §5, §6.4.

**Requires:** [R056](#r056), [R057](#r057); milestone gate rule above.

**Build:** Expose open/non-manifold/inverted/degenerate findings with bounded entity lists; add selectable/framed results and staged repair commands. Reuse report-sheet presentation.

**Verify:** Each finding identifies a fixture defect; repair is previewable/undoable and does not silently delete unrelated faces; enormous diagnostic output stays bounded.

<a id="r059"></a>

#### R059 — Implement face-aligned and opening-cutting components

**Status:** Verified. R059.a ([PR #111](https://github.com/zygote55/sketchyup/pull/111)) adds immutable face-aligned component placement with explicit glue frames, anchor containment and independent signed component scale on mirrored/sheared hosts ([contract](decisions/0054-hosted-components.md), [placement evidence](verification/R059a-component-placement.md)). R059.b ([PR #112](https://github.com/zygote55/sketchyup/pull/112)) adds bounded native through-wall cuts, first-exit selection, preserved host identities and explicit obstruction rejection ([opening evidence](verification/R059b-hosted-openings.md)). R059.c ([PR #113](https://github.com/zygote55/sketchyup/pull/113)) adds explicit canonical glue-face references, shared-edit/unique/axes behavior and schema 14 persistence; all 88 development suites, targeted sanitizers and native component regressions pass ([glue evidence](verification/R059c-component-glue.md)). R059.d ([PR #114](https://github.com/zygote55/sketchyup/pull/114)) adds immutable regeneration from one uncut surface, stable opening identities and preserved current appearance ([regeneration evidence](verification/R059d-host-regeneration.md)). R059.e ([PR #115](https://github.com/zygote55/sketchyup/pull/115)) adds persistent attachments, automatic move/resize/rehost/delete updates, bounded schema 15 records and durable Undo recovery; all 91 development suites, targeted sanitizers, installed CLI and native component regressions pass ([attachment evidence](verification/R059e-host-attachments.md)). R059.f ([PR #116](https://github.com/zygote55/sketchyup/pull/116)) adds five shared hosted-component commands, bounded discovery, metadata-aware previews and native assistant permissions/locks ([command evidence](verification/R059f-hosted-commands.md)). R059.g ([PR #117](https://github.com/zygote55/sketchyup/pull/117)) adds native glue authoring, face-placement previews, exact numeric amendment, signed transforms and bind/detach/bake controls ([native evidence](verification/R059g-native-hosted-placement.md)). R059.h ([PR #118](https://github.com/zygote55/sketchyup/pull/118)) implements attached copy/array relationships, complete assembly remapping and guarded numeric amendments ([copy evidence](verification/R059h-hosted-copy-arrays.md)); all 93 development suites, targeted sanitizers and the four native display variants pass. R059.i ([PR #119](https://github.com/zygote55/sketchyup/pull/119)) adds explicit validated room adoption through the shared command and native Edit action, preserving authored IDs/paint and enabling ordinary hosted movement, deletion and instance-only resize ([adoption evidence](verification/R059i-recipe-host-adoption.md)). All nine layers are merged with passing exact-head CI and the recorded local acceptance. **Track:** Geometry. **Scope:** O03, O02. **UX:** —.

**Requires:** [R056](#r056), [R033](#r033), [R047](#r047); milestone gate rule above.

**Build:** Promote explicit recipe host relationships into general placement behavior, gluing/alignment and opening updates on move/delete/definition changes. Support local/mirrored transforms.

**Verify:** Moving/replacing/deleting a hosted window updates the correct opening and restores its previous host; shared-definition changes preserve instance-specific placement.

<a id="r060"></a>

#### R060 — Complete solid metrics and advanced assembly recipes

**Status:** Verified; all seven layers merged with passing exact-head CI. R060.a ([PR #120](https://github.com/zygote55/sketchyup/pull/120)) implements bounded final-state `assert.measurement` postconditions using validated volume and existing frame-aware measurements ([contract](decisions/0055-geometric-assertions.md), [evidence](verification/R060a-geometric-assertions.md)); all 95 development suites, targeted sanitizers, native assistant and installed CLI checks pass. R060.b ([PR #121](https://github.com/zygote55/sketchyup/pull/121)) adds the editable gable roof with explicit pitch, overhang and vertical thickness, analytic completion assertions, native before/after fixtures and preserved adopted-room content ([contract](decisions/0056-gable-roof-recipe.md), [evidence](verification/R060b-roof-recipe.md)); all 96 development suites, targeted sanitizers, four native display variants and installed examples pass. R060.c ([PR #122](https://github.com/zygote55/sketchyup/pull/122)) adds a filled straight stair flight with explicit rise/run/count relationships, verified tread geometry, preserved scene records and editable native fixtures ([contract](decisions/0057-straight-stair-recipe.md), [evidence](verification/R060c-stair-recipe.md)); all 97 development suites, targeted sanitizers, four native display variants and installed recipes pass. R060.d ([PR #123](https://github.com/zygote55/sketchyup/pull/123)) adds tables with shared component legs and open cabinets with shared side/horizontal panels, measured member geometry, explicit clearances, ordinary instance-only edits and retained native fixtures ([contract](decisions/0058-furniture-recipes.md), [evidence](verification/R060d-furniture-recipes.md)); all 98 development suites, targeted sanitizers, four native display variants and installed examples pass. R060.e ([PR #124](https://github.com/zygote55/sketchyup/pull/124)) adds explicit unit/frame/yaw placement with preserved geometry, hosted assemblies and distant-coordinate model precision ([contract](decisions/0059-site-placement-recipe.md), [evidence](verification/R060e-site-placement.md)). R060.f ([PR #125](https://github.com/zygote55/sketchyup/pull/125)) fixes the viewport float-projection defect exposed by the near/far site comparison, with camera-relative GPU positions and consistent picking, clipping, inference and assistant previews ([contract](decisions/0060-camera-relative-rendering.md), [evidence](verification/R060f-viewport-precision.md)); all 99 development suites, native display variants and targeted sanitizers pass. R060.g ([PR #126](https://github.com/zygote55/sketchyup/pull/126)) adds the integrated half-lap joinery/study fixture, retained material/face mappings, native editing and live assembly/site trials ([procedure](M6_ACCEPTANCE.md), [gate evidence](verification/M6.md)). Integrated local acceptance passes, including 100 regression suites, native/sanitizer workflows, installed fixtures, real Blender and live ChatGPT-plan trials. The M6 gate is accepted after both exact-head CI runs passed and PR #126 merged in dependency order. **Track:** Automation. **Scope:** O06, A07, A08. **UX:** —.

**Requires:** [R058](#r058), [R059](#r059), [R053](#r053); milestone gate rule above.

**Build:** Expose validated solid volume and geometric assertions; add roof, stairs, table/cabinet and site-placement recipes using the now-available commands.

**Verify:** Expected rise/run/pitch/member dimensions and closed-volume assertions pass; unsupported geometry is reported; recipes preserve unrelated scene content and undo as one task.

### M7 — Presentation and rendering

<a id="r061"></a>

#### R061 — Implement texture mapping and material editing

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). Verified; all seven layers merged with passing exact-head CI. R061.a ([PR #127](https://github.com/zygote55/sketchyup/pull/127)) prepares the affine UV kernel with explicit repeat size/rotation, three-pin projection and inverse-transpose preservation through reflected/sheared coordinate changes ([contract](decisions/0061-affine-texture-mapping.md), [evidence](verification/R061a-texture-mapping.md)). R061.b ([PR #128](https://github.com/zygote55/sketchyup/pull/128)) adds independent front/back face projections, geometry-lineage and affine-frame preservation, schema 16 persistence and managed-image relocation ([contract](decisions/0062-face-texture-records.md), [evidence](verification/R061b-face-textures.md)); all 102 development suites, 16 targeted sanitizer suites, 16 native checks and installed compatibility checks pass. R061.c ([PR #129](https://github.com/zygote55/sketchyup/pull/129)) prepares bounded static PNG/JPEG decoding, normalized image export bytes and linear repeat sampling ([contract](decisions/0063-texture-image-decoding.md), [evidence](verification/R061c-texture-images.md)). R061.d ([PR #130](https://github.com/zygote55/sketchyup/pull/130)) integrates embedded images, independent side UVs, opacity and bounded texture transfer into GLB and Blender ([contract](decisions/0064-textured-glb-export.md), [evidence](verification/R061d-textured-export.md)). R061.e ([PR #131](https://github.com/zygote55/sketchyup/pull/131)) adds textured native drawing, independent physical sides, alpha-aware CPU/GPU selection, bounded background decoding and context-owned OpenGL dispatch ([contract](decisions/0065-viewport-textures.md), [evidence](verification/R061e-viewport-textures.md)); all 105 regression suites, 32 native checks and targeted sanitizer/installed checks pass. R061.f ([PR #132](https://github.com/zygote55/sketchyup/pull/132)) adds explicit scoped planar, three-pin and affine authoring commands, reset, stored/effective face inspection and a packaged embedded-image example ([contract](decisions/0066-texture-authoring-commands.md), [evidence](verification/R061f-texture-commands.md)). R061.g ([PR #133](https://github.com/zygote55/sketchyup/pull/133)) adds native projection editing, explicit source/target sides and world/local coordinates, shear-preserving repeat size/rotation, unit-aware origins and atomic reset ([contract](decisions/0067-native-texture-editor.md)). All 106 regression suites, 16 native display checks and targeted sanitizer/installed checks pass ([evidence](verification/R061g-texture-editor.md)); R061 delivery and the M6 gate are accepted. **Track:** Desktop. **Scope:** P01. **UX:** §5, §7.

**Requires:** [R057](#r057), [R036](#r036); milestone gate rule above.

**Build:** Add image textures, UV position/scale/rotation and projected mapping, with undoable front/back assignments and missing-asset resolution. Extend import/export material data.

**Verify:** Textured and mirrored-face fixtures retain mapping after edits/save/relocation; source textures are packaged and transparency is represented consistently.

<a id="r062"></a>

#### R062 — Implement viewport styles and display controls

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). R062.a ([PR #134](https://github.com/zygote55/sketchyup/pull/134), merged with passing exact-head CI) provides document-owned model styles, atomic history/snapshot semantics, schema 17 persistence and strict migration from historical textured files ([contract](decisions/0068-model-styles.md)). All 108 regression suites, 11 sanitizer suites, four native checks and 15 installed migration/export cases pass ([evidence](verification/R062a-model-styles.md)). R062.b ([PR #135](https://github.com/zygote55/sketchyup/pull/135)) adds all five native display modes, profiles, background/ground/grid/axes controls, shared style commands and inspection, and an undoable Styles panel ([contract](decisions/0069-native-model-styles.md)). All 109 regression suites, 44 native checks, targeted sanitizer suites and installed/schema checks pass ([evidence](verification/R062b-native-styles.md)). R062 delivery awaits dependency checks; the M6 gate is accepted. **Track:** Desktop. **Scope:** P02. **UX:** §5, §7.

**Requires:** [R057](#r057), [R011](#r011); milestone gate rule above.

**Build:** Add shaded/textured/monochrome/wireframe/X-ray display, profiles, background/ground controls and model-style persistence. Keep application theme distinct from document style.

**Verify:** Style switching preserves geometry and picking; dark/light UI and high-contrast selection remain legible; benchmark display settings are recorded.

<a id="r063"></a>

#### R063 — Implement named scenes and saved view state

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). R063.a ([PR #136](https://github.com/zygote55/sketchyup/pull/136)) prepares immutable selective scene records, stable ordering, atomic Undo/Redo, missing-reference diagnostics and schema-18 persistence ([contract](decisions/0070-saved-scene-records.md)). All 111 regression suites and seven sanitizer suites pass; installed migration checks cover all 15 property combinations, retained missing references and exact uint64 IDs ([evidence](verification/R063a-saved-scenes.md)). R063.b ([PR #137](https://github.com/zygote55/sketchyup/pull/137)) adds six shared commands, three bounded queries, scene tabs and the Scenes panel, selective recall, native camera transitions and reduced motion ([contract](decisions/0071-scene-workflows.md)). All 112 regression suites, targeted sanitizers and installed/schema checks pass ([evidence](verification/R063b-scene-workflows.md)); delivery awaits dependency checks; the M6 gate is accepted. **Track:** Core. **Scope:** P03. **UX:** §3.1, §5.

**Requires:** [R062](#r062), [R034](#r034); milestone gate rule above.

**Build:** Persist selective camera, visibility, style and section-state snapshots with scene tabs, ordering and update semantics. Define which properties a scene controls.

**Verify:** Scene changes recall only opted-in state; deleted references are reported; keyboard selection, save/undo and component/tag changes do not corrupt scenes.

<a id="r064"></a>

#### R064 — Implement section planes and section visualization

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). R064.a ([PR #138](https://github.com/zygote55/sketchyup/pull/138)) adds oriented half-space clipping, closed-contour fill with holes/islands, cut edges, exact multi-plane seams and source-triangle provenance ([contract](decisions/0072-section-geometry.md)). All 113 regression suites and the geometry sanitizer suite pass ([evidence](verification/R064a-section-geometry.md)). R064.b ([PR #139](https://github.com/zygote55/sketchyup/pull/139)) adds immutable context-scoped plane records, active-context state, atomic history, strict schema-19 persistence and retained missing contexts ([contract](decisions/0073-section-records.md)). All 115 regression suites, nine sanitizer suites, four native checks and five installed migration cases pass ([evidence](verification/R064b-section-records.md)). R064.c ([PR #140](https://github.com/zygote55/sketchyup/pull/140)) adds four shared section commands, three bounded inspection queries, strict local/world authoring and a packaged example ([contract](decisions/0074-section-commands.md)). All 116 regression suites, focused sanitizers, four native checks and installed/schema checks pass ([evidence](verification/R064c-section-workflows.md)). R064.d ([PR #141](https://github.com/zygote55/sketchyup/pull/141)) adds saved named-section activation, one-step undoable recall, missing/relocated section diagnostics and strict schema-20 persistence ([contract](decisions/0075-section-scenes.md)). All 116 regression suites, five sanitizer suites, four native sanitizer display variants and installed/schema checks pass ([evidence](verification/R064d-section-scenes.md)). R064.e ([PR #142](https://github.com/zygote55/sketchyup/pull/142)) adds native authoring, derived section drawing, cap-aware picking/inference and retained-geometry selection ([contract](decisions/0076-native-sections.md)). All 116 suites, 36 native display checks including eight sanitizer variants, and installed/package checks pass ([evidence](verification/R064e-native-sections.md)). R064.f ([PR #143](https://github.com/zygote55/sketchyup/pull/143)) adds scoped GLB/Blender surfaces and caps with separate provenance, retained side UVs/normals and explicit line-transfer losses ([contract](decisions/0077-section-export.md)). All 117 suites, focused sanitizers, eight native variants, actual Cycles/glTF and installed/package checks pass ([evidence](verification/R064f-section-export.md)). Implementation and local acceptance are complete; delivery awaits remote CI and dependency merges; the M6 gate is accepted. **Track:** Geometry. **Scope:** P04. **UX:** §5, §11.

**Requires:** [R063](#r063), [R054](#r054); milestone gate rule above.

**Build:** Add oriented/context-scoped planes, clipping, fill/edge generation and active plane state. Define picking and export behavior for clipped geometry.

**Verify:** Nested/mirrored and multi-plane fixtures yield correct clipped views and section edges; native geometry remains intact and section state persists.

<a id="r065"></a>

#### R065 — Implement associative dimensions and labels

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). R065.a ([PR #144](https://github.com/zygote55/sketchyup/pull/144)) adds stable geometric anchors, topology-lineage remapping and explicit missing/ambiguous states ([contract](decisions/0078-annotation-anchors.md)). All 118 suites, the anchor sanitizer suite and installed/package checks pass ([evidence](verification/R065a-annotation-anchors.md)). R065.b ([PR #145](https://github.com/zygote55/sketchyup/pull/145)) adds immutable annotation records, atomic topology remapping, recovery and schema-21 persistence ([contract](decisions/0079-annotation-records.md)). All 120 suites, five sanitizer suites and native/installed/package checks pass ([evidence](verification/R065b-annotation-records.md)). R065.c ([PR #146](https://github.com/zygote55/sketchyup/pull/146)) adds shared annotation commands, explicit rebinding, bounded inspection, seven regenerated catalogs and a split-reference example ([contract](decisions/0080-annotation-workflows.md)). The 121-suite regression coverage, five sanitizer suites and native/installed/schema/package checks pass ([evidence](verification/R065c-annotation-workflows.md)). R065.d ([PR #147](https://github.com/zygote55/sketchyup/pull/147)) adds the native editor, live dimensions, leaders, labels and visible broken-reference markers ([contract](decisions/0081-native-annotations.md)). All 121 suites, 16 native normal/sanitized cases and installed/package checks pass ([evidence](verification/R065d-native-annotations.md)). Implementation and local acceptance are complete; delivery awaits remote CI and ordered dependency merges. **Track:** Geometry. **Scope:** P05. **UX:** —.

**Requires:** [R064](#r064), [R035](#r035); milestone gate rule above.

**Build:** Store geometric references for dimensions, leaders and labels; update measurements through topology maps and mark broken/ambiguous references visibly.

**Verify:** Moving/splitting/deleting referenced geometry updates or invalidates annotations correctly; units, scale and save/undo are covered by fixtures.

<a id="r066"></a>

#### R066 — Implement editable 3D text and font handling

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). R066.a ([PR #148](https://github.com/zygote55/sketchyup/pull/148)) adds bounded local-font shaping, native planar/extruded glyph geometry and explicit font provenance ([contract](decisions/0082-shaped-text-geometry.md)). All 122 suites, the font geometry sanitizer suite and installed/package checks pass ([evidence](verification/R066a-shaped-text-geometry.md)). R066.b ([PR #149](https://github.com/zygote55/sketchyup/pull/149)) adds the bounded offscreen helper ([contract](decisions/0083-headless-text-worker.md)). All 123 suites, worker sanitizer coverage and installed/relocation/package checks pass ([evidence](verification/R066b-headless-text-worker.md)). R066.c ([PR #150](https://github.com/zygote55/sketchyup/pull/150)) adds schema-22 typed editable sources with cached geometry, history and recovery ([contract](decisions/0084-editable-text-persistence.md)). All 124 suites, nine sanitizer suites and native/installed/package checks pass ([evidence](verification/R066c-editable-text-persistence.md)). R066.d ([PR #151](https://github.com/zygote55/sketchyup/pull/151)) adds shared create/update/bake commands, bounded inspection and a native text-sign example ([contract](decisions/0085-editable-text-workflows.md)). All 125 suites, five sanitizer suites and schema/native/installed/package/Blender checks pass ([evidence](verification/R066d-editable-text-workflows.md)). R066.e ([PR #152](https://github.com/zygote55/sketchyup/pull/152)) adds the native editor, responsive private generation, cancellation and explicit font portability controls ([contract](decisions/0086-native-editable-text.md)). All 125 suites, eight native normal/sanitized cases and installed/package checks pass ([evidence](verification/R066e-native-editable-text.md)). Implementation and local acceptance are complete; delivery awaits remote CI and ordered dependency merges. **Track:** Geometry. **Scope:** P05. **UX:** —.

**Requires:** [R065](#r065), [R016](#r016); milestone gate rule above.

**Build:** Create text geometry from local fonts with editable source strings/settings and extrusion. Define missing-font substitution and portability reporting.

**Verify:** Glyphs with holes, Unicode and multiline fixtures form valid geometry; editing/reopening preserves source text or reports a missing font explicitly.

<a id="r067"></a>

#### R067 — Implement explicit location, sun and shadow controls

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). Implementation and local acceptance complete; remote CI and ordered dependency merges pending. R067.a ([PR #153](https://github.com/zygote55/sketchyup/pull/153)) provides the deterministic offline solar algorithm and 239 NOAA reference fixtures. R067.b ([PR #154](https://github.com/zygote55/sketchyup/pull/154)) persists studies in schema 23, scenes, history/recovery and render snapshots. R067.c ([PR #155](https://github.com/zygote55/sketchyup/pull/155)) adds shared authoring, bounded inspection and the installed example. R067.d ([PR #156](https://github.com/zygote55/sketchyup/pull/156)) adds native sun controls, scene capture and camera-focused viewport shadows ([contract](decisions/0090-native-sun-and-shadows.md), [acceptance evidence](verification/R067d-native-sun-and-shadows.md)): all 128 suites, 24 native/sanitizer cases, four integration cases and installed/package checks pass. **Track:** Rendering. **Scope:** P06, P02. **UX:** §5, §11.

**Requires:** [R062](#r062), [R008](#r008); milestone gate rule above.

**Build:** Add offline latitude/longitude/date/time/time-zone inputs and deterministic sun direction. Persist settings independently of any online map service.

**Verify:** Reference time/location fixtures and daylight-boundary cases agree with the selected algorithm; scenes and render snapshots carry the settings.

<a id="r068"></a>

#### R068 — Import reference images and export raster views

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). Implementation and local acceptance complete; remote CI and ordered merges pending. R068.a–b ([PR #157](https://github.com/zygote55/sketchyup/pull/157)) provides calibrated image dimensions, typed image entities, managed-asset persistence, schema-24 migration, atomic history/recovery and explicit surface-export losses ([contracts](decisions/0092-reference-image-records.md), [130-suite acceptance evidence](verification/R068ab-reference-records.md)). R068.c ([PR #158](https://github.com/zygote55/sketchyup/pull/158)) adds shared authoring, bounded inspection, strict catalogs and a relocatable calibration example ([131-suite acceptance evidence](verification/R068c-reference-workflows.md)). R068.d–e ([PR #159](https://github.com/zygote55/sketchyup/pull/159)) adds native image import/display/editing, component workflows, anchored calibration and exact-resolution PNG export ([131-suite, 16-case native/sanitizer and installed acceptance](verification/R068de-native-images-raster.md)). **Track:** Interchange. **Scope:** P07. **UX:** —.

**Requires:** [R061](#r061), [R062](#r062); milestone gate rule above.

**Build:** Add placed/scaled reference images with asset handling and exact-resolution raster view export. Distinguish image planes from modeled faces.

**Verify:** Calibration to a known length, opacity, clipping and relocated assets work; exported dimensions/pixel sizes match requested settings.

<a id="r069"></a>

#### R069 — Complete Blender material, camera and lighting conversion

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). Implementation and local acceptance complete. R069.a–b carries immutable sun studies and bounded HDR environments into Blender, verifies applied lighting/transfer reports and exposes native HDR setup ([133-suite, native/sanitizer, actual-pixel and installed acceptance](verification/R069ab-blender-lighting.md)). R069.c adds explicit Eevee previews and renderer fingerprints, cross-engine pixel comparisons and native/installed acceptance ([evidence](verification/R069c-eevee-preview.md)). Remote CI and ordered merges remain. **Track:** Rendering. **Scope:** P08. **UX:** —.

**Requires:** [R061](#r061), [R064](#r064), [R067](#r067), [R049](#r049); milestone gate rule above.

**Build:** Map supported textures/PBR properties, orthographic/perspective cameras, sun/HDRI and section policy. Add Eevee preview presets, explicit GPU selection and version capability reporting.

**Verify:** Reference scenes compare normals, transparency, camera framing, instancing and color management with tolerant image checks; unsupported mappings appear in a transfer report.

<a id="r070"></a>

#### R070 — Implement full render job management

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). Durable jobs, bounded concurrent scheduling, recovery, retries and native Jobs controls pass [storage/queue acceptance](verification/R070ab-durable-render-queue.md) and [135-suite, native, sanitizer and installed acceptance](verification/R070c-native-render-jobs.md). **Track:** Rendering. **Scope:** P08. **UX:** §9.

**Requires:** [R069](#r069), [R050](#r050); milestone gate rule above.

**Build:** Add bounded queues, per-job logs/manifests, retries, cleanup and retained results. Show queued/running/canceling/failed/completed states and staleness against current revision.

**Verify:** Concurrent jobs and app/worker termination preserve documents and reconcile outputs; disk/resource failures never report successful renders; CPU fallback and cancel are exercised.

<a id="r071"></a>

#### R071 — Add Blender scene handoff

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). Packed one-way scene handoff and native launch pass [137-suite, sanitizer, installed and Blender 5.2.1/5.2.2 reopening acceptance](verification/R071ab-blender-handoff.md). **Track:** Rendering. **Scope:** P09. **UX:** §9.

**Requires:** [R069](#r069), [R070](#r070); milestone gate rule above.

**Build:** Save a transferable .blend scene and launch Blender with explicit assets/settings. Explain one-way handoff and the separate lossy import path.

**Verify:** Scene opens with camera and packaged assets on the supported Blender range; external edits never silently overwrite the native document.

<a id="r072"></a>

#### R072 — Complete walk navigation and scene animation

**Status:** Delivered in the [accepted M7 checkpoint](verification/M7-accepted.md). Walk navigation, immutable capture and native frame export pass [143-suite, native, sanitizer, installed and integrated presentation acceptance](verification/R072d-animation-presentation.md). M7 acceptance is not yet claimed. **Track:** Desktop. **Scope:** G09, P03. **UX:** —.

**Requires:** [R063](#r063), [R070](#r070); milestone gate rule above.

**Build:** Add look-around/walk controls, scene transition timing and basic camera-animation export through immutable frame jobs. Respect reduced-motion settings in the UI.

**Verify:** Frame cameras and visibility match saved scenes; canceled animation preserves finished frames and document state; keyboard navigation and reduced motion work.

### M8 — Exchange and extensibility

<a id="r073"></a>

#### R073 — Stabilize the native format and migration tooling

**Status:** Delivered in the [accepted M8 gate](verification/M8.md). Public v24/container-v2 contract, strict inspection and safe migration pass [144-suite, native, sanitizer, installed and source-package acceptance](verification/R073-public-native-format.md). Merged in [#168](https://github.com/zygote55/sketchyup/pull/168), each with passing CI and no failed check at its merged head. **Track:** Interchange. **Scope:** X06, D02. **UX:** —.

**Requires:** [R037](#r037), [R065](#r065), [R063](#r063); milestone gate rule above.

**Build:** Freeze the first public document schema, migrate all earlier fixtures on a copy, document assets/chunks and expose inspect/validate/migrate CLI commands.

**Verify:** Every supported old fixture upgrades and round trips; future/corrupt versions fail safely; original files remain unchanged and unknown required records are not silently dropped.

<a id="r074"></a>

#### R074 — Complete GLB/glTF import and exchange guarantees

**Status:** Delivered across R074.a–c in the [accepted M8 gate](verification/M8.md). Bounded package capture, native conversion and source-safe File-menu/CLI workflow pass [147-suite, sanitizer, Blender, eight-platform, installed and source-package acceptance](verification/R074c-native-gltf-workflow.md). Merged in [#169](https://github.com/zygote55/sketchyup/pull/169), [#170](https://github.com/zygote55/sketchyup/pull/170), [#171](https://github.com/zygote55/sketchyup/pull/171), each with passing CI and no failed check at its merged head. **Track:** Interchange. **Scope:** X02. **UX:** §6.4.

**Requires:** [R048](#r048), [R061](#r061), [R073](#r073); milestone gate rule above.

**Build:** Import the supported mesh/hierarchy/camera/material subset and finalize export fidelity, sidecar handling, limits and per-feature loss reports.

**Verify:** Cross-application fixtures verify units, normals, mirrored instances and texture paths; animation/non-mesh limitations are enumerated rather than claimed lossless.

<a id="r075"></a>

#### R075 — Implement OBJ and MTL interchange

**Status:** Delivered in the [accepted M8 gate](verification/M8.md). R075.a–d pass [153-suite, independent Blender, sanitizer, eight-platform native, CLI, installed and source-package acceptance](verification/R075d-native-obj-workflow.md). Merged in [#172](https://github.com/zygote55/sketchyup/pull/172), [#173](https://github.com/zygote55/sketchyup/pull/173), [#174](https://github.com/zygote55/sketchyup/pull/174), [#175](https://github.com/zygote55/sketchyup/pull/175), each with passing CI and no failed check at its merged head. [Immutable catalog caching](verification/CI-PR172-schema-cache.md) retains the merged PR172 correction, with twelve passing normal/sanitizer checks at unchanged deadlines. **Track:** Interchange. **Scope:** X03. **UX:** —.

**Requires:** [R073](#r073), [R061](#r061); milestone gate rule above.

**Build:** Add bounded OBJ parsing/export, documented MTL/material subset, explicit units/axis options and asset packaging. Preserve editable groups where representable.

**Verify:** Concave faces, missing MTL/textures and oversized input produce correct geometry or explicit reports; source data never executes code.

<a id="r076"></a>

#### R076 — Implement binary and text STL interchange

**Status:** Delivered in the [accepted M8 gate](verification/M8.md). R076.a–d parsing, conversion, export and native/CLI workflows are locally complete with [158-suite, independent Blender, sanitizer, eight-platform, installed and source-package checks](verification/R076d-native-stl-workflow.md). Merged in [#176](https://github.com/zygote55/sketchyup/pull/176), [#177](https://github.com/zygote55/sketchyup/pull/177), [#178](https://github.com/zygote55/sketchyup/pull/178), [#179](https://github.com/zygote55/sketchyup/pull/179), each with passing CI and no failed check at its merged head. **Track:** Interchange. **Scope:** X03. **UX:** —.

**Requires:** [R073](#r073), [R058](#r058); milestone gate rule above.

**Build:** Add both STL forms with explicit import/export units and configurable weld/repair choices. Report that hierarchy/materials are not carried.

**Verify:** Known-dimension fixtures, invalid counts/normals and open meshes pass bounded handling; repairs require explicit scope and are undoable.

<a id="r077"></a>

#### R077 — Implement the documented 2D DXF subset

**Status:** Delivered in the [accepted M8 gate](verification/M8.md). R077.a–d implementation and [local DXF workflow verification](verification/R077d-native-dxf-workflow.md) are complete, including independent ezdxf, sanitizer, eight platform cases, final native integration, installed workflows and source packaging. Merged in [#180](https://github.com/zygote55/sketchyup/pull/180), [#181](https://github.com/zygote55/sketchyup/pull/181), [#182](https://github.com/zygote55/sketchyup/pull/182), [#183](https://github.com/zygote55/sketchyup/pull/183), each with passing CI and no failed check at its merged head. **Track:** Interchange. **Scope:** X04. **UX:** —.

**Requires:** [R024](#r024), [R073](#r073); milestone gate rule above.

**Build:** Import/export lines, supported polylines, arcs, layers and units with explicit supported entity/version lists. Keep unsupported CAD entities visible in reports.

**Verify:** Reference drawings preserve extents, arc angles and layer assignments; unsupported records are counted and never advertised as complete DWG compatibility.

<a id="r078"></a>

#### R078 — Export scaled orthographic PDF and SVG views

**Status:** Delivered in the [accepted M8 gate](verification/M8.md). R078.a–e [native measured PDF/SVG export](verification/R078e-native-measured-export.md) are locally implemented and verified, including independent physical-scale rendering, vector/raster modes, headless/native workflows, source/view preservation and eight normal/sanitized platform combinations. Merged in [#184](https://github.com/zygote55/sketchyup/pull/184), [#185](https://github.com/zygote55/sketchyup/pull/185), [#186](https://github.com/zygote55/sketchyup/pull/186), [#187](https://github.com/zygote55/sketchyup/pull/187), [#188](https://github.com/zygote55/sketchyup/pull/188), each with passing CI and no failed check at its merged head. **Track:** Interchange. **Scope:** P07. **UX:** —.

**Requires:** [R064](#r064), [R065](#r065), [R068](#r068); milestone gate rule above.

**Build:** Add vector/hidden-line view generation, raster fallback policy, page size and print scale. Reuse section/dimension data and image asset handling.

**Verify:** Known-length orthographic views measure correctly in exported units; occlusion, sections and annotations match expected output; any rasterized content is identified.

<a id="r079"></a>

#### R079 — Ship templates and the local component library

**Status:** Delivered in the [accepted M8 gate](verification/M8.md). R079.a–e [native template and library workflows](verification/R079e-native-library.md) are locally implemented and verified, including keyboard search/insertion, resource closure, atomic edits, default scenes, source preservation and eight normal/sanitized platform combinations. Merged in [#189](https://github.com/zygote55/sketchyup/pull/189), [#190](https://github.com/zygote55/sketchyup/pull/190), [#191](https://github.com/zygote55/sketchyup/pull/191), [#192](https://github.com/zygote55/sketchyup/pull/192), [#193](https://github.com/zygote55/sketchyup/pull/193), each with passing CI and no failed check at its merged head. **Track:** Desktop. **Scope:** D05, O05. **UX:** §5, §6.3.

**Requires:** [R033](#r033), [R036](#r036), [R073](#r073); milestone gate rule above.

**Build:** Add template defaults and component bundles with thumbnails, dependency assets, search and insertion. Define duplicate resource and missing-asset behavior.

**Verify:** New documents and placed components do not mutate source templates; relocated libraries work; bad bundles report bounded errors and keyboard selection is complete.

<a id="r080"></a>

#### R080 — Publish extension capabilities and lifecycle

**Status:** Delivered in the [accepted M8 gate](verification/M8.md). R080.a–d [native extension management](verification/R080d-native-extensions.md) is locally implemented and verified, including lifecycle, worker failure/cancellation, document/package guards, public atomic edits, discovery and eight normal/sanitized platform combinations. Merged in [#194](https://github.com/zygote55/sketchyup/pull/194), [#195](https://github.com/zygote55/sketchyup/pull/195), [#196](https://github.com/zygote55/sketchyup/pull/196), [#197](https://github.com/zygote55/sketchyup/pull/197), each with passing CI and no failed check at its merged head. **Track:** Automation. **Scope:** X05, A01, A06. **UX:** §11.

**Requires:** [R043](#r043), [R073](#r073); milestone gate rule above.

**Build:** Version the public command/query API, extension manifest/capabilities and compatibility policy. Add install/enable/disable/error lifecycle for the selected isolation model and a sample extension.

**Verify:** The sample uses only public commands with atomic edits; incompatible/crashed extensions cannot bypass core validation or corrupt documents; document the trust/isolation limits.

<a id="r081"></a>

#### R081 — Ship generated tool reference and executable AI recipes

**Status:** Delivered in the [accepted M8 gate](verification/M8.md). Generated reference, executable agent guide, all ten recipes, optional discovery and the combined exchange study pass [local normal/sanitizer and installed checks](verification/R081-local-agent-distribution.md). [Final integrated verification](verification/R081f-integrated-regression.md) passes all 175 tests and eight native workflows. Merged in [#198](https://github.com/zygote55/sketchyup/pull/198), [#199](https://github.com/zygote55/sketchyup/pull/199), [#200](https://github.com/zygote55/sketchyup/pull/200), [#201](https://github.com/zygote55/sketchyup/pull/201), [#202](https://github.com/zygote55/sketchyup/pull/202), each with passing CI and no failed check at its merged head. **Track:** Automation. **Scope:** A07, A08, A06. **UX:** —.

**Requires:** [R060](#r060), [R080](#r080); milestone gate rule above.

**Build:** Generate schemas/reference docs from the registry, package the agent guide and examples, and run all recipes against the supported engine/API version. Add discovery of optional capabilities.

**Verify:** Room/window/roof/stairs/furniture/site/material examples execute and assert geometry; schema drift fails CI; unavailable operations produce documented alternatives.

### M9 — Release hardening and 1.0

<a id="r082"></a>

#### R082 — Meet viewport, inference and memory budgets

**Status:** Delivered in the [accepted M9 gate](verification/M9.md). An overlapping [real-model benchmark spike](verification/R082a-real-model-baseline.md) records exact-framebuffer integrated-GPU and software results, history and partial cache memory. [Unchanged leaf projection reuse](verification/R082b-component-construction.md) reduces construction work with identical canonical output; limits and budgets are unchanged. The [100 MB native-file fixture](verification/R082c-native-persistence.md) also preserves canonical bytes across six core open/save measurements; cache and load caveats are explicit. The [native file-worker follow-up](verification/R082d-responsive-native-files.md) keeps event processing active and newer edits unsaved across 18 native checks, including the 100 MB fixture. [Unique-geometry, 32-level hierarchy and distant-coordinate fixtures](verification/R082e-performance-scenarios.md) also pass 13 bounded AMD runs while retaining the original repeated control. [Two maximum-size textures](verification/R082f-large-textures.md) pass five further AMD control/texture runs without fallback. [Production inference measurements](verification/R082g-inference.md) exposed and fixed camera-rounding self-occlusion; six focused suites and 20 native AMD runs pass. [Complete viewport timing and portable texture fixtures](verification/R082i-complete-frame.md) qualify 20 scene runs plus one control on each GPU and exposed Intel frame/edit target misses. [Viewport state reuse](verification/R082j-viewport-reuse.md) brings all 40 follow-up hardware runs within the initial frame/edit targets and passes 42 native checks, including 20 sanitizer cases. [Native 100 MB open/save timing](verification/R082m-native-file-timing.md) passes six warm/verified-OS-cache-cold cases below five seconds, with a 282 ms opening heartbeat gap retained as a finding; four normal and twelve CI-client sanitizer regressions pass. [First completed edit-frame timing](verification/R082o-edit-frame-timing.md) separates the first GPU-complete viewport from subsequent readback while retaining the old metric; ten software and twenty hardware cases pass with unchanged fixtures and limits. [Incremental component placement](verification/R082u-incremental-component-placement.md) passes 50 normal/sanitizer regressions and preserves canonical constructor controls without raising production limits. [Incremental placement validation](verification/R082ff-incremental-placement.md) keeps running totals and checks only changed records under a full-validation oracle, cutting benchmark-only raised-limit 10,000-placement construction from 770.8 s to 7.9 s with identical documents; production limits are unchanged. [Instanced inference indexing](verification/R082ee-instanced-inference.md) indexes each definition member once in local space, storing 360 instead of 360,000 primitives for 1,000 repeated placements, with results identical to a brute-force expanded search. Fixture coverage is now complete in software: the 10,000-placement, million-triangle fixture is accepted by the public path (R082.gg below). The [AMD hardware session](verification/R082ii-amd-hardware-session.md) on the RX 6800 XT (2026-10-11) passes the five 100k families, history and 100 MB file campaigns without a MISS and accepts the R082.w v2 memory budget for the 10,000-placement repeated, deep, textures and far cases (peak RSS 616–759 MB, complete-frame p95 17.3–21.7 ms against 33.3 ms); far at 10,000 placements now has a recorded run. Edit feedback at 10,000 placements misses the 100 ms target for deep (209 ms) and textures (109 ms) (D-024, Major, open: an optimization or a documented budget decision). The owner waived the Intel campaigns and the sharing-off hardware control ([ADR 0161](decisions/0161-m9-hardware-evidence-waiver.md)); they are untested, not passed. D-024 and release acceptance were then open. [Edit-feedback work](verification/R082jj-edit-feedback.md) then fixed D-024 by making a placement edit do work proportional to what changed, bringing AMD 10,000-placement edit feedback to 37.6–40.6 ms p95 for deep and textures (from 209 and 109 ms) with identical fixture and framebuffer hashes. A discrete AMD GPU is now available on CachyOS; [bounded exploratory measurements](verification/R085f-discrete-gpu.md) supplement the earlier Intel/software evidence. [Current-source AMD measurements](verification/R085g-current-discrete-gpu.md) also pass the supported fixture; the 2026-10-11 discrete-GPU campaigns are recorded in R082.ii. [Shared placement meshes](verification/R082dd-instanced-viewport.md) cut 1,000-placement viewport body-cache vectors from 101,456,000 B to 89,266 B and GPU vertex payload from 34,656,000 B to 34,656 B with identical picking and fixture hashes; 3–4 edge pixels per 1080p software frame differ, and accepting that is an open decision. The [far-family probe failure above 1,000 placements](verification/R082hh-far-inference.md) was a fixture defect: history edits detached the edited placement from its group, so it moved from the 900 km offset to the origin; edits now stay in place, new guards cover it, and far passes at 1,200 and 2,000. **Track:** Quality. **Scope:** D06, N01. **UX:** —.


The [retained tooltip progress follow-up](verification/R082bb-public-tooltip-progress.md) passes six exact-source AMD100MB cases: all18 heartbeat gaps are below50ms (worst33.005558ms), with three normal/three sanitizer I/O and four normal/four sanitizer native controls. Original bytes, fences, history, recovery, timing and resource rules remain unchanged; platform focus is reported separately. Full hardware campaigns and final integration remain open.

[Instanced component storage](verification/R082cc-instanced-storage.md) (schema 26) stops writing projected placement members, shrinking the 1,000-placement benchmark model from 6,975,154 to 538,261 JSON bytes with exact v24 and v25 migration; in-memory expansion, viewport, inference and limits follow in R082.dd–gg.

[Public placement limits](verification/R082gg-placement-limits.md) split unique geometry (unchanged values) from 20,000 placements and materialized totals (40,000 bodies, 600,000 vertices), so the 10,000-placement, million-triangle fixture is public; [R082.w v2](verification/R082w-memory-budget-v2.md) adds a 1.25 GiB supported 1M class from software measurements, pending Intel/AMD reruns, and limit rejections now name the limit, values and entity.

**Requires:** [R081](#r081), [R072](#r072); milestone gate rule above.

**Build:** Profile and optimize incremental meshes, spatial indexing, instancing, selection and history against fixed benchmark fixtures. Preserve public behavior and record cache/history memory separately.

**Verify:** Reference integrated/discrete hardware reports meet frozen frame/picking/edit budgets; long edit/undo sessions do not grow without bound. Any budget revision has explicit rationale.

<a id="r083"></a>

#### R083 — Harden files, recovery and transaction failure paths

**Status:** Delivered in the [accepted M9 gate](verification/M9.md). Overlapping hardening fixtures and the [combined local failure matrix](verification/R083d-local-failure-matrix.md) pass normal and sanitizer runs, including parser corruption, publication faults and replayable transaction/geometry sequences. The bounded [coverage-guided parser fuzzing campaign](verification/R083e-parser-fuzzing.md) records measured coverage for all ten parser formats and one sanitizer finding in Qt JSON parsing under libFuzzer, D-022, which is resolved ([PR #362](https://github.com/zygote55/sketchyup/pull/362), [R083.i](verification/R083i-fuzz-asan.md)). [D-002](verification/R083f-file-worker-hang.md), the sanitized file-worker CI hang, was in the test harness, not the product: a save failed on a nearly full CI disk and the test never dismissed the "Save failed" dialog. The file-operation native test now fails fast with the dialog text on any unexpected modal ([R083.g](verification/R083g-unexpected-modal-guard.md)). The [release-candidate walkthrough](verification/R089d-release-candidate.md) re-ran the failure-path suites, and [R083.h](verification/R083h-rc-fuzzing-and-sanitized-matrix.md) re-ran the coverage-guided fuzzing campaign and the full sanitized 13-suite failure matrix at the RC with no new finding. **Track:** Quality. **Scope:** D02, D03, D04, D06, X06. **UX:** —.

**Requires:** [R073](#r073), [R038](#r038), [R041](#r041), [R074](#r074), [R075](#r075), [R076](#r076), [R077](#r077); milestone gate rule above.

**Build:** Fuzz parsers and edit sequences; exercise disk exhaustion, malformed archives, path traversal, resource limits, journal corruption and interrupted commit/save combinations.

**Verify:** Minimized failures become regressions; no known data-loss bug remains; unknown commit outcomes reconcile safely and original files survive migration failures.

<a id="r084"></a>

#### R084 — Complete keyboard access and preference migration

**Status:** Delivered in the [accepted M9 gate](verification/M9.md). An overlapping [native accessibility inventory](verification/R084a-local-accessibility-inventory.md) records all model-panel tabs, action shortcuts and F6 routing at Wayland 1×/2×. [Named region follow-up](verification/R084b-accessible-regions.md) resolves all eight inventory naming findings at both scales; [legacy preference checks](verification/R084c-preference-compatibility.md) fix theme persistence and pass eight normal/sanitized platform combinations. [Keyboard-only measured construction](verification/R084d-keyboard-modeling.md) fixes selected-face numeric push/pull and palette focus, passing eight platform/sanitizer checks. [Versioned shortcut policy](verification/R084e-shortcut-bindings.md) and the [native editor](verification/R084f-native-shortcut-editor.md) preserve bindings and pass eight platform/sanitizer cases. [Selected-text contrast](verification/R084g-selected-text-contrast.md) and [independent text scaling](verification/R084h-interface-text-size.md) pass normal/sanitized native matrices with layout regressions checked. [Painted context-link contrast](verification/R084i-context-link-contrast.md) also resolves the default-blue dark-theme defect. [Panel shortcut reservations](verification/R084j-panel-shortcut-conflicts.md) prevent global overrides from shadowing local controls. [Keyboard-only Outliner editing](verification/R084k-keyboard-outliner.md) covers nested structure, state changes and undo/redo across eight native cases. [Linux accessibility bridge checks](verification/R084l-linux-accessibility-bridge.md) verify real AT-SPI selection, actions and measured Entity info on both display backends, and fix the dynamic selection description. [All-keyboard shortcut setup](verification/R084m-filtered-shortcut-keyboard.md) fixes hidden-command selection after filtering and passes eight normal/sanitized cases. [Subscription preference labels](verification/R084n-assistant-preference-labels.md) resolve the unnamed account/model selectors with a retained failing parent and eight passing native/sanitizer cases. [Native dialog control names](verification/R084o-native-dialog-controls.md) resolve the command palette, shortcut editor and numeric-preference findings with a retained failing parent and eight passing native/sanitizer cases. [Per-document display precision](verification/R084r-display-precision.md) adds a saved, undoable Full/fixed-decimal preference with keyboard-only dialog coverage, and adds decimal-imperial entry assertions for D01. [Visible keyboard focus](verification/R084q-visible-focus.md) gives every focusable control class a 1 px accent focus border without layout shift, with 4.65:1 outside and 3.93:1 inside contrast measured from painted pixels, and passes four native X11/Wayland 1×/2× cases in both themes at 100% and 200% text. [Keyboard-only Model panel tabs](verification/R084s-keyboard-panel-tabs.md) reach all twelve tabs, with focus in each page and back to the viewport, and add View-menu/palette commands for the four tabs that had none. The owner waived the interactive Orca screen-reader session ([ADR 0161](decisions/0161-m9-hardware-evidence-waiver.md)); it is untested, not passed. The [viewport projection label](verification/R084t-viewport-label-overlap.md) no longer overlaps the context breadcrumb in small windows, with a width/text-size/theme/nesting fixture on X11 and Wayland at 1× and 2×. The [all-dialog keyboard audit](verification/R084u-all-dialog-keyboard.md) opens all 102 dialogs from the viewport by keyboard and checks names, Tab/Shift+Tab reach and order, Escape, the default button and returned focus on X11 and Wayland at 1× and 2×, after fixing the 40 that failed on `main`, and now runs in `native.yml`. [Keyboard reachability](verification/R084v-keyboard-reachability.md) makes the tool rail one Tab stop with arrow-key movement, removes tab-bar scroll buttons from the Tab order, exercises the Model/Render and Assistant side tabs by keyboard and fixes D-026, on X11 and Wayland at 1× and 2×. **Track:** Desktop. **Scope:** N03, N05, D01. **UX:** §3–§4, §10.

**Requires:** [R046](#r046), [R079](#r079), [R080](#r080); milestone gate rule above.

**Build:** Audit focus/labels/contrast/text scale, keyboard modeling, Outliner access and shortcut editing. Add conflict resolution, navigation preferences, reduced motion and migration of saved settings.

**Verify:** Complete representative tasks without a mouse; verify contrast and screen-reader alternatives; old preferences migrate without losing user bindings.

<a id="r085"></a>

#### R085 — Validate native Wayland and supported hardware

**Status:** Delivered in the [accepted M9 gate](verification/M9.md). The [initial platform evidence](verification/R085a-current-platform-validation.md) retains three failed Wayland 1.75 cases. [Eight-bit compositor surfaces](verification/R085b-native-surface-color.md) avoid the observed RGB565 selection: 20/20 fractional cases, 12/12 sanitizer cases, the actual application smoke and all 181 integration checks pass. A separate diagnostic-readiness fixture passes eight native cases. [Actual mixed-scale Wayland transitions](verification/R085h-physical-outputs.md) pass twice on both Intel-driven displays; two X11 placement attempts fail and remain unqualified. [Explicit test-window placement](verification/R085i-assisted-output-transitions.md) now qualifies one X11 transition matrix on both outputs and another native Wayland matrix; failed helper attempts and an intermittent pre-placement cache assertion remain recorded. [Physical-key layout checks](verification/R085p-keyboard-layouts.md) pass US, German and French AZERTY shortcuts and numeric entry on X11 and nested Weston (54/54 native cases), and fix a dropped leading locale decimal separator. The [numeric keypad decimal key](verification/R085q-keypad-decimal.md) now always types the locale's separator in Measurements and numeric fields. Wayland output hotplug is [owner-attested](verification/R085r-hotplug-owner-attested.md) (2026-10-12), with a partial automated record. The owner waived the rest of the physical checks: Xcb hotplug, suspend/resume, a physical 150% output, pointer capture, input methods, D-020 on Hyprland, automatic X11 output placement and Intel graphics ([ADR 0161](decisions/0161-m9-hardware-evidence-waiver.md)); they are untested, not passed. The physical mixed-DPI transitions were not re-run at the release candidate. **Track:** Quality. **Scope:** N01, N03, N04. **UX:** §2–§3, §10.

**Requires:** [R082](#r082), [R084](#r084); milestone gate rule above.

**Build:** Run primary Omarchy/Hyprland, Qt X11 fallback, supported GPU/driver configurations, mixed DPI, multi-monitor moves, suspend/resume and input methods. Fix platform-specific regressions.

**Verify:** Publish tested versions, recordings and known unsupported configurations; 640 px and wide layouts preserve actions/Measurements at fractional scaling.

<a id="r086"></a>

#### R086 — Gate AI release on live provider evaluations

**Status:** Delivered in the [accepted M9 gate](verification/M9.md). An overlapping [versioned corpus and scoring gate](verification/R086a-frozen-provider-corpus.md) freezes eight synthetic tasks, repeated-run thresholds and hard safety blockers before live evaluations. The [OpenAI ChatGPT-plan run](verification/R086b-remote-evaluation.md) passes all 24 reviewed checks (21 live tasks and three offline controls), with no safety blockers. The [frozen local profile](verification/R086c-local-evaluation.md) fails all seven live-task thresholds (0/3 each), while all three unavailable controls and every manual fallback pass; no safety blocker was observed. By [owner decision on 2026-10-11](decisions/0160-provider-scope-for-1-0.md), a passing local configuration is not a 1.0 requirement: the supported provider is the remote OpenAI connection through a ChatGPT plan sign-in, and local profiles stay experimental ([record](verification/R086at-provider-scope-decision.md)). [Corpus v2](verification/R086by-corpus-v2.md) adds deterministic undo and recovery postconditions, scored at 100%, and is frozen ahead of its live runs. The [corpus v2 ChatGPT-plan run](verification/R086bz-remote-evaluation-v2.md) passes all 24 reviewed checks, with undo and recovery restored on 24/24 runs and no blockers. The [release-candidate run](verification/R086ca-rc-remote-evaluation.md) passes the same 24 checks at `7b01bb7a` with no blockers. [Corpus v3](verification/R086d-corpus-v3.md) keeps the same eight tasks and thresholds and freezes the ChatGPT-plan limits of PR #338 (16 turns, 524,288 reported tokens per task, no per-reply output cap, 300 s headless deadline). Its live evaluation at the 1.2.0 release candidate is still required. **Track:** Quality. **Scope:** A04, A05, A08. **UX:** —.

**Requires:** [R081](#r081), [R046](#r046), [R083](#r083); milestone gate rule above.

**Build:** Freeze the task corpus and minimum per-class success rates, then run repeated live remote/local evaluations with model/configuration/cost/latency records and malicious metadata cases.

**Verify:** Supported configurations meet declared thresholds; wrong-target mutations, false completion and unreported partial commits are release blockers; offline/manual behavior remains usable.

<a id="r087"></a>

#### R087 — Validate Arch release packages and upgrades

**Status:** Delivered in the [accepted M9 gate](verification/M9.md). [Native fixture readiness](verification/R087h-native-readiness.md) publishes complete detached-launch proof and waits for keyboard focus, passing normal and sanitizer checks with leak detection. The [development package lifecycle](verification/R087a-package-lifecycle.md) passes install, launch, MIME, same-source package upgrade, reopen and removal in the pinned disposable Arch environment. [Installed historical migration checks](verification/R087e-installed-migrations.md) additionally pass all 25 retained fixtures with the prior development package. The [current cached package and prior-application upgrade](verification/R087f-current-package.md) pass 170 tests (11 optional consumers skipped), all 25 historical migrations and the installed lifecycle across two application implementations. The [clean current-source package](verification/R087g-clean-current-package.md) additionally passes a fresh build without reused objects, 170 tests with 11 optional consumers skipped, all 25 migrations and both installed upgrade paths. [Current and reference Arch clean machines](verification/R087u-clean-machine-packages.md) (pinned and fresh current images, and a Qt 6.8.0 snapshot from 2024-10-15) each install, launch with no network, migrate all 28 fixtures, keep preferences and shortcut bindings across the upgrade from the prior package, and remove cleanly. The 1.0.0 release-candidate package passes package acceptance and the same three clean machines ([R089.d](verification/R089d-release-candidate.md)). **Track:** Release. **Scope:** N02, D02. **UX:** —.

**Requires:** [R085](#r085), [R083](#r083), [R071](#r071); milestone gate rule above.

**Build:** Finalize PKGBUILD/release automation, checksums/notices, current/reference Arch compatibility, optional dependencies and upgrade/remove behavior. Document optional AUR distribution steps.

**Verify:** Clean machines install and open migrated documents; prior-release preferences remain intact; launch has no mandatory provider/Blender/network dependency.

<a id="r088"></a>

#### R088 — Publish user workflows, support matrix and parity report

**Status:** Delivered in the [accepted M9 gate](verification/M9.md). Overlapping [installed development guides and support boundaries](verification/R088a-development-guides.md) document implemented workflows and known gaps, with byte-exact install and source-archive checks. A [59-row Core evidence index](verification/R088b-core-evidence-index.md) maps retained passing fixtures and explicit limitations without claiming full row acceptance. A [clause-level gap analysis against main](verification/R088d-core-parity-gaps.md) records the Core acceptance clauses that still lack passing evidence. The installed guide documents [viewport accessibility limits and keyboard alternatives](verification/R088e-viewport-accessibility-limits.md). The [Core parity report at the release candidate](verification/R088f-core-parity-report.md) links all 59 Core rows to RC evidence: 54 Evidenced, 5 Evidenced (owner waiver), 0 Open. **Track:** Planning. **Scope:** A07, X05, N05. **UX:** —.

**Requires:** [R086](#r086), [R087](#r087), [R078](#r078); milestone gate rule above.

**Build:** Write user/help/troubleshooting docs and release notes from verified behavior; attach scope evidence and remaining compatibility gaps. Record actual API/format/provider/Blender versions.

**Verify:** Documented workflows run on the release candidate; no screenshot, stub or untested package is counted as delivered; every Core row links to passing evidence.

<a id="r089"></a>

#### R089 — Close the 1.0 release gate and publish artifacts

**Status:** Delivered. [SketchyUp 1.0.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.0.0): tag `v1.0.0` on the release candidate. [M9 accepted](verification/M9.md) on 2026-10-13 at the 1.0.0 release candidate `7b01bb7a`. [Gate procedure](M9_ACCEPTANCE.md). The [open-defect triage list](verification/R089a-defect-triage.md) is the release-candidate triage from its 2026-10-13 update: none of 24 open items is release-blocking. The [release-candidate walkthrough](verification/R089d-release-candidate.md) re-ran the automated checks at the RC. The [release version is 1.0.0 (package 1.0.0-1)](verification/R089b-release-version.md), set from one source with a reproducible artifact script ([ADR 0162](decisions/0162-release-versioning.md)). The [1.0.0 release notes](RELEASE_NOTES.md) and the published [support matrix](SUPPORT_MATRIX.md) are fixed before the release candidate is named. The owner approved the tag and the release on 2026-10-13. **Track:** Release. **Scope:** N02, D06, A08. **UX:** —.

**Requires:** [R088](#r088); milestone gate rule above.

**Build:** Audit all M0–M9 gates, unresolved defects, artifact manifests and rollback/upgrade notes. Create the tagged native editor release through the established release workflow.

**Verify:** All 59 Core scope rows pass as a whole, with no known critical security/data-loss defect. Publish tested artifacts and clear Extended/Investigate gaps; do not claim full ecosystem parity.

### M10 — Expanded parity and conditional work

Each Extended row ships in its own gated release ([M10 acceptance](M10_ACCEPTANCE.md)).

- **F01 release: SketchyUp 1.1.0 (package 1.1.0-1).** Delivered. [SketchyUp 1.1.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.1.0): tag `v1.1.0` on the release candidate `093484f9`, approved by the owner on 2026-10-15. R090–R092 deliver the row. R092.c prepared the release: the version from its single source, package acceptance upgrading from 1.0.1-1 with the real 1.0.1-1 prior-release check, the [1.1.0 release notes](RELEASE_NOTES.md), the [support matrix](SUPPORT_MATRIX.md) and the gate procedure. The [release record](verification/F01-1.1.0.md) ([summary](verification/F01-1.1.0.json)) was taken at the release candidate. **Track:** Release. **Scope:** F01.
- **F02 release: SketchyUp 1.2.0 (package 1.2.0-1).** Delivered. [SketchyUp 1.2.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.2.0): tag `v1.2.0` on the release candidate `d9af0396` (RC3), approved by the owner on 2026-10-17 together with the remote corpus gate (R086.f). [R093](#r093) and [R094](#r094) deliver the row. The release preparation sets the version from its single source, upgrades package acceptance from 1.1.1-1 with the real 1.1.1-1 prior-release check, regenerates the provider corpus `inputSha256` values for the `SketchyUp/1.2.0` writer (prompts unchanged; [corpus v3](verification/R086d-corpus-v3.md)). By owner decision the 1.2.0 RC is evaluated with [corpus v4](verification/R086e-corpus-v4.md), the same tasks run through the native assistant limits (15 minutes). The release preparation also writes the [1.2.0 release notes](RELEASE_NOTES.md) and the [support matrix](SUPPORT_MATRIX.md). The [release record](verification/F02-1.2.0.md) ([summary](verification/F02-1.2.0.json)) was taken at the release candidate under the [M10 gate](M10_ACCEPTANCE.md). **Track:** Release. **Scope:** F02.
- **F03 release: SketchyUp 1.3.0 (package 1.3.0-1).** Delivered. [SketchyUp 1.3.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.3.0): tag `v1.3.0` on the release candidate `d69c4402` (RC3), approved by the owner on 2026-10-22 together with the remote corpus gate (R086.g, carried from RC1). Records: the [release record](verification/F03-1.3.0.md) ([summary](verification/F03-1.3.0.json)) and the [RC walkthrough](verification/F03-rc-1.3.0.md) at RC3 `d69c4402` on `release/1.3.0`, with the provider corpus [R086.g](verification/R086g-rc130-remote-evaluation.md) (corpus v5, 24/24). The gate found D-046 (RC1, #407) and D-047 (RC2, #408), both fixed. [R095](#r095) and [R096](#r096) deliver the row. The release preparation sets the version from its single source, upgrades package acceptance from 1.2.0-1 with the real 1.2.0-1 prior-release check (the schema-29 refusal in `terrain_io`), regenerates the provider corpus `inputSha256` values for the `SketchyUp/1.3.0` writer (prompts and instructions unchanged; corpus v5's new tool lists), and writes the [1.3.0 release notes](RELEASE_NOTES.md) and the [support matrix](SUPPORT_MATRIX.md). The release candidate is frozen on `release/1.3.0`, where the full CI tier runs. The release record is taken at the release candidate under the [M10 gate](M10_ACCEPTANCE.md). **Track:** Release. **Scope:** F03.
- **1.4.0 release: SketchyUp 1.4.0 (packages 1.4.0-1).** Delivered. [SketchyUp 1.4.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.4.0): tag `v1.4.0` on the release candidate `9ed43c90` (RC1), approved by the owner on 2026-10-29 together with the remote corpus gate (R086.h). Records: the [release record](verification/G-1.4.0.md) ([summary](verification/G-1.4.0.json)), with the RC walkthrough. One named group, gated as one release ([M10 acceptance](M10_ACCEPTANCE.md)): [R097](#r097) and [R098](#r098) (F04, IFC and STEP exchange; accepted as R097.g and R098.h), [R099](#r099) (F05), [R100](#r100) (F06), [R101](#r101) (F07), [R102](#r102) (C01, import only), [R107.a](#r107) (C06, offline coordinates only) and [R109](#r109) (the helper sandbox). The release preparation sets the version from its single source, moves package acceptance from 1.2.0-1 to the published 1.3.0-1 (SHA-256 `5f5c0cf8…`), checks in the tests that 1.3.0 refuses schemas 30 to 33 and opens schema 29, regenerates the provider corpus `inputSha256` values for the `SketchyUp/1.4.0` writer, regenerates the two schema fixtures that compare their own bytes, and writes the [1.4.0 release notes](RELEASE_NOTES.md), the [support matrix](SUPPORT_MATRIX.md), the [user guide](USER_GUIDE.md) and the changelog. R104.a ([PR #474](https://github.com/zygote55/sketchyup/pull/474)) and R105.a ([PR #476](https://github.com/zygote55/sketchyup/pull/476)) are merged and ship in 1.4.0 with the group. **Track:** Release. **Scope:** F04, F05, F06, F07, C01, C06; R109 hardening.
- **1.5.0 release: SketchyUp 1.5.0 (package 1.5.0-1).** Delivered. [SketchyUp 1.5.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.5.0): tag `v1.5.0` on the release candidate `1ca204fd` (RC1), approved by the owner on 2026-10-30 together with the live corpus run (R086.i, corpus v6, 24/24). Records: the [release record](verification/G-1.5.0.md) ([summary](verification/G-1.5.0.json)), written at the release candidate and first merged in [#542](https://github.com/zygote55/sketchyup/pull/542). The release preparation sets the version from its single source, moves package acceptance from 1.3.0-1 to the published 1.4.0-1 (SHA-256 `0d3dd150…`, which the release check confirms), checks in the tests that the 1.4.0 reader opens schemas 28 to 33 unchanged and refuses the schema-34 GeoTIFF terrain `terrain-dem-v34.sketchyup` unchanged, regenerates the IFC goldens, the catalog fixtures and the two schema fixtures that compare their own bytes, regenerates the provider corpus `inputSha256` values for the `SketchyUp/1.5.0` writer (the corpus stays at v6), and writes the [1.5.0 release notes](RELEASE_NOTES.md), the [support matrix](SUPPORT_MATRIX.md), the [user guide](USER_GUIDE.md), the changelog and the [M10 record](M10_ACCEPTANCE.md#the-150-release). The group: the 1.5 follow-ups R098.i, R098.j, R098.k, R099.f, R100.h and R100.i; the GeoTIFF elevation import R107.b1 to R107.b4; the source credits R107.c1 and R107.c2; the documentation R107.e; and the defect fixes D-068 to D-081. Not in 1.5.0: R107.b2 and R107.d, and the rows the owner deferred. The release record, `docs/verification/G-1.5.0.md`, is written at the release candidate. **Track:** Release. **Scope:** C06 (still Investigate); the 1.5 follow-ups of F04, F05 and F06.

- **1.6.0 release: SketchyUp 1.6.0 (package 1.6.0-1).** Delivered. [SketchyUp 1.6.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.6.0): tag `v1.6.0` on the release candidate `4e625298` (RC2), approved by the owner on 2026-10-31 ("Release it, same permission"), with the live corpus run made at RC1 (R086.j, corpus v6, 24/24) standing for RC2. RC1 (`58afe4a6`) failed the package acceptance on D-088 and was replaced before any release. Records: the [release record](verification/G-1.6.0.md) ([summary](verification/G-1.6.0.json)), written at the release candidate and first merged in [#558](https://github.com/zygote55/sketchyup/pull/558), before the tag was made. The release preparation sets the version from its single source, moves package acceptance from 1.4.0-1 to the published 1.5.0-1 (SHA-256 `92c36696…`, which the release check confirms), checks that the 1.5.0 reader opens schemas 28 to 34 unchanged and refuses the schema-35 reference image `reference-geo-v35.sketchyup` unchanged, regenerates the writer-bearing fixtures with their generators (the geographic site, the texture size, the schema-34 terrain, the schema-35 reference image, the five catalog fixtures and the IFC goldens) and the provider corpus `inputSha256` values for the `SketchyUp/1.6.0` writer (the corpus stays at v6, and its tool surface did not change since 1.4.0), and writes the 1.6.0 release notes, the support matrix, the changelog, the M10 section and ADR 0162's notes. The group: [R107](#r107) (R107.b2.1 and R107.b2.2, the georeferenced orthophoto at schema 35, viewport only; R107.c3 and R107.c3.1, the frame credit in the camera view; R107.e2, the guide viewer and guide text), and the CI flake work above. Not in 1.6.0: R107.d (held), the orthophoto in exports and frames, and the deferred rows. **Track:** Release. **Scope:** C06 (still Investigate); the 1.6.0 follow-ups.
- **1.6.0 CI flake fixes (owner, 2026-10-31).** Merged in [PR #547](https://github.com/zygote55/sketchyup/pull/547) (Wayland) and [PR #548](https://github.com/zygote55/sketchyup/pull/548) (X11), and shipped in 1.6.0, released 2026-10-31. No flake was fixed by evidence. D-019 is decided as a Limitation (2026-10-31); D-007's focus race is removed from ten dialog waits; D-040 is further mitigated; D-006, D-008, D-031 and D-034 are diagnosable. The triage counts are 24 open (0 release-blocking, 0 Major, 8 Minor, 16 Limitation). The work is the open Minor defects in the [defect triage](verification/R089a-defect-triage.md). **Track:** Release. **Scope:** —. **UX:** —.
- **1.16.1 release (packages 1.16.1-1).** [Published on 21 December 2026](https://github.com/zygote55/sketchyup/releases/tag/v1.16.1) from [PR #595](https://github.com/zygote55/sketchyup/pull/595). The [release record](verification/G-1.16.1.md) covers Cursor CLI discovery, component staging, Blender and native test fixes.
- **1.16.0 release (packages 1.16.0-1).** [Published on 21 December 2026](https://github.com/zygote55/sketchyup/releases/tag/v1.16.0) from [PR #594](https://github.com/zygote55/sketchyup/pull/594). The [release record](verification/G-1.16.0.md) covers task-specific assistant tools, quantities and placement review.
- **1.15.0 release (packages 1.15.0-1).** [Published on 20 December 2026](https://github.com/zygote55/sketchyup/releases/tag/v1.15.0) from [PR #593](https://github.com/zygote55/sketchyup/pull/593). The [release record](verification/G-1.15.0.md) covers layout, compact automation, desktop proposals, connected walls and linked plans.
- **1.9.0 release: SketchyUp 1.9.0 (package 1.9.0-1).** Delivered. [SketchyUp 1.9.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.9.0): tag `v1.9.0` on the release candidate `a1e7e170` (RC1), approved by the owner on 2026-11-08 under the same permission and RC process as 1.8.0, with the live corpus run made at RC1 (R086.n, corpus v6, 24/24). Records: the [release record](verification/G-1.9.0.md) ([summary](verification/G-1.9.0.json)), written at the release candidate and first merged in [#589](https://github.com/zygote55/sketchyup/pull/589), before the tag was made. The release preparation sets the version from its single source, moves package acceptance from the published 1.8.0-1 (SHA-256 `d44e2f66…`, which the 1.8.0 `SHA256SUMS` lists), and makes its downgrade checks against the published 1.8.0 CLI: the 153,000-vertex model opens unchanged; a 17-placement prism model of 153,034 visible faces opens unchanged and exports to GLB; and the 1.8.0 CLI refuses, with its own messages and no change to the file, a model of 1,025 component definitions, a model of 306,000 unique vertices and a model of 612,000 materialized vertices. It regenerates the writer-bearing fixtures with their generators (the geographic site, the texture size, the schema-34 terrain, the schema-35 reference image and the five catalog fixtures) and the IFC export goldens, regenerates the eight `inputSha256` values in each corpus manifest for the `SketchyUp/1.9.0` writer (the corpus stays at v6, its assistant surfaces unchanged), fixes the two defects the preparation found (D-111, the capability output's component definition count, and D-112, the Blender worker's GLB bound), records the triage rows D-099 to D-112, and writes the [1.9.0 release notes](RELEASE_NOTES.md#190), the support matrix, the changelog, the [M10 section](M10_ACCEPTANCE.md#the-190-release) and ADR 0162's notes. The group: [R113](#r113) to [R119](#r119), with the measurements of [R114](#r114) and the limits of [R115](#r115), and the documentation correction of [PR #581](https://github.com/zygote55/sketchyup/pull/581). Not in 1.9.0: binary geometry storage ([R116](#r116)), R107.d (held), the deferred rows, and PR #574. **Track:** Release. **Scope:** —. **UX:** —.
- **1.8.0 release: SketchyUp 1.8.0 (package 1.8.0-1).** Delivered. [SketchyUp 1.8.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.8.0): tag `v1.8.0` on the release candidate `9cb8d7e2` (RC1), approved by the owner on 2026-11-06 under the same permission and RC process as 1.7.0, with the live corpus run made at RC1 (R086.m, corpus v6, 24/24). Records: the [release record](verification/G-1.8.0.md) ([summary](verification/G-1.8.0.json)), written at the release candidate and first merged in [#577](https://github.com/zygote55/sketchyup/pull/577), before the tag was made. The release preparation sets the version from its single source, moves package acceptance from the published 1.7.0-1 (SHA-256 `8b51842e…`, which the 1.7.0 `SHA256SUMS` lists), and makes its downgrade checks against the published 1.7.0 CLI: the 153,000-vertex model opens unchanged; a model of 153,000 visible faces, over the 1.7.0 export cap, is exported by 1.8.0 and refused by 1.7.0 with its own message, creating no directory. It regenerates the writer-bearing fixtures with their generators (the geographic site, the texture size, the schema-34 terrain, the schema-35 reference image and the five catalog fixtures) and the IFC export goldens, regenerates the eight `inputSha256` values in each corpus manifest for the `SketchyUp/1.8.0` writer (the corpus stays at v6, its assistant surfaces unchanged), records the D-094 to D-100 triage rows (no new row at the preparation; the release candidate added D-101), and writes the [1.8.0 release notes](RELEASE_NOTES.md#180), the support matrix, the changelog, the [M10 section](M10_ACCEPTANCE.md#the-180-release) and ADR 0162's notes. The group: [R112](#r112) (read-snapshot and GLB visible-face limits, [PR #575](https://github.com/zygote55/sketchyup/pull/575)), the fixes D-094 (#569), D-095 and D-096 ([#571](https://github.com/zygote55/sketchyup/pull/571) and [#573](https://github.com/zygote55/sketchyup/pull/573)), which change the error code for a missing entity, and the documentation of [#570](https://github.com/zygote55/sketchyup/pull/570) and [#572](https://github.com/zygote55/sketchyup/pull/572). Not in 1.8.0: the one-record UV storage change (an owner decision), R107.d (held), the deferred rows, buildingSMART hosted validation, D-087 (open, Minor) and PR #574. **Track:** Release. **Scope:** —. **UX:** —.
- **1.7.0 release: SketchyUp 1.7.0 (package 1.7.0-1).** Delivered. [SketchyUp 1.7.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.7.0): tag `v1.7.0` on the release candidate `0496b4f1` (RC1), approved by the owner on 2026-11-01 under the same permission and RC process as 1.6.x, with the live corpus run made at RC1 (R086.l, corpus v6, 24/24). Records: the [release record](verification/G-1.7.0.md) ([summary](verification/G-1.7.0.json)), written at the release candidate and first merged in [#567](https://github.com/zygote55/sketchyup/pull/567), before the tag was made. The release preparation sets the version from its single source, moves package acceptance from the published 1.6.0-1 to the published 1.6.1-1 (SHA-256 `414e7851…`, which the 1.6.1 `SHA256SUMS` lists), adds the downgrade checks against the published 1.6.1 CLI (a schema-35 reference-image save opens unchanged; a model over the 1.6.1 unique limit, made at check time, is refused with 1.6.1's message and left unchanged), regenerates the writer-bearing fixtures with their generators (the geographic site, the texture size, the schema-34 terrain, the schema-35 reference image and the five catalog fixtures) and the IFC export goldens, regenerates the eight `inputSha256` values in each corpus manifest for the `SketchyUp/1.7.0` writer (the corpus stays at v6), records the four limits that R110 and R111 leave open as Limitation rows D-090 to D-093, and writes the [1.7.0 release notes](RELEASE_NOTES.md#170), the support matrix, the changelog, the [M10 section](M10_ACCEPTANCE.md#the-170-release) and ADR 0162's notes. The group: [R110](#r110) (raised unique geometry limits, [PR #565](https://github.com/zygote55/sketchyup/pull/565)) and [R111](#r111) (removing unused definitions, materials and assets, [PR #564](https://github.com/zygote55/sketchyup/pull/564)). Not in 1.7.0: R107.d (held), the deferred rows, buildingSMART hosted validation, and D-087 (open, Minor). **Track:** Release. **Scope:** —. **UX:** —.
- **1.6.1 release: SketchyUp 1.6.1 (package 1.6.1-1).** Delivered. [SketchyUp 1.6.1 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.6.1): tag `v1.6.1` on the release candidate `8947872c` (RC1), approved by the owner on 2026-10-31 under the same permission and RC process as 1.6.0. Records: the [release record](verification/G-1.6.1.md) ([summary](verification/G-1.6.1.json)), written at the release candidate and first merged in [#562](https://github.com/zygote55/sketchyup/pull/562), before the tag was made. A patch of 1.6.0 that carries the two durable-outcome fixes of [PR #560](https://github.com/zygote55/sketchyup/pull/560): D-089 (Major, the commit budget counts the stored containers, not the in-memory model) and D-086 (Limitation, the budget is 268,812,472 bytes). Its release preparation sets the version from its single source, moves package acceptance from 1.5.0-1 to the published 1.6.0-1 (SHA-256 `f701d61f…`, which the 1.6.0 `SHA256SUMS` lists), adds a check that the 1.6.0 reader opens the schema-35 reference-image save that 1.6.1 writes, regenerates the writer-bearing fixtures with their generators, regenerates the eight `inputSha256` values in each corpus manifest for the `SketchyUp/1.6.1` writer (the corpus stays at v6), and writes the [1.6.1 release notes](RELEASE_NOTES.md#161), the support matrix, the changelog, the [M10 section](M10_ACCEPTANCE.md#the-161-release) and ADR 0162's notes. **Track:** Release. **Scope:** —. **UX:** —.

<a id="r090"></a>

#### R090 — Add documentation-sheet records and linked views

**Status:** Delivered. Drawing-sheet and linked-view records, schema 27 persistence, linked-view evaluation and the shared commands and queries are implemented ([ADR 0163](decisions/0163-documentation-sheets.md); PRs #310–#313 and R090.e). The [R090.e acceptance record](verification/R090e-drawing-sheets.md) ([summary](verification/R090e-drawing-sheets.json)) shows the Verify line passing: records round trip, and a model edit marks an accepted view stale while its declared scale stays 1:50. It also fixes [D-030](verification/R089a-defect-triage.md). The sheet UI is R091. **Track:** Core. **Scope:** F01. **UX:** —.

**Requires:** [R089](#r089), [R078](#r078); milestone gate rule above.

**Build:** Create a separate sheet/document model for pages, scales, view references and update tracking. Preserve links to specific model scenes and expose stale/broken reference states.

**Verify:** Page and view records round trip; changing model geometry updates or marks linked views stale without changing declared scale.

<a id="r091"></a>

#### R091 — Build sheet layout, annotations and title blocks

**Status:** Delivered. The Sheets workspace is built and enabled: page canvas, model views with Changed and Broken states, edit-view, lines, rectangles, text, labels, referenced dimensions with Reattach, title blocks, workspace-scoped shortcuts and the Pages tree ([ADR 0164](decisions/0164-sheet-layout-interface.md); PRs #316, #317, #319–#323 and R091.h). The [R091.h acceptance record](verification/R091h-sheet-layout.md) ([summary](verification/R091h-sheet-layout.json)) shows the Verify line passing: a three-page set is laid out and revised, the referenced dimension follows the moved geometry, Reattach and Choose scene repair broken references, and the model's records and bytes are unchanged by every page operation. Printing and PDF of pages are R092. **Track:** Desktop. **Scope:** F01. **UX:** [UX_DESIGN §13](UX_DESIGN.md#13-sheets).

**Requires:** [R090](#r090); milestone gate rule above.

**Build:** Add multi-page layout tools, alignment/snapping, title blocks, dimensions and annotations with keyboard access and undo.

**Verify:** A small drawing set can be laid out and revised; referenced dimensions update and page editing never modifies source model geometry.

<a id="r092"></a>

#### R092 — Export and print coordinated documentation sets

**Status:** Delivered. [SketchyUp 1.1.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.1.0) with R092. R092.a, the headless engine (sheet PDF export with real text, the shared preflight and reconciliation report, `sketchyup-cli --export-sheets` and the `drawing_sheets.export_preflight` query), is merged (PR #325; [ADR 0164](decisions/0164-sheet-layout-interface.md#r092-export)). R092.b, the desktop export dialog with live preflight, the export report sheet, raster views from the viewport, and Print at 100%, is merged (PR #327). R092.c prepares the 1.1.0 release (version, upgrade baseline, release documents and the [M10 gate procedure](M10_ACCEPTANCE.md)). The [R092.d acceptance record](verification/R092d-sheet-export.md) ([summary](verification/R092d-sheet-export.json)) checks the Verify line at the release candidate, and the [F01 release record](verification/F01-1.1.0.md) accepts the row. The owner approved the tag and the release on 2026-10-15. **Track:** Interchange. **Scope:** F01. **UX:** —.

**Requires:** [R091](#r091); milestone gate rule above.

**Build:** Add batch PDF/print output with view scales, fonts/assets and model-update reconciliation reports.

**Verify:** Measured scale, page count, clipping and annotation fixtures match output; missing fonts/references are reported before publishing.

<a id="r093"></a>

#### R093 — Implement constrained component parameters

**Status:** Delivered. The expression engine, parameter records with the dependency graph and regeneration, schema 28 persistence, and the shared commands, queries and MCP surface are implemented ([ADR 0165](decisions/0165-constrained-component-parameters.md); owner choices remain on their defaults). R093.a and R093.b merged in PRs #339 and #341; R093.c, R093.d and R093.e reached `main` with the 1.2.0 release candidate (#342). [SketchyUp 1.2.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.2.0) with R093; the [F02 release record](verification/F02-1.2.0.md) accepts the row. The [R093.e acceptance record](verification/R093e-component-parameters.md) ([summary](verification/R093e-component-parameters.json)) shows the Verify line passing in `dev` and `sanitize`: the width change gives the same golden digest in both builds; a cyclic or invalid formula refuses the whole batch or file unchanged; the library calls no process, file, network or loader symbol. A 300-second fuzz campaign found nothing, and the parse, evaluation and load budgets are asserted at ten times their measured values. This is local verification; CI runs once at the end of F02. **Track:** Core. **Scope:** F02. **UX:** —.

**Requires:** [R089](#r089), [R033](#r033); milestone gate rule above.

**Build:** Specify a bounded expression language, dependency graph, typed units and parameter schema. Keep formulas non-executable and detect cycles/resource abuse.

**Verify:** Changing width drives dependent geometry deterministically; invalid/cyclic formulas cannot partially commit or execute host code.

Implementation split ([ADR 0165](decisions/0165-constrained-component-parameters.md#layer-plan) has the files and tests). Each slice requires its predecessor; R093 remains open until R093.e passes.

- **R093.a — Expression engine.** **Build:** A Qt-free `sketchyup_parameter_expression` library: lexer, parser, static type and unit checker, iterative evaluator and canonical printer for the ADR 0165 grammar, with its limits and `PARAMETER_*` error codes; the `parameter-expression` libFuzzer format and seeds; the in-ctest `parameter_expression_fuzz`. **Verify:** Every production, precedence rule, unit rule and domain error is tested, with byte offsets; canonical text re-parses to the same tree and value; each limit accepts n and refuses n+1 before the work it bounds; golden values match bit for bit in `dev` and `sanitize`; the library's undefined symbols include no process, file, network or loader call.
- **R093.b — Parameter records, dependency graph and regeneration.** **Build:** Definition parameter and driver records, instance overrides, the acyclic graph with deterministic order, the six driver kinds, variant regeneration and sharing, re-baselining of the template, repeat identities, hosted re-cuts, and the rules for `component.edit`, `component.edit_instance`, make-unique and replace on parametric components; `Edit`, history and memory accounting. No persistence. **Verify:** Overriding the table fixture's width from 0.9 m to 1.2 m stretches the top and moves only the right legs, with byte-identical results across repetitions, shuffled insertion, undo/redo and the two builds; a cyclic, ill-typed or out-of-range change and a regeneration failure in any placement refuse the whole batch with every record pointer-identical.
- **R093.c — Schema 28 persistence.** **Build:** Retain the `v1.1.0` writer output as `release-1.1.0-v27.sketchyup` first; then the schema-28 root tables, the `component-parameters-v1` feature, the 26/27/28 writer policy, bundle and template capture, the ADR 0108 "Schema 28" section and a `component-parameters-v28.sketchyup` fixture; fuzz seeds and fault-corpus counts. **Verify:** Every field round trips; v1–27 fixtures load unchanged; non-canonical, unknown or missing fields and cyclic or ill-typed stored formulas are refused without changing the file; deleting every parameter writes 27 or 26 again; the 1.1.0-1 package refuses the v28 fixture unchanged and opens a parameter-free save from the new package.
- **R093.d — Commands, inspection, MCP and assistant surface.** **Build:** The `component_parameter.*` operations and `component_parameters.*` queries, including the read-only `evaluate` dry run and driver rebind stamps; regenerated `docs/api` files; `assistantVisible()` hides every `component_parameter` name. **Verify:** Batches are atomic and one undo entry; stale revisions and every refusal code leave the document unchanged; `evaluate` never changes the document; MCP and the headless session expose every operation; `assistant_tool_surface_tests` passes against the unchanged baseline.
- **R093.e — Acceptance record.** **Build:** `docs/verification/R093e-component-parameters.md` with a JSON summary, a 300-second campaign for the new and changed fuzz formats, and the measured parse, evaluation and load budgets. **Verify:** The R093 Verify line passes at a recorded commit in `dev` and `sanitize`, with no fuzz finding, and the ADR records R093.a–e as complete.

<a id="r094"></a>

#### R094 — Ship configurable component authoring and assemblies

**Status:** Delivered ([ADR 0166](decisions/0166-configurable-component-interface.md); owner choices on their defaults). The owner approved the interaction design on 2026-10-16 ([R094 UX design, canvas; private to the owner](https://claude.ai/artifact/2jGARq96WrYiFnSAmcyptY)). ADR 0166 decides how the desktop delivers it on top of the records, queries and driver states of [ADR 0165](decisions/0165-constrained-component-parameters.md#what-r094-needs-from-r093). R094.a–h reached `main` with the 1.2.0 release candidate (#342): the resizable sidebar, the core and command additions, Entity info parameters, definition authoring with drivers and the Preview ghost, the states and dialogs, the six assemblies with the Components tab, instanced variants and the acceptance script. The [R094.h acceptance record](verification/R094h-configurable-components.md) ([summary](verification/R094h-configurable-components.json)) shows the Verify line passing at a recorded commit, with the native matrix and the installed package run locally in the pinned image. That record is local verification; CI ran once at the end of F02, and all ten jobs passed at the release candidate ([F02 release record](verification/F02-1.2.0.md)). [SketchyUp 1.2.0 is released](https://github.com/zygote55/sketchyup/releases/tag/v1.2.0) with R094; the owner approved the tag on 2026-10-17. The R094.g million-triangle families ran on the AMD discrete GPU on 2026-10-19 ([R094.g record](verification/R094g-variant-instancing.md#hardware-run-2026-10-19)): complete-frame p95 18.0–19.8 ms against 33.3 ms and edit to complete frame 34.8–37.4 ms against 100 ms for both the variant and repeated families. **Track:** Desktop. **Scope:** F02. **UX:** [ADR 0166](decisions/0166-configurable-component-interface.md).

**Requires:** [R093](#r093), [R059](#r059); milestone gate rule above.

**Build:** Add parameter inspector, definition authoring, regeneration previews and reusable architectural/furniture assemblies.

**Verify:** Instance overrides and shared defaults behave predictably; regeneration preserves edit scope/materials and warns about incompatible manual changes.

Implementation split ([ADR 0166](decisions/0166-configurable-component-interface.md#layer-plan) has the files and tests). R094.a is independent. R094.b requires R093.c and R093.d; R094.c–f require R094.b and merge in order; R094.g requires R093.b only and may merge at any point. Every native suite named below is a `sketchyup_native_fixture` suite listed in `.github/workflows/native.yml` and runs on X11 (`xvfb-run`) and Wayland (`scripts/test-wayland.sh`) at 1× and 2×. R094 remains open until R094.h passes.

- **R094.a — Resizable sidebar.** **Build:** A vertical separator between the viewport and the Tray/Assistant side tabs that resizes the sidebar horizontally: drag, double-click resets, Ctrl+Alt+[ and Ctrl+Alt+] while the separator has focus, 240–720 px with a 360 px default, the width persisted across sessions; the separator is a Tab stop with an accessible name and value. **Verify:** Dragging and the keys resize within the bounds and survive a restart; the GL viewport is never reparented; panel contents reflow without horizontal scrolling at 240 px and 200 % text; the native suite it adds and `keyboard_reachability_tests`, `visible_focus_input_tests` and `text_size_input_tests` pass on X11 and Wayland at 1× and 2×.
- **R094.b — Core and command additions for the interface.** **Build:** `component_parameter.promote` (make unique when shared, promote the placement's values to the copy's defaults, clear its overrides; hidden from the assistant by its prefix); the optional `assembly {id, version}` field on parameter records in the still-open schema 28, with the codec, `native-format-v1.json`, the ADR 0108 addendum, the regenerated v28 fixture and fuzz seeds; error details the interface needs (`body` on `LOCKED_ENTITY` from parameter commands, the violated bound, an `evaluate` target type if R093.d lacks it); complete dry-run geometry for regenerated placements; history labels from `Viewport::commitCommands`; regenerated `docs/api` files. Headless suite `component_parameter_desktop_tests`. **Verify:** Promotion gives a unique definition whose defaults equal the placement's former values with identical geometry and one undo entry; the `assembly` field round trips, is refused when malformed and is dropped by make-unique; a dry run of an override returns every changed member, copy and host face while revision, history and records stay pointer-identical; `assistant_tool_surface_tests` passes against the unchanged baseline.
- **R094.c — Entity info parameters.** **Build:** The Info tab as collapsible sections; "Parameters · this placement" with override, default and derived rows, captions, per-row reset, Ctrl+Backspace, Reset all and Edit definition; Measurements-box syntax in document units; live validation through `component_parameters.evaluate`; commit on Enter or focus loss, Esc restores; Measurements box routing with amend; one labelled entry per change; the `information` theme token. New native suite `component_parameter_input_tests` (also at 1.5). **Verify:** Each change is one entry with its label and undoes exactly; typed lengths in metric and feet-and-inches give the same SI override; out-of-bound and unregenerable values are refused at the field without clamping and leave the document unchanged; every control is reachable by keyboard and named over AT-SPI; the suite and the `entity_info_input_tests`, `text_size_input_tests`, `theme_input_tests` and `keyboard_reachability_tests` extensions pass on X11 and Wayland at 1× and 2×.
- **R094.d — Definition authoring, drivers and preview.** **Build:** The parametric context banner and Preview strip; "Parameters · definition" (tree, inline editor, + Parameter, F2, Alt+Up/Down, Delete); "Drivers" (tree with state, driver editor, Rebind and Rebind all); Add driver (Shift+D, + Driver, rail action in the context) offering only the kinds the selected member accepts; the stretch plane by drag with snapping and by typed value; `FormulaField` checked as you type with caret offsets and the one-click unit fix; the ghost as a `previewBatch` dry run. New native suite `component_authoring_input_tests`. **Verify:** Defining the ADR 0165 table fixture entirely through the interface gives byte-identical records to the command fixture; the ghost never changes revision, history or dirty state; regeneration keeps the open context, selection and materials; Shift+D conflicts with no default; the suite and the `shortcut_input_tests` extension pass on X11 and Wayland at 1× and 2×.
- **R094.e — States, refusals and dialogs.** **Build:** The "has its own values" dialog (Cancel, Make unique and edit through `component_parameter.promote`, Edit definition at defaults by suspending and restoring the placement's overrides); every `PARAMETER_*` code, `LIMIT_EXCEEDED`, `LOCKED_ENTITY` and `STALE_REVISION` shown at its control with the ADR 0166 §5 wording and actions (Use 120 mm, Show the driver, Select the locked placement); the changed-since-bound strip with Rebind and Undo. New native suite `component_parameter_state_input_tests`. **Verify:** Opening and closing at defaults without an edit leaves records and saved state unchanged, and with edits leaves exactly two extra labelled entries and the placement's values restored; each refusal leaves revision, history and records unchanged and names its cause; the dialog passes the accessibility audit and settles on Wayland; the suite and the `native_accessibility_audit`, `visible_focus_input_tests` and `accessibility_bridge_test.py` extensions pass on X11 and Wayland at 1× and 2×.
- **R094.f — Assemblies and the Components tab.** **Build:** Six in-repo, MIT-licensed assembly sources (interior door and casement window that cut openings, dining table, bookshelf, base cabinet, straight stair; no third-party assets); `sketchyup-cli --build-assembly` generating `.sketchylib` bundles with drawn thumbnails at build time, installed to `share/sketchyup/assemblies`; the Components Tray tab with the configurable-assemblies filter, cards, values form and note that Dynamic Components are not imported; placement with a ghost, onto a hovered or selected wall face for cutting assemblies; `placeLibraryAssembly` reusing the in-model definition by assembly identity and placing, overriding and cutting in one edit. Headless `assembly_bundle_tests` and `assembly_placement_tests`; new native suite `assembly_library_input_tests`. **Verify:** Each bundle builds byte-identically twice and places at its defaults and bound extremes; placing a door with a 1000 mm width on a wall is one entry that cuts a 1000 mm opening, and changing the width in Entity info re-cuts it in one entry; a second door reuses the definition; the installed package contains the six bundles; the suite passes on X11 and Wayland at 1× and 2×.
- **R094.g — Instanced variant rendering.** **Build:** Viewport mesh sharing and the inference index keyed by the variant's member records, so placements with equal values share meshes and members no driver changes share with default placements; the R082 benchmark fixture gains an all-overridden variant family. New native suite `variant_instancing_input_tests`. **Verify:** Framebuffer and picking hashes match with sharing on and off; 1,000 placements of one non-default variant stay within 10 % of the default family's body-cache and GPU vertex payloads; the 10,000-placement all-overridden fixture meets the M9 complete-frame and edit-feedback budgets in software (and on the AMD machine when available); the suite passes on X11 and Wayland at 1× and 2×.
- **R094.h — Acceptance record.** **Build:** `component_acceptance_input_tests` (the ADR 0166 §10 script), a "Configurable components" section and the Shift+D shortcut in UX_DESIGN, and `docs/verification/R094h-configurable-components.md` with a JSON summary covering the Verify line, the X11 and Wayland 1× and 2× matrix, the R094.g measurements and an installed smoke test of the assemblies. **Verify:** The R094 Verify line passes at a recorded commit: overrides and shared defaults behave as specified across undo, redo, save and reopen; regeneration keeps the edit scope and materials; a hand edit inside the definition shows Changed with Rebind; the ADR records R094.a–h as complete.

<a id="r095"></a>

#### R095 — Import contours and create terrain surfaces

**Status:** Delivered; no R095 defect is open (D-044 fixed 2026-10-19). R095.a–e3 delivered and accepted with open gaps by the [R095.f acceptance record](verification/R095f-terrain.md) ([summary](verification/R095f-terrain.json), 2026-10-19). The Verify line and every check of ADR 0168 §6 pass at a recorded commit, and the native matrix runs the three terrain desktop suites on X11 and Wayland at 1× and 2×. Of the 250,000-triangle budgets, parse and triangulate (0.36–0.50 s), commit, open, save and added memory pass; parse and triangulate lacked progress and cancel ([D-044](verification/R089a-defect-triage.md), Minor), fixed on 2026-10-19: stage progress in the import dialog, the roles step and a terminal CLI, and a cancel that stops the run within 55 ms at 250k ([ADR 0168, D-044 notes](decisions/0168-terrain-import-and-surfaces.md#implementation-notes-d-044)); file growth passes for the mesh chunk, which the owner confirmed on 2026-10-19 is what the budget covers (closing [D-045](verification/R089a-defect-triage.md)); the one-tile replacement budget waits for R096. The complete frame passes on the AMD discrete GPU (2026-10-19, [record](verification/R095f-terrain.md#budgets)): p95 0.79–0.94 ms at 249,970 triangles, with and without 1 m contour lines and elevation bands, against 16.7 ms; the M9 fixture at 250,000 triangles is 4.7–4.9 ms on the same machine. R095.g is done: the in-app assistant sees `site.describe`, `terrain.describe` and `terrain.elevation_at` (decision 10), measured offline at about 1,000 more tokens a turn and within the corpus task budget, with the tool-surface baseline re-pinned and corpus v5 frozen for the next live run ([ADR 0168, R095.g notes](decisions/0168-terrain-import-and-surfaces.md#implementation-notes-r095g)). R095.h is done: Create terrain from selection opens a roles step when the selection has a closed loop or spans more than one tag, giving each tag Automatic, Contour, Breakline, Boundary, Hole or Ignore in the import dialog's shared role table, with the command's own validation inline before Create (owner decision 12, [ADR 0168, R095.h notes](decisions/0168-terrain-import-and-surfaces.md#implementation-notes-r095h)). The one-tile replacement budget is closed by the [R096.g record](verification/R096g-terrain-editing.md#budgets) (2026-10-21): p95 17.6–21.9 ms to the sculpt preview frame on the AMD GPU. Nothing remains. Design accepted ([ADR 0168](decisions/0168-terrain-import-and-surfaces.md), owner decisions and UX design approved 2026-10-18). **Track:** Geometry. **Scope:** F03. **UX:** [ADR 0168](decisions/0168-terrain-import-and-surfaces.md#decisions).

**Requires:** [R089](#r089), [R054](#r054); milestone gate rule above.

**Build:** Add contour/elevation ingestion, terrain triangulation and georeferenced local origins with explicit coordinate conversion.

**Verify:** Terrain fixtures preserve elevations and units; far-from-origin data stays precise and invalid contours generate bounded reports.

<a id="r096"></a>

#### R096 — Implement terrain editing, drape and stamp

**Status:** Delivered and accepted by the [R096.g acceptance record](verification/R096g-terrain-editing.md) ([summary](verification/R096g-terrain-editing.json), 2026-10-21); nothing remains. Design accepted ([ADR 0169](decisions/0169-terrain-editing-drape-stamp.md), owner decisions 2026-10-19; UX design approved 2026-10-20, [UX_DESIGN §15](UX_DESIGN.md#15-terrain-editing)). R096.a (edit core) is in two stacked parts. Part 1: the `terrain-v1` amendments (source ids, stored tiling, tile keys, the edit list, the key-order digest; no pinned digest changed), structural sharing in the history charge, the edit mesh and its grid index (also behind `terrain.elevation_at`), stable tiling with local tile replacement, the generalised tile-ID rule, the seam checker and `terrain_edit_benchmark`: a one-tile commit at 250k triangles is p95 44–57 ms against the 100 ms budget, and at least 561 one-tile edits fit the terrain history budget ([ADR 0169, R096.a notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096a)). Part 2: the replay engine (Regenerate after edits is a no-op), `terrain.reset_edits` and `terrain.remove_edit`, replay in Regenerate and Terrain settings with progress and cancel (1,000 entries replay in 1.0–1.1 s against the proposed 3 s; cancel within 52 ms), and per-tile surface and contour caches (commit plus display update p95 50–81 ms). R096.c (cavity re-triangulation and contour edit): `retriangulateTerrainCavity` in the adapter with the `terrain-cavity` fuzz target, and `terrain.edit_source`, `terrain.add_source` (with promotion of a display contour) and `terrain.remove_source` as edit kinds that replay exactly, with located refusals (crossings, duplicates, the outline, protected regions), an elevation-only path and stable source ids; checks C1, C2, C5, C6 and C7 hold after the edits, Undo and Redo, save and reopen and Regenerate. At 250k triangles a contour-edit preview is p95 ≤ 16.1 ms for cavities up to 2,048 triangles and a one-tile contour commit p95 58.7 ms (79.8 ms with the command and the display update), against 100 ms each ([ADR 0169, R096.c notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096c)). R096.b (sculpt and smooth): `terrain.sculpt` as the edit kinds `sculpt` and `smooth` that replay exactly, with a brush (a swept stroke of 1–256 points, radius 0.01–1,000 m, smooth, linear or constant falloff) or a closed region with a falloff width; raise moves each vertex once by its distance to the whole stroke, smooth runs Jacobi iterations that never write the neighbours outside; only Z changes; pad vertices are protected through the `protects` hook; contour, breakline and spot-point vertices under the change are clipped from the current sources (split lines keep their id for one run, the others take recorded ids); checks C1, C2, C5, C6 and C7 hold after the edits, Undo and Redo, save and reopen and Regenerate. At 250k triangles a sculpt preview is p95 ≤ 3.8 ms, a one-tile sculpt commit p95 39–66 ms (49–85 ms with the command and the display update) against 100 ms, a brush over nine tiles previews in ≤ 6.6 ms and commits in about 100 ms, and 1,000 sculpts replay in 1.35–1.55 s ([ADR 0169, R096.b notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096b)). R096.d (building-pad stamp): `terrain.stamp_pad` as the edit kind `stamp` that replays exactly, with every footprint form (a face, a group's lowest face, an edge loop, a polygon), daylight grading by cut and fill slopes (rays from the outline, ≤ 15° fans at convex corners, exact crossings per triangle) or a fixed-width band, a self-intersection repair that keeps the outer boundary, and one cavity with a flat pad CDT and the outline, rays and daylight line as constraints; `terrain.update_edit` changes a pad's elevation, slopes or mode or restamps it, replaying the list; pads are protected from sculpt, smooth, contour edits and other stamps (located refusals), and `terrain.describe` reports them; checks C1, C2, C3, C5, C6 and C7 hold after stamps, Restamp, Undo and Redo, save and reopen and Regenerate. At about 245k triangles a one-tile pad previews in ≤ 4 ms p95 and commits at p95 46–58 ms (56–76 ms with the display update) against 100 ms ([ADR 0169, R096.d notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096d)). R096.e (projection and drape): `terrain.drape` projects edges and faces in any context vertically; imprint (the edit kind `drape`, replaying exactly) splits only the triangles the lines cross, each within itself, so elevations are unchanged (C4 within 1e-9 m at 10,000 points; worst 2.8e-14 m in the tests), joins the lines to the sources as breaklines (crossed contours gain the crossing points at their elevation), clips and reports parts outside the outline, refuses slivers and drapes onto pads with their locations, and with region paint gives every triangle inside a face its material on every rebuild; overlay makes ordinary lifted geometry in a new group and leaves the terrain unchanged; checks C1, C2, C4, C5, C6 and C7 hold after drapes, Undo and Redo, save and reopen and Regenerate. At about 245k triangles a one-tile drape previews in ≤ 1.3 ms p95 and commits at p95 41–56 ms (51–72 ms with the display update) against 100 ms; a kilometre-long line across 25–98 tiles commits in 183–212 ms, and 90–100 drapes replay in 0.64–0.82 s ([ADR 0169, R096.e notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096e)). R096.f1 (desktop preview path, Sculpt and Smooth): the Terrain menu between Draw and Camera, the rail's Terrain slot after Tape, terrain entries in the viewport context menu, Shift+S and `[`/`]`, the tool options strip (switcher and options with Measurements-box syntax, wrapping, F6), and the Sculpt and Smooth tools of UX §15.2 (brush rings and weighted vertex dots on the surface, swept strokes, the one-spot brush, Ctrl and Shift, region scope, pads without dots, amend of a typed value through a terrain-aware `Document::amendLast` policy, the keyboard-only path with `[x, y]` and `@E, N`, hover refusals). The terrain preview path draws the candidate in place of the tiles it replaces with normals for them and their seam ring and contours per candidate tile, bit-equal to the committed display; the committed tiles equal the previewed candidate bit for bit, Escape leaves the document and frame unchanged, and `terrain.sculpt` commits the plan its preview or dry run made instead of planning twice ([ADR 0169, R096.f1 notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096f1)); `terrain_edit_input_tests` runs in the native matrix on X11 and Wayland at 1×, 2× and 1.5 and at 200 % text. Measured from input event to presented frame at 250k under llvmpipe (`terrain_budget_benchmark --sculpt-frames`): a one-tile preview is p95 67–112 ms, most of it the software frame (the AMD session is still to judge it), and a one-tile commit is p95 187–216 ms against 100 ms, **not met** (command 72–83 ms and the display cache rebuild 56–75 ms before the frame; the fixes are recorded for R096.g); nine tiles preview at 174–189 ms and commit at 524–565 ms. R096.f1b (the one-tile commit budget): the whole-terrain digest leaves the commit's critical path without changing its definition (computed once, on first read or by a background worker; readers block or compute, saves, Undo and Redo read the final value, C7 and every digest test unchanged), seam-ring tiles patch their normals instead of re-tessellating, contours upload per tile row, and the surface cache finds its seam ring through vertex incidence. A one-tile commit is now p95 106–117 ms under llvmpipe, of which the CPU part (command, refresh and cache rebuild) is 51–64 ms and the software frame 42–65 ms; ≤ 100 ms end to end waits on the AMD session (R096.g). Nine tiles commit at 341–417 ms ([ADR 0169, R096.f1b notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096f1b)). R096.f1c: the Terrain section keeps its figures per tile (elevation range, flat areas), rescanning only an edit's new tiles with the full scan's exact results, so with the terrain selected a one-tile commit is p95 124.3 ms on points and 115.7 ms on contours, 2–6 ms over the same commit without the section (159.0 and 232.1 ms before). The batch's two edit validations (staged, then published) stay: removing either would weaken the validation contract. Skipping `compareTopology`'s adjacency for created and erased tiles (about half of each run, 45–65 ms per nine-tile command) is recorded for R096.g ([ADR 0169, R096.f1c notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096f1c)). R096.f2 part 1 (the preview worker and Edit contours): contour edits plan on a one-thread, latest-wins worker that runs the command's own dry run on the immutable edit mesh and current sources (the commands' dry runs factored and shared, their behaviour unchanged), with the committed tiles equal to the previewed candidate bit for bit; **Terrain → Edit contours** draws source contours, breaklines and spot points over faded display contours, selects a source with vertex and midpoint handles, previews a drag or an insertion with the changed region outlined, refuses a crossing, the outline or a pad at the pointer (red dashed run, ×, label, site coordinates in the failure-styled status bar; releasing changes nothing), sets a typed elevation, deletes vertices and sources, switches the role, adds contours, breaklines and spot points and promotes display contours, with a keyboard-only path ([ADR 0169, R096.f2 notes](decisions/0169-terrain-editing-drape-stamp.md#implementation-notes-r096f2)). From input event to presented frame at 250k under llvmpipe (`terrain_budget_benchmark --edit-frames`), a contour-edit preview is p95 53–84 ms and an added breakline's 57 ms, within 100 ms (the plan itself under 1 ms on the worker), and a one-tile contour commit p95 114–171 ms, as the sculpt commit (the AMD session judges it). R096.f2 part 2 (Stamp pad and Drape): **Terrain → Stamp pad** takes a selected or clicked face, group or component (its lowest horizontal face highlighted first) or a closed loop, sets the pad's elevation by pointer or typing less a remembered pad offset, previews daylight or fixed-width grading on the worker with cut and fill tinted and patterned (a legend in the strip), the rays and the labelled daylight line, refuses at the place with an ×, and revises the stamp with a typed elevation or slope afterwards; **Terrain → Drape** and the context menu's **Drape onto terrain** preview the selected edges and faces on the surface with region paint and clipped parts in red, imprint (the terrain selected afterwards) or overlay with Lift (the new group selected). Previews at 245k triangles under llvmpipe are p95 60.6 ms (stamp) and 49.7 ms (drape); one-tile commits p95 102.2 and 81.7 ms. R096.f2 part 3 (the Terrain edits list): the Info tab's **Terrain edits** section lists the changes with their kind, title, values and ID and an accessible sentence each, outlines the selected change in the view (double-click frames it), and runs Remove, Edit pad…, Restamp (unavailable with its reason when the building is gone) and Reset edits… as replay jobs with progress and Cancel in the status bar, one undoable edit each; skipped changes stay listed with their reasons and the last notices show with Show report. A Remove replaying 256 changes at 245k triangles takes 1.69 s to the frame with progress, and a cancel stops it within 22 ms. R096.g (acceptance): the Verify line and checks C1–C7 of ADR 0169 §6 pass after every operation kind, Undo and Redo, save and reopen, and Regenerate, and every row of §9 passes at `f1da21a3` (C5 at 250k and the history-budget refusal are untested gaps); the four terrain desktop suites pass on X11 and Wayland at 1× and 2× (CI on PR #396 and locally in the pinned image). On the AMD RX 6800 XT (2026-10-21, three runs, input event to presented frame at 250k) every budgeted row passes: one-tile commits p95 55.6–74.0 ms (sculpt), 90.2–92.3 ms (contour edit), 70.2–71.6 ms (stamp pad) and 51.6–51.8 ms (drape) against 100 ms, and every one-tile preview at most 21.9 ms, which closes R095.f's one-tile replacement row; nine-tile commits are reported at 237–406 ms. Replaying 1,000 entries takes 1.0–1.7 s against 3 s, at least 525 one-tile edits stay undoable against 64, and the edit mesh keeps added memory within 200 MB. `compareTopology` no longer builds adjacency maps when no edge ID is on both sides (a created or erased tile), validating each side as before: a nine-tile desktop command is 21–25 % faster with every validation outcome unchanged ([PR #401](https://github.com/zygote55/sketchyup/pull/401), [record](verification/R096g-terrain-editing.md#decision-comparetopology-on-one-sided-changes)). Follow-ups, none blocking: the contour-edit commit's 8–10 ms of hardware headroom (the source-line overlay at about 14 ms a frame and the cache rebuild are the levers), a 406 ms nine-tile outlier, the stamp preview frame measured without readback against the 16.7 ms row, C5 at 250k and the history-budget refusal for an R096 edit (untested), and the resident memory a whole-terrain region paint holds in history. **Track:** Geometry. **Scope:** F03. **UX:** [UX_DESIGN §15](UX_DESIGN.md#15-terrain-editing).

**Requires:** [R095](#r095); milestone gate rule above.

**Build:** Add scoped sculpt/smooth, contour edit, projection/drape and building-pad stamp operations with reversible previews.

**Verify:** Contours and pad heights remain consistent; editing a local region preserves distant terrain and supports undo/save.

<a id="r097"></a>

#### R097 — Deliver a documented IFC exchange subset

**Status:** Accepted (R097.g), 2026-10-28, with the owner's decisions 9 and 10: the 10,000-body import (about 12 s) is a documented limit, and the IFC export passes the buildingSMART rules run locally but was not checked by the hosted service ([R097.f](verification/R097f-ifc-exchange.md), section R097.g; the native matrix from the full tier of [PR #515](https://github.com/zygote55/sketchyup/pull/515)). Design accepted 2026-10-22 ([ADR 0171](decisions/0171-ifc-exchange-subset.md)). R097.a (library, helper skeleton and packaging) delivered in #413 and #414: IfcOpenShell 0.9.0 vendored and built as private shared libraries (13 minutes at four jobs), `sketchyup-ifc-worker --probe`, an API probe that re-checked every library claim of the ADR (it corrected the units, context-priorities, failed-subtraction and run-time-dependency text; [implementation notes](decisions/0171-ifc-exchange-subset.md#implementation-notes-r097a)), the split package `sketchyup-ifc` (18.0 MB compressed) and a cached-prefix CI job that leaves ordinary pull requests unchanged. R097.b (the import) delivered in #417, #418 and #419: the bounded conversion package and its decoder (`parser_fuzz_ifc_package`), `sketchyup-ifc-worker --import` (units, spatial tree, placements, properties and quantities, materials and per-face colours, an accounting identity checked against a raw-text scan, restart without the element at fault), the application's conversion into one new unsaved document (planar patches, a tag per class family with spaces on a hidden tag, property caps, shared geometry as components, native validation) and `sketchyup-cli --import-ifc`; the two R097.a questions are settled (rescale a file whose context count hid its unit; an open tessellated host that the kernel flags is converted uncut), the library hangs on cyclic aggregation and crashes on one kind of wrongly typed reference (both contained), and the budgets are measured ([implementation notes](decisions/0171-ifc-exchange-subset.md#implementation-notes-r097b)). R097.c (georeferencing on import) delivered in #421: the Model context's `IfcMapConversion` and `IfcProjectedCRS` set the document's site origin when no rotation is involved (schema 29, said in the report), a rotation keeps the project axes and is reported unless `--ifc-georef grid` turns the model to the map grid, and anything a translation cannot hold (map units in feet, a scale, factors, several conversions) is reported with its reason; a non-identity world coordinate system refuses the file ([implementation notes](decisions/0171-ifc-exchange-subset.md#implementation-notes-r097c)). R097.d (the IFC4 export) delivered in #422: the application captures a document into a bounded export package, the helper writes the IFC4 file with IfcOpenShell (every body one `IfcTriangulatedFaceSet`, no view or certification claim, a header and owner history that carry only the injected time), `sketchyup-cli --export-ifc` publishes it without replacing anything, `GlobalId`s are kept from an import when valid and unique and otherwise derived from the document identity and the body ID, the site origin is written as an `IfcProjectedCRS` and `IfcMapConversion` only when its label is an authority code, and the report balances written, written-as-copies and not-written against the model's items; checks G1 to G7 pass (the files also pass `ifcopenshell.validate`, web-ifc and the buildingSMART gherkin rules; the hosted validation service is left to R097.f) and a model of 100,000 faces exports in 1.7 s ([implementation notes](decisions/0171-ifc-exchange-subset.md#implementation-notes-r097d)). R097.e1 (the desktop import screens) delivered in #428: **Import IFC…** opens the options dialog (the file, the unit when the file doesn't declare one, spaces, georeference, maximum deviation, the helper's state line, the amber Limited banner and the red cheap-refusal banner of `checkIfcSource`), the conversion runs on a worker thread with a seven-step progress sheet (progress, elapsed time, cooperative Cancel), the two unsaved-changes gates (before the helper and at the commit, a cancel there discards the finished import), the report sheet re-shown from the menu, the "not installed" and "cannot start" availability sheets, the report chip on the status row while the imported model is open (the design's mockup `after`), and the import committed as one undoable **Import IFC** edit of a new unsaved model whose source file is never modified; the `ifc_import_dialog` desktop suite (S0 to S9 against stand-in helpers, offscreen) passes on the native matrix ([implementation notes](decisions/0171-ifc-exchange-subset.md#implementation-notes-r097e1)); R097.e2 (the export screens) delivered in #433: **File → Export IFC…** opens the plan dialog (the `planIfcExport` numbers before anything is written: Written, one Not-written line per kind, the Georeferencing row and What this is), the system Save dialog with no overwrite prompt (an existing name is refused, nothing written), the four-step progress sheet while capture and export run on a worker thread off the UI (cooperative Cancel, the sheet closing only once the runner has finished), and the report (the banner, the balance line, Needs your attention with the coordinate-system fix and each replaced `GlobalId` with Select in model, Not written and Notices); it reuses the R097.e1 import screens (the runner, the progress sheet, the report and the §16.6 refusal shape) rather than copying them, and the `ifc_export_dialog` desktop suite (T1 to T8 against stand-in helpers, offscreen) passes on the native matrix ([implementation notes](decisions/0171-ifc-exchange-subset.md#implementation-notes-r097e2)). R097.e1/e2's screens were refactored by the exchange-screens refactor (#436) into the shared exchange runner, progress sheet, report and sheet builders (the IFC import's own shapes); the suites are unchanged. R097.f (the acceptance record, [verification/R097f-ifc-exchange.md](verification/R097f-ifc-exchange.md), with its [summary](verification/R097f-ifc-exchange.json)) has the verdict partial and is not yet accepted. Every check that a run can prove passes on the pinned image, except two items still open: the buildingSMART hosted validation, which is for the owner (so the export claim is conditional on it), and the native matrix, which runs on the pull request with the `full-ci` label ([PR #442](https://github.com/zygote55/sketchyup/pull/442)). The budgets are measured: the 100,000-face model at 5,000 bodies meets its 10 s budget, and the 9,996-body case misses it (11.1 to 11.8 s), as the record states. The support-matrix row, the user-guide section and the exchange-boundaries entry state the claims (import of `IFC2X3`, `IFC4` and `IFC4X3_ADD2`; export of `IFC4` only). **F04 is not delivered until R098 also completes and the M10 gate accepts the release.** **Track:** Interchange. **Scope:** F04. **UX:** —.

**Requires:** [R089](#r089), [R074](#r074); milestone gate rule above.

**Build:** Select an IFC library/schema subset with distribution review; map supported hierarchy, properties and geometry with a fidelity report. Limit claims to demonstrated import/export directions.

**Verify:** Named fixtures preserve claimed units, hierarchy and properties; unsupported entities are reported, and converted geometry remains inspectable.

<a id="r098"></a>

#### R098 — Deliver a documented STEP exchange subset

**Status:** Accepted (R098.h), 2026-10-28 ([R098.d record](verification/R098d-step-exchange.md), sections 9 to 12): E1 to E5, E7 and E8 pass after R098.e to R098.g (PRs #509 to #511); E6 passes for the refusals and stops, and restart-and-exclude is deferred to 1.5 (owner decision 7); the missed import and export speeds are documented limits (owner decision 8); the export budget is the largest model a document can hold, 23 s (owner decision 13). R098.i ([PR #522](https://github.com/zygote55/sketchyup/pull/522)) builds the restart-and-exclude that decision 7 deferred to 1.5. R098.j (section 14 of the record) speeds up the STEP conversion: the import with a new native file takes 10.2 s and the export 10.0 s, both still over budget and accepted under owner decision 8. R098.k (section 15 of the record) builds the STEP entity cap that 1.5 follow-up 7 asked for, refused before any transfer, and keeps one tessellation thread: parallel meshing gives identical output and no speed-up on the 100-sphere model. Design accepted ([ADR 0172](decisions/0172-step-exchange-subset.md), owner decisions approved 2026-10-23). The R098.a skeleton is delivered in #427: the worker's `--probe-step` (a hand-written ISO-10303-21 header scan plus the OCCT `STEPControl_Reader` model read and the write round trip in the default schema and the AP242 option), `--write-step` (the section 7 corpus) and `--import-step` (the section 5 metadata, the section 2 unit policy and the refusals); the private set gains 11 libraries (17.6 MiB, the 26-library closure now taken from the worker's own `DT_NEEDED` as well, and the X11/font `depends` of `TKV3d`), the fixtures and the verify-script update are in place (AP242 settles at part 442; [implementation notes](decisions/0172-step-exchange-subset.md#implementation-notes-r098a-skeleton-2026-10-23)); R098.a2 delivers the tessellation and the conversion package (the worker's `--import-step --output`: the `BRepMesh` tessellation at the section 3 defaults and the per-file options, the section 5 unit policy with the declared-unit-authoritative conversion to metres, one mesh per transferred solid under one `IfcStepAssembly` root with the section 6 triangle caps and the refusals, the budgets measured and the 64 MiB parse budget's miss recorded; [implementation notes](decisions/0172-step-exchange-subset.md#implementation-notes-r098a2-2026-10-24)); R098.a3 delivers the application side (the STEP runner with the application's own source checks, `sketchyup-cli --import-step` and File › Import STEP… on the R097.e1 screens; [implementation notes](decisions/0172-step-exchange-subset.md#implementation-notes-r098a3-2026-10-25)); R098.b delivers the section 4 mapping and the worker's `--import-step` rlimit options its runner passes (the package gains the assembly/instance tree — the XDE product structure, the shared-mesh design with the placement as the node transform — the name, colour, layer, tag and provenance mapping, the `STEP` tag family, the `Import STEP` label and the STEP notice wordings; [implementation notes](decisions/0172-step-exchange-subset.md#implementation-notes-r098b-2026-10-25)); the exchange-screens refactor (#436) moves the STEP import screens onto the shared runner, progress sheet, report and sheet builders ([implementation notes](decisions/0172-step-exchange-subset.md#implementation-notes-exchange-screens-refactor-2026-10-25)); R098.c delivers the export: `sketchyup-ifc-worker --export-step` (AP214 DIS by default, AP203 as the option, AP242 refused, millimetres, through the XDE writer, with the assemblies, the instances, the names, the colours, the layers and the hidden state), `exportStepFile`, `sketchyup-cli --export-step`, and the E5 round trip; the 1,000,000-triangle budget is measured and not met (the export is refused above 256 MiB for unshared faces); R098.c2 delivers File › Export STEP… on the shared exchange screens: the plan dialog (the schema choice, the written and not-written lines, the size note above 250,000 triangles), the system Save dialog, the progress sheet on a worker thread, the report and the refusals ([implementation notes](decisions/0172-step-exchange-subset.md#implementation-notes-r098c2-2026-10-25)); R098.d delivers the hardening and the publication: the STEP fixture corpus is final (the origin and licence of each file, and which are generated and which hand-written), the packaging carries `share/doc/sketchyup/STEP-SOURCE.txt` and checks the STEP toolkits, the path map selects the IFC job for the STEP sources, fixtures and tests, the acceptance record ([R098d](verification/R098d-step-exchange.md)) runs E1 to E8 and measures every §6 budget (the misses stay recorded for the owner), and the user guide, the support matrix and the exchange boundaries state the loss of editability and the limits ([implementation notes](decisions/0172-step-exchange-subset.md#implementation-notes-r098d-2026-10-25)). **F04 needs the M10 gate**: the STEP row is part of the 1.4.0 group, which is gated as one release, like F01 to F03. The [R098 record](verification/R098d-step-exchange.md) is partly met: E3, E5 and E7 pass in full; E1, E2, E4, E6 and E8 are partial; three budgets are missed and await the owner's decision. **Track:** Interchange. **Scope:** F04. **UX:** —.

**Requires:** [R089](#r089), [R073](#r073); milestone gate rule above.

**Build:** Select a STEP adapter and define tessellation/solid conversion policy, units and supported directions; explain loss of parametric/NURBS editability.

**Verify:** Known solids meet dimensional/tessellation error tolerances; invalid or unsupported surfaces are reported without silently changing scale.

<a id="r099"></a>

#### R099 — Add camera paths and batch presentation output

**Status:** Accepted (R099.e). The acceptance record ([R099.e](verification/R099e-presentation.md), [summary](verification/R099e-presentation.json), 2026-10-27, updated 2026-10-28) first found the Verify line partly met: frame count and timing match, and cancellation works on real Blender. The camera poses are pinned at the planner, not per frame in the batch, and there is no unrelated-job fixture. **Updated 2026-10-28:** the Verify line holds, and every §6 row holds, two as amended by the parent (P4, the schema row names the released readers' refusal wording; P5, the determinism row names the per-frame fields compared). [PR #501](https://github.com/zygote55/sketchyup/pull/501) (R099.e2) fixed O6 and added the unrelated-job, destroy-the-capture and undo checks; R099.e3 ([PR #506](https://github.com/zygote55/sketchyup/pull/506), merged 2026-10-28) adds the rendered camera (within 1 µm on real Blender), the render queue fix and the MPEG-4 refusal text. Owner decisions 2 to 5 are carried to the 1.4.0 release decisions, and the live version-6 assistant run is the corpus run at the 1.4.0 RC. The 2026-10-27 findings follow. Of the ten §5 rows, nine pass; batch capture failed there (1,747 ms p95 against 500 ms) and meets the budget after [PR #500](https://github.com/zygote55/sketchyup/pull/500) (p95 160 to 183 ms: the encoder no longer builds a terrain tile's JSON that it then discards; the bytes are unchanged) and the per-frame preparation row cannot be frozen, because the row it cites has no number. A changed Blender refused Start with the wrong reason; that defect is fixed in PR #501. The owner decides the remaining findings ([the record's §8](verification/R099e-presentation.md#8-owner-decisions)); [ADR 0173](decisions/0173-camera-paths-batch-output.md) gives the measured values. Slices: R099.a (records and schema 30) merged in [PR #446](https://github.com/zygote55/sketchyup/pull/446); R099.b (the job store, the one-capture batch engine and `--export-presentation`) in [PR #448](https://github.com/zygote55/sketchyup/pull/448); R099.c (video, the camera path, render preset and presentation commands, and the re-pinned assistant surface) in [PR #449](https://github.com/zygote55/sketchyup/pull/449); R099.d1 (the engine and worker for the UI) in [PR #473](https://github.com/zygote55/sketchyup/pull/473); R099.d2 (the Presentations dialog) in [PR #475](https://github.com/zygote55/sketchyup/pull/475); R099.d3 (the batch dialog, Jobs rows, results and quit prompt) in [PR #484](https://github.com/zygote55/sketchyup/pull/484). Implementation notes for each slice are in [ADR 0173](decisions/0173-camera-paths-batch-output.md). **Owner decisions for 1.4.0 (2026-10-28):** the per-frame preparation budget is 1 s at the 95th percentile (measured 323 ms, so it passes); the whole-batch projection of about 3.4 hours is accepted, with no full run; a 250,000-triangle terrain is not rendered or batched, and the limits stay until 1.5; the 512 KiB and 256 KiB byte budgets are dropped and the count limits stay, but the code still enforces the byte budgets, so dropping them needs a code change ([ADR 0173](decisions/0173-camera-paths-batch-output.md), Implementation notes (1.4.0 owner decisions, 2026-10-28)). Design accepted ([ADR 0173](decisions/0173-camera-paths-batch-output.md), owner decisions approved 2026-10-23). **Track:** Rendering. **Scope:** F05. **UX:** [UX_DESIGN §17](UX_DESIGN.md#17-presentation-batches) (approved by the owner on 2026-10-27). **R099.f (2026-10-29):** a 250,000-triangle terrain and a 20,000-body capture now render; the 20,000-body limit stays, since its preparation is over the 1 s budget ([R099e section 12](verification/R099e-presentation.md#12-r099f-render-limits-for-terrains-and-large-captures)).

**Requires:** [R089](#r089), [R072](#r072), [R070](#r070); milestone gate rule above.

**Build:** Add named camera paths, easing/timing and repeatable batch output across scenes/render presets. Retain immutable snapshot provenance.

**Verify:** Frame count/timing and camera poses match fixtures; cancellation/retry handles partial output without replacing unrelated jobs.

<a id="r100"></a>

#### R100 — Add custom styles and richer asset authoring

**Status:** Accepted (R100.g). The acceptance record ([R100.g](verification/R100g-custom-styles-assets.md), [summary](verification/R100g-custom-styles-assets.json), 2026-10-28) finds the Verify line and every ADR 0174 §10 check passing, with the native matrix from PR #490's full tier and the sanitizers and fuzzing of §5. The §9 budgets are measured and frozen: the style apply is marginal, the import's time holds but its progress and cancel are not built, and the desktop catalog dialog stalled the UI thread for 2.1 s per selection on a 128 MiB catalog (findings F-1 to F-7 of the record's §8). F-1 and F-3 are fixed by [PR #504](https://github.com/zygote55/sketchyup/pull/504) (merged 2026-10-28): about 0.1 s per selection and a 0.5 GB process peak. F06 is released only through the M10 gate. R100.i ([PR #521](https://github.com/zygote55/sketchyup/pull/521)) builds the catalog insert's progress sheet and Cancel: the insert runs off the UI thread, and Cancel changes nothing (ADR 0174 §9 row 4; the R100.g record's F-2 is fixed). Slices: R100.a (the optional edge stroke, schema 31 with `edge-styles-v1`, the `.sketchystyle` envelope, `style.apply` and the `style.export` query) is merged in [PR #457](https://github.com/zygote55/sketchyup/pull/457); R100.c (the `.sketchycat` catalog format and `catalog.list`) in [PR #456](https://github.com/zygote55/sketchyup/pull/456); R100.d (the catalog library reference, `catalog.import`, `catalog.export` and `catalog.library`; component-definition deduplication not done) in [PR #458](https://github.com/zygote55/sketchyup/pull/458); R100.e (the style and catalog CLI flags) in [PR #459](https://github.com/zygote55/sketchyup/pull/459). See the ADR 0174 implementation notes. R100.b (textured presets: the fifteen signed-off presets under Textured in the New material dialog, with the embedded CC0 and generated textures) is merged in [PR #477](https://github.com/zygote55/sketchyup/pull/477). R100.f1 (the edge stroke's per-control `document.style` edits, kept off the assistant's schemas, and its viewport drawing: dash, opacity, texture tiling and the missing-texture hatch) is merged in [PR #482](https://github.com/zygote55/sketchyup/pull/482). R100.b2 (the material texture size: each preset's tile size is stored with its material, schema 33 with `material-texture-size-v1`, after R107.a's schema 32; the commands, the catalogs and the `.skp` import; see the ADR 0174 R100.b2 implementation notes) is merged in [PR #485](https://github.com/zygote55/sketchyup/pull/485). R100.f3 (the Asset catalogs dialog, its missing-dependency report and Export asset catalog, per §18.5 to §18.7) is merged in [PR #488](https://github.com/zygote55/sketchyup/pull/488); R100.f2 (the Styles tab's Edge stroke and Style library sections, File > Import style… and File > Export style…, and the dotted-edge measurement) is merged in [PR #490](https://github.com/zygote55/sketchyup/pull/490) (ADR 0174, implementation notes R100.f2); R100.g (the acceptance record) is in its ADR 0174 implementation notes (R100.g). R100.h (1.5 follow-up 3: **Save report…** in the asset catalog report, the solid, hatched and cross-hatched accounting bar, and the "Nothing was saved." refusal wording) is in [PR #520](https://github.com/zygote55/sketchyup/pull/520). **Owner decisions for 1.4.0 (2026-10-28):** the catalog import's progress and Cancel are planned for 1.5 (a 128 MiB catalog imports in about 0.6 s today), and the Styles UX gaps are accepted for 1.4.0 and fixed in 1.5 ([ADR 0174](decisions/0174-custom-styles-asset-authoring.md), Implementation notes (R100.g)). Design accepted ([ADR 0174](decisions/0174-custom-styles-asset-authoring.md), owner decisions approved 2026-10-23). **Track:** Desktop. **Scope:** F06. **UX:** [UX_DESIGN §18](UX_DESIGN.md#18-styles-edge-strokes-and-asset-catalogs) (approved by the owner on 2026-10-27).

**Requires:** [R089](#r089), [R062](#r062), [R079](#r079); milestone gate rule above.

**Build:** Add packaged edge styles, expanded material presets and authored asset catalogs with dependencies and distribution metadata.

**Verify:** A style/catalog relocates cleanly, preserves appearance and reports missing dependencies; assets are never substituted silently.

<a id="r101"></a>

#### R101 — Add quantities, reports and schedules

**Status:** Accepted (R101.f). The acceptance record ([R101.f](verification/R101f-quantities-reports.md), [summary](verification/R101f-quantities-reports.json), 2026-10-27) finds V1–V12 passing. The large-model test `quantities_large_input_tests` shows the UI never stopping for more than 26 ms locally (50 ms in CI) while the run computes, the section adding 13 to 38 ms locally (156 ms in CI) to an edit, and Cancel within 100 ms (11 to 65 ms locally, 51 ms in CI; Debug); an edit's own synchronous work on that model (0.30 to 0.85 s) is outside R101 and carried as the record's finding 22. The §12 panel re-run budget is met, marginal (p95 at most 985 ms in six of seven series). The parent decided the record's §8 items 2 to 8, and item 1 by measurement, on 2026-10-27; the owner can reopen them ([the record's §8](verification/R101f-quantities-reports.md#8-owner-decisions); the design is [ADR 0175](decisions/0175-quantities-reports-schedules.md), accepted 2026-10-23). Slices R101.a–f; R101.a (merged, #450): the report engine, the request model with its refusals, the counting pass (§2), units, precision and the revision stamp, the session `report.run` query kept off the assistant, and the Q1–Q4 fixtures with checks V1–V4, V6, V8 and V9 (ADR 0175 §1–§4, §11; implementation notes R101.a). R101.b (merged, #452): the CSV file of record and the JSON form (§6), `sketchyup-cli --report` without the schedule flags (§8), the quantities-a fixture with hash-pinned goldens (V10), the CLI and session parity (V12), and the budgets of §12 confirmed in a Release build on quantities-b (implementation notes R101.b). R101.c (merged, #453): the user-level schedule store keyed by document identity (§7, option b), save, describe and delete with the identity guard and the stale-ID refusal, no document schema change (V11), the flags `--schedule`, `--list-schedules`, `--save-schedule` and `--delete-schedule` (§8), and the session `report.schedule` kept off the assistant (implementation notes R101.c). R101.d (merged, #455): `report.run` and `report.schedule` on MCP under their registry names, with no `reports.*` alias, parity with the session, the refusals, store isolation, and the assistant still off (ADR 0175 §9; implementation notes R101.d). R101.e1 (#478, merged): the engine, schedule-store and command support the Quantities panel needs, with no UI: progress and cancel (the cancel latency and the re-run measured against their budgets), schedule rename and update with the pinned precision, body IDs on invalid rows in the session, the selection file export, and the shared "Not a solid" words (ADR 0175 §12; implementation notes R101.e1). R101.e2 (#480, merged): the Quantities Tray section with its off-thread runs and Cancel, the invalid list, schedules, the CSV and JSON exports, refusals, and the audited dialogs (UX_DESIGN §19; implementation notes R101.e2). R101.f (the acceptance record, 2026-10-27, PR #489) adds the V7 large-model test `quantities_large_input_tests` (fast tier, X11 1×, offscreen); its checks and measured budgets are in [verification/R101f-quantities-reports.md](verification/R101f-quantities-reports.md) (implementation notes R101.f). **Track:** Automation. **Scope:** F07. **UX:** [UX_DESIGN §19](UX_DESIGN.md#19-quantities-and-schedules) (approved by the owner on 2026-10-27).

**Requires:** [R089](#r089), [R060](#r060); milestone gate rule above.

**Build:** Build configurable component/material counts, areas/volumes and CSV/tabular reports from document semantics. Include units, filters and source revision.

**Verify:** Shared components, hidden content and nested transforms follow explicit counting rules; geometry edits update totals and invalid solids are not counted as known volumes.

<a id="r102"></a>

#### R102 — Deliver SKP support only after feasibility passes

**Status:** Accepted (R102.e), on the narrowed claim (owner decision 11, 2026-10-28). The acceptance record ([R102.e](verification/R102e-skp-import.md), [summary](verification/R102e-skp-import.json), 2026-10-28) finds every check that ran passing, and R102.f ([PR #513](https://github.com/zygote55/sketchyup/pull/513)) closes or narrows its findings; S5 (textures against a SketchUp screenshot) and the real-file matrix stay open, and the claim is "SketchUp 2024 files import; one 2024 model was tested; other 2021-and-later versions use the same container and are untested; 2013 to 2020 files are best effort, tested only with synthetic files." Design accepted ([ADR 0176](decisions/0176-skp-import.md), owner decisions approved 2026-10-25): import only, through the MIT-licensed OpenSKP C++ reader (owner-chosen 2026-10-25) in a sandboxed `sketchyup-skp-worker` helper, mapped to native faces with holes, components, tags and textured materials. Export stays unsupported. Slices R102.a–d; R102.a merged (#435); R102.b merged (#437): the mapping of the decoded package to a native document ([ADR 0176](decisions/0176-skp-import.md) §4, implementation notes R102.b); R102.c merged (#439): File › Import .skp file… with its progress, report, refusals and availability sheets, and `sketchyup-cli --import-skp` ([ADR 0176](decisions/0176-skp-import.md) §9, implementation notes R102.c); R102.d ([PR #441](https://github.com/zygote55/sketchyup/pull/441), merged 2026-10-25): the helper's notices and source record, the linkage check, the sanitizer and fuzz lines, the user guide page and the support-matrix row, and the OpenSKP pin re-checked against upstream issue #442 and not moved ([ADR 0176](decisions/0176-skp-import.md) §9, implementation notes R102.d). R102 is delivered in slices a to d: SketchUp (.skp) import only, with no export, which is what C01 claims. D-070, a test sampling flake in the import dialog suite found at the 1.4.0 RC1 full tier, is fixed in PR #519 (test only; the import is unchanged). **Track:** Interchange. **Scope:** C01. **UX:** —.

**Requires:** [R089](#r089), [R005](#r005); milestone gate rule above.

**Build:** If the early investigation passes, implement the agreed reader/writer directions and version subset with preserved geometry/hierarchy/materials where supported. Otherwise publish the blocker and supported conversion workflow.

**Verify:** The tested file/version matrix and per-feature losses substantiate every compatibility claim; an investigation or converter alone cannot mark native read/write supported.

<a id="r103"></a>

#### R103 — Investigate and conditionally implement Ruby extension compatibility

**Status:** Deferred indefinitely by the owner on 2026-10-27 ([ADR 0177](decisions/0177-ruby-extension-feasibility.md), accepted: not viable for 1.x; C02 stays unsupported). **Track:** Automation. **Scope:** C02. **UX:** —.

**Requires:** [R089](#r089), [R080](#r080); milestone gate rule above.

**Build:** Inventory target extensions and required runtime/APIs; publish feasibility and isolation design first. If viable, add an explicitly bounded compatibility layer with representative extension fixtures.

**Verify:** Each supported extension runs its documented workflows without bypassing transactions; unsupported APIs are explicit. A new native extension API is not evidence of Ruby compatibility.

<a id="r104"></a>

#### R104 — Investigate Dynamic and Live Component interoperability

**Status:** Design accepted ([ADR 0178](decisions/0178-dynamic-live-component-feasibility.md), owner decisions 1–5, 7 and 9 approved 2026-10-27). R104.a (Dynamic Component attributes read as read-only metadata, with self-authored fixtures), R104.c (no-network test; no Live Component is labelled, because the file does not mark one) and R104.d (the public wording) are merged in [PR #474](https://github.com/zygote55/sketchyup/pull/474) (2026-10-27). Formula mapping (R104.b) is deferred indefinitely. **Delivered part in 1.4.0 (owner decision 12, 2026-10-28):** R104.a ships in 1.4.0, with the no-network check and wording of R104.c and R104.d; its attributes are read as read-only properties, no formulas are evaluated, and it is tested on synthetic files only. R104.b is not in 1.4.0. **Track:** Interchange. **Scope:** C03. **UX:** —.

**Requires:** [R094](#r094), [R102](#r102); milestone gate rule above.

**Build:** Research stored formats, formula semantics and service dependencies separately. Implement only evidenced subsets, or document remaining gaps against native configurable assemblies.

**Verify:** Representative source assets retain claimed parameter/update behavior; offline and service-dependent cases are distinguished and no proprietary service is assumed available.

<a id="r105"></a>

#### R105 — Investigate supported hosted asset access

**Status:** Design accepted ([ADR 0179](decisions/0179-hosted-asset-access-feasibility.md), owner decisions 2026-10-27): user-mediated downloads only for 1.x (R105.a: the user guide page and named refusals for `.zip`, `.dae`, `.usdz` and `.fbx`) merged in [PR #476](https://github.com/zygote55/sketchyup/pull/476), with no network code ([implementation notes](decisions/0179-hosted-asset-access-feasibility.md#implementation-notes-r105a)); the Poly Haven CC0 adapter and its cache (R105.b, R105.c) approved as design only, after 1.x; Sketchfab (R105.d) deferred; network stance N1–N9 adopted. **Delivered part in 1.4.0 (owner decision 12, 2026-10-28):** R105.a ships in 1.4.0 (the user-guide page and the named refusals); R105.b to R105.d are not in 1.4.0. **Track:** Interchange. **Scope:** C04. **UX:** —.

**Requires:** [R089](#r089), [R079](#r079); milestone gate rule above.

**Build:** Confirm supported access/authentication, asset permissions, distribution and cache behavior before adding a hosted catalog adapter. Keep the local library independent.

**Verify:** If viable, exercise sign-in, denied access, import losses and offline cache; otherwise document supported user-mediated downloads without claiming service integration.

<a id="r106"></a>

#### R106 — Deliver DWG support only after feasibility passes

**Status:** Deferred indefinitely by the owner on 2026-10-27 ([ADR 0180](decisions/0180-dwg-feasibility.md), accepted: DWG import not needed; DWG stays unsupported, DXF unchanged). **Track:** Interchange. **Scope:** C05. **UX:** —.

**Requires:** [R089](#r089), [R005](#r005), [R077](#r077); milestone gate rule above.

**Build:** Implement only the agreed library, versions and import/export subset after a supported Linux distribution path exists. Preserve the distinct DXF feature report.

**Verify:** Known drawings verify units, supported entities and layers; unsupported records are reported and tests distinguish DWG support from a DXF conversion workaround.

<a id="r107"></a>

#### R107 — Investigate and conditionally add maps/geolocation services

**Status:** Design accepted ([ADR 0181](decisions/0181-maps-geolocation-feasibility.md), owner 2026-10-27). Merged, and shipped in [SketchyUp 1.5.0](RELEASE_NOTES.md#150) except where noted: R107.a (offline WGS84 and UTM coordinates, the site's geographic record at schema 32, [PR #483](https://github.com/zygote55/sketchyup/pull/483)), shipped in 1.4.0; R107.b1 (the bounded GeoTIFF reader for the 3DEP and GLO-30 subset, the UTM window import as a terrain with its source record at schema 34, and the `--import-terrain` GeoTIFF options, [PR #529](https://github.com/zygote55/sketchyup/pull/529)); R107.b1.1 (LZW decoding, [PR #530](https://github.com/zygote55/sketchyup/pull/530)); R107.b1.2 (the reduced-resolution overview images of a 3DEP tile are skipped, [PR #531](https://github.com/zygote55/sketchyup/pull/531)); R107.b3 (the engine of the desktop import, [PR #534](https://github.com/zygote55/sketchyup/pull/534)); R107.b4 (the GeoTIFF page of the terrain import dialog, [UX §20](UX_DESIGN.md#20-terrain-from-a-downloaded-elevation-file-desktop), [PR #536](https://github.com/zygote55/sketchyup/pull/536)); R107.c1 (the DEM notice in the GLB, OBJ, DXF, STL, IFC and presentation manifest exports, [PR #533](https://github.com/zygote55/sketchyup/pull/533)); R107.c2 (the visible credits on PDF sheets, measured PDF and SVG drawings and presentation frames, [PR #535](https://github.com/zygote55/sketchyup/pull/535)); and R107.e (the user-guide page, the support-matrix row and the non-affiliation wording, [PR #537](https://github.com/zygote55/sketchyup/pull/537)). The dialog's link to the user-guide page ([PR #538](https://github.com/zygote55/sketchyup/pull/538)) also shipped in 1.5.0. Not in 1.5.0: R107.b2 (orthophoto placement, optional) and R107.d (Nominatim geocoding, held). SCOPE C06 stays Investigate until R107.d is accepted ([ADR 0181](decisions/0181-maps-geolocation-feasibility.md) §11). **Track:** Interchange. **Scope:** C06. **UX:** —. R107.c1 (the DEM notice in the GLB, OBJ, DXF, STL, IFC and presentation manifest exports, with the visible credits left to R107.c2) is merged in [PR #533](https://github.com/zygote55/sketchyup/pull/533) (ADR 0181 implementation notes R107.c1). R107.b3 (PR #534) builds its engine side (the path-based GeoTIFF import, the file's facts, the room-aware spacing, the zero-offset refusal, the site's geographic record, the digest bound to the read, the refusal codes and the located voids; ADR 0181 implementation notes R107.b3); the dialog is R107.b4. R107.c2 (the visible credits: the PDF sheet's "Sources" line, the measured PDF and SVG credit, and the burned-in note on DEM frames) is merged in [PR #535](https://github.com/zygote55/sketchyup/pull/535) (ADR 0181 implementation notes R107.c2). R107.b4 (the GeoTIFF page of the terrain import dialog, [UX_DESIGN §20](UX_DESIGN.md#20-terrain-from-a-downloaded-elevation-file-desktop)) is in [PR #536](https://github.com/zygote55/sketchyup/pull/536): the dialog reads the file in windows, the engine is unchanged, and the notes are in ADR 0181 (Implementation notes R107.b4). R107.e (the user-guide page, the support-matrix row and the non-affiliation wording) is merged in [PR #537](https://github.com/zygote55/sketchyup/pull/537). The dialog's "Open the user guide" link (UX §20.1, R107.b4 link) is merged in [PR #538](https://github.com/zygote55/sketchyup/pull/538); on 2026-10-31 the owner chose an in-app guide viewer for the form of the guide it opens (R107.e2, 1.6.0). The 1.6.0 items below are merged and shipped in [SketchyUp 1.6.0](https://github.com/zygote55/sketchyup/releases/tag/v1.6.0), released 2026-10-31, whose record is [verification/G-1.6.0.md](verification/G-1.6.0.md).

**1.6.0 plan (owner, 2026-10-31).** The owner scoped 1.6.0 to R107.b2 (a georeferenced orthophoto), the GeoTIFF follow-ups and the CI flake fixes (the flake row is in M10). The design is in [ADR 0181](decisions/0181-maps-geolocation-feasibility.md#r107b2-and-the-160-follow-ups-design-2026-10-31), in [UX §21](UX_DESIGN.md#21-orthophoto-as-a-georeferenced-reference-image-desktop) and [§22](UX_DESIGN.md#22-user-guide-viewer), and in the amendments to [§17.13](UX_DESIGN.md#1713-amendment-2026-10-31-the-frame-credit-checkbox) and [§20.1 and §20.2](UX_DESIGN.md#20-terrain-from-a-downloaded-elevation-file-desktop). The slices, in order: R107.e2's viewer (the in-app guide, which replaces the system-browser opener); R107.c3 (the frame credit in the camera view, and the burn-in checkbox); R107.b2.1 (the engine and CLI, with schema 35; [#545](https://github.com/zygote55/sketchyup/pull/545), merged for 1.6.0); R107.b2.2 (the desktop import); and R107.e2's guide text for the orthophoto and the checkbox, last. R107.e2's viewer is merged in [PR #546](https://github.com/zygote55/sketchyup/pull/546) and ships in 1.6.0. R107.c3 is merged in [PR #549](https://github.com/zygote55/sketchyup/pull/549) and ships in 1.6.0 (ADR 0181, Implementation notes (R107.c3)). R107.c3.1 (stills and animation frames burn a DEM notice only when the terrain is in the camera's view, as frames do) is merged in [PR #550](https://github.com/zygote55/sketchyup/pull/550) and ships in 1.6.0 (ADR 0181, Implementation notes (R107.c3.1)). R107.b2.2 (the desktop import, [UX §21](UX_DESIGN.md#21-orthophoto-as-a-georeferenced-reference-image-desktop)) is merged in [PR #551](https://github.com/zygote55/sketchyup/pull/551) and ships in 1.6.0 (ADR 0181, Implementation notes R107.b2.2). R107.e2's guide text (the orthophoto section, the batch checkbox and the support-matrix row) is merged in [PR #552](https://github.com/zygote55/sketchyup/pull/552) and ships in 1.6.0. The five R107.b2 owner decisions were taken on 2026-10-31 (ADR 0181, R107.b2 section).

**Requires:** [R089](#r089), [R067](#r067), [R095](#r095); milestone gate rule above.

**Build:** Choose supported data sources, coordinates, access/cost/attribution and caching rules. Add explicitly optional online lookup/import while retaining offline manual coordinates.

**Verify:** Denied access/offline use do not block modeling; tested source data aligns with local geometry and attribution survives applicable exports.

<a id="r108"></a>

#### R108 — Specify and prototype multi-user document collaboration

**Status:** Deferred indefinitely by the owner on 2026-10-27 ([ADR 0182](decisions/0182-collaboration-feasibility.md), accepted: concurrent editing is not needed; models are shared as files). **Track:** Core. **Scope:** C07. **UX:** —.

**Requires:** [R089](#r089), [R041](#r041); milestone gate rule above.

**Build:** First decide conflict/ownership semantics, identity, transport and service operations. Prototype concurrent edits and recovery before breaking production delivery into follow-up PRs; this item does not promise a complete hosted service.

**Verify:** Two-client fixtures demonstrate defined conflict handling, disconnection and recovery without lost updates; publish the feasibility decision and subsequent delivery scope before implementation claims.

<a id="r109"></a>

#### R109 — Sandbox the file-parsing helper processes

**Status:** Delivered (S0 to S6). The shared sandbox library (`src/sandbox/`, S0) and the `.skp` helper (S1) are merged in #481, after the refusal-code fix in #470. The IFC and STEP helper (S2) is merged in #487, with its use-after-free fix in #495 and its sanitizer-only `sched_yield` in #496. The text and extension helpers (S3, S4) are merged in #491. The Blender job (S5) is merged in #494. S6, the required `sandbox_available` check, the socket refusals as EPERM for every helper, the sanitized `sandbox_tests` and the closing records, is the PR that closes the row: #502. Design accepted ([ADR 0183](decisions/0183-helper-process-sandbox.md), owner decisions approved 2026-10-27), now implemented. **Track:** Core. **Scope:** — (hardening of shipped helpers). **UX:** —.

**Requires:** [R070](#r070), [R097](#r097), [R098](#r098), [R102](#r102); milestone gate rule above.

**Build:** A shared in-tree sandbox library (no new dependency): `PR_SET_NO_NEW_PRIVS`, a Landlock ruleset confined to the input and a private directory, and a raw seccomp-bpf allow-list with a kill default. Apply it, fail closed, in the SKP, IFC/STEP, text and extension workers and the Blender job (offline, private home, exec of its own binary only), including the developer probe modes. Report a sandbox kill as `sandboxViolation`, never as a crash to restart.

**Verify:** Each helper's committed fixtures produce output identical to an unsandboxed run; a sandboxed helper cannot open a socket, exec another program or read outside its directory; an unavailable layer refuses with a named reason; the required `sandbox_available` CI check passes on the runner images.

<a id="r110"></a>
#### R110 — Raise the unique geometry limits

**Status:** Delivered (in 1.7.0); implemented in PR #565. The owner approved the change and its numbers on 2026-11-01: vertices, faces and wires per document go from 100,000 to 300,000, and edges from 300,000 to 900,000. The native file bound rises to 256 MiB and the model chunk to 96 MiB, with no schema or document version change. The materialized limits and the per-body kernel limits are unchanged. The undo history budget rises from 64 MiB to 192 MiB. On 2026-11-01 the owner also limited one component definition to 200,000 vertices, faces and wires and 600,000 edges, so every component edit fits that budget, and raised the modeled worst-case memory ceiling from 3 GiB to 3.75 GiB. The worst case is 3.58 GiB with the measured excess, and about 3.72 GiB with the 150 MB hardware delta, under the 4 GiB job cap; hardware acceptance stays under the [ADR 0161](decisions/0161-m9-hardware-evidence-waiver.md) waiver. The measured record is [R082w v3](verification/R082w-memory-budget-v3.md). The v2 record under-counted the per-unique-vertex cost, and v3 says so.

**Requires:** [R082.gg](verification/R082gg-placement-limits.md) (the split of unique geometry from placements), [R082.w v2](verification/R082w-memory-budget-v2.md) (the calibration the new limits extend).

**Build:** `DocumentLimits::unique` and `NativeLimits` take the new values, with `static_assert`s that keep each unique value at or below its materialized value. The restatements follow the constants or state the new values: the capability output, the published contract (`docs/api/native-format-v1.json`, and the two outcome budgets in `transactions-v1.json` and `headless-session-v1.json`), the terrain explode budget, the copy array, the catalog payload, the automation model read and the documents. Per-body kernel limits and per-import caps are unchanged, and so are the staging, transaction and snapshot budgets. The undo history budget is `Document::historyLimit`, 192 MiB, and its refusal message states that number. A legacy raw JSON file keeps 128 MiB, as its own constant `NativeLimits::rawJsonBytes`. The in-process inline form keeps the 256 MiB file bound, because presentation capture and the native round-trip checks hold whole documents inline. One component definition's own members are limited to 200,000 vertices, faces and wires and 600,000 edges (`DocumentLimits::definition`, enforced in `validateComponentDefinitions`, which every stored definition reaches; the SKP and IFC importers apply it too), so one component edit fits the undo budget. The capability output reports the four new values.

**Verify:** `document_limits_tests` and `document_limits_io_tests` accept exactly 300,000 vertices, faces and wires and 900,000 edges, refuse one more on edit and on load with the D06 message naming the new maximum, and refuse a 96 MiB + 1 document chunk and a 256 MiB + 1 file before decoding. `unique_limits_acceptance` saves, reopens and re-saves a 300,000-vertex model byte for byte (35 MiB document chunk), takes a small scripted transaction, saves, and undoes it. It then moves all 150 loose bodies in one edit (charged 174.5 MiB, accepted and undone); refuses a 100-body whole-document transaction at the 128 MiB staging budget (261.4 MiB staged) and commits a 20-body one; accepts one member edit of a component of two closed 100,000-face spheres (183.1 MiB charged, undo and redo exact); and refuses the same edit with three spheres (300,000 faces) at 192 MiB. `unique_limits_benchmark` (manual, core only) and `real_model_benchmark` measured the families, the densest shape, a 89 MiB file and a 191 MiB history edit (R082w v3). The normal build and the touched suites pass. The sanitized run in the pinned image passes for the five limit and purge suites, with `unique_limits_acceptance` at a peak RSS of 3,977 MiB against the 4 GiB container cap (1,667 s).

<a id="r111"></a>

#### R111 — Remove unused definitions, materials and assets

**Status:** Delivered (in 1.7.0); PR #564. Scripting only; the desktop interface does not change. The rules are in [ADR 0005](decisions/0005-document-protocol.md#removing-unused-definitions-r111).

**Requires:** [ADR 0005](decisions/0005-document-protocol.md#implementation-notes-d-075) (the D-075 removals that these commands extend) and [ADR 0165](decisions/0165-constrained-component-parameters.md) (the library assembly identity).

**Build:** `component.delete_definition` removes one definition that nothing places, nests or identifies as a library assembly, and refuses any other with a named blocker. `document.purge_unused` removes every unused definition, then every unused material, then every unused asset, in one edit that a dry run reports without changing the document. Both are registered in the catalog, so they reach the session, transactions, MCP and the tool reference. The desktop assistant's allowlist omits them, as it omits `material.delete`. The API contracts are regenerated with the project's generators.

**Verify:** `purge_unused` on a synthetic mixed document (placed, library-assembly, nested and unused definitions; cascading materials and assets), with a dry run that leaves the saved bytes identical, undo and redo, a save and reopen, and a scripted session round trip; the `commands` and `components` suites; the assistant tool-surface baseline and the generator drift checks.

<a id="r112"></a>

#### R112 — Raise the read-snapshot and GLB visible-face limits

**Status:** Delivered (in 1.8.0). The work stopped once at the memory rule: with a GLB export on top of a loaded viewport, the modelled worst case is 3.99 GiB, over the 3.75 GiB ceiling of the time. On 2026-11-06 the owner raised the ceiling to 8 GiB ([R082w v4](verification/R082w-memory-budget-v4.md#the-owners-decision)), so the cap applies to every GLB export. The owner approved the numbers on 2026-11-06: the read-snapshot budget from 256 MiB to 512 MiB, and the GLB visible-face cap from 100,000 to 600,000 (the materialized face limit), with the manifest bound at 192 MiB. No file format, schema or document version changes. Decisions and numbers: [ADR 0005, R112](decisions/0005-document-protocol.md#r112-snapshot-and-glb-limits-180).

**Requires:** [R110](#r110) (the raised unique and materialized limits), [R082w v3](verification/R082w-memory-budget-v3.md) (the memory model and its ceiling), [ADR 0032](decisions/0032-glb-snapshots.md) (the export and its manifest).

**Build:** `Document::readSnapshotByteLimit` replaces the 256 MiB literal at all eleven sites, through `withinReadSnapshotBudget`; no refusal states a number. `glbVisibleFaceLimit` (600,000) replaces `visibleFaceLimit`; `exportGlb` takes the budget as an argument so that tests reach the refusal. `glbManifestByteLimit` is 192 MiB, and `blender_worker.py` states the same bound. The capability output reports `readSnapshotBytes` and `glbVisibleFaces`. Triangles (1,000,000), references (2,000,000), the binary (256 MiB), the JSON chunk (16 MiB) and the 20,000-body render snapshot are unchanged. Not changed: the file format, the 600,000 materialized limit, the 96 MiB model limit, the 256 MiB file limit, and the UV storage (left out of 1.8.0; [D-099](verification/R089a-defect-triage.md)).

**Verify:** `snapshot_glb_limits_acceptance` (new, slow core, 78 s, peak 1,539 MiB): 291,994 faces in 29 definitions, two catalog entries imported with a nested definition, validation, save and reopen byte for byte, scene records unchanged, a GLB export with everything visible whose visible triangles equal the triangulated faces; the budget helper accepts the charge and refuses one byte less; the cap accepts its visible count and refuses one face less by name, changes nothing, and hiding a body lowers the visible count. `glb_export_tests` (192 MiB refusal), `unique_limits_acceptance` (R110, passes), and the export, catalog, render, Blender and inspection suites pass. `snapshot_glb_limits_benchmark` (manual, core and I/O) and the CLI measured the synthetic models in the pinned image under the 4 GiB cap: the smooth worst case is 464.9 MiB with assets; a 600,000-face export takes 22.1 s and peaks at 1,326 MiB; validate, save and reopen take 7 to 66 s at 1,231 to 1,453 MiB; the export adds about 278 MiB above the loaded model. The textured and coloured variants exceed 512 MiB and their export refuses by name ([D-100](verification/R089a-defect-triage.md)). The generator checks match. Not measured: the desktop viewport, hardware (D-091 stays open), and the Blender path. The 1.8.0 release preparation exercises the PR contract and CI. At the preparation, the Debug build (the fast-tier flags) passed `snapshot_glb_limits_acceptance` in 576 s with a peak of 1,546 MiB, and `unique_limits_acceptance`, `command_tests` and the I/O suites passed (2026-11-06).

<a id="r113"></a>

#### R113 — Bring every file format up to the published model limits

**Status:** Delivered (in 1.9.0) ([PR #582](https://github.com/zygote55/sketchyup/pull/582)). Approved by the owner on 2026-11-07, after a comparison with SketchUp showed that formats refuse models within the published limits ([D-102](verification/R089a-defect-triage.md)). The branch `feat/r113-format-caps` implements it, and the measurements are in [R113](verification/R113-format-limits.md): exports take the materialized limits and imports the unique limits; a mesh over the one-body limit continues in another body; the `.skp` definition count is named and counted; the OBJ import's quadratic hot spot is fixed; the GLB triangle cap moves to 1,800,000, with the Blender worker's bound; the STEP output bound stays at 256 MiB, because a raised bound did not let the helper finish a model of 300,000 distinct faces. That and the undo budget's refusal of a large glTF import are [D-103](verification/R089a-defect-triage.md), still open.
**Requires:** [R110](#r110), [R112](#r112).

**Build:** OBJ, STL, glTF and DXF take their caps from the document limits instead of a literal of 100,000. Exports take the materialized limits. Imports take the unique limits. A mesh over the one-body limit (100,000 faces or vertices) imports as several bodies and the report says so, instead of being refused, and a `.skp` body does the same instead of losing faces. A glTF mesh is no longer charged twice against one budget. The STEP export's output bound follows the model limits if the helper can do it. A `.skp` file over 1,024 definitions gets a named result, not a generic validation failure. OBJ import stops being superlinear. Parser bounds that exist to stop hostile files stay, and are checked against the new sizes. No file format change.

**Verify:** a new acceptance test takes a model at the published limits through every export and through OBJ, STL and glTF imports, so that a format cap below the limits can't return unnoticed. The hostile-input tests and fuzz targets for the changed parsers still pass.

<a id="r114"></a>

#### R114 — Measure the model limits on real hardware

**Status:** Delivered (in 1.9.0) ([PR #583](https://github.com/zygote55/sketchyup/pull/583)). The owner approved using the GPU PC on 2026-11-07, and the measurements are recorded in [R114-hardware-limits](verification/R114-hardware-limits.md) (JSON beside it). Within the frame and edit budgets: 10,000 placements, 2.4 million unique faces, 512 MiB of textures; within the frame budget only: 800,000 faces in one body, 27 placements of a 176,000-face definition, 1,024 definitions. No product limit changes. The 300,000-face tier answers [D-091](verification/R089a-defect-triage.md), which it closes for the AMD GPU. The results also found [D-104 to D-107](verification/R089a-defect-triage.md), owned by R115, [R117](#r117) and [R118](#r118). Binary storage is not justified ([R116](#r116)).

**Requires:** nothing merged; it measures `main`.

**Build:** a private build on the GPU PC (RX 6800 XT, 22 GiB), using the benchmark-only limit scale, which product targets never define. It measures frame time, edit feedback, memory, video memory, open, save and export at today's limits and at 2, 4 and 8 times them, for repeated placements, dense definitions, unique geometry, a single dense body and textures.

**Verify:** a record under `docs/verification/` with the machine, driver, source revision and raw results, and a recommendation for each limit. No product limit changes in this entry.

<a id="r115"></a>

#### R115 — Raise the placed-face and texture limits

**Status:** Delivered (in 1.9.0) ([PR #585](https://github.com/zygote55/sketchyup/pull/585)), built on `feat/r115-raise-limits` (2026-11-07), with the review fixes of 2026-11-08. The raised values, the CI changes (the at-limit programs are manual, and CI checks the boundaries by counts or by a bound passed in), the sweep of every other literal, and the schema regeneration are in [R115](verification/R115-raised-limits.md). **The at-limit acceptance ran on the GPU PC on 2026-11-08** (the machine was idle at 04:03): cases 1 to 5 and the export and OBJ and STL import cases passed; the glTF import failed, refused by the component definition count (one definition per glTF mesh, 12,000 here); the STEP case and the Blender import of the GLB did not run. The open results are recorded as defects: the glTF refusal is [D-108](verification/R089a-defect-triage.md), the STEP case stays in [D-103](verification/R089a-defect-triage.md), and the time of large edits at these limits is [D-109](verification/R089a-defect-triage.md). [D-104](verification/R089a-defect-triage.md) is closed.

**Requires:** [R113](#r113), [R114](#r114).

<a id="r116"></a>

#### R116 — Binary geometry storage

**Status:** Not built. The owner agreed on 2026-11-07 to build it if the measurements justify it, and [R114](verification/R114-hardware-limits.md#binary-storage-r116) shows they do not. Geometry is stored as JSON in a chunk whose 96 MiB bound is a constant: the same format wrote and read a 258 MB model at 2.4 million faces, in 6 s, so [R115](#r115) raises the bound with no schema change. Reconsider this only if a measured open time or peak memory becomes what stops a model.

**Requires:** [R114](#r114).

<a id="r117"></a>

#### R117 — Fast edits on large models, and push/pull on large bodies

**Status:** Delivered (in 1.9.0) ([PR #584](https://github.com/zygote55/sketchyup/pull/584); [record](verification/R117-edit-path.md), JSON beside it). The edit path validates only what an edit changes: a placement move at 1,024 definitions takes 5 to 6 ms p95 on the GPU PC (was 268 ms), and a definition edit 14 ms (was 1,057 ms), so [D-107](verification/R089a-defect-triage.md)'s edit part is closed. Creation of definitions is still superlinear (1,024 take 6 to 8 s on the laptop, 4,096 take 118 s on the GPU PC), so the creation part stays open. The history charge counts each changed record once, which closes the charge part of [D-104](verification/R089a-defect-triage.md) (the budget part is R115's). Push/pull works on any body inside the one-body limit, with a near-linear coplanar check, which closes [D-106](verification/R089a-defect-triage.md). The count of definitions is 4,096, the largest tier measured within the 100 ms edit budget on the GPU PC (22 ms move and 59 ms definition-edit p95 at 4,096 with the product build); the next tier, 8,192, is projected above the budget and was not built.

**Requires:** [R114](#r114).

<a id="r118"></a>

#### R118 — Viewport textures past the decoded budget

**Status:** Delivered (in 1.9.0) ([PR #586](https://github.com/zygote55/sketchyup/pull/586)). Implemented, with laptop smoke runs only. The GPU PC measurement is not run: `sketchyup-gpu` was unreachable on 2026-11-08, and the RC's GPU PC run was waived by the owner on 2026-11-10, so [D-105](verification/R089a-defect-triage.md) is fixed in 1.9.0 without the 512 MiB case on the GPU PC ([record](verification/R118-viewport-textures.md), [G-1.9.0](verification/G-1.9.0.md)). The viewport held at most 128 MiB of decoded textures and 128 images, so a model inside the stored-texture limit showed placeholders: eight 2048 × 2048 images or two 4096 × 4096 images fill it ([D-105](verification/R089a-defect-triage.md), [R114](verification/R114-hardware-limits.md) item 8). R118 raises the budget and, past it, shows textures at a lower resolution instead of placeholders, so every texture inside the stored limit displays. Its measurement on the GPU PC at the stored-texture limit that [R115](#r115) sets is not yet made.

**Requires:** [R115](#r115).

<a id="r119"></a>

#### R119 — glTF meshes used by one node import as groups

**Status:** Delivered (in 1.9.0) ([PR #587](https://github.com/zygote55/sketchyup/pull/587)), without the at-limit import on the GPU PC, which the owner waived for the RC on 2026-11-10 ([record](verification/R119-gltf-meshes.md), JSON beside it; [G-1.9.0](verification/G-1.9.0.md)). The owner decided on 2026-11-08 that a glTF mesh used by one node imports as a plain group, and only a mesh used by several nodes becomes a component. So a GLB that SketchyUp exported from a model of more than 4,096 bodies imports again, since its bodies are not definitions ([D-108](verification/R089a-defect-triage.md)). A mesh used by several nodes is one component definition, counted against the 4,096 limit, which is named before anything is built.

**Requires:** [R115](#r115).

#### 1.5 follow-ups from the 1.4.0 decisions

Recorded 2026-10-28 from the owner's decisions on the 1.4.0 release documents. None of these is in 1.4.0. Each is a row for the 1.5 plan:

1. **Render limits for 250,000-triangle terrains** (owner decision 3): raise the GLB export's 100,000-face limit and the render snapshot's 20,000-body limit, so that such a terrain can be rendered and batched ([ADR 0173](decisions/0173-camera-paths-batch-output.md), R099.e §8 item 4). **Partly done** (R099.f, [R099e section 12](verification/R099e-presentation.md#12-r099f-render-limits-for-terrains-and-large-captures)): a 250,000-triangle terrain and a 20,000-body capture now export and render. The terrain counts against its own class, and the manifest bound is 128 MiB. The 20,000-body limit stays. Open: the terrain takes 3.7 s to prepare and the 20,000-body capture 1.7 s, over the 1 s per-frame row (an owner decision), and a 10,000-placement capture is still refused.
2. **Catalog import progress and Cancel** (R100.g OD-5, owner decision 5): the insert runs on a worker, with a progress sheet after a second and a Cancel that changes nothing before the edit is composed (a Cancel after that commits the insert); a 128 MiB catalog imports in about 0.35 s ([ADR 0174](decisions/0174-custom-styles-asset-authoring.md)). **Done:** [PR #521](https://github.com/zygote55/sketchyup/pull/521) (R100.i).
3. **Styles dialog gaps** (R100.g OD-11, owner decision 6): the **Save report…** button, the hatched usage bar and the "Save refused:" wording ([ADR 0174](decisions/0174-custom-styles-asset-authoring.md)). **Done:** [PR #520](https://github.com/zygote55/sketchyup/pull/520) (R100.h).
4. **STEP restart-and-exclude** (owner decision 7): a STEP file that crashes the helper is refused whole today ([ADR 0172](decisions/0172-step-exchange-subset.md)). **Done:** [PR #522](https://github.com/zygote55/sketchyup/pull/522) (R098.i).
5. **STEP conversion speed** (owner decision 8): **Partly done** (R098.j, [R098d section 14](verification/R098d-step-exchange.md#14-r098j-step-conversion-speed-2026-10-29)). The import of a 100-sphere model with a new native file takes 10.2 s against 10 s (was 14 s), and without a file 6.9 s, which meets its budget. The export of a 90,954-face model takes 10.0 s against 5 s (was 17 s), and its file is 100 MB, not 224 MB. Still open: the native save's round-trip check, the writer's cost per entity, and a tessellated export, which needs AP242 ([ADR 0172](decisions/0172-step-exchange-subset.md)).
6. **buildingSMART hosted validation of the IFC export** (owner decision 10): the owner runs the hosted service on the six export goldens. The export has passed the local rules only ([R097.f](verification/R097f-ifc-exchange.md)).
7. **A STEP entity cap and its geometry threads** (parent decision, 2026-10-28, R098.h): ADR 0172 §6 names a 2,000,000-entity cap and four geometry threads. The STEP import has no entity cap (the 128 MiB input limit and the helper's 4 GiB and 120 s limits bound a file), and the pinned OCCT build meshes on one thread ([R098.d](verification/R098d-step-exchange.md)). **Done:** [PR #525](https://github.com/zygote55/sketchyup/pull/525) (R098.k): the cap is built; the threads were measured and not built, since parallel meshing gives identical output and no speed-up on the 100-sphere model, so the STEP mode keeps one thread ([R098d section 15](verification/R098d-step-exchange.md#15-r098k-the-step-entity-cap-and-the-step-geometry-threads-2026-10-29), [ADR 0172](decisions/0172-step-exchange-subset.md) section 6).

<a id="post-190-roadmap"></a>

### M10 — Agent workflows and architectural editing

Proposed 2026-12-12, revised 2026-12-13, following [1.9.0](verification/G-1.9.0.md).
See the [build plan](BUILD_PLAN.md#post-190-plan) for the reference edit,
permissions, benchmark targets, patch freeze policy and deferrals, and
[scope matrix](SCOPE.md#post-190-scope) for acceptance. All versions below
(proposed 1.9.1 through 1.15) are proposals, not release commitments;
building-related groups (proposed 1.14 and 1.15) are conditioned on [R160](#r160)
format and geometry evidence. Local implementation and review do not imply a merged PR.
Use the [review contract](#pr-opening-and-review-contract) when starting a row.
Each heading is a suggested PR title. Higher PR numbers (`R152`–`R160`) are
stable decision, benchmark or conditional adapter entries that may be
prerequisites of lower-numbered implementation rows.

**Start with [R120](#r120).** Reproduce the offline audit and pin discovery
bytes and assistant schema hashes before changing behavior. Then run
[R121](#r121) and [R122](#r122) independently and close proposed 1.9.1 with
[R123](#r123). Start [R134](#r134)'s deterministic evaluation harness
immediately after [R120](#r120), independently of proposed 1.12, so compact
edit acceptance ([R130](#r130)) and the matched benchmark ([R156](#r156)) can
use it before proposed 1.10 closes.

| Proposed group | Scope and PRs | Parallel overlap | Join point |
| --- | --- | --- | --- |
| Proposed 1.9.1 (patch) | A09 · [R120–R123](#r120) | [R121](#r121) validation and [R122](#r122) labels after [R120](#r120) | [R123](#r123) walkthrough and client/version handshake matrix |
| Proposed 1.10 | A10–A11 · [R124–R133](#r124), [R152–R157](#r152) (uses early [R134](#r134)) | [R124](#r124)–[R126](#r126), [R134](#r134), [R152](#r152), [R154](#r154), [R155](#r155) in parallel after baseline/matrix | [R127](#r127) + [R152](#r152)/[R154](#r154)/[R155](#r155) → [R128](#r128) → [R153](#r153) (conditional), [R129](#r129), [R131](#r131), [R157](#r157) → [R130](#r130) → [R156](#r156) → [R132](#r132) → [R133](#r133) |
| Proposed 1.11 | F08 · [R144–R145](#r144) | Runs in parallel with any agent or architecture track | [R144](#r144) → [R145](#r145) (`R145.a` → `R145.b`), independently shippable |
| Proposed 1.12 | A12 · [R134–R136](#r134) | [R134](#r134) starts right after [R120](#r120); [R135](#r135) overlaps 1.10 client/skill work once [R127](#r127), [R134](#r134) and [R154](#r154) land | [R135](#r135) → [R136](#r136) (decoupled from [R133](#r133)) |
| Proposed 1.13 | A13–A14 · [R137–R143](#r137), [R158–R159](#r158) | [R158](#r158) headless render ADR and [R159](#r159) desktop lifecycle ADR in parallel after prerequisites | [R137](#r137)/[R138](#r138) → [R139](#r139) and [R140](#r140) → [R141](#r141), joined with [R142](#r142) at [R143](#r143) (decoupled from [R136](#r136)) |
| Proposed 1.14 (conditional on [R160](#r160)) | F09 · [R160](#r160), [R146–R148](#r146) | [R160](#r160) ADR & spike can start immediately on 1.9.0 in parallel with agent tracks | [R160](#r160) → [R146](#r146) (`a`–`c`) → [R147](#r147) (`a`–`b`) → [R148](#r148) (`a`–`b`) |
| Proposed 1.15 (conditional on [R160](#r160)/F09) | F10 · [R149–R151](#r149) | [R149](#r149) (`a`–`b`) and [R150](#r150) (`a`–`b`) proceed once [R148](#r148) lands | [R143](#r143), [R145](#r145), [R150](#r150) → [R151](#r151) |

**Integration rules and patch freeze policy.**
- **Land dependencies first.** Early fixtures, spikes and ADRs may overlap
  release groups; never merge a later group's runtime or schema changes into an
  earlier RC.
- **Separate patch and minor development.** The owner chose a standalone
  1.9.1 patch on 2026-12-13. Keep its schemas and format unchanged under
  [ADR 0162](decisions/0162-release-versioning.md). Develop 1.10 in isolation
  and keep its API and schema changes off `main` until the patch release
  branch is cut and frozen.
- **Track isolation and live provider rules.** No release gate may wait on a
  different track's new live provider integration (`R133 → R136` and
  `R136 → R143` are intentionally absent). Preserve fresh owner approval before
  any live provider run; never configure user clients or issue live network
  calls automatically.
- **Byte-pinned embedded assistant before [R135](#r135).** Preserve the
  [transaction contract](decisions/0025-transaction-dispatch.md) and existing
  full API. Keep new external operations, [R124](#r124)'s `terrain` kind enum
  and [R127](#r127)'s enriched descriptions/output schemas out of the embedded
  assistant via separate transport projections. Check `assistant_tool_surface`
  byte hashes pinned in [R120](#r120) on every registry change; [R135](#r135)–[R136](#r136)
  own the deliberate assistant schema and corpus updates.
- **M10 acceptance and governance.** For each proposed group, add its
  walkthrough and frozen inputs to [M10 acceptance](M10_ACCEPTANCE.md) before
  RC freeze. Every row in the group must pass. Record the RC, evidence and
  remaining limits in a separate verification record; a proposed version never
  authorizes a tag, publication, live provider run or client edit.

**First verification loop.** With a development build, run the focused suites
below, then add the row's new cases and installed-process replay. Keep the
provider offline for this loop. Repeat affected native workflows on the
[UX matrix](#ux-coverage-and-review-fixtures).

```sh
ctest --test-dir build/dev --output-on-failure -R '^(mcp|automation_audit|automation_session|transaction_dispatch|inspection|model_recipes|terrain_import|purge_unused|shipped_recipes|tool_reference_drift|assistant_tool_surface)$'
python3 scripts/generate-api-schemas.py --root . --cli build/dev/sketchyup-cli --app build/dev/sketchyup --check
```

### Proposed 1.9.1 · Diagnostics and early client tests (A09)

<a id="r120"></a>

#### R120 — Reproduce the automation audit, pin discovery bytes and assistant hashes

**Status:** [Reproduced locally](verification/R120-automation-audit.md). **Track:** Automation tests. **Scope:** A09. **UX:** —.

**Requires:** [R042](#r042), [R043](#r043), [R081](#r081).

**Build:** Drive the installed CLI from a temporary directory. Reuse the shipped room, terrain DEM and an unused swatch. Capture compact requests, wire sizes, normalized responses and saved-model checks for script, session and MCP. Record the exact pinned headless MCP `tools/list` request, request ID, protocol version and LF-terminated byte count (audit baseline 242,040 bytes), plus the pinned 1.9.0 embedded assistant schema/surface SHA-256 hashes (`assistant_tool_surface`). Add offline protocol/handshake probes (including `initialize` vs `server/discover`) without editing client configs or making live network calls. Separate known 1.9.0 limitations from passing conformance tests.

**Verify:** Reproduce the two failed preflights, terrain filter, labels and five ambiguous errors offline. Record the audit baseline of 67 headless tools, 56 fallback descriptions, zero output schemas, exact discovery bytes and pinned assistant hashes; do not freeze deficiencies as requirements. Verify the successful resize, abort, stale revision, duplicate commit and saved copy without modifying the input.

<a id="r121"></a>

#### R121 — Report the failing field in a command or nested query

**Status:** [Implemented locally](verification/R123-local-diagnostics.md). **Track:** Validation. **Scope:** A09. **UX:** —.

**Requires:** [R120](#r120).

**Build:** In the shared validator, use the command or query discriminator to diagnose a failed union. Preserve strict validation, existing v1 error codes and v1 response shape verbatim so current clients do not break. Include the command index, JSON field path and permitted values or bounds in the diagnostic message without echoing arbitrary input.

**Verify:** Distinguish 1400 m width, definition scope, numeric body ID, unknown command and extra field while asserting exact v1 error codes and unchanged schemas. A missing nested target identifies its path. Correct each on the same untouched draft; existing valid scripts, schemas and pinned assistant hashes still pass.

<a id="r122"></a>

#### R122 — Preserve Window A and Window B instance labels

**Status:** [Implemented locally](verification/R123-local-diagnostics.md). **Track:** Recipes. **Scope:** A09. **UX:** —.

**Requires:** [R120](#r120), [R047](#r047).

**Build:** Give the first placement its own name after creating the shared definition in `model_recipes.cpp`. Preserve definition identity, slot metadata and previously saved names. Explicitly account for the visible `Window A`/`Window B` label change in affected golden fixtures and provider corpus input hashes/expectations without mutating already-saved legacy fixtures or expanding assistant schemas. Do not use labels as keys.

**Verify:** A recursive search finds one of each on new rooms before and after reload. Resize and adopt the old fixture labeled “Recipe window” without renaming it. Verify updated goldens, corpus input metadata and shared vs instance-only edits; confirm assistant tool schemas remain byte-pinned.

<a id="r123"></a>

#### R123 — Publish a tested connection walkthrough, real client handshake matrix and known limits

**Status:** [Walkthrough tested locally](verification/R123-local-diagnostics.md) and [client matrix recorded](verification/R123-client-handshakes.md). **Track:** Documentation and QA. **Scope:** A09. **UX:** —.

**Requires:** [R121](#r121), [R122](#r122).

**Build:** Update the agent and CLI guides with an actual stdio discovery exchange, version metadata, private outcomes setup and save/reconnect sequence. Produce an early real client/version handshake matrix targeting **Claude Code, Codex and Cursor** by recording observed handshake behavior, exact client versions, protocol versions and failures (such as initialize-only refusal under [ADR 0028](decisions/0028-local-mcp.md)) without assuming support or mutating user client configurations. Explain that the existing headless preset builds the core only, and document the script-only preflight workarounds and terrain filter limitation until R124–R125.

**Verify:** Replay the walkthrough examples with a clean installed CLI. Record exact tested client versions and observed handshake results (or explicitly record any unavailable client as untested, never assumed). Compare generated artifacts to the registry and verify zero patch-level schema, format or assistant-hash changes.

### Proposed 1.10 · External file agent (A10–A11)

[R134](#r134)'s deterministic evaluation harness (listed under proposed 1.12) starts immediately after [R120](#r120) and is required before compact edit acceptance ([R130](#r130)) and the matched benchmark gate ([R156](#r156)). Follow the [separate patch and minor development rule](#post-190-roadmap).

<a id="r124"></a>

#### R124 — Make terrain inspection a real read and filter terrain bodies

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Terrain and inspection. **Scope:** A10. **UX:** —.

**Requires:** [R120](#r120), [R095](#r095).

**Build:** Add a bounded read-only route for `terrain.inspect_source` through sessions and MCP. Share the script parser and report. Never inject edit history for a read. Add `terrain` to the external entity-kind filter through a separate transport projection so the embedded assistant's tool schemas stay byte-pinned before [R135](#r135). Keep the existing import command and transport limits.

**Verify:** Four XYZ points give the same extents and proposed origin as a script. Test malformed and oversized sources, no revision or history change, and exactly the terrain from [the DEM fixture](../tests/fixtures/terrain-dem-v34.sketchyup). Confirm `assistant_tool_surface` hashes match the [R120](#r120) baseline byte for byte.

<a id="r125"></a>

#### R125 — Separate the cleanup report from the purge edit

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Document and automation. **Scope:** A10. **UX:** —.

**Requires:** [R120](#r120), [R111](#r111).

**Build:** Expose a bounded unused-records query shared with `document.purge_unused`. Report names, IDs and counts even when empty. Keep actual removal an explicit revision-checked edit; direct no-op callers to the read path rather than manufacturing undo entries. Keep embedded assistant schemas unchanged via separate transport projection.

**Verify:** Match script dry-run results for an empty model and an unused swatch. Check dependencies, stale reads, an intervening new use, the removal receipt and one undo. A read alone never calls `prepareEdit`, and `assistant_tool_surface` hashes remain unchanged.

<a id="r126"></a>

#### R126 — Return resolvable document inventory and typed references

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Inspection. **Scope:** A11. **UX:** —.

**Requires:** [R120](#r120), [R040](#r040), [R099](#r099).

**Build:** Add paged document inventories for tags, materials, definitions, camera paths and render presets, including unused records. Resolve body IDs under the expected revision to complete typed references. Preserve canonical decimal IDs and distinguish document records from topology IDs.

**Verify:** Find an unused swatch and an existing preset without guessing IDs. Resolve a nested window including its ancestors; reject stale, foreign and deleted references. Test page boundaries and record sizes on a large fixture.

<a id="r127"></a>

#### R127 — Generate useful tool contracts, error output schemas and bounded full catalog

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Registry and CI. **Scope:** A10. **UX:** —.

**Requires:** [R124](#r124), [R125](#r125), [R126](#r126).

**Build:** Give each registry entry a purpose, units, defaults, effects, scope, result shape, error shape, example and supported bindings. Emit full MCP descriptions, success output schemas, structured error output schemas (`isError`) and reference tables through **separate transport projections** so embedded assistant schemas remain byte-pinned until [R135](#r135). Set and enforce an explicit byte/entry ceiling on the full MCP `tools/list` catalog well inside [ADR 0028](decisions/0028-local-mcp.md)'s 1 MiB response bound. Classify script-only and non-stageable forms explicitly; keep legacy inputs compatible and point invalid routes to their replacement.

**Verify:** Fail drift checks on a generic description, invalid example, unclassified binding or full-catalog ceiling breach. Give every advertised operation a positive process fixture or an explicit unmet precondition. Validate success outputs and `isError` error output schemas independently; test nested requests, installed artifacts and unchanged [R120](#r120) `assistant_tool_surface` hashes.

<a id="r152"></a>

#### R152 — Decide MCP client handshake compatibility and adapter boundary

**Status:** [Updated for the Cursor CLI handshake](decisions/0184-mcp-handshake-compatibility.md). **Track:** MCP and Architecture. **Scope:** A11. **UX:** —.

**Requires:** [R120](#r120), [R123](#r123).

**Build:** Review the real client/version handshake matrix (Claude Code, Codex, Cursor) recorded in [R120](#r120) and [R123](#r123) against [ADR 0028](decisions/0028-local-mcp.md) (`server/discover` vs legacy `initialize`). Commit an ADR deciding whether a versioned compatibility adapter is required, its exact protocol versions, negotiation boundaries, security/scope invariants and parity test requirements. Make no support promises for untested or incompatible clients.

**Verify:** Committed ADR cites concrete observed client versions and failure modes from [R123](#r123) and yields an unambiguous go/no-go decision for [R153](#r153). No runtime protocol claim is added before parity tests pass.

<a id="r154"></a>

#### R154 — Record authorization, catalog pagination and socket boundary ADR

**Status:** [Decision drafted](decisions/0185-mcp-authorization.md). **Track:** Architecture and Security. **Scope:** A10, A11. **UX:** —.

**Requires:** [R120](#r120).

**Build:** Commit an ADR before [R128](#r128) specifying: (a) grants set solely at launch flags (file sessions) or explicit native consent (desktop sessions), never escalated by tool discovery or client capabilities; (b) explicit bindings for `Inspect`, `Propose`, `Automate`, and separate image/save/export grants; (c) mandatory backend permission enforcement at dispatch including nested calls (`transaction.apply`, `transaction.inspect`, compound calls); (d) full vs compact catalog coexistence and surface separation; (e) exact pagination rules reconciled with [ADR 0028](decisions/0028-local-mcp.md)'s single-page catalog rule (specifying `tools/list` vs `tools.search`/`model.find` cursor behavior); and (f) the local socket threat boundary (user-private permissions, peer ownership, untrusted model/image data, no arbitrary paths/shell/credentials/network).

**Verify:** Committed ADR includes a permission matrix covering every operation class and nested call path, an explicit reconciliation or amendment to ADR 0028 pagination, and negative test cases to enforce in [R128](#r128), [R135](#r135), [R138](#r138) and [R140](#r140).

<a id="r155"></a>

#### R155 — Specify the compact modeling and draft publication contract

**Status:** [Decision drafted](decisions/0186-compact-modeling.md). **Track:** Transactions and MCP. **Scope:** A11. **UX:** —.

**Requires:** [R120](#r120), [R041](#r041), [R154](#r154).

**Build:** Commit a contract ADR before [R128](#r128) defining the compact modeling wire protocol over [ADR 0025](decisions/0025-transaction-dispatch.md): explicit draft start (`model.draft_begin`, never implicit on read); typed lazy validation plus edit/assert batches; intra-draft step references; monotonic `stageVersion` checks and `operationId` idempotent replay (`REQUEST_CONFLICT` on payload mismatch); strict separation between ephemeral target/draft handles (bound to session, document, revision and hierarchy, invalidated on disconnect/change/expiry) and durable publication `requestId` plus immutable `payloadHash` returned at seal (`model.preview`) before `model.commit`; and post-restart `model.status` and `model.reconcile` using explicit document scope and the durable outcome store ([ADR 0023](decisions/0023-durable-outcomes.md), [ADR 0024](decisions/0024-transaction-coordinator.md)).

**Verify:** Committed contract includes worked wire examples and state transitions for draft creation, batched edit+assert failure, step references, replay, seal, lost commit reply and post-restart reconciliation; confirms no silent rebase or post-restart recreation from raw commands.

<a id="r128"></a>

#### R128 — Offer a compact, permission-filtered MCP profile

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** MCP. **Scope:** A11. **UX:** —.

**Requires:** [R127](#r127), [R152](#r152), [R154](#r154), [R155](#r155).

**Build:** Implement the opt-in [compact profile](BUILD_PLAN.md#proposed-compact-interface) over the shared dispatcher per [R154](#r154) and [R155](#r155). Start with `model.summary`, `tools.search`, `tools.describe`, bounded inspection and structured machine-readable error paths with tested error output schemas. Load command schemas on demand. Enforce profile grants in the backend at dispatch including nested requests, not just in catalog filtering. Preserve the existing full server and ADR 0028 single-page/pagination contract as amended by [R154](#r154).

**Verify:** Measure all startup calls against the [≥80% discovery byte budget](BUILD_PLAN.md#how-to-measure-improvement) (≤48,408 B vs the R120 242,040 B baseline). Check pagination, unknown names, `isError` output schema validation and negative tests proving an `Inspect` client cannot mutate, write schedules, capture images, save or export—even through nested calls. Confirm `assistant_tool_surface` stays byte-pinned.

<a id="r153"></a>

#### R153 — Implement conditional versioned MCP handshake adapter

**Status:** [Released in 1.16.1 for Cursor CLI file stdio](decisions/0184-mcp-handshake-compatibility.md). **Track:** MCP. **Scope:** A11. **UX:** —.

**Requires:** [R152](#r152), [R128](#r128).

**Build:** Implemented **only if [R152](#r152) determines** that target clients (Claude Code, Codex, Cursor) require a versioned handshake compatibility adapter (such as legacy `initialize` negotiation) beyond [ADR 0028](decisions/0028-local-mcp.md). Isolate version negotiation in an explicit versioned adapter wrapping both full and compact profiles without weakening grants, bounds, document scope or error semantics. Make no promises for unverified protocol versions or clients. If [R152](#r152) finds no adapter is required, close this entry as Not required with a pointer to the ADR.

**Verify:** Full parity test suite demonstrating identical authorization, nested call enforcement, rate/size bounds, structured errors and discovery byte budgets across native and adapted handshakes, plus real installed-client replay for every claimed client/version. Unsupported versions still fail cleanly with actionable errors.

<a id="r129"></a>

#### R129 — Find targets by meaning and location

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Inspection and Outliner. **Scope:** A11. **UX:** §§4–5.

**Requires:** [R126](#r126), [R128](#r128).

**Build:** Support subtree, metadata role, kind, tag, material, definition, visibility and spatial bounds with an explicit coordinate frame. Return ranked candidates with reasons and ephemeral opaque handles bound to session, document, revision and hierarchy per [R155](#r155). Share the filters with Outliner search. Never infer a host from proximity alone.

**Verify:** Find the requested nested window after rotation and ID changes. Duplicate rooms return candidates; an ambiguous frame requires clarification. A stale handle after reparenting, edit or session close fails. Bound and measure traversal on a large hierarchy.

<a id="r130"></a>

#### R130 — Stage a measured edit through the compact profile

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Transactions. **Scope:** A11. **UX:** —.

**Requires:** [R128](#r128), [R129](#r129), [R134](#r134).

**Build:** Implement the full [R155](#r155) compact draft/seal/publish loop over existing transactions: explicit `model.draft_begin`, typed lazy validation + edit/assert batches (`model.create`, `model.modify`, `model.check`), intra-draft step references, `stageVersion` and `operationId` replay, sealing (`model.preview`) returning durable `requestId` + immutable `payloadHash` before `model.commit`, and post-restart `model.status` + `model.reconcile` using document scope and durable storage. Expose commit, status, reconcile and separately authorized save only to file automation (`Automate`).

**Verify:** Run the [window workflow](BUILD_PLAN.md#reference-workflow-and-authority) and [R134](#r134)'s deterministic ID-free harness via both compact and full profiles before acceptance. Compare geometry, undo and saved state, not allocated IDs. Reconcile a lost commit reply after process restart exactly once using `requestId` and `payloadHash`. Reject stale/cross-session ephemeral handles, invalid assertions, mismatched `operationId` retries and unauthorized nested edits.

<a id="r156"></a>

#### R156 — Run matched end-to-end compact vs full benchmark gate

**Status:** [Matched offline checks passed](verification/R156-file-agent.md). The [opt-in runner](../tests/agent_evaluation_v1/LIVE.md) is available. The owner excluded live model measurements from 1.16.1. No live comparison is claimed. **Track:** Evaluation and QA. **Scope:** A11. **UX:** —.

**Requires:** [R130](#r130), [R134](#r134).

**Build:** Build and run an early matched end-to-end benchmark comparing compact vs full profiles on like-for-like fixtures, prompts, clients, models and permissions using [R134](#r134)'s frozen ID-free tasks. Evaluate the four proposed reduction targets — **≥80% discovery wire bytes**, **≥50% reported tokens**, **≥30% tool calls** and **≥30% latency** — with a realistic gate methodology: hard deterministic gates on discovery bytes, local dispatch latency and scripted correctness; statistical multi-repetition reporting (median and spread across three repetitions per task) for owner-approved live runs. Keep external MCP results strictly distinct from embedded assistant results and deterministic offline runs strictly distinct from live provider runs.

**Verify:** Deterministic matched suite passes with ≥80% discovery reduction, zero correctness regressions and zero wrong-target writes, false completions, unreported partial outcomes or undo/recovery failures. Publish the benchmark report under `docs/verification/` showing bytes, calls, latency and (when owner-approved live runs are executed) reported tokens separately; record unrun live evidence as unmeasured rather than substituting scripted passes or blocking unrelated tracks.

<a id="r131"></a>

#### R131 — Package a CLI-only preset and connection diagnostics

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Build and integration. **Scope:** A11. **UX:** —.

**Requires:** [R123](#r123), [R128](#r128), [R153](#r153).

**Build:** Add a distinct CLI-without-desktop preset and document its exact Qt dependencies (`QCoreApplication` baseline, informing [R158](#r158)). Provide offline diagnostics and a config generator for explicit paths and profiles without editing client settings or probing credentials. Integrate [R153](#r153) negotiation checks if implemented.

**Verify:** From a clean build and installed package, start a temporary session, discover and inspect a model without a display. Check bad paths, unsupported handshakes, optional helpers and actionable exit codes. Publish the updated tested client/version matrix (Claude Code, Codex, Cursor — recording untested/unsupported clients honestly).

<a id="r157"></a>

#### R157 — Define Python client versioning, compatibility and distribution policy

**Status:** Client compatibility policy recorded in ADR 0189 in the 1.10 checkout. **Track:** Developer tools and Release. **Scope:** A11. **UX:** —.

**Requires:** [R128](#r128), [R155](#r155).

**Build:** Commit a policy ADR before [R132](#r132) specifying the Python client's package name, SemVer vs SketchyUp CLI/schema compatibility and handshake negotiation rules, minimum supported Python version, dependency policy (preferring stdlib-only runtime), distribution channel (source archive / Arch packaging vs optional PyPI publication rules, with no unapproved publication claim), deprecation policy and CI test matrix.

**Verify:** Committed policy unambiguously resolves how a client detects incompatible CLI/schema versions, how breaking vs additive compact-profile changes map to client versions, and how installed-package tests run offline in CI.

<a id="r132"></a>

#### R132 — Ship a small Python client for file automation

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Developer tools. **Scope:** A11. **UX:** —.

**Requires:** [R130](#r130), [R131](#r131), [R157](#r157).

**Build:** Wrap discovery, paging, ephemeral handles, explicit draft start, step references, `stageVersion`/`operationId` retries, sealing (`requestId`/`payloadHash`) and post-restart outcome reconciliation per [R155](#r155) and [R157](#r157). Keep the executable authoritative for validation. Expose explicit commit, save and abort; never auto-commit when leaving a context.

**Verify:** A standalone example completes the room workflow without reading the source tree. Test version/capability mismatch handling, cancellation, TTL expiry, subprocess loss after commit, post-restart reconciliation, stale revision and save failure. Distinguish an unknown outcome from an aborted transaction.

<a id="r133"></a>

#### R133 — Distribute a modeling skill and runnable quickstart

**Status:** Implemented in the isolated 1.10 checkout. See [local verification](verification/R156-file-agent.md). **Track:** Documentation and packaging. **Scope:** A11. **UX:** —.

**Requires:** [R132](#r132), [R156](#r156).

**Build:** Package provider-neutral instructions, minimal client configurations and executable examples for inspection, editing an existing file, checking measurements and recovering a commit. Include a units and coordinate cheat sheet, the published client/version matrix and a fallback when a binding is absent.

**Verify:** From installed files alone, follow the skill against synthetic models with no provider or Blender. Verify the examples in CI, including paths with spaces, a missing helper and a second launch that preserves the original.

### Proposed 1.11 · Human layout and clearances (F08, independently shippable)

This group requires only delivered 1.0 capabilities and can be developed, verified and shipped in parallel with or independently of agent, assistant or wall-graph releases.

<a id="r144"></a>

#### R144 — Align and distribute existing objects in a chosen frame

**Status:** [Tested in the separate layout checkout](verification/F08-layout-clearance.md). **Track:** Modeling. **Scope:** F08. **UX:** §4.

**Requires:** [R030](#r030), [R031](#r031), [R035](#r035).

**Build:** Add shared commands and native controls for edge or center alignment and equal gaps between existing placements. Define anchor, fixed ends, axis, frame and treatment of locked or hosted objects. Do not duplicate geometry.

**Verify:** Space three unequal cabinets in a rotated group. Compare manual and scripted extents and gaps; preserve definitions, anchors and fixed ends. Refuse an impossible span or locked target atomically; undo and redo.

<a id="r145"></a>

#### R145 — Measure clearances and classify interference

**Status:** [Tested in the separate layout checkout](verification/F08-layout-clearance.md). **Track:** Geometry. **Scope:** F08. **UX:** §§4–5.

**Requires:** [R054](#r054), [R055](#r055), [R058](#r058), [R144](#r144).

**Build:** Use bounding boxes for candidate selection only. Define supported solid-pair distance, contact tolerance and an explicit indeterminate result for unsupported or over-budget geometry. Expose paged findings through the shared query/CLI layer and native selection highlighting so proposed 1.11 ships independently of agent drafts; provide a shared validation predicate reusable as a draft assertion when the compact profile is present.

**Verify:** Verify known gaps, contact, overlap, containment and separated solids with overlapping bounds. Include open shells, mirrored instances and an exhausted pair budget. A failed clearance check rolls back an asserting transaction atomically.

Implementation split:
- **R145.a — Solid-pair clearance kernel and shared query:** Bounding-box broad phase, exact supported solid-pair distance/contact/overlap/containment classification, explicit indeterminate status, pair budget and deterministic CLI/query fixtures. Requires [R054](#r054), [R055](#r055), [R058](#r058), [R144](#r144).
- **R145.b — Native clearance feedback and assertion hook:** Paged findings UI, viewport highlighting, non-color indicators and shared transactional validation hook. Requires `R145.a`; completes the R145 gate.

### Proposed 1.12 · Embedded assistant (A12)

Start [R134](#r134) immediately after [R120](#r120), independently of this release, so its deterministic harness gates compact edit acceptance ([R130](#r130)) and the matched benchmark ([R156](#r156)). [R135](#r135) and [R136](#r136) are decoupled from external skill packaging ([R133](#r133)) and do not block proposed 1.13 ([R143](#r143)).

<a id="r134"></a>

#### R134 — Freeze an ID-free agent evaluation and deterministic harness alongside the release corpus

**Status:** [Offline suite implemented locally](../tests/agent_evaluation_v1/README.md). **Track:** Evaluation. **Scope:** A12. **UX:** —.

**Requires:** [R120](#r120), [R086](#r086).

**Build:** Add an independent deterministic harness and frozen ID-free task suite with randomized allocation order, nested instances, duplicate names, clarification answers, hostile metadata, cancellation and interrupted commits. Score with engine measurements and state comparisons. Strictly separate deterministic offline checks (used immediately to gate [R130](#r130) and [R156](#r156)) from owner-approved live provider runs.

**Verify:** The scorer rejects a correct-looking wrong target, a partial save reported as complete and a retry that edits twice. Pin control prompts, fixture seeds, permissions and scoring before evaluating candidates. Keep historical `corpus v6` evidence intact and make zero live network calls.

<a id="r135"></a>

#### R135 — Load assistant tool groups without expanding authority

**Status:** Released in [1.16.0](verification/G-1.16.0.md). The [v7 evaluation](verification/R086p-rc1160-remote-evaluation.md) passed. **Track:** Assistant. **Scope:** A12. **UX:** §8.

**Requires:** [R127](#r127), [R134](#r134), [R154](#r154).

**Build:** Deliberately unpin and version the embedded assistant tool surface and corpus for the first time since 1.9.0. Share registry descriptions and search with the embedded assistant while intersecting relevant groups with the user's grant on every request per [R154](#r154). Keep deletion, shared edits and publication under existing host controls.

**Verify:** Test group changes, nested component edits, untrusted names and denied tools. Measure serialized tools per turn and cumulative usage; run the existing offline provider, score and re-pinned `assistant_tool_surface` checks. Confirm no model-visible commit or save.

<a id="r136"></a>

#### R136 — Enable quantities and placement parameters in the assistant

**Status:** Released in [1.16.0](verification/G-1.16.0.md). The [v7 evaluation](verification/R086p-rc1160-remote-evaluation.md) passed. **Track:** Assistant and QA. **Scope:** A12. **UX:** §§8, 14, 19.

**Requires:** [R135](#r135), [R094](#r094), [R101](#r101).

**Build:** First allow read-only quantities, then preview one placement override without promoting definition defaults. Add the cabinet and nested-room tasks to the embedded-assistant candidate suite. Keep schedule writes, arbitrary catalogs and other groups off.

**Verify:** Compare totals with the report engine. Measure both cabinet placements before and after, reject a locked instance, undo and reload. Run offline deterministic checks first; obtain fresh owner approval before any live provider evaluation and record live results separately from offline checks and external MCP metrics.

### Proposed 1.13 · Visual feedback and desktop collaboration (A13–A14)

Decoupled from proposed 1.12's live provider integration ([R136](#r136)). Decide headless rendering ([R158](#r158)) before preview/PDF work and desktop proposal lifecycle ([R159](#r159)) before native session binding.

<a id="r158"></a>

#### R158 — Decide headless rendering runtime, font dependencies and fallback limits

**Status:** [Rendering boundary proposed](decisions/0190-headless-rendering.md). **Track:** Presentation and Core. **Scope:** A13. **UX:** —.

**Requires:** [R120](#r120), [R131](#r131), [R064](#r064), [R078](#r078).

**Build:** Commit an ADR before [R137](#r137) and [R142](#r142) deciding the process/library boundary between `QCoreApplication` headless JSON/MCP sessions and Qt offscreen `QGuiApplication` (or isolated helper) plus font/fontconfig dependencies required for orthographic preview images and sheet PDF export. Specify maximum image dimensions, encoding overhead and complete MCP response byte ceilings (within [ADR 0028](decisions/0028-local-mcp.md)'s 1 MiB limit), and define the explicit disabled/unavailable fallback when offscreen graphics or fonts are absent.

**Verify:** Committed ADR proves how pure JSON/MCP modeling sessions remain fully operational without a display, offscreen GUI plugin or font stack, and defines deterministic unavailable-image error envelopes that never invent renders or break modeling sessions.

<a id="r137"></a>

#### R137 — Produce bounded previews from immutable file snapshots

**Status:** Implemented and tested in the isolated 1.13 checkout. See `docs/verification/R143-native-workflows.md` there. **Track:** Presentation. **Scope:** A13. **UX:** —.

**Requires:** [R130](#r130), [R158](#r158), [R064](#r064), [R078](#r078).

**Build:** Start with deterministic orthographic plan, front and section previews for live and draft snapshots without Blender or a display, implementing the [R158](#r158) runtime boundary and disabled fallback. Specify supported styles, image and response budgets, camera, clipping, revision and draft version. Label omitted content.

**Verify:** Check projection of known points and section cuts, image bounds, cancellation, an unsupported style and the disabled-rendering fallback while verifying JSON sessions remain operational. Refuse oversized output without changing the document. Compare measurements independently of pixels.

<a id="r138"></a>

#### R138 — Offer consented native viewport thumbnails

**Status:** Implemented and tested in the isolated 1.13 checkout. See `docs/verification/R143-native-workflows.md` there. **Track:** Desktop inspection. **Scope:** A13. **UX:** §§7–8.

**Requires:** [R128](#r128), [R154](#r154), [R158](#r158), [R043](#r043), [R068](#r068).

**Build:** Reuse the desktop capture service behind a separate opt-in image grant ([R154](#r154)). Downsample within the declared pixel and encoded-response limit including transport overhead ([R158](#r158)). Capture only the bound viewport, not surrounding UI. Keep the existing inspection socket unchanged.

**Verify:** Test disabled consent, busy and hidden views, high DPI, stale camera state, replaced windows and slow readers. Validate the complete MCP reply against its byte ceiling; never send an image as automatic remote context.

<a id="r139"></a>

#### R139 — Compare proposed changes using measurements and matched views

**Status:** Implemented and tested in the isolated 1.13 checkout. See `docs/verification/R143-native-workflows.md` there. **Track:** Preview UX. **Scope:** A13. **UX:** §§7–8, 10.

**Requires:** [R137](#r137), [R138](#r138).

**Build:** Extend changed-record pages with optional names, scope, before/after dimensions and warnings. Pair images at the same camera and scale, identify changed objects and keep the numerical diff usable when capture is disabled or unavailable.

**Verify:** On the room edit identify the changed opening, unique definition and unchanged sibling. Reject mismatched revisions or cameras. Test no-image mode, hidden geometry, pagination, keyboard navigation and non-color indicators.

<a id="r159"></a>

#### R159 — Specify desktop proposal lifecycle, nonblocking review and expiry ADR

**Status:** [Decision drafted](decisions/0188-desktop-proposals.md). **Track:** Native automation and UX. **Scope:** A14. **UX:** §§6, 8.

**Requires:** [R154](#r154), [R155](#r155), [R046](#r046).

**Build:** Commit an ADR before [R140](#r140) defining the desktop `Propose` session lifecycle: nonblocking human approval (the user continues inspecting or editing freely; competing human edits invalidate pending proposals cleanly without modal freezes); proposal-only read status and bounded state notifications/subscriptions without privilege escalation; explicit **sealed vs unsealed** disconnect, TTL expiry, window close and document-replacement policies (e.g., unsealed drafts clean up immediately; sealed proposals never auto-apply and never strand review ownership on client disconnect or expiry); and strict dispatch-layer denial of client commit, save, schedule writes and export.

**Verify:** Committed ADR includes state-transition tables for unsealed and sealed proposals across apply, discard, human edit, client disconnect, TTL expiry and document replacement, plus negative authorization invariants enforced in [R140](#r140) and [R141](#r141).

<a id="r140"></a>

#### R140 — Bind an external proposal to one native document session

**Status:** Implemented and tested in the isolated 1.13 checkout. See `docs/verification/R143-native-workflows.md` there. **Track:** Native automation. **Scope:** A14. **UX:** §§6, 8.

**Requires:** [R130](#r130), [R159](#r159), [R046](#r046).

**Build:** Implement the explicitly started proposal service per [R159](#r159) using the existing coordinator and user-private socket boundary ([R154](#r154)). Enforce a single review owner across embedded and external drafts, proposal-only read status/notifications and the explicit sealed vs unsealed disconnect, expiry and cancellation rules. Deny direct commit, save, schedule changes and export at dispatch.

**Verify:** With two clients and an active internal assistant, prove only one proposal owns review. Exercise unsealed vs sealed disconnect, TTL expiry, document replacement with the same file and competing human edits. No client can bypass human approval or discard human edits.

<a id="r141"></a>

#### R141 — Review external edits in the native assistant panel

**Status:** Implemented and tested in the isolated 1.13 checkout. See `docs/verification/R143-native-workflows.md` there. **Track:** Desktop. **Scope:** A14. **UX:** §§3, 8, 10.

**Requires:** [R139](#r139), [R140](#r140).

**Build:** Show origin, target, instance versus definition scope, measured changes and nonblocking Apply/Discard controls in the existing panel per [R159](#r159). Bind review to the sealed `requestId`/`payloadHash` identity; invalidate proposals when the document changes or selection-dependent targeting becomes stale.

**Verify:** Apply once, undo once, discard, edit manually while a proposal is pending, disconnect before approval (both unsealed and sealed) and reconcile a lost reply after approval. Test keyboard-only review, a narrow window, both themes and 1×/2× on X11 and Wayland.

<a id="r142"></a>

#### R142 — Export authorized artifacts from a verified revision

**Status:** Implemented and tested in the isolated 1.13 checkout. See `docs/verification/R143-native-workflows.md` there. **Track:** File automation. **Scope:** A13. **UX:** —.

**Requires:** [R130](#r130), [R137](#r137), [R158](#r158), [R048](#r048), [R092](#r092).

**Build:** Expose GLB and sheet PDF export to launcher-bound destinations in file automation only, honoring [R158](#r158)'s offscreen/font dependency boundary and disabled fallback. Reuse existing preflight and snapshot paths. Return the source revision, artifact identity, checksums and loss notices. Separate export from rendering and document save.

**Verify:** Verify successful output against the selected revision and clean unavailable refusal when PDF offscreen/font dependencies are absent (while GLB and JSON modeling continue working). Refuse stale sources, unauthorized paths, existing outputs and broken sheet views. Cancellation or failure publishes no partial deliverable and does not undo a prior commit.

<a id="r143"></a>

#### R143 — Exercise desktop and file workflows end to end

**Status:** Implemented and tested in the isolated 1.13 checkout. See `docs/verification/R143-native-workflows.md` there. **Track:** Integration and QA. **Scope:** A14. **UX:** §§6, 8.

**Requires:** [R141](#r141), [R142](#r142).

**Build:** Add paired installed-client walkthroughs for a selected native window and a headless file, using the same change request and comparable deterministic evidence. Update the access matrix and recovery guide.

**Verify:** Demonstrate `Inspect`, `Propose` and `Automate` with negative permission tests. Reopen the exported model copy, check the sibling and verify the artifact manifest. Exercise denied capture, unavailable headless rendering, stale selection, nonblocking competing edit, interrupted approval and no Blender—without requiring any live AI provider.

### Proposed 1.14 (conditional on R160 evidence) · Connected walls, openings and rooms (F09)

The [F09 verification record](verification/F09-wall-plan.md) covers the R160 decision and two-room workflow. See [1.15.0 acceptance](verification/G-1.15.0.md) for the installed checks.

<a id="r160"></a>

#### R160 — Record wall-graph representation, format migration ADR and join feasibility spike

**Status:** [Geometry and format verified locally](decisions/0187-wall-graph.md) for [R146](#r146)–[R151](#r151). **Track:** Architecture and Geometry. **Scope:** F09. **UX:** —.

**Requires:** [R059](#r059), [R073](#r073), [R093](#r093).

**Build:** Commit an ADR and run an isolated geometry feasibility spike before F09/F10 implementation: specify authoritative wall-graph records (axes, justification/side, thickness, height, ID stability across edits), supported corner/L/T joins and explicit detach semantics, tolerances and self-intersection refusal, and the native format schema / `requiredFeatures` migration policy ([ADR 0108](decisions/0108-public-native-format.md), [ADR 0162](decisions/0162-release-versioning.md)) ensuring unchanged old documents stay in their old format while older readers cleanly refuse new required features.

**Verify:** Reproducible spike fixtures pass L/T join creation, shared-wall move, detach, opening-cut compatibility, undo and invalid-join refusal; ADR records format version impact and explicit non-goals (curved walls, multi-level stacks). If unresolved geometry or format blockers appear, proposed 1.14 and 1.15 remain gated until resolved.

<a id="r146"></a>

#### R146 — Author and persist connected straight walls

**Status:** [Implemented in the isolated F09 build](verification/F09-wall-plan.md). **Track:** Document and modeling. **Scope:** F09. **UX:** §§4, 6.

**Requires:** [R160](#r160), [R059](#r059), [R073](#r073), [R093](#r093).

**Build:** Implement connected straight walls per [R160](#r160), generating editable geometry through core commands in three reviewable child PRs.

**Verify:** Draw and move joined walls, preserving unaffected IDs and materials. Refuse invalid joins and self-intersections. Check undo, recovery, migration and older-reader refusal for new required features; unchanged old content keeps its old format.

Implementation split:
- **R146.a — Wall-graph records, commands and persistence:** Persistent wall-graph records, core create/move/detach commands, undo, recovery and `requiredFeatures` migration. Requires [R160](#r160).
- **R146.b — Join geometry regeneration and refusal fixtures:** Corner/L/T miter regeneration, unaffected ID/material preservation and invalid-join / self-intersection refusal suite. Requires `R146.a`.
- **R146.c — Native wall drawing and editing interaction:** Pointer/numeric wall placement, inference snapping, join preview and native UX fixtures. Requires `R146.b`; completes the R146 gate.

<a id="r147"></a>

#### R147 — Place and move hosted windows and doors

**Status:** [Implemented in the isolated F09 build](verification/F09-wall-plan.md). **Track:** Components. **Scope:** F09. **UX:** §§4, 14.

**Requires:** [R146](#r146), [R094](#r094).

**Build:** Use existing host attachments and configurable assemblies for rectangular openings on supported walls. Define offsets, sill, wall-end clearance, floor-touching door cuts, move, resize, detach and delete. Handle a floor notch explicitly rather than treating it as an interior hole.

**Verify:** Move one window and resize a door; verify frame, opening and remaining wall volume. Reject overlap, unsupported cuts and locked hosts without partial edits. Reopen and remeasure; retain the original authored-room workflow.

Implementation split:
- **R147.a — Hosted opening records, wall cuts and floor notches:** Core opening placement, wall-cut and floor-notch regeneration, move/resize/detach/delete commands, overlap/clearance refusal and persistence. Requires [R146](#r146).
- **R147.b — Native opening placement and parameter integration:** Interactive placement, inference along host wall, parameter-override wiring and native UX fixtures. Requires `R147.a`, [R094](#r094); completes the R147 gate.

<a id="r148"></a>

#### R148 — Derive rooms from a connected single-level plan

**Status:** [Implemented in the isolated F09 build](verification/F09-wall-plan.md). **Track:** Architecture. **Scope:** F09. **UX:** §§4–5.

**Requires:** [R147](#r147).

**Build:** Define closed boundaries on interior wall faces, shared-wall ownership, area convention and room identity on boundary edits. Offer names, level and room membership to inspection. Surface open boundaries and ambiguous splits rather than guessing.

**Verify:** Draw two adjacent rooms; move the common wall and verify both net areas, a single shared wall and stable unaffected openings. Test a gap, split, merge, undo, save and reload. Do not classify arbitrary meshes as authored rooms.

Implementation split:
- **R148.a — Interior boundary derivation and room persistence:** Closed-loop room extraction on interior wall faces, shared-wall ownership, net area calculation, split/merge identity rules and persistence. Requires [R147](#r147).
- **R148.b — Room inspection, Outliner and open-boundary diagnostics:** Inspection summaries, native Outliner/viewport room labels and open-gap / ambiguous-split diagnostics. Requires `R148.a`; completes the R148 gate.

### 1.15.0 · Linked constraints and documentation (F10)

The [F09 two-room workflow](verification/F09-wall-plan.md) and F10 shipped together in [1.15.0](verification/G-1.15.0.md).

<a id="r149"></a>

#### R149 — Link dimensions with bounded architectural rules

**Status:** [Verified in F10](verification/F10-linked-plan.md) and [released in 1.15.0](verification/G-1.15.0.md). **Track:** Parametric editing. **Scope:** F10. **UX:** §§4, 14.

**Requires:** [R148](#r148), [R093](#r093).

**Build:** Start with a fixed offset and equal spacing of openings on one host. Specify a bounded dependency graph with explicit drivers, cycle detection, conflict explanations and a release action. Keep measurements distinct from driving dimensions.

**Verify:** Move the host and verify the linked values, unaffected objects and one history item. Reject cycles, contradictory values and impossible clearances atomically. Check persistence and the manual fallback with no provider.

Implementation split:
- **R149.a — Bounded rule graph, solver and persistence:** Dependency graph records, fixed-offset and equal-spacing evaluation, cycle/conflict rejection, atomic rollback and persistence. Requires [R148](#r148), [R093](#r093).
- **R149.b — Native driving-dimension UX and release controls:** Driving-dimension controls distinct from passive measurements, conflict explanations and explicit release action. Requires `R149.a`; completes the R149 gate.

<a id="r150"></a>

#### R150 — Refresh linked plans and quantities after wall edits

**Status:** [Verified in F10](verification/F10-linked-plan.md) and [released in 1.15.0](verification/G-1.15.0.md). **Track:** Documentation. **Scope:** F10. **UX:** §§13, 19.

**Requires:** [R149](#r149), [R092](#r092), [R101](#r101).

**Build:** Connect room and opening records to existing linked views, dimensions and schedules. Mark ambiguous references for review, retain sheet acceptance rules and expose room and opening summaries through the shared inspection path.

**Verify:** Check net floor area, wall quantities and opening counts before and after the shared-wall edit. Compare native results, JSON/CSV and sheet preflight. A broken reference must not silently attach to a neighboring wall.

Implementation split:
- **R150.a — Room and opening quantities and broken-reference checks:** Schedule/quantity bindings for walls, rooms and openings, JSON/CSV parity and broken-reference detection. Requires [R149](#r149), [R101](#r101).
- **R150.b — Linked sheet view and dimension refresh:** Sheet view/dimension update propagation and preflight checks after wall/room edits. Requires `R150.a`, [R092](#r092); completes the R150 gate.

<a id="r151"></a>

#### R151 — Prove the two-room workflow across manual and agent paths

**Status:** [Verified in F10](verification/F10-linked-plan.md) and [released in 1.15.0](verification/G-1.15.0.md). **Track:** Integration and QA. **Scope:** F10. **UX:** §§4, 8, 13, 19.

**Requires:** [R143](#r143), [R145](#r145), [R150](#r150).

**Build:** Ship a synthetic plan, a measured recipe and an ID-free deterministic agent task (via [R134](#r134)'s harness). Add authorized architecture operations to external discovery with examples and deterministic evaluation coverage (never requiring a live AI provider to gate F10). Publish the supported geometry subset and unsupported cases.

**Verify:** Create the plan, space furniture, move the common wall, inspect clearance, refresh quantities and export a sheet. Compare normalized manual, file and approved desktop results after undo/redo and reload. Reject a blocked opening and preserve the prior state.

## Scope-to-PR coverage

Every scope ID appears below. A row with several PRs closes only when its complete
acceptance criteria pass; an early foundation PR does not mark the whole row Done.
Class and gate remain governed by SCOPE.md. Investigate rows remain conditional.

| Scope | Planned PRs |
| --- | --- |
| N01 | [R001](#r001), [R002](#r002), [R007](#r007), [R010](#r010), [R011](#r011), [R082](#r082), [R085](#r085) |
| N02 | [R007](#r007), [R014](#r014), [R087](#r087), [R089](#r089) |
| N03 | [R002](#r002), [R006](#r006), [R010](#r010), [R013](#r013), [R021](#r021), [R029](#r029), [R039](#r039), [R050](#r050), [R084](#r084), [R085](#r085) |
| N04 | [R002](#r002), [R006](#r006), [R010](#r010), [R085](#r085) |
| N05 | [R006](#r006), [R010](#r010), [R013](#r013), [R028](#r028), [R034](#r034), [R046](#r046), [R084](#r084), [R088](#r088) |
| D01 | [R001](#r001), [R004](#r004), [R008](#r008), [R022](#r022), [R027](#r027), [R035](#r035), [R084](#r084) |
| D02 | [R004](#r004), [R008](#r008), [R012](#r012), [R015](#r015), [R036](#r036), [R037](#r037), [R038](#r038), [R073](#r073), [R083](#r083), [R087](#r087) |
| D03 | [R004](#r004), [R006](#r006), [R009](#r009), [R015](#r015), [R018](#r018), [R022](#r022), [R030](#r030), [R039](#r039), [R041](#r041), [R083](#r083) |
| D04 | [R004](#r004), [R006](#r006), [R012](#r012), [R038](#r038), [R051](#r051), [R083](#r083) |
| D05 | [R079](#r079) |
| D06 | [R020](#r020), [R058](#r058), [R082](#r082), [R083](#r083), [R089](#r089) |
| G01 | [R003](#r003), [R015](#r015), [R016](#r016), [R017](#r017), [R019](#r019), [R020](#r020) |
| G02 | [R003](#r003), [R016](#r016), [R018](#r018), [R020](#r020) |
| G03 | [R021](#r021), [R023](#r023) |
| G04 | [R023](#r023) |
| G05 | [R024](#r024) |
| G06 | [R025](#r025), [R026](#r026) |
| G07 | [R026](#r026), [R027](#r027) |
| G08 | [R028](#r028), [R032](#r032) |
| G09 | [R011](#r011), [R029](#r029), [R072](#r072) |
| G10 | [R022](#r022) |
| E01 | [R003](#r003), [R019](#r019), [R020](#r020), [R021](#r021), [R029](#r029) |
| E02 | [R030](#r030) |
| E03 | [R031](#r031), [R033](#r033) |
| E04 | [R052](#r052) |
| E05 | [R053](#r053) |
| E06 | [R054](#r054) |
| E07 | [R003](#r003), [R055](#r055), [R056](#r056) |
| E08 | [R057](#r057) |
| E09 | [R003](#r003), [R020](#r020), [R058](#r058) |
| O01 | [R032](#r032), [R039](#r039) |
| O02 | [R033](#r033), [R039](#r039), [R047](#r047), [R059](#r059) |
| O03 | [R059](#r059) |
| O04 | [R034](#r034) |
| O05 | [R079](#r079) |
| O06 | [R008](#r008), [R035](#r035), [R060](#r060) |
| P01 | [R036](#r036), [R057](#r057), [R061](#r061) |
| P02 | [R017](#r017), [R062](#r062), [R067](#r067) |
| P03 | [R063](#r063), [R072](#r072) |
| P04 | [R064](#r064) |
| P05 | [R065](#r065), [R066](#r066) |
| P06 | [R067](#r067) |
| P07 | [R068](#r068), [R078](#r078) |
| P08 | [R048](#r048), [R049](#r049), [R050](#r050), [R051](#r051), [R069](#r069), [R070](#r070) |
| P09 | [R071](#r071) |
| A01 | [R001](#r001), [R004](#r004), [R009](#r009), [R013](#r013), [R040](#r040), [R043](#r043), [R080](#r080) |
| A02 | [R040](#r040) |
| A03 | [R006](#r006), [R041](#r041), [R046](#r046) |
| A04 | [R006](#r006), [R044](#r044), [R046](#r046), [R086](#r086) |
| A05 | [R044](#r044), [R045](#r045), [R086](#r086) |
| A06 | [R042](#r042), [R043](#r043), [R080](#r080), [R081](#r081) |
| A07 | [R042](#r042), [R047](#r047), [R051](#r051), [R060](#r060), [R081](#r081), [R088](#r088) |
| A08 | [R044](#r044), [R047](#r047), [R051](#r051), [R060](#r060), [R081](#r081), [R086](#r086), [R089](#r089) |
| X01 | [R037](#r037) |
| X02 | [R048](#r048), [R074](#r074) |
| X03 | [R075](#r075), [R076](#r076) |
| X04 | [R077](#r077) |
| X05 | [R080](#r080), [R088](#r088) |
| X06 | [R004](#r004), [R073](#r073), [R083](#r083) |
| F01 | [R090](#r090), [R091](#r091), [R092](#r092) |
| F02 | [R093](#r093), [R094](#r094) |
| F03 | [R095](#r095), [R096](#r096) |
| F04 | [R097](#r097), [R098](#r098) |
| F05 | [R099](#r099) |
| F06 | [R100](#r100) |
| F07 | [R101](#r101) |
| C01 | [R005](#r005), [R102](#r102) |
| C02 | [R103](#r103) |
| C03 | [R104](#r104) |
| C04 | [R105](#r105) |
| C05 | [R005](#r005), [R106](#r106) |
| C06 | [R107](#r107) |
| C07 | [R108](#r108) |
| A09 | [R120](#r120), [R121](#r121), [R122](#r122), [R123](#r123) |
| A10 | [R124](#r124), [R125](#r125), [R127](#r127), [R154](#r154) |
| A11 | [R126](#r126), [R128](#r128), [R129](#r129), [R130](#r130), [R131](#r131), [R132](#r132), [R133](#r133), [R152](#r152), [R153](#r153), [R154](#r154), [R155](#r155), [R156](#r156), [R157](#r157) |
| A12 | [R134](#r134), [R135](#r135), [R136](#r136) |
| A13 | [R137](#r137), [R138](#r138), [R139](#r139), [R142](#r142), [R158](#r158) |
| A14 | [R140](#r140), [R141](#r141), [R143](#r143), [R159](#r159) |
| F08 | [R144](#r144), [R145](#r145) (`R145.a`–`R145.b`) |
| F09 | [R160](#r160), [R146](#r146) (`R146.a`–`R146.c`), [R147](#r147) (`R147.a`–`R147.b`), [R148](#r148) (`R148.a`–`R148.b`) |
| F10 | [R149](#r149) (`R149.a`–`R149.b`), [R150](#r150) (`R150.a`–`R150.b`), [R151](#r151) |

## UX coverage and review fixtures

| Design area | Responsible work |
| --- | --- |
| §1–§2 principles/platform | [R002](#r002), [R006](#r006), [R010](#r010), [R085](#r085) |
| §3 window/palette/responsive behavior | [R010](#r010), [R013](#r013), [R046](#r046), [R084](#r084), [R085](#r085) |
| §4 interaction, numeric entry, inference and contexts | [R021](#r021), [R022](#r022), [R023](#r023), [R024](#r024), [R025](#r025), [R026](#r026), [R027](#r027), [R028](#r028), [R029](#r029), [R032](#r032), [R033](#r033) |
| §5 Tray panels | [R034](#r034), [R035](#r035), [R036](#r036), [R039](#r039), [R058](#r058), [R062](#r062), [R063](#r063), [R067](#r067), [R079](#r079) |
| §6 document lifecycle/reports | [R012](#r012), [R037](#r037), [R038](#r038), [R039](#r039), [R074](#r074), [R075](#r075), [R076](#r076), [R077](#r077) |
| §7 themes/visual feedback | [R010](#r010), [R011](#r011), [R046](#r046), [R062](#r062), [R084](#r084) |
| §8 assistant/privacy/failure states | [R041](#r041), [R044](#r044), [R045](#r045), [R046](#r046), [R047](#r047), [R086](#r086) |
| §9 rendering | [R049](#r049), [R050](#r050), [R069](#r069), [R070](#r070), [R071](#r071) |
| §10 accessibility/preferences | [R013](#r013), [R022](#r022), [R034](#r034), [R084](#r084), [R085](#r085) |
| §11–§12 milestone rollout/decisions | [R001](#r001), [R006](#r006), [R088](#r088) |
| Post-1.9.0 · §§3–8, 10, 14, 19 targeting and proposal review | [R129](#r129), [R135](#r135), [R136](#r136), [R138](#r138)–[R141](#r141), [R143](#r143), [R159](#r159) |
| Post-1.9.0 · §§4–6, 8, 13–14, 19 layout, rooms and linked documentation | [R144](#r144)–[R151](#r151) |

Use the supplied draw, context, assistant, render and narrow screens as visual
references. Add behavior fixtures for light/dark themes, a 640 px tile, a 1600 px
split layout, text scaling, keyboard-only tasks, dirty-save races, stale previews
and reconnect after commit. Tests should assert behavior and accessibility;
pixel comparisons supplement them and must tolerate documented font/GPU variance.

## PR opening and review contract

Copy this template into each implementation PR and replace every placeholder:

```text
Roadmap: Rxxx (and child ID if split)
Milestone / scope IDs / UX sections:
Owner / reviewer role:
Depends on: actual PR links and merge state
Problem and resulting behavior:
Implementation boundary and explicit follow-up work:
Document/API/schema changes and migrations:
Validation: commands, fixtures, native evidence, measured budgets
Failure/undo/recovery cases exercised:
Known limitations and effect on milestone completion:
```

An entry changes to In progress when its real PR is opened, then to Verified only
after implementation and acceptance evidence are reviewed and merged. Mark blocked
work with the specific missing dependency/decision; do not hide it by deleting the
row. Use `docs/verification/` for durable evidence summaries, not credentials,
private models or huge raw recordings. Link larger approved artifacts explicitly.

The original sequence through M5 established the shared edit and render workflow.
For the next proposed sequence see [the post-1.9.0 plan](#post-190-roadmap).
GitHub assigns PR numbers as work is opened.
