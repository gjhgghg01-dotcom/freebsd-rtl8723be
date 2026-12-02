# Phase 7 — real-hardware root cause: RX length accounting

Status: driver fix + model fidelity + telemetry + FreeBSD-side scripts.
Date: 2026-11-29.  Baseline: commit `919a54d` (Phase 6.2.1).

## 0. TL;DR

The RTL8723BE's RX descriptor `PKT_LEN` field counts the 802.11 frame (FCS
included) and **does not include the 32-byte driver-info header** that the
device prepends to the same DMA buffer.  The port assumed the opposite.  On the
laptop that meant:

* every delivered frame was **truncated by 32 bytes** (beacons and probe
  responses lost their tail IEs; data frames lost the end of their payload),
* every frame shorter than 32 bytes was **dropped** with the observed
  `short RX frame: len=30 pull=32`,
* therefore net80211 could not populate its scan list, could not authenticate
  or associate, and DHCP/ARP/ICMP could never work.

`src/rtlwifi/pci.c` now claims `PKT_LEN + drvinfo + shift` bytes before pulling
the driver-info header, which is the exact equivalent of what Linux's
`skb_put(len); skb_reserve(drvinfo)` does -- linuxkpi's `skb_pull()` subtracts
from `len`, so the two calls must be composed differently.

## 1. What the hardware run showed

Confirmed working on the ASUS E402MA (FreeBSD 15.1-RELEASE-p6, GENERIC,
MAXCPU=1024):

| item | evidence |
|---|---|
| module load/unload | `rtlwifi0: ...`, `rtlwifi0: detached`, no panic |
| firmware | `successfully loaded firmware image 'rtlwifi/rtl8723befw_36.bin'` |
| rfkill | `rtlwifi: wireless switch is on` |
| EFUSE MAC | `02:00:00:00:00:01` (not the `02:00:00:...` fallback) |
| MSI | dedicated `irq93: rtlwifi0`, interrupt count rising |
| wlan0 | created, `linuxkpi: Using chanctx emulation.` |
| scan | one AP ever: `Neighbor_AP_3` `02:00:00:00:00:02`, channel 1 |

Failing: repeated `short RX frame: len=38 pull=32` / `len=30 pull=32` drops, the
nearby `TEST_AP` hotspot never appearing in any scan, and `wpa_supplicant` never
reaching `associated`.

## 2. Root cause

### 2.1 Arithmetic from the hardware itself

The two log lines carry the whole proof:

```
short RX frame: len=30 pull=32, dropped
```

`pull` is `drvinfo_size + bufshift`, and the hardware reported
`drv_info_size = 4` units of 8 bytes = 32.  A **30-byte** value cannot contain
a 32-byte header.  `PKT_LEN` is therefore the frame length, not the buffer
length.  (38 is consistent: a 34-byte frame + 4-byte FCS.)

### 2.2 Primary source: Linux's own rtl8192cu path

`drivers/net/wireless/realtek/rtlwifi/rtl8192cu/trx.c`, `_rtl_rx_process()`:

```c
skb_len   = skb->len;
drvinfo_len = get_rx_desc_drvinfo_size(rxdesc) * RTL_RX_DRV_INFO_UNIT;
pkt_len   = get_rx_desc_pkt_len(rxdesc);
WARN_ON(skb_len < (pkt_len + RTL_RX_DESC_SIZE + drvinfo_len));
...
skb_pull(skb, (drvinfo_len + RTL_RX_DESC_SIZE));
```

The assertion is the definition: `pkt_len` excludes both the descriptor and the
driver-info header.  (The PCIe path has no in-band descriptor, so the pull is
`drvinfo` only -- but the length relation is identical.)

### 2.3 Why the port shipped the wrong accounting

Linux's PCIe path does:

```c
skb_put(skb, len);                    /* len = PKT_LEN              */
skb_reserve(skb, drvinfo + shift);    /* moves data AND tail         */
```

