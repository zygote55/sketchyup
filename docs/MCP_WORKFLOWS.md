# Review the same room edit in a window and a file

Widen the left window on the front wall from 1.2 m to 1.4 m outer width.
Keep the right window at 1.2 m. The room recipe names the left occurrence
**Window A** and the right occurrence **Window B**. Both start with the same
component definition. An instance-scoped resize gives Window A its own
definition and updates its wall opening.

Use an installed SketchyUp desktop and CLI from the same build. Both
walkthroughs work with a compatible local stdio client and require neither a
live AI provider nor Blender. The desktop workflow uses Linux local MCP.
Follow the [installed file and artifact walkthrough](MCP_ARTIFACTS.md) for
the headless counterpart.

## Access and publication

| Operation | Inspect, desktop or file | Propose, desktop | Automate, file |
| --- | --- | --- | --- |
| Discover and measure the live model | Bound window or input file | Bound window | Bound input file |
| Stage and measure a private draft | Denied | Own draft and granted modeling commands | Own draft and granted modeling commands |
| Seal and publish a draft | Denied | Client seals with `model.preview`. A person uses **Apply** in the bound window. | Client seals with `model.preview` and commits to the bound model and outcome store. |
| Drop a pending draft or proposal | Unavailable | Client can discard its own work. The window also offers **Discard** for a sealed proposal. | Client can discard its own work. |
| Observe or recover publication | Unavailable | Client reads its proposal lifecycle with `proposal.status`. The window owns durable reconciliation. | Client uses scoped `model.status` or `model.reconcile` with the original commit identity. |
| Request an image | Separate image grant for a viewport thumbnail or a live file preview, according to the binding | Separate checkbox for a viewport thumbnail | Separate launch grant for a live or draft file preview |
| Save a native copy or export an artifact over MCP | Denied | Denied | Separate launch-bound destinations for saving and exporting |
| Raw transactions, arbitrary file paths, shell or network | Denied | Denied | Denied |

Local desktop consent binds one window and its current in-memory model, including
unsaved changes. Local processes running under your Linux user account can use
the private socket while the grant is active. The profile and thumbnail grant
are fixed until revocation. [Desktop consent](MCP_DESKTOP.md) ·
[Authorization and scope](decisions/0185-mcp-authorization.md)

## Prepare the same room

Run the shipped room recipe once with an installed CLI. Set `prefix` to your
installation directory.

```sh
prefix=/usr
cli="$prefix/bin/sketchyup-cli"
examples="$prefix/share/doc/sketchyup/examples"
umask 077
work="$(mktemp -d)"
"$cli" --recipe "$examples/room-recipe-v1.json" --new \
  --output "$work/Original room.sketchyup" \
  --outcomes "$work/Setup outcomes"
```

Open **Original room.sketchyup** in the desktop window for the first
walkthrough. Use the same file as the input for file Automate. Carry out desktop
Apply and Undo before saving the desktop model so the original on disk remains
available as the baseline.

## Inspect the window

1. In the room window, choose **View → Local MCP Inspect or Propose…**.
   Leave **Inspect** selected and **Allow viewport thumbnails** unchecked.
   Click **Start Inspect** and **Copy command**. Use the copied
   `sketchyup-cli --mcp-connect` command and its socket argument as the
   client's stdio server.
2. On that connection, send `server/discover`, `tools/list`, and
   `model.summary`. The summary reports `binding: "desktop"`,
   `profile: "inspect"`, and `grants.image: false`. Verify that direct calls
   to `view.thumbnail` and `model.draft_begin` fail as unknown tools and
   neither appears in the list.
3. Call `model.find` using the following arguments. Replace the document ID
   and revision with the values in `model.summary`.

   ```json
   {
     "documentId": "<documentId>",
     "expectedRevision": "<revision>",
     "filters": {"role": "window", "kind": "component"},
     "frame": {"space": "world"},
     "bounds": {
       "minimum": [-100, -100, -100],
       "maximum": [100, 100, 100],
       "relation": "intersects"
     }
   }
   ```

   Confirm both placements are in **Recipe room**. Window A has the lower
   world X position in this recipe. The X extents
   (`bounds.maximum[0] - bounds.minimum[0]`) measure 1.2 m for both windows.
   The spatial filter requests bounds in world coordinates. Use the occurrence
   coordinates for this room and ask for clarification if your own model
   has several equally plausible matches.
4. Open **MCP Inspect active** in the window and choose **Revoke access**.

For a raw stdio client, send one newline-terminated JSON-RPC object per
request. Use `tools/call` with `params.name` and `params.arguments` for
named tools. Every request includes
`params._meta["io.modelcontextprotocol/protocolVersion"]` set to the supported
version (currently `2026-07-28`) and
`params._meta["io.modelcontextprotocol/clientCapabilities"]` set to an empty
object. For tool replies, check both the JSON-RPC `error` and `result.isError`
before reading `result.structuredContent`. [Connection setup](MCP_CONNECTION.md)

## Propose, review, Apply, and Undo

1. Open the Local MCP dialog again. Explicitly select **Propose**, leave
   thumbnails unchecked, and click **Start Propose**. Copy and run its new
   bridge command. Repeat discovery and confirm `model.summary` reports
   `profile: "propose"`. Verify `view.thumbnail`, `model.commit`,
   `model.save`, and `model.export` are absent and direct calls fail.
