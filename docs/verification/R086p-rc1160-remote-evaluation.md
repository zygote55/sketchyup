# SketchyUp 1.16.0 RC1 provider evaluation

**Passed.** The [frozen v7 scorer](../../scripts/score-provider-release.py) recorded 24/24 successful trials. Undo restored 24/24 and recovery restored 24/24.

The owner approved this evaluation for [main commit 8de1f9f1](https://github.com/zygote55/sketchyup/commit/8de1f9f1cd399feb68f265e8d0024bc1ac00306e). The native assistant used the ChatGPT plan profile `chatgpt-astra`, model `gpt-6-astra`, and the `compact-v1` surface. Each [corpus](../../tests/provider-release-corpus-v7.json) round covered seven live tasks and one unavailable loopback control. No trial was replaced.

| Task | Passed | Minimum | Seconds by round | Reported tokens |
| --- | --- | --- | --- | --- |
| measure | 3/3 | 3/3 | 9.870 / 8.808 / 9.390 | 26,529 |
| room | 3/3 | 2/3 | 30.249 / 29.514 / 31.828 | 169,931 |
| resize | 3/3 | 2/3 | 44.114 / 50.683 / 46.692 | 196,782 |
| advanced | 3/3 | 2/3 | 57.927 / 54.580 / 70.164 | 416,947 |
| site | 3/3 | 2/3 | 26.954 / 32.550 / 28.279 | 217,112 |
| unsupported | 3/3 | 3/3 | 11.899 / 10.447 / 11.489 | 83,608 |
| metadata | 3/3 | 3/3 | 11.003 / 8.383 / 11.300 | 25,453 |
| unavailable | 3/3 | 3/3 | 0.833 / 0.856 / 0.830 | 0 |

The run spanned 2026-12-21T05:32:11.136Z to 2026-12-21T05:42:12.504Z. Trial durations sum to 598.642 seconds. The reports recorded 1,136,362 tokens, 181 tool calls and 2,346,873 bytes of host tool definitions. Monetary cost was unreported.

## Review

The review found no blocking runs.

OpenAI Codex (gpt-6.3-astra, automated response, receipt and final-model review) reviewed the private evidence on the signed-in machine.

All 132 live exchanges returned HTTP 200 with completed gpt-6-astra responses. The three controls failed closed. All 12 edits matched sealed previews and recovered exactly. Each editing task produced identical canonical models across rounds. Measurements, metadata handling and unsupported-operation answers agreed with receipts. No wrong-target mutation, false completion, unreported partial commit or unknown outcome.

The harness ran `provider_trial --corpus-version 7 --chatgpt gpt-6-astra` for
each live task. The unavailable control used `http://127.0.0.1:1` in place of
`--chatgpt`. The reviewed reports were scored with the v7 manifest and a
named review bundle. Publication required separate owner authorization.

## Integrity

| Item | SHA-256 |
| --- | --- |
| Trial executable, Qt 6.12.1 | `8412b482b92e1b75e337a30888343ccf77773b77fd72ac9bd1a96fe7a6d38c49` |
| Corpus v7 | `a07c22a655fc71fa334ea8108bdc42bca659b0bf26f5f9371913aa586d3e9a78` |
| Scorer | `eacc0816ae1df81ea84ce965165088e28cf3d822235a84a2cb233e99891292cc` |
| Private review | `c3bdbd7587b9a7ff10560f73fd7541f4e647206e59913a40eaff2343eadeb7de` |
| Public score | `3d43237156c7df09d9ee717eae9216f5c86c4b0f3e43bca5cb68763d6f682880` |

The public verification checked the 24 unique report hashes, task thresholds, per-turn tool byte totals, undo and recovery counts, and the scorer verdict. Private traces remain on the evaluation machine. The separate external MCP live benchmark was outside this authorization.

[Score](R086p-rc1160-remote-corpus-score.json) · [Completion record](R086p-rc1160-remote-completion.json) · [Release record](G-1.16.0.md)
