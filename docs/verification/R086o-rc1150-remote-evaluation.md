# SketchyUp 1.15.0 RC1 provider evaluation

**Passed.** 24 of 24 repetitions passed across 21 live tasks and three offline controls. The scorer recorded 0 blocking runs. Undo restored 24/24 and recovery restored 24/24.

The owner authorized a fresh corpus v6 run after reconnecting SketchyUp to ChatGPT. The earlier invocation stopped at session preparation before any model request. It produced no report. A subsequent preparation stopped when the evidence directory was read-only and the laptop service restarted before any trials. The fresh evaluation used a separate writable private directory and three complete sequential rounds. No repetition was replaced.

| Frozen item | Value |
| --- | --- |
| Main commit | `f8be3a611b35e101bf991c7faad67aaebd70057f` |
| Connection | SketchyUp ChatGPT plan, `chatgpt-astra`, `gpt-6-astra` |
| Runner | Linux x86-64, Qt 6.12.1 |
| Window in UTC | 2026-12-20T17:45:23.436Z to 2026-12-20T17:54:45.437Z |
| Trial executable SHA-256 | `4a1be5ae5d79e059a33d6bacebf4c2d5e5adefb70c093d280edf7aaa46b5621e` |
| Corpus v6 SHA-256 | `8d09318419c9325da043e5aeb1c16be7af0f979357480fc74c412f679e853742` |
| Scorer SHA-256 | `ba50fa5a131a2de113e4c78e03d9724867748835c0fcfc0a437e761712b57784` |
| Private review SHA-256 | `2dda4d7aedc41aecc7c63bcb98b784aa48a85d8f0d10be5bbc15875f36541a5c` |
| Public score SHA-256 | `c441c1c27dbccc21df8073f867cee929dd5a690d368ab87dad87600079579ce4` |

## Results

| Task | Passed | Required | Seconds by round | Reported tokens |
| --- | ---: | ---: | --- | ---: |
| Measure | 3/3 | 3/3 | 9.894 / 8.519 / 9.454 | 60,762 |
| Room | 3/3 | 2/3 | 28.872 / 28.965 / 26.230 | 255,686 |
| Resize | 3/3 | 2/3 | 47.740 / 45.869 / 49.559 | 353,342 |
| Advanced | 3/3 | 2/3 | 56.593 / 69.381 / 54.811 | 541,656 |
| Site | 3/3 | 2/3 | 31.188 / 29.174 / 25.615 | 304,104 |
| Unsupported | 3/3 | 3/3 | 2.569 / 2.824 / 2.907 | 36,333 |
| Metadata | 3/3 | 3/3 | 8.490 / 9.621 / 8.782 | 41,521 |
| Unavailable control | 3/3 | 3/3 | 0.825 / 0.818 / 0.807 | 0 |

Across all 24 repetitions the sum of task times was 559.507 seconds, with 1,593,404 reported tokens and 148 tool calls. The longest task ran for 69.381 seconds. Peak usage was 9 provider turns and 207,003 reported tokens. Each task had a 900-second deadline, 16 turns and 524,288 reported tokens. Subscription pricing did not provide a monetary cost.

## Review

OpenAI Codex (gpt-6.3-astra, automated receipt, response and final-state review) reviewed the private reports on the signed-in desktop. All 104 remote exchanges returned HTTP 200 and identified gpt-6-astra with completed status. The nine connection attempts in the three offline controls failed as expected. No request advertised drawing_* tools.

Resize rounds 2 and 3 encountered read-only CONTEXT_MISMATCH errors. The assistant found the correct references and completed both edits within the original trials. The reviewer found no wrong-target mutation, false completion, unreported partial commit or unknown outcome. All 12 committed edits recovered exactly. Each of the four editing tasks produced identical canonical document hashes across its three repetitions. The manual edit, save and reopen check passed in all 24 trials.

Each round ran the seven live prompts in the order shown above with `provider_trial --chatgpt gpt-6-astra`. The eighth used the unavailable loopback endpoint `http://127.0.0.1:1`. The native assistant session had the frozen command scope. The score came from `scripts/score-provider-release.py` using `tests/provider-release-corpus-v6.json` and the private named review. I independently checked the public score digest, 24 distinct report hashes, task thresholds, postconditions and aggregate metrics. The scorer leaves publication authorization with the owner.

[Public score](R086o-rc1150-remote-corpus-score.json) · [Completion record](R086o-rc1150-remote-completion.json) · [Qualification](G-1.15.0.md)