In Linux `skb_reserve()` does not change `len`, so the skb ends up describing
exactly `PKT_LEN` bytes starting at the frame.  linuxkpi's `skb_reserve()`
KASSERTs an empty skb, so the port used `skb_pull()`.  `skb_pull()` **subtracts
from `len`**, so `skb_put(PKT_LEN) + skb_pull(32)` yields a frame that is 32
bytes too short.  Phase 6 then added a guard (`if (skb->len < pull_len) drop`)
to keep `skb_pull` from returning NULL -- which turned the truncation into a
visible drop for short frames but left every long frame truncated.

### 2.4 What it broke, mechanically

* **Scan**: beacons/probe responses arrive 100-300 bytes long; 32 bytes cut from
  the tail removes or truncates the last IE.  net80211's IE walk rejects most
  of them, so the scan list stays empty (the one AP that appeared is the one
  whose beacon happened to survive).
* **Association**: auth/assoc responses are 30-60 bytes; minus 32 they are
  either shorter than a fixed header (dropped) or unparsable.
* **DHCP/ARP/ICMP**: data frames lose their payload tail; IP length checks fail.
* **The short-frame warnings** are the same bug: ACK/QoS-null/C2H frames are
  shorter than the driver-info header, and the guard dropped them.

## 3. Hypotheses tested and rejected

* **linuxkpi chanctx / scan never switches channel.**  Rejected with
  model-side evidence.  The model now decodes `RF_CHNLBW` from writes to BB
  `0x840` and gates RX injection on the channel, and a Phase-7 scan still
  succeeds.  The trace shows the driver programming channels
  `10, 6, 11, 7, 2, 3, 4, 5, 8, 9, 10, 6` (net80211's order, ending on the AP's
  channel 6).  `dev.rtlwifi.0.stats.chan_cfg/chan_sw` count the same.
* **Antenna selection (`ANT=0/1/2`).**  `ant_sel` only overrides
  `btcoexist.btc_info.{ant_num,single_ant_path}` (`rtl8723be/hw.c:2708`); it
  cannot fix a length bug, and its effect is now visible as
  `dev.rtlwifi.0.stats.antenna`.  Nothing in the RX path depends on it.
* **A FreeBSD kernel bug in the scan path.**  The Phase-6.2 MAXCPU/
  `WORK_CPU_UNBOUND` bug was real and is fixed (`src/Makefile` include order,
  T7 verifies the sentinel against `kern.smp.maxcpus`).  It is not this bug:
  the failure here is deterministic and disappears with the length fix alone.

## 4. The fix

`src/rtlwifi/pci.c`, `_rtl_pci_rx_interrupt()`: compute
`pull_len = drvinfo + bufshift (+24 for the new TRX flow)`, claim
`need = PKT_LEN + pull_len` bytes (`skb_put`), then `skb_pull(pull_len)`.
The tailroom check uses `need`, so a corrupt descriptor is dropped instead of
over-reading.  The arithmetic lives in `src/compat/rtlwifi_rxlen.h` so the host
test asserts the same code the driver runs.  `RTL_NO_PULL_FIX=1` compiles the
old accounting back in (RED knob).

### 4.2 Second root cause: a nullfunc TX report freed after unregister

Phase-7 verification (T4 data-path reload cycles) reproduced a second,
independent teardown panic:

```
Fatal trap 12: page fault at 0x0, current process = kldunload
#5 linuxkpi_ieee80211_tx_status+0x45
#6 rtl_free_entries_from_ack_queue+0x5b
#7 rtl_deinit_core+0x6c
#8 rtl_pci_disconnect+0x38c
```

`_rtl_pci_tx_isr()` does not report a completed **nullfunc** immediately: it
parks the skb in `tx_report->queue` (`pci.c:557`) and only the 1-second
watchdog timeout or `rtl_deinit_core()` releases it.  `rtl_deinit_core()` runs
*after* `ieee80211_unregister_hw()` has destroyed the VAP and freed those
skbs' net80211 nodes, so `ieee80211_tx_status()` dereferences a dead node.
Unloading within a second of association/ping is enough to hit it.

