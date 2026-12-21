# SketchyUp 1.16.1 RC1 provider evaluation

**Passed.** The frozen v7 scorer recorded 24/24 successful trials. Undo restored 24/24 and recovery restored 24/24.

The owner approved this evaluation for [main commit 9e938c92](https://github.com/zygote55/sketchyup/commit/9e938c92b99e0b212bfceb27a954200000f58e94). The native assistant used the ChatGPT plan profile `chatgpt-astra`, model `gpt-6-astra`, and the `compact-v1` surface. Each round covered seven live tasks and one unavailable loopback control. No trial was replaced.

| Task | Passed | Minimum | Seconds by round | Reported tokens |
| --- | --- | --- | --- | --- |
| measure | 3/3 | 3/3 | 11.300 / 8.031 / 10.196 | 26,533 |
| room | 3/3 | 2/3 | 34.606 / 30.703 / 32.028 | 170,537 |
| resize | 3/3 | 2/3 | 51.571 / 51.284 / 46.354 | 225,152 |
| advanced | 3/3 | 2/3 | 61.430 / 65.620 / 58.612 | 330,502 |
| site | 3/3 | 2/3 | 31.399 / 29.521 / 37.827 | 223,273 |
| unsupported | 3/3 | 3/3 | 12.427 / 10.920 / 12.603 | 78,797 |
| metadata | 3/3 | 3/3 | 8.999 / 11.102 / 9.365 | 22,078 |
| unavailable | 3/3 | 3/3 | 0.825 / 0.820 / 0.855 | 0 |

The run spanned 2026-12-21T19:07:22.644Z to 2026-12-21T19:17:54.783Z. Trial durations sum to 628.398 seconds. The reports recorded 1,076,872 tokens, 189 tool calls and 2,310,767 bytes of host tool definitions. The ChatGPT plan reported usage without a monetary amount per trial. The score records cost as unknown.

## Review

No blocking runs.

OpenAI Codex (gpt-6.3-astra, automated response, receipt and final-model review) reviewed the private evidence on the signed-in machine.

All 127 live exchanges returned HTTP 200 and completed on gpt-6-astra. Three controls failed closed. All 12 commits matched their sealed previews. Each edit produced identical final models across rounds. Two initial resize inspections encountered context mismatches and recovered within the original trials. Measurements, metadata handling and unsupported answers matched receipts. No wrong target, false completion, hidden partial commit or unknown outcome.

## Integrity

| Item | SHA-256 |
| --- | --- |
| Trial executable, Qt 6.12.1 | `1e7c328fc7d78e3d117ceb68deafd4c9b9f27ecc807e26a0b9993ef57f65b893` |
| Corpus v7 | `61c91c3351a808d09eb62244725954b6e07bb2fe25305e7ab50a68aa53fc9379` |
| Scorer | `eacc0816ae1df81ea84ce965165088e28cf3d822235a84a2cb233e99891292cc` |
| Private review | `a85385d1191156f6bd44c2b815c1f4fb79c93aa9db2fbd486bd2f420eba08f4d` |
| Public score | `4d504a81397d4657011828950162cd260ae30876d23cda35141f26d44e3bae0f` |

The public verification checked the 24 unique report hashes, task thresholds, per-turn tool byte totals, undo and recovery counts, and the scorer verdict. Private traces remain on the evaluation machine. The owner excluded the separate external MCP live comparison.

[Score](R086q-rc1161-remote-corpus-score.json) · [Completion record](R086q-rc1161-remote-completion.json) · [Release record](G-1.16.1.md)
