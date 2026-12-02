# Phase 6 evidence

Self-describing log of the Phase-6 re-review.  Every file here was produced by
a command in `tests/`; nothing is hand-written except the two summary files
that are marked as such (`detach_nosettle.txt`).

| file | produced by | what it proves |
|---|---|---|
| `fleet_check_models.txt` | `hermes-fleet --check-models` | the permitted `wus` pool is entirely MISSING (404), so the two-family review condition is not met |
| `t5_order_divergence.txt` | `tests/vm/t5_golden.sh capture-order` + `verify-order` | an ordered replay of the bring-up register stream diverges in 25206 of 33302 lines; this is why T5 compares a set |
| `persona_rx_burst.txt` | `tests/vm/t6_personas.sh` | the model fills all 512 RX descriptors (no free slot) and the driver still associates, pings and unloads cleanly |
| `persona_late_frame.txt` | `tests/vm/t6_personas.sh` | a frame left in the ring after HIMR=0 is not abandoned: the drain reports, no warning, clean unload |
| `detach_after_fix_data.txt` | the data-path reload loop (30 cycles) on the current driver | no sleeps, RX drain in place: 0 hangs, 0 panics |
| `detach_after_fix_scan.txt` | the scan-in-flight reload loop (30 cycles) | same, with net80211's scan machinery armed at unload |
| `detach_nosettle.txt` | summary of the first experiment (superseded) | 30/30 + 30/30 with the sleeps compiled out -- insufficient evidence, see the next row |
| `detach_hang_epoch.txt` | two `procstat -kk -a` captures of a hung `kldunload` | the unload hang is real, happens on both builds (with and without the settle sleep), and has no visible epoch reader |
| `t6_pkg.txt` | `tests/vm/t6_pkg.sh` | package build / install / load from `/boot/modules` / scan / delete |

Notes:

- **The unload hang is OPEN** (`detach_hang_epoch.txt`): a `kldunload` with
  traffic in flight can sit forever in `_if_delgroup_locked`'s
  `NET_EPOCH_WAIT()` inside `ieee80211_vap_destroy()`, with no thread inside
  the epoch.  It reproduced with and without the settle sleep, so the sleep was
  removed as ineffective, not as a fix.
- `detach_nosettle.txt` is a *transcript summary*: the two summary lines it
  contains are the exact output of the runs, but the 30-cycle evidence turned
  out to be insufficient (100 cycles hung), and the `RTL_NO_SETTLE` knob now
  exists only to reproduce the hang.
- The `late-frame` persona injects reliably but the driver's `tasklet_kill()`
  consumes the frame before the drain runs, so `persona_late_frame.txt` shows
  `pending 0 -> 0` rather than `1 -> 0`.  That is reported as measured, not
  massaged: the RX path is already quiescent when the drain runs, and the drain
  remains as a guard for the case where it is not.
