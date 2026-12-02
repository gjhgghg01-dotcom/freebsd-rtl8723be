# Changelog

All notable changes to this project are documented here.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

The port was developed in numbered phases; the phase numbers are kept because
they are referenced by file names under `research/` and `docs/`.

## [Unreleased]

### Known issues (inherited from FreeBSD 15.1 `linuxkpi`, not fixable here)

- One `rtlwifi0` workqueue thread leaks per load/unload cycle
  (`linuxkpi_ieee80211_ifattach()` allocates it, nothing destroys it).
- Rapid repeated `kldunload` can block in `if_detach()`'s network-epoch wait.
- `linuxkpi` stores `signal - c_nf` in an `int8_t`; signals stronger than
  −32 dBm wrap. Worked around by clamping to −33 dBm.

## [0.2.0] — 2026-12-01

First hardware-verified release. Everything below was measured, not inferred;
the evidence file for each claim is listed under `research/`.

### Added

- **RSSI fallback + `MATCH_RSSI` fix (Phase 8).** `net80211` rejects any BSS
  below 8 dB above its −96 dBm noise floor. When the aggregate OFDM PWDB byte
  decodes at or below that floor, the driver now uses the per-path AGC gain from
  the same PHY report (the value `rtw88` uses as its primary RSSI) and clamps the
  published RSSI to the representable window `[-95, -33] dBm`. This is what made
  a one-metre hotspot visible instead of invisible. `tests/vm/t8_rssi.sh`,
  `research/phase8_evidence/t8_rssi.txt`.
- **Driver telemetry.** Lock-free counters under `dev.rtlwifi.0.stats`
  (RX/TX by 802.11 type, IRQ breakdown, channel switches with RF readback,
  `rssi_*`, `phystatus_zero`) plus a `dev.rtlwifi.0.debug` bitmask.
- **`tx_ok` completion accounting** wired into `_rtl_pci_tx_isr`.
- **FreeBSD-side scripts** `01_test.sh` … `04_save_to_usb.sh`: bounded bring-up,
  scan, WPA2 association, and USB artefact collection with checksum verification.
- **FreeBSD port skeleton** (`packaging/`) and a `.pkg` builder that works
  without a ports tree.

### Fixed

- **RX descriptor length accounting (Phase 7).** `PKT_LEN` counts the 802.11
  frame plus FCS and *excludes* the 32-byte PHY driver-info header. Because
  `linuxkpi`'s `skb_pull()` subtracts from `len` (unlike Linux's
  `skb_reserve()`), the driver now does `skb_put(len + pull_len)` then
  `skb_pull(pull_len)`. This removed the 32-byte truncation of every frame and
  the `short RX frame` drops. `research/phase7_evidence/`.
- **Unload double-free / teardown order (Phase 5).** `rtl_drain_ack_queue()`
  releases `tx_report->queue` entries before `ieee80211_unregister_hw()`, so
  `linuxkpi_ieee80211_tx_status()` never touches freed `net80211` nodes.
- **PS-path taskqueue crash on teardown** and the `rtl_ips_nic_on →
  cancel_delayed_work_sync` panic (Phase 5).
- **`callout_reset_sbt_on` panic on 1-vCPU guests (Phase 6.2).** `MAXCPU` is a
  compile-time constant; `opt_global.h` is now force-included first so the
  module and kernel agree on `WORK_CPU_UNBOUND` (1024). Regression gate
  `tests/vm/t7_smp1_cycles.sh`, knob `RTL_NO_OPT_FIRST=1` reproduces the panic.
- **`skb_pull` / firmware-timer issues (Phase 6.1).** Re-derived from the wire
  layout rather than from `sizeof()` of an overlayed `linuxkpi` struct.
- **Non-destructive channel readback (Phase 8).** A diagnostic readback after
  `switch_channel()` used to read the pre-write register and trigger a spurious
  retry mid-scan; the readback is now advisory and never triggers a write.

### Verified

- **Physical hardware, 2026-11-30:** RTL8723BE (`10ec:b723`) on FreeBSD
  `15.1-RELEASE-p6 GENERIC`, `MAXCPU=1024` — module attaches, loads
  `rtl8723befw_36.bin`, reads the EFUSE MAC, MSI fires, WPA2-Personal
  associates, DHCP leases, internet reachable (`packages were installed over
  it`).
- **QEMU device model:** scan, association and ICMP at 56 / 512 / 1400-byte
  payloads with 0 % loss; 100/100 load-unload cycles on both `GENERIC` and an
  `INVARIANTS` kernel.
- **Host suite T1:** 7 suites green, including 8031 frame-construction
  assertions and 25 RSSI checks.

## [0.1.0] — 2026-11-27

Internal milestone, never published separately.

### Added

- Out-of-tree port of Linux `rtlwifi` / `rtl8723be` that builds and loads as
  `if_rtlwifi.ko` against FreeBSD 15.1 (`src/`, `src/compat/`).
- Register-level QEMU device model for `10ec:b723` with DMA rings, an
  injectable AP, and trace events for RX/TX and channel selection
  (`sim/qemu/`).
- Gate harness T2–T7: lifecycle matrix (`msi=0/1`, `fw-broken`, `no-efuse`,
  `efuse-blank`), end-to-end data path, register-replay goldens, package
  install, and 1-vCPU callout cycles.
- Host unit suite T1 and an evidence-audit script that fails when a doc cites a
  file that does not exist.

### Fixed

- `pr_fmt` redefinition, `tasklet_struct`, `udelay/msleep`, `INTEL_VENDOR_ID`
  collision, `module_param_named(..., ullong)` and the `IEEE80211_MIN_ACTION_SIZE`
  object-macro clash — all linuxkpi gaps documented in `docs/`.

## [0.0.1] — 2026-11-25

Scaffold. Architecture, gap matrix, test plan and the VM bootstrap
(`docs/ARCHITECTURE.md`, `docs/TEST_PLAN.md`, `docs/GAP_MATRIX.md`).
