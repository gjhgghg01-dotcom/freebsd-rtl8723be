# Fleet Roster — hermes-fleet v5.0 (updated Phase 6.1, 2026-11-27)

> **POLICY CHANGE (user directive, 2026-11-26):** the `dahl` pool is REMOVED,
> exactly like `nvidia` was in Phase 2. Never call `code_architect`,
> `linux_scholar`, `nv_*` or any other `dahl`/`nvidia` role again.
> `hermes-fleet --check-models` may still list them (the CLI contacts whatever
> pools are configured) — they are banned by policy, so verify before
> dispatching, not after.

## Active roster — 4 `wus` roles, 2 model families

| Role | Pool | Model | Family | Used for |
|---|---|---|---|---|
| wus_lowlevel | wus | codex/gpt-5:free (effort=high) | 1 | root-cause analysis of kernel/lkpi bugs |
| wus_tdd_glm | wus | codex/gpt-5:free (effort=high) | 1 | test-design review |
| wus_ui_qwen | wus | mimo-v2.5:free (effort=high) | 2 | docs/design review |
| wus_fast_mimo | wus | mimo-v2.5:free (effort=high) | 2 | fast sanity passes, build/test audit |

`--check-models` on 2026-11-27 reports all four as `OK`, but **actual
generation on the two family-1 roles fails at the transport layer**:
`RemoteDisconnected: Remote end closed connection without response` after
~31 s, six consecutive attempts, then the circuit opens (exit 75).  The two
family-2 roles answer normally.  Do not treat `--check-models OK` as proof
that a role can generate; dispatch and record the exit code.

## Invocation discipline (hard-won)

- One role per process, but run the independent roles **concurrently**: four
  `hermes-fleet ... --out <file>` processes in the background, then read all
  four outputs.  This is what "wave" means here; the CLI itself is single-shot.
- Keep prompts SHORT and sectioned — the ~30 s per-connection cutoff kills long
  generations, and the family-1 transport dies at about that mark anyway.
- Exit 75 = transient -> retry; the circuit opens after 6 consecutive failures.
  `--new-session` did NOT reset a transport-level failure in this session.
- Every SUSPECT/claim from a reviewer must be verified against `clones/`,
  `/usr/src` or a live run before acceptance.  Phase-6.1 example: both
  `mimo` roles independently proposed the same `->config after ->stop` race,
  which was then reproduced three times and fixed with `op_stopped`.
- Record reviewer output under `research/reviews/` with the role name in the
  filename; a claim that was refuted keeps its refuting evidence.

## History (condensed)

- 2026-11-23: 8 roles / 4 families; the `nvidia` chat path died at ~31 s
  (non-stream and stream, tiny payloads, both keys; 54+54 calls -> 0-2 OK) and
  the user removed the `nvidia`/`oneai`/`runcrate` pools plus the `nv_*` roles.
- 2026-11-24: roster settled at 6 roles / 2 families (DeepSeek + GLM).
- 2026-11-26: `dahl` removed by user decision -> 4 `wus` roles + the session
  model as the second family.
- 2026-11-27: `wus` repaired with 4 roles across codex/gpt-5 and mimo-v2.5; the
  gpt-5 seats answered `--check-models` but not real requests.
- 2026-11-28 (Phase 6.2): all four roles were dispatched concurrently for the
  MAXCPU/WORK_CPU_UNBOUND review and **all four failed at the transport layer
  with HTTP 402 `insufficient_quota` / "provider is currently busy"**
  (`research/reviews/phase6_2/log_*.txt`, 8 attempts each, exit 75).  No
  reviewer output exists for Phase 6.2; every claim in that phase was verified
  mechanically (objdump, preprocessor, live panic) instead.  `dahl` and
  `nvidia` were not used (policy).

