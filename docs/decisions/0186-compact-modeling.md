# 0186 — Compact modeling and draft publication

**Status. Proposed contract for R155.** This decision defines compact v1 for
[R128](../PR_ROADMAP.md#r128) and [R130](../PR_ROADMAP.md#r130) under
[ADR 0185](0185-mcp-authorization.md) and the
[build plan](../BUILD_PLAN.md#proposed-compact-interface).

## Shared implementation and new behavior

| Available today | Required for compact v1 |
| --- | --- |
| The [transaction registry](../../src/automation/transaction_catalog.cpp) and [dispatcher](../../src/automation/transactions.cpp) support explicit begin, cumulative preparation, version checks, cached successful apply replies and preview/seal. Draft inspection uses the shared bounded inspection registry. [ADR 0025](0025-transaction-dispatch.md). | Small wrapper schemas, lazy typed lookup, connection-owned handles, typed step outputs and references, atomic edit/assert input and structured errors with paths in the original compact arguments. |
| The [command registry](../../src/automation/catalog.cpp) describes typed commands. The [executor](../../src/automation/commands.cpp) and [measurement assertions](../../src/automation/measurement_assertions.cpp) evaluate final-candidate postconditions, with aggregate results and measurement work limits. | A typed per-step output interface in the shared preparation path and validation of reference use before and during execution. A compact wrapper cannot infer step ownership from an aggregate list of IDs. |
| The [coordinator](../../src/automation/transaction_coordinator.cpp) and [outcome store](../../src/io/outcome_store.cpp) co-record a candidate and receipt, publish after durability, and support launcher-selected restart recovery. [ADR 0023](0023-durable-outcomes.md) and [ADR 0024](0024-transaction-coordinator.md). | Identity-scoped outcome dispatch, including an uncertainty path that verifies the requested identity before any publication or abort. Legacy status and reconciliation can have broader effects. |
| The [file session](../../src/automation/session.cpp) pins launcher-supplied input, outcome and output paths and checks revision and file replacement on save. | Compact uses that trusted binding and ADR 0185 grants at every dispatch. Propose lifecycle is owned by the native review service under [R159](../PR_ROADMAP.md#r159). |

## Scope and wire types

Examples show MCP tool arguments and the reply's `structuredContent`. A tool
call names the wrapper in `tools/call.params.name`. Wrapper arguments are closed
objects. The server supplies internal API version, dispatch discriminator,
bound document and draft base to shared operations. It checks all client scope
and comparison fields against that binding first.

| Field | Type and meaning |
| --- | --- |
| `documentId` | String of 32 lowercase hex digits. Persistent native document identity. |
| `expectedRevision`, `baseRevision`, `revision` | Canonical uint64 decimal strings, including `"0"`. Compare exact revisions and verify the internal current snapshot stamp. |
| `epoch` | Canonical positive uint64 decimal string. Outcome store epoch, currently `"1"`. `model.summary` exposes it for Automate. |
| `draftHandle`, `targetHandle` | Opaque, case-sensitive strings, 1–128 ASCII bytes from `[A-Za-z0-9_-]`, issued by the server. Each has a distinct token namespace. Internal transaction UUIDs and stage IDs stay private. |
| `stageVersion`, `expectedVersion`, `currentVersion` | JSON integers 0–100. Begin returns version 0. A successful append advances it by one. |
| `operationId`, `stepId` | Client strings of 1–128 and 1–64 ASCII bytes respectively from `[A-Za-z0-9_-]`. Operation IDs are unique per draft across append wrappers. Step IDs are unique across accepted steps in a draft. |
| `requestId`, `payloadHash` | Server-issued positive canonical uint64 decimal string and lowercase 64-digit SHA-256 hex string. Their scope is the launcher-bound store, `documentId` and `epoch`. Persist the four fields together before sending commit. |
| Published entity IDs | Positive canonical uint64 decimal strings, as in the registry. A receipt's entity IDs describe the commit revision. Compact target fields use a typed handle or step reference. |

An opaque target handle identifies an exact entity kind and ID in a specific
hierarchy path, including the instance path for shared definitions. A draft
handle pins its authorized hierarchy scope and live base. Both pin the
originating connection, grant, document session, revision and snapshot stamp.
Draft inspection targets also pin the draft handle and stage version. Close,
replacement, expiry or change to any pinned scope invalidates the handle,
including edit followed by undo and a changed draft inspection version. A save
of unchanged content preserves the live snapshot binding. A target issued for
the live base may be used in its matching draft only while the exact target
still resolves within that prepared candidate. Removed or replaced targets
require explicit selection. Ambiguous search matches require caller selection
before editing. Handles and durable identities confer no grants.

On an accepted append, retain the target's checked entity and hierarchy
provenance inside the draft. Later preparation revalidates that provenance
against the pinned base, candidate and current grant. Expiry of an input token
prevents its use in a new step but does not remove an accepted step. A replay
also reauthorizes the accepted provenance without resolving the token again.

## Begin, apply and check

`model.draft_begin` requires `documentId` and `expectedRevision`. It accepts
optional `ttlSeconds` and `history` with ADR 0025's begin schema, subject to host
authorization for history metadata. The host pins hierarchy from the binding's
authorized scope. Begin allocates an empty private draft at version 0. Summary,
discovery, target reads and draft reads create no draft and issue no durable
intent. For example, with a launcher-bound document at revision 12:

```json
{"documentId":"d472443b398b4ff1ae76d8d7ffd7bc01","expectedRevision":"12","history":{"label":"Place panel"}}
```

```json
{"draftHandle":"d_q9Vxd3jh4rKXj87s","status":"draft","baseRevision":"12","stageVersion":0,"expiresInMs":60000}
```

`model.create`, `model.modify` and `model.check` require `draftHandle`,
`expectedVersion`, `operationId` and a nonempty `steps` array. Each step is
`{"stepId":string,"input":object}`. The `input.command` discriminator chooses
an authorized typed command schema fetched by exact name through
`tools.describe`. The host supplies wrapper metadata, validates the chosen
schema and runs core geometry, range, lock and scope checks. Every nested
command and assertion receives the same authorization and validation.
`model.create` accepts batches with at least one create-class edit and
`model.modify` accepts batches with at least one modify-class edit. Both
accept granted create and modify steps and top-level measurement assertions in
the same batch. Registry metadata declares each command's wrapper class and
output slots explicitly. `model.check` appends assertions only to a draft
with staged edits. Checking creates a versioned postcondition that stays in the
cumulative draft.

Compact v1 must recursively validate and count nested commands. The current
`component.edit` and `component.edit_instance` schemas accept generic command
objects inside `commands`. Resolve each child's authorized schema by name
before execution. Count every parent and child against the cumulative
100-step limit. Children may consume earlier top-level outputs but cannot
declare a `stepId`, produce a referenceable output or use a sibling's output.

For a definition edit require explicit shared-definition authority. Resolve
the selected placement's member through the verified instance mapping to
the corresponding canonical member of that definition. Reject an ambiguous
mapping, a foreign member or any affected placement outside the grant.
For an instance edit verify the member belongs to the selected occurrence
and preserve that occurrence binding through any make-unique operation.
Reject an unsupported mapping before installation. Recheck these mappings
on cumulative preparation. Neither scope may be inferred from a raw body ID.

At each registry-declared compact target field use
`{"targetHandle":"t_4mVx63qHyKe8Zu7F"}` or
`{"stepId":"panel","output":"body"}`. These alternatives appear only at
declared typed fields, including authorized nested target positions. A step
reference points to an earlier accepted step or an earlier edit in the current
append, within the same draft. Single outputs have a named slot. List outputs
add a zero-based integer `index` into a registry-defined ordered slot. A
forward, missing, incompatible, deleted, ambiguous or out-of-scope output is
`INVALID_STEP_REFERENCE`. The server resolves references against output
provenance from the same cumulative preparation, then validates the resolved
registry input. It validates the producer's output kind, hierarchy and
continued existence at the consumer. It cannot use a guessed ID, a label or
a positional match against the final aggregate created list. References stay
symbolic within the draft across appends. Failure allocates no surviving
binding or provisional output. For this example `geometry.face` declares the
single body slot `body`.

Edits run in step order on the original base plus cumulative staged work.
All assertions, including earlier accepted assertions, evaluate against the
final private candidate after the edits. Assertion references must still point
backward in step order. Assertions are read-only postconditions using the
registry's explicit local/world frame and absolute SI tolerance, per axis for
bounds. A failed edit, assertion, expiry or limit preserves the previous version,
prepared state and accepted replay receipts. Recheck the base stamp, draft
deadline and budget before replacing the private candidate. There is no silent
rebase or retarget.

In compact Automate, pass both `draftHandle` and `expectedVersion` at the top
level of `model.inspect` to query the corresponding private snapshot, before
or after sealing. Version 0 reads the draft's pinned base. The reply's `revision`
is the snapshot's document revision, which is also the revision to pass as
`expectedRevision` when pinning a follow-up query. Use references from the
candidate, for example `data.items[].ref` from `entities.query` or `data.ref`
from `entity.resolve_body`, as `arguments.target` for `measure.entity` at the
same draft version. These inspection references retain the candidate's hierarchy
path and use the existing inspection schema. Opaque modeling targets and step
outputs continue to authorize edits.

Draft reads use the same query allowlist, permission checks and size limits as
live reads. Continuation cursors bind the connection, draft, version, revision
and query scope. The connection revalidates the draft's live base, version,
and expiration on each read. Queries leave the draft version, replay receipts,
and outcome store untouched. Omit the two draft fields for live queries.
Compact Inspect has access to live queries only.

A `model.create` append creates a square face and measures its area within the
same append:

```json
{
  "draftHandle":"d_q9Vxd3jh4rKXj87s","expectedVersion":0,"operationId":"create-panel",
  "steps":[
    {"stepId":"panel","input":{"command":"geometry.face","loops":[[[0,0,0],[1,0,0],[1,1,0],[0,1,0]]]}},
    {"stepId":"area","input":{"command":"assert.measurement","body":{"stepId":"panel","output":"body"},"space":"world","metric":"area","expected":1,"tolerance":0.001}}
  ]
}
```

```json
{"status":"draft","draftHandle":"d_q9Vxd3jh4rKXj87s","operationId":"create-panel","stageVersion":1,"currentVersion":1,"replayed":false}
```

The next `model.modify` append references that earlier output. The move runs
privately and the minimum test fails, leaving the face in its original position
at version 1.

```json
{
  "draftHandle":"d_q9Vxd3jh4rKXj87s","expectedVersion":1,"operationId":"move-panel",
  "steps":[
    {"stepId":"move","input":{"command":"geometry.translate","body":{"stepId":"panel","output":"body"},"delta":[2,0,0]}},
    {"stepId":"minimum","input":{"command":"assert.measurement","body":{"stepId":"panel","output":"body"},"space":"world","metric":"minimum","expected":[3,0,0],"tolerance":0.001}}
  ]
}
```

```json
{"code":"ASSERTION_FAILED","message":"World minimum differs from the requested value.","path":"/steps/1/input/expected","effects":{"evaluation":"started","draft":"unchanged","publication":"unchanged","outcome":"unchanged"},"details":{"currentVersion":1,"actual":[2,0,0],"expected":[3,0,0],"tolerance":0.001,"unit":"m","space":"world"}}
```

### Apply replay

Once a call's binding, syntax and grants are checked, look up its operation ID
before comparing the version or rejecting a sealed draft. Reauthorize the full
payload and its target scope on replay. Use the server's deterministic
normalized typed argument encoding, including wrapper name, expected version,
step order, IDs, symbolic references, and normalized declared defaults. Object
member order is immaterial. A matching successful retry returns its original
append receipt with `replayed:true` and `currentVersion` set to the current draft
version. It runs no steps, renews no lease and writes nothing. A different
well-formed authorized payload or expected version for the same ID yields
`REQUEST_CONFLICT`, even if the supplied version is now stale. A fresh ID with
the wrong version yields `STALE_STAGE_VERSION`. Failed appends consume neither
their operation ID nor their step IDs.

Correcting the failed append above to `"expected":[2,0,0]` with the same
`move-panel` ID advances to version 2. Resending the original `create-panel`
arguments verbatim then returns:

```json
{"status":"draft","draftHandle":"d_q9Vxd3jh4rKXj87s","operationId":"create-panel","stageVersion":1,"currentVersion":2,"replayed":true}
```

Changing `expectedVersion` on that resend to 2 produces:

```json
{"code":"REQUEST_CONFLICT","message":"Operation ID is already bound to different append arguments.","path":"/operationId","effects":{"evaluation":"not_started","draft":"unchanged","publication":"unchanged","outcome":"unchanged"},"details":{"currentVersion":2}}
```

An assertion-only `model.check` appends another postcondition and returns the
same append receipt shape at version 3:

```json
{
  "draftHandle":"d_q9Vxd3jh4rKXj87s","expectedVersion":2,"operationId":"check-panel",
  "steps":[
    {"stepId":"size","input":{"command":"assert.measurement","body":{"stepId":"panel","output":"body"},"space":"world","metric":"dimensions","expected":[1,1,0],"tolerance":0.001}}
  ]
}
```

## Seal and publish

`model.preview` requires `draftHandle` and the current `expectedVersion`, with
at least one staged edit. It freezes the prepared model, accepted baseline,
history, final validated assertions and resolved command inputs. Automate
durably records pending intent before returning the pair. Hash the normalized
immutable publication batch with the coordinator's SHA-256 encoding, including
document, base revision, commands, checks and history. Keep the base
fingerprint in the store. A client echoes the returned hash without computing
it from wire JSON. Seal must preserve the verified candidate and resolution;
if the adapter re-prepares during seal as legacy dispatch does, it must verify
the same candidate and outputs before issuing intent. Commit applies the sealed
prepared edit through the coordinator. It never evaluates raw commands.

```json
{"draftHandle":"d_q9Vxd3jh4rKXj87s","expectedVersion":3}
```

```json
{"status":"sealed","draftHandle":"d_q9Vxd3jh4rKXj87s","stageVersion":3,"baseRevision":"12","documentId":"d472443b398b4ff1ae76d8d7ffd7bc01","epoch":"1","requestId":"41","payloadHash":"ea84f681b02031c6aaab0db7d06466e18ad8857bb9061408115e505fba8ca112","expiresInMs":46000}
```

The hash and handles in the examples are illustrative server output. Repeating
preview at the same version while the sealed draft is available returns the
same durable identity. A lost reply can be recovered this way in the original
binding. New appends fail with `SEALED_TRANSACTION`. A seal failure before
checkpoint replacement leaves the draft available within its original lease.
An uncertain seal freezes every dependent store operation. Until the seal
has a verified identity, the client must stop. The trusted launcher must
restart and verify the store, retiring any orphaned intent before accepting
new work. A caller without the pair cannot commit or reconcile that request.

For Automate, `model.discard` takes exactly one of `{draftHandle}` or the durable
scope and pair shown below. The first discards an owned unsealed draft or
cancels its sealed request, and the second cancels only the identified durable
request. A late cancellation returns the original terminal outcome. Propose
uses the draft/proposal handle through native review; the Propose seal returns
the sealed proposal state and summary through the host, without the durable
publication pair. Any durable intent is host-owned. Proposal-only status and
notifications report own proposal lifecycle, independent of `model.status` and
`model.reconcile`, which are available only to Automate. Only native human
approval can publish a Propose seal. R159 controls its disconnect, expiry and
review lifecycle.

The following arguments are identical for Automate `model.commit`,
`model.status`, `model.reconcile` and durable `model.discard`. They select the
already bound document and outcome epoch. They take no draft handle, revision
override, path or commands.

```json
{"documentId":"d472443b398b4ff1ae76d8d7ffd7bc01","epoch":"1","requestId":"41","payloadHash":"ea84f681b02031c6aaab0db7d06466e18ad8857bb9061408115e505fba8ca112"}
```

The coordinator checks the exact base snapshot, durable base fingerprint,
authorization and lease for pending work. A confirmed commit advances the
revision once with one undo task. It stores the bounded original result,
including mappings and undo metadata, with the candidate. Terminal retries
return the original outcome and result even if the current live revision has
advanced. Publication does not implicitly save or export the document.

Known durable outcomes return `status`, the four scope and identity fields,
and `baseRevision`. The default committed `result` contains the original
`revision` and `created` body IDs, with an empty array if none survive.
Aborted outcomes contain `result.reason`. Pending outcomes omit `result`.
Unknown outcomes return `status`, `documentId`, `epoch`, `requestId` and
`reconciliationRequired:true`. An unsealed discard returns `draftHandle`
and `status:"discarded"`.

| Starting state | Effect and resulting state |
| --- | --- |
| No draft | Explicit begin creates version 0. Reads leave state unchanged. |
| Unsealed | Valid append advances version once. Failure or replay leaves it unchanged. Discard, expiry, disconnect or changed base retires the draft. |
| Sealed, pending | Exact valid commit publishes after durability. Discard records an abort. Expiry, stale base or lost staging makes pending work ineligible and leads to a scoped or trusted abort. |
| Checkpoint replacement uncertain | Freeze dependent operations. Status reports unknown. Reconcile a matching commit or abort by its original identity. An unidentified seal requires trusted restart. |
| Committed or aborted | The receipt is terminal. Commit, status, cancel and reconcile return that outcome without another edit or history entry. |
| Unknown or pruned | No matching receipt is available. The identity cannot create work or establish that publication did not occur. |

## Lost reply and scoped reconciliation

Suppose commit of request `"41"` succeeds but its reply is lost and the process
exits before saving. A normal reopen against the older input requires
recovery. The trusted launcher opens the original document and original
outcome store with explicit recovery enabled. Startup validates the checkpoint
and recovers the latest verified native before/after pair and undo entry. The
caller sends the same four arguments to `model.status` and, for reconciliation,
`model.reconcile`. Both return the same terminal outcome. Any authorized
projection of additional stored members preserves their original values.
For this example the default projection is:

```json
{"status":"committed","documentId":"d472443b398b4ff1ae76d8d7ffd7bc01","epoch":"1","requestId":"41","payloadHash":"ea84f681b02031c6aaab0db7d06466e18ad8857bb9061408115e505fba8ca112","baseRevision":"12","result":{"revision":"13","created":["73"]}}
```

Revision 13 is published and dirty on that recovered binding. The designated
native file still contains its previous saved revision. With a separate save
grant, `model.save` checks `{"documentId":"d472443b398b4ff1ae76d8d7ffd7bc01","expectedRevision":"13"}`
against the current binding and returns its own save receipt from the existing
session save path. Recovered work uses the separately selected output copy.
A save failure or uncertain save leaves the durable publication receipt
intact. `result.revision` identifies the original publication, while
`model.summary` describes live revision and dirty state. Recovery verifies
stored model bytes and an undo delta. If restart lost an uncommitted sealed
candidate, trusted startup or scoped reconciliation records
`STAGING_UNAVAILABLE`. No post-restart operation recreates staging from raw
commands.

Legacy `TransactionCoordinator::reconcile()` takes no identity. It synchronizes
the store, can publish a retained candidate, and aborts orphans across the
store. Legacy `transaction.status` can also retire drafts and record aborts.
Compact requires a scoped coordinator path. On the owner thread, apply these
rules before invoking any effectful primitive:

1. Check the Automate grant, bound session, store, document and epoch, and
   canonical ID/hash syntax before lookup. A scope mismatch fails before
   accessing the store. For a retained identity compare its exact hash before
   any logical mutation. A mismatch is `REQUEST_CONFLICT`. A caller-supplied
   pair cannot select or substitute the retained publication.
2. On a ready store, `model.status` is observation only. It returns the stored
   outcome, including pending intent awaiting authorized resolution, with no
   retirement. A matching terminal `model.reconcile` returns the same receipt.
   Matching pending work with valid staging remains pending. Matching stale,
   expired or orphaned pending work can be aborted with its verified reason.
   An absent or pruned record returns `status:"unknown"` and
   `reconciliationRequired:true`; no record is created.
3. Before each commit or abort checkpoint write, retain the operation kind,
   scope, ID and hash, plus the prepared publication or intended abort reason.
   This includes aborts during discard or reconciliation. Preserve that record
   on uncertainty. Only the matching identity can trigger synchronization.
   The checkpoint is the store's durability unit. Verify the matching record
   before applying effects. Status alone never synchronizes.

   - For an uncertain commit, publish once only if the verified commit is the
     latest candidate, its stored bytes equal the retained candidate and the
     live base stamp still matches. If verified pending, record an abort with
     reason `VERIFIED_NO_COMMIT`. If this abort becomes uncertain, retain the
     new abort operation and keep the candidate fenced.
   - For an uncertain abort, return the verified abort receipt or, if the
     record is still pending, retry only that abort with the retained reason.
     This path requires no publication object and cannot publish a candidate.
   - A verified abort releases the matching staging and any retained candidate.
     Missing, corrupt or divergent evidence leaves the binding blocked.
     A different identity cannot start reconciliation or learn the retained
     identity. Unidentifiable writes require trusted recovery.
4. Scoped calls never sweep unrelated drafts or outcomes, release another
   candidate or use legacy store-wide reconciliation as a fallback. Trusted
   launcher startup may synchronize the bound store, restore its latest
   verified candidate and retire lost staging under ADR 0024. Those are
   launcher-owned effects, independent of any client pair.

If request `"41"` instead encounters possible checkpoint replacement while
the original coordinator is still running, `model.status` with the same
arguments reports:

```json
{"status":"unknown","documentId":"d472443b398b4ff1ae76d8d7ffd7bc01","epoch":"1","requestId":"41","reconciliationRequired":true}
```

With the same arguments, `model.reconcile` returns the committed projection
above if the exact commit is verified. If the checkpoint verifies pending
intent and no commit, it returns the scoped outcome with `status:"aborted"`
and `result:{"reason":"VERIFIED_NO_COMMIT"}`.

## Limits and errors

Apply ADR 0185 discovery and search bounds and the current registry budgets.
Compact arguments and the full normalized cumulative batch each fit 64 KiB of
compact JSON. A draft admits at most 100 cumulative steps counting nested
commands and assertions. Honor the existing measurement evaluator limits
including 32 assertions and 16 distinct target bodies. Admit at most four
drafts per coordinator, with a shared retained ceiling of 1 GiB as reported by
the current registry. Charge proposals, transcripts, output references and
cached receipts against that ceiling. Limit a connection to 256 live target
handles and expire each no later than 60 seconds after issue or earlier on scope
invalidation. Capacity refusals do not silently evict valid handles.

Draft lifetimes are monotonic, 1–300 seconds from begin, default 60. Seal uses
only the remaining whole seconds and refuses with less than one second left.
Retries never extend lifetime. Bound private inspection at 16 KiB input and
256 KiB output, diff pages at 100 records, transaction structured replies at
272 KiB and stored results at 256 KiB. Enforce transport limits including the
serialized MCP framing and duplicated text/structured result where used.
Outcome capacity is 10,000 records and `outcomeStoreBytes` as reported by the
registry. Retain terminal outcomes at least 30 days under ADR 0023's admission
policy, with the latest recovery pair and ID high-water mark preserved.
Enforce response and retained receipt budgets before irreversible effects.

Malformed MCP envelopes use JSON-RPC errors. Tool failures use
`isError:true` and a closed structured object with required `code` (stable
string), `message` (diagnostic string up to 2048 characters), `path` (JSON
Pointer into original arguments, empty string for the whole request),
`effects`, and `details` (an object, empty when absent). `effects.evaluation`
is `not_started` or `started` for this call's private execution, and
`effects.draft` is `unchanged`, `advanced`, `sealed`, `discarded` or `unknown`.
`effects.publication` is `unchanged`, `published` or `unknown`.
`effects.outcome` is `unchanged`, `pending`, `committed`, `aborted` or `unknown`
and describes this call's effect on the durable record. An uncertain durable
write reports `unknown` for its affected state and requires the original
identity or trusted recovery. On scope and authorization failures
omit foreign state from details. Return success envelopes for observed states
such as `aborted` and `unknown`, with an abort reason for aborted outcomes.
Those states are not transport failures.

Apply the same closed error schema to compact failures generated before
backend dispatch. For example, `RATE_LIMIT` returns `path:""`,
`details:{"retryAfterMs":500}`, `effects.evaluation:"not_started"` and
`unchanged` for all other effects. Preserve the existing full MCP envelope
with its top-level `retryAfterMs`.

Keep shared error codes where applicable. Use `INVALID_REQUEST` for malformed
arguments, `WRONG_DOCUMENT` or `WRONG_EPOCH` for mismatched explicit scope,
`PERMISSION_DENIED` for denied effects, and `INVALID_HANDLE` for invalid or foreign
handles. An owned stale or expired draft may report `STALE_REVISION` or
`TRANSACTION_EXPIRED` while its identity remains known. Report the current
version for authorized `STALE_STAGE_VERSION` and append `REQUEST_CONFLICT`.
Retain core validation, assertion and admission codes, including
`ASSERTION_FAILED`, `MEASUREMENT_UNAVAILABLE`, `LIMIT_EXCEEDED`, `STAGE_LIMIT`
and `OUTCOME_LIMIT`. Preserve actionable paths and typed bounds. For example,
a width of `1400` in a compact window resize returns:

```json
{"code":"INVALID_REQUEST","message":"Width is outside the supported range.","path":"/steps/0/input/width","effects":{"evaluation":"not_started","draft":"unchanged","publication":"unchanged","outcome":"unchanged"},"details":{"minimum":0.3,"maximum":10,"unit":"m"}}
```

R128/R130 conformance exercises the examples through public dispatch. Include
cross-session handles, stale base after undo, unauthorized nested steps and
replays, assertion rollback, replay conflict, lost seal reply, and a lost
commit reply both before and after restart. Inject uncertainty on each side of
checkpoint replacement with a second pending identity. Verify that wrong
document, epoch, ID or hash cannot publish or abort either request and that
reconciliation of the matching pair affects only that request. Verify undo
and native file bytes independently of the durable receipt.
