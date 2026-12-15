# 0188 — Desktop proposal lifecycle and nonblocking review

**Status. Proposed architecture for [R159](../PR_ROADMAP.md#r159).** This decision
gates [R140](../PR_ROADMAP.md#r140) and [R141](../PR_ROADMAP.md#r141). It extends
[ADR 0185](0185-mcp-authorization.md) for desktop authority and transport and
[ADR 0186](0186-compact-modeling.md) for the Propose draft and seal contract.

## Native ownership and review

The user explicitly starts a private `Propose` listener bound to one window
and its in-memory document session. The window's shared host review service
owns one slot, the native coordinator and the outcome fence. The panel's
Reconcile action and the window's fence use that service even with no embedded
provider or running Propose listener. Use the existing borrowed-document
publication path to preserve native history and add one undo entry.
[ADR 0037](0037-native-assistant-transactions.md),
[coordinator](../../src/automation/transaction_coordinator.cpp),
[panel](../../src/app/assistant_panel.cpp), [window](../../src/app/window.cpp).

Acquire the slot on accepted external `model.draft_begin` or at embedded
editing-task start, before clearing any overlay or starting credential lookup,
provider turns or clarification. A contender gets a busy refusal without
learning who owns the slot. Hold it through review and retirement, including
failed cleanup. Release it when the task ends and any durable outcome is
verified. Route panel actions and shortcuts through the
current slot. Apply, Discard and any embedded Refine action on a sealed
preview must carry the exact internal `(requestId, payloadHash)` displayed at
review. Refine retires that seal before staging new work.

Serialize socket dispatch, slot changes, native edits, review actions and
teardown on the document owner thread. Inspection, navigation and ordinary
editing continue during staging and review. A competing edit accepted first
invalidates the proposal. An Apply accepted first becomes its own history
entry. Native review and cleanup proceed independently of socket input,
notification delivery and client replies.

## Dispatch and authority

Use ADR 0185's fixed, consented command and image grants for the lifetime
of the listener. The embedded panel's per-request destructive and shared
toggles confer no Propose authority. Check binding, grant, scope and matching
discriminators for the entire request, including every nested command and
query after lowering, before dispatch can prune, stage or call the outcome
store. Resolve step-dependent targets in private preparation and authorize
their actual scope before executing the dependent step.

Deny client `model.commit`, `model.status`, `model.reconcile`,
`model.save` / `document.save`, `report.schedule`, `model.export`, and
`view.capture` without its separate grant, directly or nested. Reject raw
transaction calls, including `transaction.commit`, `transaction.cancel`,
`transaction.status`, `transaction.reconcile` and `transaction.abort`.
`model.discard` can request retirement only through the host lifecycle for
the caller's own draft or proposal. An internal durable pair confers no
client authority.

Serve draft describe, inspect and diff from bounded owned snapshots, with
scope, version and lifetime checks, and proposal status and notifications
from the host's in-memory projection. These read paths perform no pruning,
outcome-store opens, lookups or writes, cancellations, reconciliation or
publication. Keep lifecycle maintenance outside legacy dispatcher read
paths. [Dispatcher](../../src/automation/transactions.cpp),
[native bridge](../../src/automation/native_assistant_session.cpp).

## Seal, Apply and retirement

`model.preview` seals the exact candidate under ADR 0186. Complete native
lock, scope, base, lease and admission checks before the durable begin.
A seal failure before checkpoint replacement preserves an otherwise
eligible draft within its lease. If a check fails after a known durable begin,
retire that exact intent through host cancellation. Keep the pair private.
The seal reply carries the proposal handle, review state and bounded summary.
Show origin, target, instance versus definition scope and measured changes
with keyboard-accessible Apply and Discard. Numerical review works with
capture disabled.

Propose Apply requires explicit human approval in the window even in embedded
assistant direct mode. Recheck the active pair, base revision and snapshot,
target and scope, recorded selection/context dependencies, native locks,
idle modeling gesture and deadline. Publish the retained prepared edit once
through the coordinator. Apply creates no save, export or schedule effect.
Discard never undoes published history.

At staging record the exact hierarchy paths and any dependencies used to
resolve targets or authorize scope. Selection is a dependency only when the
host explicitly binds target resolution or scope to live selection metadata.
An explicit entity/path handle alone has no live selection dependency.
Editing context is a dependency when the authorized scope is pinned to the
active native editing path. Invalidate when a recorded dependency changes.
Camera motion and unrelated selection changes preserve review. A newly
ineligible lock, target or scope retires the work as stale at review or
Apply, even without a revision change. Undo cannot revive an invalidated seal.

Use the original monotonic draft deadline from compact begin. A seal's
deadline is the earliest of that deadline, five minutes from seal and the
coordinator's eligibility limit. Check expiry at dispatch, on a host timer
and immediately before accepting durable commit work. If the final monotonic
check fails, abort as expired. If the store's wall-clock guard returns
`expired_before_commit`, treat it as the same expired retirement. Route
either expiry abort through the cancellation rules, including any checkpoint
failure. Replay, reconnect and reads never extend the lease.

| Event | Unsealed draft | Sealed, pending review | Uncertain seal, Apply or abort |
| --- | --- | --- | --- |
| Human Apply | Refuse. | Publish the exact eligible seal. A busy gesture requires a new explicit Apply. A stale action cannot approve a successor. | Refuse. |
| Human Discard or authorized `model.discard` | Drop draft and release slot. | Disable Apply, clear overlay and abort the exact intent as discarded. | Preserve host reconciliation. |
| Competing edit, undo/redo, changed dependency or newly ineligible lock | Retire affected draft as stale and release slot. | Clear review and abort as stale. Keep any accepted human change. | Fence dependent edits. |
| Client connection ends | Drop draft and release slot. | Detach. The window can still Apply or Discard within the lease. | Detach and retain the host record, slot and fence. |
| Lease expires | Drop draft and release slot. | Disable Apply, clear overlay and abort as expired, even with zero clients. | Keep Apply disabled and retain the slot and fence. |
| Propose listener stops or consent is revoked or changed | Drop any external draft. | Clear any external review and abort its pending intent. | Revoke external access and retain host reconciliation. |
| Window closes or document is replaced, including reopening the same file | Close Propose access and drop the draft before Save/Discard confirmation. | Close Propose access and verify abort before Save/Discard confirmation. | Refuse close or replacement before entering Save/Discard confirmation. |

Propose stop or revocation immediately closes the listener, drops clients and
invalidates proofs before cleanup. It leaves the shared host, Reconcile
control and any embedded slot in place. For normal window close or document
replacement, check the shared fence first, then close Propose access and
retire active work across both origins before prompting to Save or Discard.
If retirement is uncertain or abort is still unverified, keep the window
open. Retire the native session only once replacement or close is approved.
Canceling the prompt leaves the document open with proposals already retired.

Latch cancellation reason and remove Apply eligibility before requesting the
scoped abort. Expose the ineligible proposal as retiring until the abort
is verified. For a known pre-checkpoint failure, make at most one automatic
cleanup retry without waiting on any client. If it still fails, show a
host-visible cleanup error and Retry action. Keep the slot and disabled Apply
until the host verifies retirement. A retry that crosses an uncertain
checkpoint enters reconciliation. A known pre-checkpoint Apply failure
without a retirement condition leaves the seal eligible for a new explicit
Apply within its lease. Late Discard or expiry after confirmed Apply
preserves the applied outcome.

## Proposal handles, reconnect and status

In the successful external begin reply issue an opaque `proposalHandle` in
a namespace distinct from `draftHandle`, plus an independent cryptographically
random 256-bit `resumeSecret` encoded as unpadded base64url. Keep the secret
in client memory and a verifier in host memory. Compare verifiers in
constant time. Exclude the secret from UI, logs, journals,
notifications and errors. The peer UID admits a connection to the listener.
The proposal handle locates a record and the secret proves ownership on
reattachment.

Use `draftHandle` for the unsealed draft, including discard. The original
connection may use it to discard its pending seal. Once durable begin is
accepted or its outcome is uncertain, proposal status and subscription take
`{proposalHandle}`. The handle is unavailable to those operations while the
draft is unsealed. `model.discard` also accepts exactly `{proposalHandle}` for
an owned pending seal, including after reattachment. Uncertain and retiring
records permit observation only. Late discard of an owned terminal seal
returns its original state without an effect.

For same-connection lost-seal-reply recovery, a matching `model.preview`
retry at the sealed version returns the same handle and summary while review
is pending. During uncertainty, retirement or terminal retention it returns
the handle and current proposal status without resealing. Keep the original
connection's draft handle and sealed version as a bounded replay alias for
that purpose while the proposal record exists.

On socket disconnect, close, error or backpressure drop, mark the connection
inactive, release its client slot and detach all owned sealed, uncertain,
retiring and retained terminal records synchronously on the owner thread.
Drop connection-owned drafts, ephemeral handles and subscriptions. Finish
logical teardown before accepting another connection or dispatching another
request. Socket object destruction may be deferred, and admission must
process any already-dead attachment before checking capacity or takeover.
[Native MCP](../../src/app/native_mcp.cpp).

Reattach over a checked socket using `{proposalHandle,resumeSecret}`. Verify
proof, listener generation, document ownership stamp and current grant, and
attach the detached record in one owner-thread operation. Retry on that
connection is idempotent. A handle alone grants no access, and a second live
connection cannot take over an attachment. Use a uniform unavailable
response for invalid proof, foreign or missing records and takeover. A new
connection receives only scoped lifecycle access, with no restored draft,
inspection, selection or subscription handles. Reopening, listener restart
and revocation invalidate old proofs.

Status projects state, reason, remaining time and the original applied
revision when known. Subscriptions are opt-in and connection-owned. Recheck
binding, grant and ownership on registration and delivery, and coalesce to
one pending state update per subscription within socket bounds. Drop slow
connections. After reconnect the client reads the latest snapshot and
subscribes again. The path exposes no preview data, durable pair, unrelated
records or replay queue. It may report ineligibility pending host retirement.

Retain at most 32 terminal sealed records per listener for up to five minutes
after resolution, evicting the oldest terminal record first. They hold the
bounded status projection, ownership and replay metadata and consume no
review slot. Absence provides no evidence about publication. Keep unresolved
host records until reconciliation or verified retirement, and discard all
client-visible records on binding teardown.

## Uncertain durable outcome

Before checkpoint replacement, retain the bound identity and intended
direction in host state:

- For seal, capture the prospective `(requestId, payloadHash)` from durable
  begin's allocation before it writes. Treat an uncertain seal as
  intended-abort with a seal-failure reason. A successful begin returns the
  same pair. Any post-begin retirement, including expiry or admission
  failure before the seal reply, records intended-abort for that pair before
  attempting cancellation.
- For Apply, record intended-apply with the exact pair, original base and
  retained publication candidate. For discard, stale retirement or expiry,
  record intended-abort with the exact pair and reason. If the store's
  final wall-clock check chooses expiry, record intended-abort before its
  abort write.

On uncertainty report unknown, clear Apply and the overlay, and retain
identity, direction, any publication candidate, the slot and the shared
fence. Fence manual and embedded dependent edits, new drafts, staging,
seals, save and normal close or replacement. Client teardown and deadline
expiry still run and cannot clear uncertainty.

Only the host reconciles against the verified reloaded checkpoint for the
same document and store. For intended-apply, verify a durable commit
matches the retained candidate and original live base, then publish once.
A verified abort retires the intent. If the record is still pending, switch
to intended-abort and record a verified-no-commit abort. For intended-abort,
verify the existing abort or abort the exact reloaded pending record even
if it still has a staging binding. For an uncertain begin only, verified
absence of the prospective identity in the pre-begin checkpoint establishes
that no intent was created. Keep the fence if the expected outcome cannot
be verified, including a mismatched identity or another uncertain checkpoint
during reconciliation. Clear it only after verified retirement or
publication. Reconciliation never returns the intent to review or replays
commands. On forced process exit preserve the journal for explicit native
recovery under [ADR 0037](0037-native-assistant-transactions.md).
[Outcome store](../../src/io/outcome_store.cpp).

## Acceptance for R140 and R141

- **Authority.** Exercise direct and nested denials, mixed discriminators,
  a forbidden later child, ungranted capture and attempts using an internal
  pair. Assert no stage advance, output effect, outcome-store access or
  unrelated cleanup. Assert zero outcome-store calls for draft and proposal
  reads, including expired or uncertain observations. Reuse ADR 0185's
  private endpoint and peer rejection cases.
- **Ownership.** Race two clients and an embedded task starting credential
  setup. Drop sockets before seal, after seal acceptance and after terminal
  resolution before delivery. Reconnect immediately at the client limit.
  Reject missing, wrong and revoked proof, foreign handles and simultaneous
  takeover. Verify same-connection seal replay, scoped reattached discard and
  original applied revision after a lost reply. Exercise backpressure,
  late discard after Apply and terminal record eviction.
- **Review.** Apply and undo once. Reject duplicate or stale actions. Apply,
  discard and expire detached seals. Delay the timer and force expiry at
  both final commit gates. Change selection, editing context, locks and
  history, including changes unrelated to the target. Verify stale retirement
  preserves the human edit. Exercise keyboard review, a narrow window, both
  themes and 1×/2× on X11 and Wayland.
- **Teardown and recovery.** Inject pre- and post-checkpoint failures at
  seal, Apply, cancellation and reconciliation abort. Verify bounded cleanup
  retries, exact identity recovery and no revival of pending review. Stop or
  revoke Propose during uncertainty and while the embedded assistant owns the
  slot. Verify Reconcile with no provider or listener. Check that failed
  retirement blocks close before Save/Discard and that reopening the same
  file invalidates old access.

Use deterministic local fixtures with controlled clocks, fake clients and
coordinator fault injection. [Socket tests](../../tests/native_mcp_tests.cpp),
[bridge tests](../../tests/native_assistant_session_tests.cpp),
[panel tests](../../tests/assistant_panel_tests.cpp).
