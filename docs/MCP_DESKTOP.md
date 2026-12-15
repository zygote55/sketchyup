# Inspect an open SketchyUp model over MCP

**View → Local MCP Inspect or Propose…** defaults to read-only Inspect for
the active Linux window, including unsaved changes. The separate **Propose**
option lets a client submit edits for human review. See the
[room walkthrough](MCP_WORKFLOWS.md) for approval, revocation and recovery. You can also press
**Ctrl+K** and search for **MCP Inspect**.

1. Open **Local MCP Inspect or Propose…** and review the consent prompt. Leave
   **Allow viewport thumbnails** off for numerical and model inspection, or
   select it to let clients request an image of this window’s modeling
   viewport. The checkbox starts off each time you grant access.
2. Select **Start Inspect**, then **Copy command**. Use that command and its
   arguments as your MCP client’s stdio server. It runs the existing
   `sketchyup-cli --mcp-connect` bridge against the private socket generated
   for this window. Keep the model window open while the client uses it.
3. Select **MCP Inspect active** in the status row or reopen the View menu
   entry, then select **Revoke access** to close the listener and disconnect
   existing clients. Closing the management dialog leaves access active.

The listener uses a private Unix socket. Any local program running under
your Linux user account can exercise the granted access. Starting Inspect
opens the listener. Starting a client is a separate step you control,
and the connection requires no credentials. Inspect grants no editing,
saving, exporting, or proposal authority.

Replacing the model, including reopening the same file, or closing the
window revokes access. When SketchyUp asks whether to save or discard
changes during close or replacement, the listener has already stopped.
Start Inspect again to obtain a fresh command. To change the thumbnail
grant, revoke access and give consent again.

The legacy Linux `--mcp-inspection-socket` launch option and the file-based
stdio workflow are also available. [CLI connection setup](MCP_CONNECTION.md)

## Connected plans

Propose includes `wall.slide`, `wall.opening.set` and `layout.distribute` in
the reviewed edit commands. Inspect cannot stage these edits. Use
[the linked plan example](WALL_PLAN.md#repeat-the-measured-revision) to
check the effects before applying. The embedded assistant retains its existing
command list.