2. Run `model.find` again. Use Window A's fresh `targetHandle` from this
   connection. Call `model.draft_begin` with `documentId` and
   `expectedRevision` from the new summary. Keep the returned
   `proposalHandle` and `resumeSecret` in client memory for reconnection.
   Call `model.modify` with the returned draft handle and version:

   ```json
   {
     "draftHandle": "<draftHandle>",
     "expectedVersion": 0,
     "operationId": "widen_left",
     "steps": [{
       "stepId": "resize",
       "input": {
         "command": "assembly.window.resize",
         "body": {"targetHandle": "<Window A targetHandle>"},
         "scope": "instance",
         "width": 1.4
       }
     }]
   }
   ```

3. Call `model.compare` with `draftHandle` and `expectedVersion` from the
   append receipt's `stageVersion`. If the reply includes `nextOffset`,
   fetch the remaining pages with that offset and the same version. Check the
   `beforeRevision` and `afterRevision`. Record the following evidence
   from the measured rows. File Automate returns the corresponding
   comparison under `data` from the `model.inspect` query
   `proposal.compare`.

   | Measured item | Before | Proposed |
   | --- | ---: | ---: |
   | Window A outer width | 1.2 m | 1.4 m |
   | Window A wall opening width | 1.2 m | 1.4 m |
   | Window B outer width | 1.2 m | 1.2 m |
   | Window B wall opening width | 1.2 m | 1.2 m |

   Window A's instance changes to a unique definition. Window B's instance
   and definition stay the same. Check that `model.summary` still reports
   the original live revision.
4. Call `model.preview` with the same draft handle and version. The reply
   reports a pending proposal. In the window, open **MCP proposal** and
   check the Assistant panel for the **External MCP proposal**, Window A,
   instance scope, and the **Before** and **Proposed** measurements.
5. Choose **Apply** in the Assistant panel. The revised window and wall
   opening appear in the live model in one history entry. Read the applied
   revision with `proposal.status` and check the two live widths again
   with `model.find`. Choose **Edit → Undo** once and rediscover both
   placements at the new live revision. Both widths return to 1.2 m.
   The proposal receipt still records the original applied revision.

Run the native regression fixture from a desktop-enabled build with a
working display and OpenGL. Its executable needs the sibling
`sketchyup-cli`. It places the same recipe into an open window, runs the
copied bridge command, and exercises both consent profiles, detached review,
keyboard Apply, native Undo, and a competing native edit.

```sh
/absolute/build/desktop_room_proposal_tests
```

## Repeat with file Automate

Use **Original room.sketchyup** with a dedicated outcomes directory and an
explicit output copy. Stage the same target and compare the same measurements
before committing. Then save the committed model to the bound copy and
export to the separately granted artifact destination. Reopen the saved
model in Inspect and verify both widths. Verify the artifact's content and
its receipt's revision, byte count and SHA-256. The companion walkthrough
includes the exact file launch, render fallback, and artifact verification
commands. [File workflow and artifact evidence](MCP_ARTIFACTS.md)

## Recover an interrupted edit

| Situation | Recovery |
| --- | --- |
| The selected target is ambiguous, the revision changed, or a handle is stale | Refresh `model.summary`, rerun `model.find`, and confirm the intended occurrence before preparing a new edit. Handles are connection-scoped. A live selection change alone leaves an explicitly targeted proposal independent of the new selection. |
| An ordinary native edit wins while a proposal is pending | The accepted edit remains in the window. The old proposal retires with `STALE_REVISION`. Refresh the model and prepare a fresh proposal if the change is still wanted. Undoing the competing edit leaves the old proposal retired. |
| The bridge disconnects before sealing | The host drops the unsealed draft. Connect again, rediscover the target, and start a fresh draft. |
| A seal reply is lost and the connection survives | Retry `model.preview` on the same connection with the original draft handle and sealed version. The reply identifies the same proposal. |
| The bridge disconnects after sealing | The window can still Apply or Discard while the lease is valid. Reconnect using the same active listener and send `proposal.reattach` with the original `proposalHandle` and `resumeSecret`. Read the current status and subscribe again if needed. If Apply already happened, a retained receipt returns the original applied revision. |
| A proposal expired, the listener was revoked, or the window was closed or reopened | Check the window for the current model. A pending lease cannot be extended by reconnecting. Revocation and replacement invalidate old proofs. Give fresh consent and rediscover before any new draft. A missing receipt cannot establish whether publication happened. |
| The desktop panel reports an unknown outcome or unverified cleanup | Use **Reconcile** for an unknown outcome or **Retry cleanup** for a verified cleanup failure. The bound window owns recovery even with the listener stopped. Wait for the window to confirm the outcome before resuming edits or closing it. |
| A file commit reply is lost | Keep the original outcomes directory and the seal's `documentId`, `epoch`, `requestId`, and `payloadHash`. Check `model.status` or use identity-scoped `model.reconcile`. If reopening is needed, use `--recover-latest` with the original input and outcomes directory, then verify both placements before saving the copy. |
| Images are denied or a headless render reports `RENDER_UNAVAILABLE` | Continue with numerical comparison and model inspection. The file guide lists the optional runtime requirements for matched PNGs and PDF export. |

[Desktop proposal lifecycle](decisions/0188-desktop-proposals.md) ·
[Headless preview runtime and fallback](MCP_PREVIEW.md#runtime-and-fallback) ·
[File commit recovery](skills/sketchyup/SKILL.md)
