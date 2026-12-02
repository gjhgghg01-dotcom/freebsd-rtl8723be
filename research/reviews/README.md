# Review record — Phase 5/6 (session 2)

## Fleet status (2026-11-26)

`hermes-fleet --check-models`:

```
linux_scholar          | dahl      | zai-org/GLM-5.3-Flash                    | OK
code_architect         | dahl      | deepseek-ai/DeepSeek-V4-Flash-0731       | OK
wus_lowlevel           | wus       | zai-org/glm-5.3-flash:free               | MISSING
wus_ui_qwen            | wus       | zai-org/glm-5.3-flash:free               | MISSING
wus_tdd_glm            | wus       | zai-org/glm-5.3-flash:free               | MISSING
wus_fast_mimo          | wus       | zai-org/glm-5.3-flash:free               | MISSING
```

Every role in the only *permitted* pool (wus) points at
`zai-org/glm-5.3-flash:free`, which now answers HTTP 404 "Model not found"
(`ll_out.txt` is the empty result of the attempt).  The `dahl`/`nvidia` pools
are BANNED by user order and were not used.

Consequence: the 2-family review could not be performed as specified.  The
review was done by the session model (family 2) against the source; the user
remains the third judge.  This is recorded here rather than papered over.

## Self-review (family 2) — checkpoints verified against the tree

| # | Claim | Verification |
|---|---|---|
| 1 | `rtlpriv->detached` is set before any callback can run | `rtl_pci_disconnect()` sets it before `disable_interrupt`; the guarded ops are the 16 that can touch BAR2/workqueue; `rtl_op_stop`/`remove_interface`/`add_interface` are deliberately NOT guarded so unregister still tears down |
| 2 | `rtl_deinit_deferred_work()` runs on the unload path | called explicitly in disconnect; `rtl_op_stop`'s early return (`is_hal_stop`) is why it used to be skipped |
| 3 | scan abort cannot run with `ic_scan == NULL` | guarded by `rtlmac->act_scanning`, which is only true between sw_scan_start and sw_scan_complete |
| 4 | `skb_pull()` cannot under-flow | returns NULL and leaves the skb untouched when `len < drvinfo`; drvinfo is 8 and frames are >= 24 bytes |
| 5 | EFUSE image is parseable | tests/unit/test_efuse.c parses the model's own bytes; live MAC is 02:11:22:33:44:55 |
| 6 | queue tables match the driver | tests/unit/test_tables.sh re-derives 22 values from pci.h/reg.h |
| 7 | beacon/auth/assoc wire format | tests/unit/test_frames.c, 8031 checks incl. LE fields, IE walk and checksums |
| 8 | interrupts respect HIMR | `sim_set_hisr()` gates on the mask; the INTx storm is gone (unload took 0 s in 5/5 cycles) |

Note: row 4 above was an assumption ("frames are >= 24 bytes"), not an
invariant enforced by code.  Phase 6.1 adds the explicit `skb->len < pull_len`
guard precisely because the device can report a shorter length.

## Phase 6.1 — four-role `wus` review (2026-11-27)

Roster and model health: `docs/ROSTER.md`.  `--check-models` returned OK for
all four roles, but the two `codex/gpt-5:free` roles failed every real request
at the transport layer (`RemoteDisconnected` at ~31 s, six attempts, circuit
open) — see `phase6_1/wus_lowlevel_wave1_failure.txt` and
`phase6_1/wus_lowlevel_transport_failure.txt`.  The two `mimo-v2.5:free` roles
answered all four waves.  So this is a **one-family** adversarial review plus
the session model, not the two-family condition the directive asks for.

| Wave | Role | Output | Outcome |
|---|---|---|---|
| 1 docs | wus_ui_qwen | `phase6_1/wus_ui_qwen_docs.txt` | confirmed phone-model removal, title/count fixes, epoch wording downgrade, maturity statement, INSTALL checklist |
| 1 build/tests | wus_fast_mimo | `phase6_1/wus_fast_mimo_build.txt` | T5 semantic assertions, persona honesty, MAC change, stale-artifact risk |
| 2 causal | wus_ui_qwen / wus_fast_mimo | `phase6_1/wus_ui_qwen_causal.txt`, `..._mimo_causal.txt` | both proposed config-after-stop; the hypothesis was implemented and **refuted** (4th panic with the guard, interface up) |
| 3 final diff | wus_ui_qwen / wus_fast_mimo | `phase6_1/wus_ui_qwen_final.txt`, `..._mimo_final.txt` | 5 SUSPECTs each; verified below |

### Final SUSPECTs and their disposition

| SUSPECT | Verification | Verdict |
|---|---|---|
| RX guard is not proven; no truncated-SKB injection on the default build | True: `RTL_NO_PULL_GUARD` is the only RED, and the guard logged 0 drops in 200 green cycles.  A `short-frame` persona is still missing. | accepted as a **test gap**; documented in the report |
| `pull_len` could be oversized and pass the length check | `rx_drvinfo_size`/`rx_bufshift` are u8, `pull_len` max 534; after the check `skb_pull` cannot underflow.  A garbage-but-smaller drvinfo shifts the frame; net80211 drops it. | no code change |
| FW timer: 50 ms arming could fire during scan/config | `RTL_ARM_FWCLKOFF_ON_INIT` is a test knob, not the shipped default; the default build never arms it (`low_power_enable=false`).  The callback runs in softclock and takes only spinlocks. | no code change; noted that the GREEN proves the timer is safe to arm, not that the real PS path runs |
| Reverted `op_stopped`: correlation vs causation | The guard was in the build for the 4th panic (`rtl_op_config+0xd0`, interface up), so its refutation is experimental, not correlational. | no change |
| Thread leak is linuxkpi's, not the port's | `grep workq linux_80211.c` shows only create/queue, no destroy; `ic_tq` and driver wq are freed every cycle.  The workqueue name is copied by `taskqueue_create`, so no dangling string. | confirmed |
| EFUSE MAC :66 is a test-fixture change, not a datasheet fact | True: the synthetic image is arbitrary, locally administered bit set.  Its purpose is only to make station != BSSID. | confirmed; wording says "model choice" |

The two `mimo` roles did not find a defect in the shipped code that survived a
live check; the material output is the test-gap list above.
