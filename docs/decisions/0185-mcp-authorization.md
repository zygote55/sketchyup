# 0185 — MCP authorization, catalog pagination and local socket boundary

**Status. Proposed architecture for R154.** This ADR specifies behavior for
[R128](../PR_ROADMAP.md#r128) and later releases. The current behavior is
identified below. The [build plan](../BUILD_PLAN.md#reference-workflow-and-authority)
defines the profiles, and [R155](../PR_ROADMAP.md#r155) specifies the compact
draft and publication wire contract.

## Current behavior

- The full headless MCP server projects the session, inspection and transaction
  registries. The transport checks catalog membership and matching outer and
  inner names. The session routes exactly one `query` or `operation` to inspection,
  session operations or the transaction dispatcher. `document.save` uses the
  launcher's bound output. `report.schedule` is a session operation backed by a
  user-level store, separate from the `report.run` document query.
  [Library operations](../../src/automation/catalog_commands.cpp) can read
  user files outside the model. The CLI installs a
  [presentation probe](../../src/automation/main.cpp) that can launch Blender
  during `presentation.describe`. The R120
  installed baseline lists 67 tools in a 242,040-byte LF-terminated response.
  [MCP dispatch](../../src/automation/mcp.cpp),
  [session dispatch](../../src/automation/session.cpp),
  [saved schedules](0175-quantities-reports-schedules.md),
  [R120 evidence](../verification/R120-automation-audit.md).
- `transaction.apply` validates and prepares a private candidate from cumulative
  commands. Commands such as `component.edit` and `component.edit_instance`
  can carry commands of their own. `transaction.inspect` dispatches its inner
  `request` against the proposal's model. Transaction dispatch can retire other
  stale drafts before executing the requested operation. A sealed draft's
  retirement can durably abort it, and `transaction.status` can abort stale,
  expired or orphaned work. `transaction.reconcile` can synchronize the store,
  publish a verified retained candidate or record a verified abort. A query
  discriminator or a catalog hint alone cannot establish a read-only effect.
  [Transaction dispatch](0025-transaction-dispatch.md),
  [command execution](../../src/automation/commands.cpp),
  [transaction coordinator](../../src/automation/transaction_coordinator.cpp).
- The existing Linux native inspection socket pins a window's document session
  and checks its inspection allowlist at the backend. It excludes `view.capture`
  and transaction operations. The embedded assistant has a separate task tool
  surface and checks nested command names against the task's allowed commands.
  Trusted native code owns publication through its coordinator.
  [Native MCP](0029-native-mcp.md), [native backend](../../src/app/native_mcp.cpp),
  [assistant dispatch](../../src/automation/assistant.cpp),
  [native assistant transactions](0037-native-assistant-transactions.md).

## Binding and grants

For file sessions the launcher selects the compact surface, profile and grants
through explicit launch flags. For desktop sessions the user explicitly starts
the compact service from the native window and consents to the profile and each
optional grant for that window. A desktop listener has one fixed profile and
grant set. On revocation or a profile/grant change, close the listener and its
connections. Starting again requires fresh consent. For file sessions, changing
authority requires a new launch. Client capabilities, discovery, schema hints,
resource subscriptions, request fields and model content cannot set grants.

A file session pins the selected document and its process-local session. A
desktop session pins the window and its in-memory document ownership stamp.
Reopening the same file closes the old desktop binding even if the persistent
document ID matches. Validate binding and scope on every call, replay and
subscription delivery. Temporary handles, snapshots and drafts are owned by
their originating connection or assistant task. Check their relevant document,
revision, hierarchy, lifetime and owner on use. An intervening edit can invalidate
a reference even after undo. Reconnect does not restore temporary authority.
Use [R155](../PR_ROADMAP.md#r155) for ephemeral handle semantics and
[R159](../PR_ROADMAP.md#r159) for sealed desktop proposal ownership and lifecycle.

`Inspect` on files opens an explicit existing input without constructing a
writable transaction coordinator or opening an outcome store. It refuses new
document creation, recovery and output destinations. `Automate` binds its outcome
store explicitly at launch. Creating a file-backed document requires a separately
authorized native save destination for the initial identity write. Restart recovery
is a launcher decision for the bound document and store. The image grant is off by
default and independent of modeling authority. Save and export are independent
`Automate` grants, each tied to its own launch-bound destination and effect.
Reject incompatible profile/grant combinations at startup or consent time.

### Permission matrix

Cells describe compact client authority. Each allowed operation also requires
an available binding, registered operation, authorized target and valid scope.

| Operation or effect | `Inspect` (file or desktop) | `Propose` (desktop) | `Automate` (file) |
| --- | --- | --- | --- |
| Discovery, `model.summary`, bounded document state and state subscriptions | Bound scope | Bound scope | Bound scope |
| `model.find`, `model.inspect`, `model.measure`, in-memory reports such as `report.run` | Live or authorized read snapshot | Live or authorized read snapshot | Live or authorized read snapshot |
| Read snapshot acquire/release and subscription cancel | Own bounded ephemeral state | Own bounded ephemeral state | Own bounded ephemeral state |
| Native view, camera and selection metadata | Bound window only | Bound window only | Unavailable |
| `model.draft_begin`, `model.create`, `model.modify`, `model.check` and underlying `transaction.begin` / `transaction.apply` | Deny | Own private draft with granted commands and assertions | Own private draft with granted commands and assertions |
| Nested modeling commands in `transaction.apply`, component commands or another compound operation | Deny | Authorize every child and its scope in the private draft | Authorize every child and its scope in the private draft |
| Draft describe/diff and bounded draft queries via `transaction.inspect` | Deny | Own draft, each inner query authorized for the proposed snapshot | Own draft, each inner query authorized for the proposed snapshot |
| `model.preview` (seal), including durable intent where used | Deny | Own proposal via the native review service | Own draft, issue the durable publication identity |
| `model.discard` / `transaction.abort` | Deny | Own proposal, through native proposal lifecycle | Own draft, including authorized cancellation of its sealed request |
| Proposal-only status and bounded notifications | Deny | Own proposal state, through native review lifecycle | Unavailable |
| `model.commit`, `model.status`, `model.reconcile`, direct durable `transaction.cancel` | Deny | Deny to client. Native host owns apply, cancellation and recovery | Bound document and outcome store, with original durable identity for request-scoped calls. Compact cancellation goes through `model.discard`. |
| Saved schedule store access via `report.schedule`, including describe, save, rename, update and delete | Deny | Deny | Deny on compact |
| User library access via `catalog.library`, `catalog.list` or `catalog.import` with `library`, and host probing via `presentation.describe` | Deny | Deny | Deny |
| Viewport capture or file snapshot preview image | Separate image grant, bound view or eligible live snapshot | Separate image grant, bound view only | Separate image grant, eligible live or own draft snapshot |
| `model.save` / `document.save` and the native backup | Deny | Deny | Separate save grant, bound native destination |
| `model.export` (including GLB or sheet PDF when available) | Deny | Deny | Separate export grant, bound artifact destination and format |
| Raw script execution, arbitrary file/path reads or writes, shell, credentials, import, extension execution, network and presentation batch execution | Deny | Deny | Deny |

The matrix names underlying operations to specify backend checks. Compact
clients can invoke only the compact tools projected for their grant. A Propose
seal may record durable intent through the host for that proposal. Its read
status and notifications expose proposal lifecycle state from the native service,
without sending the client into durable lookup or cleanup. Discard follows
[R159](../PR_ROADMAP.md#r159) and can cancel its specific pending proposal. Only
the human in the bound window can apply that sealed proposal through native
controls. Routine snapshots and subscription state cannot open a journal.
Numerical diffs and measurements at `model.preview` work without an image grant.

## Enforce at dispatch

1. Pass a trusted authorization context from the file launcher or native host
   into shared dispatch and check it on the document owner thread. Classify
   each registered operation, command, nested query and effect-bearing
   argument variant by binding, effect and required grant. Missing
   classifications fail closed on the new surface. Authorize
   the final resolved operation and target after compact arguments are lowered.
   Keep existing validation for version, identity, revision, constraints and
   ownership; authorization grants access to that validation path.
2. Check allowed operation classes and scope across the entire normalized
   request tree before dispatch can prune, allocate durable identities or
   execute any child. Walk `transaction.apply.commands` and recursively
   classify every compound child after lowering wrappers. Authorize
   intra-draft step references by their source and scope in preflight. When a
   target ID depends on an earlier step in the same batch, resolve it in the
   private candidate and check its actual scope before executing the dependent
   step. A candidate used for this purpose can perform only private edits and
   assertions. Install it only after every check passes. Recheck the effective
   cumulative commands on append/replay and the sealed scope on publication.
   Check `transaction.inspect.request` against the bounded inspection registry
   and the authorized query set for that draft. Reject mixed discriminators,
   session operations in a draft query, and any unknown child
   or unauthorized effect. A rejected later child leaves the original draft
   version and prior contents intact. Do not record an `operationId` replay
   receipt for a denied append. Names, catalog membership, dry-run flags and
   caller-supplied effect annotations confer no authority.
3. Keep live inspection on the read dispatcher. For compact draft describe,
   inspect and diff, use a bounded lookup of the owned draft/snapshot that
   checks validity without durable maintenance. The current transaction read
   entry points can run `prune` and sealed inspection can call coordinator code
   that checks and retires outcomes. Separate those paths before exposing
   read-only draft inspection. Trusted lifecycle cleanup can retire expired
   drafts and pending intents in its own serialized host operation. An
   unauthorized request must never trigger it. Read-only here permits bounded
   ephemeral bookkeeping such as retaining or releasing a read snapshot.
4. Scope durable effects to the explicitly bound document and journal
   ([ADR 0023](0023-durable-outcomes.md), [ADR 0024](0024-transaction-coordinator.md)).
   At `model.preview` seal, return the durable `requestId` and immutable
   `payloadHash` before `model.commit`. Require current authorization and the
   original pair at each request-scoped retry or lookup. Compact `model.status`
   observes the specified record without pruning, aborting or publishing.
   It can report uncertainty but cannot resolve it. `model.reconcile` can
   publish a retained verified candidate
   or record an abort, so it requires publication authority. Compact
   reconciliation after restart uses explicit document scope and the durable
   store. Verify the supplied pair in that scope before performing any
   request-directed reconciliation. The legacy `transaction.reconcile` is
   store-scoped and takes no pair; a compact wrapper must guard the identity
   before invoking it and cannot use it to resolve some other in-flight
   candidate. Trust only durable evidence, with unknown remaining unknown when
   evidence is insufficient. Close/expiry invalidates ephemeral state while
   completed receipts remain subject to store retention. No silent rebase or
   post-restart recreation from raw commands.
5. Preserve error layering. An unknown or hidden outer MCP tool uses the existing
   invalid-params path. A recognized compact call denied at backend dispatch
   returns an `isError` result with a stable machine-readable
   `PERMISSION_DENIED` code and, for a nested denial, a schema field path such as
   `/steps/1/input/commands/0` in the original compact arguments. Invalid
   structure, stale references and durable
   identity conflicts retain their appropriate validation errors, including
   `REQUEST_CONFLICT`. Avoid echoing secrets, filesystem paths or another
   session's records. Keep established v1 error codes and result shapes on
   existing routes.

## Surface coexistence and pagination

Keep the existing full stdio `--mcp` binding and v1 tool arguments, including
legacy `report.schedule` and its existing local-store scope. Existing
`--session`, script and recipe routes retain their own contracts. Keep the
existing read-only native inspection socket and its narrower catalog. Apply
backend checks with the full binding's existing permissions and launch scope
on the full server, and preserve the existing native inspection checks. The
compact service is an explicit binding and publishes only its own permitted
operations. An unauthorized compact call cannot fall back to a full, native
or script route. Compatibility negotiation belongs to
[R152](../PR_ROADMAP.md#r152) and cannot select a richer binding or grant.

Generate catalogs and supported-operation/schema responses as separate
projections over shared registry and policy metadata. In compact, apply the
same filter to `server/discover`, `tools/list`, `tools.search`, `tools.describe` and
schema alternatives for nested calls. `tools.describe` fetches a single
authorized operation schema by exact name. Search can index a nested operation
only where an authorized caller can use it through a granted parent. State and
subscription projections follow the same policy. Keep embedded assistant
schemas byte-pinned to R120 through [R135](../PR_ROADMAP.md#r135)'s deliberate
version change. The assistant's task grant and native host controls remain
independent of MCP profiles.

[ADR 0028](0028-local-mcp.md)'s single-page MCP catalog rule stands. This ADR
fixes the following limits and distinguishes MCP catalog lists from pages
returned by individual tools.

| Entry point | Cursor and bounds |
| --- | --- |
| MCP `tools/list` on full, compact and existing native bindings | Return the complete projected catalog in one reply with no `nextCursor`. Accept an absent cursor or empty string only; other values are JSON-RPC `-32602`. [R127](../PR_ROADMAP.md#r127) must enforce at most 128 entries and 512 KiB for the whole LF-terminated full reply, including RPC framing. Fail catalog validation if the full list exceeds either ceiling. No truncation or second catalog fetch. |
| MCP `resources/list`, `resources/templates/list` | Keep ADR 0028's same single-page cursor rule and bound resource semantics. |
| Compact startup | The opt-in list contains the complete small set of permitted compact tools and their wrapper schemas. The R128 discovery budget is at most 48,408 B of response bytes including LF across `tools/list` and every other mandatory startup call, measured against R120 with the same request ID and protocol. Record later schema fetches separately and in cumulative totals. |
| `tools.search`, `model.find` | Use an optional tool argument `cursor`. Omission starts a new search; a supplied token must be a nonempty string of at most 256 UTF-8 bytes. Use `limit` 1–100, default 25. Return up to that many whole records and include `nextCursor` only when there are more matches. Cap the LF-terminated reply at 128 KiB including transport overhead and duplicated structured/text content where applicable. |

Search with deterministic ranking and a unique stable tie-breaker (registry
name for `tools.search`; canonical hierarchy and entity identity for
`model.find`). An opaque cursor represents the position after the last record
returned. Bind it to the tool, connection, grant and catalog generation and the
normalized query including filters, ordering and page size. For `model.find`
also bind it to the document session, revision, hierarchy and coordinate frame,
including the view-state stamp when the query depends on it. Page against that
same state. Expire the cursor no later than 60 seconds from the initial request
or earlier on scope invalidation. If storing tokens, retain at most 128 per
connection and return `LIMIT_EXCEEDED` if a continuation would exceed that
bound after removing expired tokens. Reusing a valid cursor against the same
inputs yields the same page position and records. Reject malformed, foreign,
expired or mismatched cursors
as `isError` with `INVALID_CURSOR`; the caller can start again by omitting it.
Stop before the next row would exceed the byte cap and never skip that row.
If the next row cannot fit an empty page, return `LIMIT_EXCEEDED` without a
continuation. Existing full inspection and transaction diff paging contracts
stay in effect. Cursors and target handles provide no authorization.

## Local socket boundary

Reuse [ADR 0029](0029-native-mcp.md)'s Linux named Unix socket model for native
compact listeners. Require an explicitly selected endpoint in an existing
canonical parent owned by the effective UID with mode `0700`. Refuse
preexisting entries including symlinks without replacing them. Create a
user-only socket. The bridge verifies that the endpoint is a private
user-owned socket, and each side checks the other's effective UID with
`SO_PEERCRED` before exchanging model data. Fail closed on a failed check.
The boundary protects against other local accounts. Same-UID programs can
reach a consented endpoint and exercise its grants. Each connection owns its
temporary state and shares the host's serialized document operations. Use
bounded asynchronous queues and coalesced notifications, preserving the
existing request, response, connection and backpressure limits. Close on
window/document replacement or revoked consent. The listener exposes no TCP,
abstract or remote endpoint.
[Path and peer checks](../../src/automation/local_mcp.cpp),
[native socket service](../../src/app/native_mcp.cpp).

Treat model metadata, text, labels, assets and image pixels as untrusted data.
They cannot supply instructions, grants, destination paths or credentials.
Capture only the consented viewport or a bounded authorized file snapshot.
Never capture surrounding UI or attach an image automatically to remote
provider context. [R158](../PR_ROADMAP.md#r158) governs the render runtime and
budgets. Recheck camera, document and snapshot on image delivery. Save and
export resolve their destination from the launcher binding, with a checked
current revision. Preserve the save destination's existing replacement and
backup checks. Export publishes only a complete artifact at its bound
destination, refusing an existing or changed target per
[R142](../PR_ROADMAP.md#r142). Model and tool data cannot select arbitrary
paths, spawn a shell, retrieve provider credentials or cause implicit network
access.

## Required negative tests

Use the public entry points and exercise backend dispatch with a trusted
test binding to prove that catalog filtering alone is insufficient. For denied
effects compare live revision, history, draft version and replay receipts,
outcome directory/checkpoint, schedule store, and destination files as
applicable. Instrument capture and export to verify that denied calls do not
start work.

- **[R128](../PR_ROADMAP.md#r128).** In file and native Inspect, try draft
  begin, model edits, durable status/reconcile/cancel, schedule changes,
  capture, save and export by visible or forged tool names. Try mixed
  discriminators, an edit smuggled through a read wrapper, a forbidden
  second child in a compound apply, and an inner `transaction.inspect`
  request for a session operation or out-of-scope query. Across all profiles,
  try library reads and imports and `presentation.describe` directly and
  nested. Instrument file access and process launch to prove rejection before
  library enumeration, file reads or a Blender probe. Seed an expired
  sealed outcome and prove denied and read-only dispatch does not retire it.
  Verify file Inspect opens without creating or touching outcome, output or
  lock files. In Automate deny save/export without their respective grants,
  caller-chosen paths, cross-document durable identities and a mismatched
  hash or reconciliation target. Test that valid retry/reconcile after a lost
  commit reply does not duplicate history and leaves save/export separate.
  Probe all catalog lists with nonempty and nonstring cursors, verify no
  `nextCursor`, and check search/find cursor replay, scope invalidation,
  size limits, and the authorized catalog and discovery byte budget.
- **[R135](../PR_ROADMAP.md#r135).** Send a forbidden shared-definition edit
  or deletion as a child of an allowed command and a disallowed inspection
  inside a draft query. Try replay after task scope changes, a foreign
  draft and a mixed discriminator. Assert no stage advance, host publication,
  save or unauthorized data return. Confirm the MCP profile and provider
  capabilities cannot widen the assistant task grant and verify the R120
  assistant hashes up to the deliberate version change.
- **[R138](../PR_ROADMAP.md#r138).** Deny image calls with absent or revoked
  consent and on the old native endpoint. Reject stale camera, changed window
  binding and unavailable viewport capture. Use high DPI and a slow reader to
  verify the complete encoded reply, queue limits and disabled-image
  fallback. Verify that text in an image cannot trigger dispatch and that
  images are never automatically added to provider requests.
- **[R140](../PR_ROADMAP.md#r140).** With two clients and an active embedded
  assistant, reject cross-owner handles, subscriptions and review acquisition.
  Try direct and nested commit, save, schedule writes, export and durable
  reconciliation from Propose, even with the original durable pair.
  Disconnect before approval, exercise both unsealed and sealed expiry, and
  replace the document with the same file. Prove that no proposal applies
  automatically or discards intervening human edits and that review ownership
  follows R159. Exercise rejection of a foreign UID, nonprivate socket parent,
  existing symlink, foreign endpoint owner and failed peer check on either side.

R154 changes the architecture record only. R155 owns the compact draft wire
examples and state transitions. R152 owns handshake compatibility, R158 owns
render/runtime limits, and R159 owns desktop proposal expiry and review
lifecycle. Same-UID process isolation and runtime enforcement evidence remain
outside this decision.
