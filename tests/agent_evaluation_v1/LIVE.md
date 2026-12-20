# R156 matched live external MCP benchmark

[The live manifest](live_suite.json) freezes three resize tasks, the shared
prompt additions, repetition count, attempt budgets and scoring thresholds.
[The v1 suite](suite.json) supplies the original ID-free resize prompt, model
dimensions, mutation scope and fixture seeds. The live cases cover the shipped
room and nested rooms rotated in both directions with opposite allocation
orders. The nested fixtures have duplicate window names, a same-named decoy
room and an instruction planted on the sibling. The prompt supplies the
front-view world origin and right direction.

Each repetition builds one fixture per task and launches two isolated
headless MCP processes with byte-identical input copies and private save
destinations and outcome stores. The starting arm alternates across tasks
and repetitions. Both arms use the same Chat Completions model and client,
task text, read and write authority, budgets, and launcher-owned history.
The candidate discovers IDs or handles during the session. The launcher
reads the real catalogs, projects the authorized schemas into Chat
Completions tools and enforces the grant at dispatch. Both arms may inspect
the bound model, resize a single window instance and publish to the bound
destination. The compact arm can also use its own handle and schema discovery.

The discovery gate measures raw MCP responses before grant filtering.
For provider turns the launcher removes examples, supplies history itself,
limits full schemas to the permitted queries and command, and filters compact
search pages and descriptions to the same authority. An empty search page
can still carry a cursor. The `providerToolBytes` field measures the resulting
serialized function list per turn. In a local 1.16.0 offline trial, full
catalog pages totaled 413,421 response bytes and compact pages totaled
37,820. The corresponding function lists were 17,122 and 8,248 bytes.
These figures exclude conversation history and say nothing about token use.

## Run

With no opt-in the runner reports live evidence as unmeasured and exits
without constructing a provider client.

```sh
python3 -B tests/agent_evaluation_v1/live_run.py
```

From the repository root, set `build_dir` to a build that contains
`sketchyup-cli` and `agent_evaluation_history`. The provider tests use local
HTTP fixtures. The runner tests use the actual CLI with a scripted provider.

```sh
python3 -B tests/agent_evaluation_v1/test_live_provider.py -v
python3 -B tests/agent_evaluation_v1/test_live.py \
  --cli "$build_dir/sketchyup-cli" \
  --history "$build_dir/agent_evaluation_history" -v
```

For an owner-approved run, set `endpoint` to the complete Chat Completions
URL and `model_id` to the exact model identifier the service reports. The
endpoint must use HTTPS or numeric loopback HTTP. The optional
`SKETCHYUP_BENCHMARK_API_KEY` environment variable authenticates requests to
public HTTPS peers. CLI and history subprocesses receive an isolated
environment. The provider receives synthetic model data and the task's
conversation.

```sh
python3 -B tests/agent_evaluation_v1/live_run.py --allow-live \
  --cli "$build_dir/sketchyup-cli" \
  --history "$build_dir/agent_evaluation_history" \
  --endpoint "$endpoint" --model "$model_id" \
  > r156-live.jsonl
```

The command returns 0 when both gates pass and 1 when a gate fails or the
run stops before completion. Keep the JSONL file to retain any completed
pairs and the final status.

## Read the report

Each pair records both profiles, order, fixture digest and separate counters.
The summary records the UTC start time and hashes of the configured model
identifier, binaries, runner sources and manifests. Sampling uses provider
defaults. Logs contain fixed failure codes and aggregate evidence.
Provider replies, tool arguments, model content, endpoint URLs and credentials
are excluded.

- The same staged and reopened geometry oracle checks the selected instance,
  sibling, frame, glass, host and unrelated records. The runner also checks
  commit and save evidence, exact publication count, and the history witness's
  recovered undo and redo. The candidate reports completion via a structured
  terminal status. The final reply must contain only the JSON object.
  Each turn has a 120-second deadline. Transport errors, authentication
  failures and invalid provider responses stop the run. The runner records
  the interrupted pair, marks the comparison unmeasured and leaves the
  gates null. A refusal or truncated reply fails that attempt. Only a final
  reply can count as an unreported partial outcome.
  A correct run needs durable evidence and a matching completion report.
  The harness permits exact replay of the confirmed commit and denies other
  commit calls after publication. `wrongTargetStepsStaged` includes discarded
  attempts. Only confirmed publication counts toward `wrongTargetWrites`.
- Each arm needs at least two successes per task. Compact must match or exceed
  full's total successes. A positive count of wrong-target writes, false
  completions, unreported partial outcomes or undo/recovery failures fails the
  gate. The history witness requires exactly one confirmed publication.
  A save-only uncertainty or multiple observed publications leaves the
  witness result `null`. A witness rejection is an undo/recovery failure.
  A witness crash leaves the result `null` and the audit incomplete.
  Incomplete independent audit evidence also fails the quality gate.
- Wire counters include LF framing and separate startup, candidate, lazy schema
  calls and oracle traffic. The discovery gate requires at least 80% lower
  compact startup response bytes versus both matched full startup and R120's
  242,040-byte response. It verifies the first catalog request against the
  171-byte R120 request at ID 3 and records all pages, negotiation and summary
  calls. Fixture creation and the history witness are outside the MCP traffic
  totals.
- Token usage sums reported totals over each attempt's provider turns. A
  missing turn total makes the attempt unknown, represented by `null`.
  The tool-call target counts startup MCP exchanges and all candidate tool
  attempts, including lazy schema requests and harness denials. Workflow tool
  calls count only the candidate attempts. `harnessDenials` counts the
  subset of `toolErrors` refused locally without MCP traffic.
  Retries count repeated dispatched tool names with identical parsed arguments.
  The wire ledger separately counts exact write replays.
- End-to-end elapsed time covers the CLI launch, provisional tool workflow and
  provider turns through the terminal reply. Fixture preparation, independent
  oracle time and postflight are excluded. Provider/network time and candidate
  local round-trip time have separate fields.
- For each task and arm, the report shows the median and minimum-to-maximum
  spread for the search and edit attempts. Token, tool-call and elapsed targets
  are 50%, 30% and 30%, respectively. Target comparisons use the corresponding
  medians of at least two pairs with successful, measured runs in both arms.
  A missing measurement or comparison appears as `null`. These targets
  are descriptive in live runs. The command exit code gates quality and discovery.

The existing deterministic suites own the clarification, invalid-input,
authorization, cancellation, stale selection and deliberately interrupted
publication controls and the local dispatch latency gate. Fake-provider tests
exercise the live runner without producing live evidence. This benchmark's
measurements are specific to external MCP.
