# R156 file automation benchmark

On 2026-12-14 the isolated `t3/external-read-apis` checkout, based on
`e872b691`, passed the [offline file workflow](../PR_ROADMAP.md#r156) in
three consecutive runs. Each run scored **17 of 17 cases on both interfaces**.
The CLI-only Debug build used Qt 6.8.2, Python 3.13.5, Ninja and
`-DCMAKE_CXX_FLAGS_DEBUG=-g0`. The CLI still reports 1.9.0. Its SHA-256 was
`3f56914035ade8eebee7d8b2509087f6ec92b9f65252041580f06d27ec033c6c`.
No release or support status changed.

## Reproduction

Run in the file automation checkout. Each repetition writes one JSON object per
case followed by a summary. Keep failed repetitions for diagnosis.

```sh
cmake --preset cli-only -DCMAKE_CXX_FLAGS_DEBUG=-g0
cmake --build --preset cli-only --parallel 2
ctest --preset cli-only --output-on-failure
mkdir -p results
for n in 1 2 3; do
  python3 -B tests/agent_evaluation_v1/run_matched.py \
    --cli build/cli-only/sketchyup-cli \
    --history build/cli-only/agent_evaluation_history >"results/matched-$n.jsonl"
done
```

For 1.15 CI, CTest invokes the runner once with `--repetitions 3`. Each
repetition starts in a fresh directory and reverses the previous order of
the profiles for each case. Correctness, discovery and the 30% call reduction
must pass in every repetition. The latency check compares the sum of all
three compact runs with the sum of all three full runs and requires at least
a 30% reduction. Every measured call counts, including slow seals. The JSON
summary reports each repetition’s total and seal timings alongside the
combined result. The standalone runner still defaults to one pass.

The CLI and history witness came from the same CLI-only build.
The [v1 task manifest](../../tests/agent_evaluation_v1/suite.json)
SHA-256 was `e7bdcca3f1abc321bb05d50ab34593bab5e94abdd773cfec7ee5316e1d0c1562`.
No corpus v6 inputs were changed.

## Results

The task totals include every launch's `server/discover`, LF-framed
`tools/list`, initial session description or model summary, later command
schema lookups and candidate calls. The runner alternates which profile
runs first. It records independent checks, fixture edits and intentional
retry probes separately. Both arms made zero candidate retries of an identical
write. An intervening edit and both the stale preview and competing save
are probes in each arm. The read-only scorer resolves the original fixture
IDs in the private candidate, including in cases that never publish. It
does not append to the evaluated draft. Receipt validation uses the same
container and digest checks for both arms.

| All 17 cases | Full file MCP | Compact file MCP | Reduction |
| --- | ---: | ---: | ---: |
| Calls including startup and schema lookups | 326 | 178 | 45.4% |
| Request bytes | 129,001 | 57,461 | 55.5% |
| Response bytes | 8,472,045 | 1,062,129 | 87.5% |
| Local round trips, run 1 | 1,722 ms | 894 ms | 48.1% |
| Local round trips, run 2 | 1,677 ms | 882 ms | 47.4% |
| Local round trips, run 3 | 1,744 ms | 927 ms | 46.9% |
| Excluding sealing, run 1 | 1,177 ms | 878 ms | 25.4% |
| Excluding sealing, run 2 | 1,147 ms | 866 ms | 24.5% |
| Excluding sealing, run 3 | 1,197 ms | 909 ms | 24.1% |

The [end-to-end local target](../BUILD_PLAN.md#post-190-plan) passed.
Full preview prepares the commands again. Compact preview admits the already
validated stage. In the second run this difference saved 514 ms of the 795 ms
total. The speedup therefore includes engine work. **All three runs fell
short of 30% when sealing was excluded.** The JSON always reports both
comparisons. Use `--require-nonseal-target` to make the latter diagnostic
an additional exit condition. The standard test requires correct results,
discovery within budget, and 30% reductions in both calls and total local
round-trip time. Both arms use the same cached command catalog.

The largest measured compact startup was 39,101 bytes, a reduction of
83.8% against the historical 242,040-byte list and at least 90.2% against
matched full startup. The dedicated connection test measured 47,672 bytes
through search, lazy describe and the first bounded query with a save grant,
within the 48,408-byte budget. Inspect exposes five tools. Automate with
save exposes fifteen. The full server advertises 71.

## Correctness and limits

Six successful cases per profile checked the saved geometry, native undo
and redo. Cases include swapped ID order, rotated nested rooms, ambiguous
names, a locked host, an intervening swatch and loss of a commit reply.
The resize workflow checks the resulting instance, glass and sibling.
The scorer rejected the deliberate wrong target, false save and double
edit. The matched runs use an external scripted client. Full MCP uses
harness-enforced grants, compact MCP enforces the launch profile itself.
Compact seal admits the same immutable candidate into the durable coordinator
without executing the modeling commands twice.

All 12 CLI-only tests passed, including the five matched-runner regression
cases. The installed guide, explicit save, lost reply and recovery were
replayed successfully. The pinned upstream schema check validated 344
messages and 89 contracts. The separate desktop-enabled run originally
passed 26 of 28 focused checks. An offline Debian guest with Landlock and
seccomp active passed the text-dependent inspection suite. The complete
command suite timed out during terrain stamping under emulation.

Claude Code 2.1.346 and Codex CLI 0.177.3 listed the five compact Inspect
tools offline on a development build. Cursor was unavailable. The file
checkout records that replay in `docs/verification/R131-compact-client-handshakes.md`.
The provider token target and live latency remain unmeasured. User settings
were unchanged. No live evaluation or publication was performed.
