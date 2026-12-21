# 0184 — MCP handshake compatibility

**Decision updated for 1.16.1.** Keep MCP `2026-07-28` as the default
under [ADR 0028](0028-local-mcp.md). Offer a separate file stdio adapter
for the observed Cursor handshake.
[R152](../PR_ROADMAP.md#r152), [R153](../PR_ROADMAP.md#r153).

## Observed compatibility

On Linux, Claude Code 2.1.346 (`claude mcp get sketchyup`) reported Connected
and Codex CLI 0.177.3 (`mcpServerStatus/list` through its app server) reported
67 tools. Both sent `server/discover` followed by `tools/list` at `2026-07-28`
over stdio to installed SketchyUp CLI 1.9.0. Codex's driver sent `initialize`
on its separate app-server connection. These client checks cover discovery and
listing only. The installed walkthrough exercised model operations separately.
Cursor was unavailable during those checks. [R123 client matrix](../verification/R123-client-handshakes.md),
[CLI walkthrough](../AI_MODELING.md#connect-edit-and-reopen-over-stdio).

## Cursor CLI and the 1.16.1 adapter

Cursor CLI `2026.12.15-99da7c2` on Linux twice sent `initialize` with
`protocolVersion: 2025-11-25` and no native request metadata. The default
server returned `-32602`. This triggered R153. The client identified itself
as `Cursor 1.0.0` on the wire. The installed build identifies the tested
version more precisely. See [local verification](../verification/1.16.1-stabilization.md).

The explicit `--mcp-adapter 2025-11-25` option selects a tools-only session.
After `initialize` the client sends `notifications/initialized`. The adapter
supports ping, listing, calls and cancellation. It translates envelopes for
the existing dispatcher and omits the native result marker on replies.
It does not provide resources, subscriptions or desktop access. Client
capabilities cannot select a profile or add grants.

## Default negotiation and refusal

Validate `params._meta` protocol version and client capabilities on each request.
`server/discover` advertises only `2026-07-28`. Discovery is optional for a
correctly versioned request. There is no automatic downgrade or legacy fallback.
The synthetic legacy `initialize` probe at `2025-11-25` failed with `-32602`
because it lacked the required metadata. With valid current metadata,
`initialize` reached dispatch and failed with `-32601` (unknown method).
`server/discover` carrying the unsupported version in metadata returned
`-32022` with the requested and supported versions. An incompatible client
needs a build that speaks the advertised protocol.
[R120 probes](../verification/R120-automation-audit.md),
[R123 controls](../verification/R123-client-handshakes.md#synthetic-server-only-control).

## Conditions for additional adapters

Extend only when an installed target client with a known build reproducibly
requires a different handshake. Record the wire exchange and exact protocol
version before selecting an explicit versioned adapter for full and compact.
Keep version negotiation at the wire boundary. The launcher or native user
consent fixes the binding, profile, grants, document or window, and any outcome
store or destination. Negotiation and capability metadata convey no authority.
All normalized calls, including nested commands and queries, must pass the
same backend checks. Compact has no fallback to a richer route. Inspection,
private proposals, publication and separate image, save and export grants
retain their [ADR 0185 boundaries](0185-mcp-authorization.md).

Before claiming compatibility, replay every claimed installed client/version
and test parity on full and compact against their native handshake paths.
Compare catalogs and scope, allowed and denied calls (including nested and
cross-document calls), durable effects and retries, JSON-RPC errors and tool
`isError` results, rate and size limits, and actionable refusal of unsupported
versions. Count all mandatory startup reply bytes including framing against
the compact 48,408 B budget. Enforce the full one-page catalog ceiling from
ADR 0185.