Fix: `rtl_drain_ack_queue()` (new, `base.c`) releases the queue in the
pre-unregister teardown block of `rtl_pci_disconnect()`, with the nodes still
alive; the later call in `rtl_deinit_core()` finds it empty.  RED knob
`RTL_NO_ACKQ_DRAIN=1`.  Evidence:
`research/phase7_evidence/panic_ackq_after_unregister.txt`; after the fix,
37 consecutive data-path reload cycles (12 + 25) ran with 0 panics, 0 failed
loads/unloads and 37/37 pings.

## 5. Diagnostics (new)

`dev.rtlwifi.<unit>.debug` (bitmask, writable):
`1` channel switches + RF_CHNLBW readback/retry, `2` RX drops, `4` TX,
`8` IRQ.

`dev.rtlwifi.<unit>.stats.*` (u64 counters, writable `reset`):
scan_start/complete, chan_cfg/chan_sw/chan_retry/chan_fail/chan_req/chan_hw/
chan_list, tx_* by 802.11 type (probe/auth/assoc/EAPOL/data/null) plus
ring_full/dma_err/ok, rx_* by type (beacon/probe_resp/auth/assoc_resp/EAPOL/
data/mgmt/ctl) plus c2h/short/crc/icv/tailroom, irq_* (rx/tx/rdu/beacon/err),
and state snapshots (rcr, antenna, swenc, last frame controls).

Implemented in `src/compat/rtlwifi_diag.{c,h}`; the counters are plain adds in
the RX/TX/IRQ paths (no locks: one writer per counter) and the sysctl tree is
freed on detach.  `chan_hw`/`chan_fail` are only meaningful on real hardware:
the QEMU model decodes the RF write but does not emulate the 3-wire readback,
so with `DEBUG=1` the model reports `chan_fail` by design.

## 6. Model fidelity (so the VM can catch this class of bug)

`sim/qemu/rtl8723be_sim.c`:

1. RX layout is the real one: 32-byte driver info, `drvinfo_size = 4`,
   `pkt_len = frame + FCS` only.
2. RX injection is gated on the channel programmed into `RF_CHNLBW`
   (new trace event `rtl8723be_sim_rf_chnl`), so a scan must really leave
   channel 1 to find the AP.
3. Every unicast frame sent to the AP is acknowledged with a 10-byte ACK, i.e.
   the short-control-frame path is exercised on every association and data run.
4. Data responses require `sta_associated`; before this a driver that never
   associated still had its pings answered.
5. ARP answers only target the AP's own address (10.0.0.1) and ICMP only
   answers datagrams addressed to it.  Answering every ARP target made an
   ARP probe for 10.0.0.2 look like an address conflict and broke dhclient.

## 7. Verification

| check | result | evidence |
|---|---|---|
| build (guest, `-Werror`) | 0 errors, 0 warnings | `research/phase7_evidence/build.txt` |
| T1 host tests (6 suites, incl. new RX-length test) | GREEN | `sh tests/unit/run.sh` |
| T2 matrix (5 cells) | GREEN 5/5 | `vm/run/t2_phase7.log` |
| T3 RED (`RTL_NO_PULL_FIX=1`) | RED, 7 failures: no AP in scan, no association, 3x ping 100% loss | `research/phase7_evidence/t3_red_no_pull_fix.txt` |
| T3 GREEN | GREEN: AP on ch6, associated, ping 56/512/1400 = 0.0% loss, negative control clean | `research/phase7_evidence/t3_green_phase7.txt` |
| counters after GREEN | 948 RX (913 beacons, 17 control/ACK, 0 short), 67 TX (51 probe req), 28 channel configs | `research/phase7_evidence/stats_after_t3_green.txt` |
| T4 data-path reload cycles (GENERIC, assoc+ping+unload each cycle) | GREEN 25/25 + 12/12: 0 failures, 0 panics, 0 hung, 37/37 pings | `research/phase7_evidence/t4_data_25.txt` |
| T5 golden registers | GREEN: 698 register writes identical, 10 phase counters identical, 8/8 semantic contracts | `research/phase7_evidence/t5_verify.txt` |
| T7 1-vCPU (MAXCPU sentinel + cycles) | GREEN: sentinel 1024 == 1024, 60/60 cycles, 0 failures, 0 hung, 0 panics, 59/60 pings, MSI=1 | `research/phase7_evidence/t7.txt` |
| unload | `rtlwifi0: detached`, sysctl tree removed, no panic | `research/phase7_evidence/unload.txt` |

