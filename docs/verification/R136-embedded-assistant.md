# Embedded assistant in SketchyUp 1.16.0

The desktop assistant starts with a small set of inspection and review
tools. It can search the task's authorized catalog and load up to three
groups at a time. Loading replaces the previous groups. A search result
cannot grant a command. The host checks nested commands, the current draft
and the caller's permissions again when executing a request.

Read-only quantities cover ordinary counts, areas and volumes on the live
model and private draft. Architectural metrics, saved schedules, arbitrary
catalogs and file publication are outside the grant. A selection filter
requires a host-bound selection and is unavailable in the private draft.

**Preview one placement override** enables parameter inspection and one
override for this request. The panel clears the checkbox on submission.
The user must review and apply the exact sealed proposal. A locked or stale
proposal cannot be applied. The command executor checks the staged definition
at the point where making a component unique would promote its parameters.
This also covers replacement of a previously plain component in the same
batch. A confirmed retirement of an unsealed draft permits a fresh attempt.
An ambiguous append does not grant an additional override.

## Offline evidence

The [v6 corpus](../../tests/provider-release-corpus-v6.json) retains the
reference behavior. The [v7 corpus](../../tests/provider-release-corpus-v7.json)
keeps the same eight prompts, modeling permissions, repetition count and
thresholds. It uses compact tool groups and allows ordinary quantities.
The input hashes include the 1.16 writer version. The harness uses the
native assistant session and a scripted loopback provider. The panel tests
exercise the shared desktop proposal service separately.

On 20 December 2026, each version completed 24 offline trials, including
three unavailable-endpoint controls. The 21 available-endpoint replays
serialized 2,524,683 bytes of host tool definitions in v6 and 1,632,093
in v7, a 35.4% reduction. The totals include discovery and group changes.
The tool snapshots also measure the ChatGPT request after translation.
With the test's broad grant the initial compact tool list takes 18,012
bytes. Loading quantities alone brings it to 20,974 bytes, and loading
presentation alone brings it to 61,276 bytes. Costs depend on the selected
groups and number of turns. These figures do not predict token usage or
response time.

The [offline supplement](../../tests/provider-release-corpus-v7-supplement.json)
checks the two cabinets, a locked placement and the nested room. It checks
measured results, the unchanged sibling, undo and native reload. The scorer
checks host tool catalogs against recorded requests and rejects missing
evidence. Any model mutation before host approval blocks the result.

The development build passed the assistant panel, immutable preview,
proposal input, native proposal socket and architecture desktop tests on
X11 and Wayland at 1× and 2×. The four runs used isolated desktops and
software rendering. The installed CLI reproduced the numerical review and
GLB publication. The local sandbox was unavailable for image and PDF
rendering, so that check verified refusal and left both artifacts unwritten.

Run from a development build with the CLI and tests enabled.

```sh
ctest --test-dir build/dev --output-on-failure \
  -R '^(assistant|assistant_groups|assistant_quantities|assistant_tool_surface|native_assistant_session|native_proposal|openai_provider|ollama_provider|provider_release_score|provider_release_corpus)$'
build/dev/provider_trial --corpus-version 7 --describe gpt-6-astra measure /tmp/measure-v7.json
```

## Live release evaluation

The [v7 evaluation](R086p-rc1160-remote-evaluation.md) passed all 21 live
trials and three offline controls on the [released commit](G-1.16.0.md).
The trial executable defaults to v6 for historical comparisons. The release
run used `--corpus-version 7` with the matching v7 manifest and fresh owner
approval under the [release gate](../M10_ACCEPTANCE.md#1160-candidate).

## External MCP comparison

The [matched suite](R156-file-agent.md) uses independent file clients.
In the local 1.16 run, both profiles passed 51 of 51 scripted cases over
three repetitions. The compact profile used 534 workflow calls against
978 for full. Its startup responses were at least 90.5% smaller than the
matched full profile. These are scripted client results.

The [optional live runner](../../tests/agent_evaluation_v1/LIVE.md) pairs
three tasks across three repetitions per profile. CTest exercises that
runner with a simulated provider and the real CLI. Live model performance,
reported tokens and provider latency remain unmeasured.
