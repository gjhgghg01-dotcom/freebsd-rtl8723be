# Test Plan — OOT rtlwifi kmod + RTL8723BE QEMU simulator

Status: DRAFT for 2-family review. Builds on docs/ARCHITECTURE.md (stage
definitions) and docs/GAP_MATRIX.md (verified API surface).

## 1. Test layers

| Layer | Environment | Scope |
|---|---|---|
| T1 unit | host (Kali) or FreeBSD build host, no VM | compat shims, register-trace replay, Makefile validity |
| T2 boot | FreeBSD 15.1 VM (QEMU + sim device) | kldload/probe/attach/EFUSE/FW download |
| T3 e2e data | FreeBSD 15.1 VM | wlan0 scan/assoc/TX/RX ping |
| T4 stress | FreeBSD 15.1 VM (INVARIANTS+WITNESS) | attach/detach loops, late-IRQ, ring-overflow, leaks |
| T5 regression | host | replay recorded register traces against sim (golden files) |

## 2. T1 unit tests (no VM; tests/unit/)

- tests/unit/compat_shims_test.c — compile-only + minimal-host-run harness
  (sys/ param table, mod_params defaults, module_param_named no-op macro,
  tunable->struct mapping); run on host with plain cc against stub headers.
- tests/unit/register_trace_replay.py — replays hand-extracted register
  sequences (fw download handshake from rtl8723com/fw_common.c:165 +
  rtl8723be/hw.c:1368) against a pure-Python model of the sim state machine;
  golden files in tests/golden/*.trace.
- tests/unit/makefile_check.sh — bmake -n parsing of our Makefile against a
  stubbed sys/conf (catches bsd.kmod.mk misuse BEFORE VM time).
- Acceptance: all pass on host; zero FreeBSD kernel headers required.

## 3. T2 boot tests (VM; tests/vm/)

- t2_attach.sh: boot VM with sim device -> kldload order
  (linuxkpi, linuxkpi_wlan, if_rtlwifi) -> dmesg must show:
  pci probe 10ec:b723 -> EFUSE read -> FW download OK -> wlan0 created.
- t2_nofw.sh: sim persona "fw_broken" -> driver must log the hw.c:1371 path
  and still create wlan0 (fw-less mode) without panic.
- t2_msi_vs_intx.sh: run boot twice with hw.rtlwifi.msi=1 / =0.
- Acceptance: exit codes + dmesg regex assertions; artifacts under vm/run/.

## 4. T3 e2e data tests (VM; tests/vm/)

- t3_scan_assoc.sh: ifconfig wlan0 scan | grep SIM_SSID; wpa_supplicant
  assoc (open first, then PSK); dhcp in-device (static IP in sim).
- t3_ping.sh: host<->VM ping over wlan0; 100 packets; rtte sanity;
  tcpdump-free (device logs instead, keeps VM light on 4GB host).
- Acceptance: assoc state via ifconfig; >=98% ping success.

## 5. T4 stress tests (INVARIANTS+WITNESS kernel; tests/vm/)

- t4_reload.sh: 1000x `kldunload if_rtlwifi && kldload if_rtlwifi`; assert no
  WITNESS output, malloc counters return to baseline (diff via vmstat -m).
- t4_late_irq.sh: sim persona delays MSI delivery 1-200ms randomly during
  TX bursts; assert no panic, no stale tx_status_irqsafe double-calls.
- t4_ring_overflow.sh: sim fills RX ring faster than driver drains; assert
  driver drops gracefully (RX overflow counter) and recovers.
- t4_lockorder.sh: run all above under WITNESS with full backtraces; any
  warning = red (fix in Phase 5, not waived).
- Acceptance: zero panic, zero WITNESS warnings, bounded queue growth.

## 6. T5 regression (host, no VM)

- Golden register traces captured during every green T2/T3 run
  (vm/run/*.trace committed to tests/golden/ when behavior changes).
- tests/unit/register_trace_replay.py must replay every golden trace against
  the CURRENT sim model — catches unintended device-side behavior drift
  between driver iterations.

## 7. Gate criteria per phase

| Phase | Gate |
|---|---|
| 3 | VM boots; linuxkpi+linuxkpi_wlan kldload; if_rtw88 control test (OQ-1 live proof); our module builds (-j2) |
| 4 | module compiles clean (-Wall, -Werror locally), T1 green |
| 5 | T2 -> T3 -> T4 all green in order; no stage advanced while previous red |
| 6 | full suite green + adversarial re-review + docs complete |

## 8. Host resource rules (4GB RAM, metered net)

- QEMU guest: 1 vCPU, 1024MB RAM, e1000 for mgmt NIC + sim device; disk qcow2
  8GB. Camoufox tabs CLOSED before VM boot (standing rule).
- VM image downloaded once in Phase 3; snapshots between test layers to avoid
  reinstall cycles.

## 9. Gates as implemented (Phase 5/6)

The plan above was written before the simulator existed.  What actually runs,
and what each gate proves:

| Gate | Command | Proves | Evidence |
|---|---|---|---|
| T1 | `sh tests/unit/run.sh` | constants/layout, Makefile invariants, EFUSE image vs the driver's PG walk, 802.11 frame format (8031 checks), simulator queue tables vs pci.h/reg.h | console + `tests/unit/*` |
| T2 | `sh tests/vm/t2_matrix.sh` | attach + firmware in five cells (msi 0/1, fw-broken, no-efuse, efuse-blank), station MAC from EFUSE | `t2_matrix.txt`, `t2_cell_*.txt` |
| T3 | `sh tests/vm/t3_e2e.sh` | scan lists the AP on channel 6, auth+assoc, ARP/ICMP at 56/512/1400 bytes | `t3_ping.txt` |
| T4 | `sh tests/vm/t4_gate.sh generic\|rtldebug` | 100 active reload cycles, unload during scan, late-irq and ring-overflow personas, no panic/WITNESS | `t4_*_reload.txt`, `t4_*_scan_unload.txt`, `t4_*_<persona>.txt` |
| T5 | `sh tests/vm/t5_golden.sh capture\|verify` | **register-set** replay: the set of (register, value, size) triples the driver writes during bring-up, plus a phase-presence summary, **plus semantic contracts** for the ranges the set comparison must exclude: the LLT chain (`0x01e0`: entry *i* → *i+1* and the `0xff` terminator), PCIE_CTRL TX kicks, HISR acknowledgement after HIMR, RX/TX ring bases (256-byte aligned, non-zero) and firmware-download completion with the checksum acked. Order is NOT compared (see below). | `t5_golden_regs.txt`, `t5_golden_phases.txt`, `t5_semantic.txt`, `t5_replay.txt` |
| T6 package | `sh tests/vm/t6_pkg.sh` | .pkg builds, installs, loads, scans, and uninstalls cleanly | `phase6_evidence/t6_pkg.txt` |
| T6 personas | `sh tests/vm/t6_personas.sh` | `rx-burst` GREEN (pending 1 -> 0, one-shot at the first beacon tick) and `late-frame` **diagnostic** (frame injected, `pending 0 -> 0` because the pending RX tasklet consumed it before the drain) | `persona_rx_burst.txt`, `persona_late_frame.txt` |
| T7 | `sh tests/vm/t7_smp1_cycles.sh [N]` | 1-vCPU scan-end/delayed-work gate: the built module's `WORK_CPU_UNBOUND` immediate (objdump of `rtl_ips_nic_off`) equals `sysctl kern.smp.maxcpus`, and N data-path cycles (load -> create -> up -> assoc -> ping -> down -> unload) on a 1-vCPU guest produce no panic and no hung unload.  `RTL_NO_OPT_FIRST=1` rebuilds the pre-fix include order and must reproduce the panic | `t7_smp1_cycles_green.txt`, `t7_smp1_cycles_red.txt` |

Determinism rules learned the hard way:

- The register trace is split: the bring-up path (load → create → up) is
  recorded as a **set** of writes with DMA ring bases masked, because the
  ordered stream is not reproducible: once HIMR is enabled the interrupt path
  writes 0x00b0/0x00b4/0x00b8/0x00bc concurrently with the init thread, and the
  RF/BB calibration work item writes 0x0800-0x0fff.  Measured: 25206 of 33302
  ordered lines differ between two boots, dominated by those registers.
  `capture-order`/`verify-order` keep that measurement reproducible; they are a
  diagnostic, not a gate.  **No byte-order-equality claim is made anywhere.**
- Even the *set* is not stable without exclusions: two captures of the same
  binary differ in 62 (register, value) pairs, all inside documented volatile
  ranges (clock/power gates 0x0003/0x001d/0x0082, MCUFWDL 0x0080 because it
  carries the firmware page number, HISR 0x00b4, LLT 0x01d0-0x01ff because the
  values encode DMA page addresses, PCIE_CTRL 0x0300-0x0304, TX DMA index
  0x0361, BB 0x0840).  `normalise_regs()` drops exactly those ranges, prints
  how many pairs it dropped, and compares the rest.  The inherited gate failed
  on a fresh binary because of this — it was flaky, not just weak.
- The lifecycle is compared as a *phase presence* summary (counts for the
  deterministic events, presence for the timing-dependent ones).
- Every gate boots a fresh guest with its own QEMU persona and writes its own
  evidence file; nothing depends on state left behind by a previous gate.
- T7 loads the driver with MSI (`kenv compat.linuxkpi.msi=1`).  In this QEMU
  machine the rtl sim and `em0` share legacy IRQ 11; the sim is a
  level-triggered source and a 1-vCPU guest can wedge inside the shared
  interrupt path before the rtl handler gets to ack HISR.  That is a
  harness/machine artefact (separate from the callout bug: the trace stops
  with `HIMR=0x200084ff` and no register writes), so the gate uses
  edge-triggered MSI — which is also the configuration the original 1-vCPU
  panic was reproduced with.  INTx remains covered by the SMP=2 T4 cycles.

Modelling deviations that the tests work around (stated, not hidden):

- The synthetic AP's BSSID is 02:11:22:33:44:55 and the station MAC from the
  EFUSE image used to be the same address; since Phase 6.1 the image hands out
  02:11:22:33:44:66, so a data-path gate no longer needs
  `ifconfig wlan0 ether ...`.  T2 and T3 assert the EFUSE address directly.
  (The older stress scripts still set it explicitly; that is now redundant but
  harmless.)
- The personas are device-model injections, not silicon behaviour:
  `ring-overflow` is a spurious descriptor-unavailable report (the frame is
  still delivered), `rx-burst` is the real "every descriptor is taken" case
  (**one-shot**: the burst is only fired at the first beacon tick, so it
  discriminates one unload per boot, not every cycle in a loop), and
  `late-frame` injects one frame exactly when the driver masks interrupts —
  measured `pending 0 -> 0` because the pending RX tasklet consumes it before
  `rtl_pci_drain_rx()` runs, so it is a **diagnostic**, not a drain proof.