## 8. Harness bugs found and fixed

* `tests/vm/t3_e2e.sh` matched `*"0.0% packet loss"*`, which also matches
  `"100.0% packet loss"`: a fully failing run reported "0% loss".  The pattern
  now requires the leading space (`*" 0.0% packet loss"*`).  The same string
  was wrong in `t6_personas.sh`.
* ping could leave through the VM's `em0` NAT and "prove" a dead wlan0 was
  fine.  T3 now pings with `-S <wlan0 address>` and runs a negative control
  (wlan0 down -> the same ping must fail).
* the model injected beacons regardless of channel and answered data before
  association (see §6).

## 9. Open items

* **linuxkpi thread leak (kernel).**  `linuxkpi_ieee80211_ifattach()` creates
  an ordered workqueue named after the wiphy and never destroys it: one
  `rtlwifi0` thread leaks per load.  Not fixable from an OOT module; recorded
  in `docs/UPSTREAM_BUG_REPORTS.md`.
* **`epoch_wait` unload hang (kernel/net80211).**  Not reproduced in 200
  data-path cycles in Phase 6.1, but never disproved either; the driver-side
  quiesce+drain remains.
* **Scan can wait forever on an already-associated VAP (net80211).**  On one
  Phase-7 VM run a third `ifconfig wlan0 scan` stopped in `soreceive()` while
  the driver had already logged `scan_start == scan_complete == 3`; a later
  scan from the same state completed normally, so it is a race, not a
  deterministic defect, and it is not root-caused.  `01_test.sh` bounds every
  scan with `timeout 20` and reports a timed-out pass instead of hanging.
* **Hardware confirmation: done (2026-11-30, user run).**  The Phase-7 bundle
  (sha256 `208a1a8b...`) loaded on the physical card, associated over
  WPA2-Personal, obtained DHCP, and reached the internet (packages were
  installed over that link).  The scan/telemetry path can still be re-run any
  time with `01_test.sh`; with `DEBUG=1`, `stats.chan_hw` is the RF_CHNLBW
  readback and `chan_fail` counts switches that did not take effect -- the one
  link the model cannot prove.  Attach the laptop's `report.txt`/`wpa.log` to
  `research/phase7_evidence/` when available.

## 10. Reproduction

Kali (host):

```
sh packaging/make_transfer_bundle.sh        # scp the .ko from the VM, add fw+scripts
cp -r ~/rtl8723be-transfer /media/usb/      # or mount the FAT32 stick and use 04_save_to_usb.sh
```

FreeBSD (laptop, root):

```
sh 01_test.sh                 # ANT/SWENC/MSI/DEBUG/SCANS knobs, regdomain etsi/DE
sh 03_wifi.sh "YOUR_WIFI_SSID" "..."     # wpa_supplicant -dd, dhclient -v, ping
sh 02_unload.sh               # final counters, unload, sysctl/thread checks
sh 04_save_to_usb.sh /dev/da0s1
```

In the VM (SMP=2, simulator):

```
sh scripts/vm/boot.sh                      # SIM_DEV=1 TRACE=1 HEADLESS=1
sh tests/vm/t3_e2e.sh
sh tests/vm/t4_cycles.sh 20 scan && sh tests/vm/t4_cycles.sh 20 data
```
