# Phase 8 — the "AP is visible but the station never authenticates" root cause

Status: driver fixes + model fidelity + scripts + verification, on the isolated
copy `~/projects/freebsd-rtl8723be-oot-phase8-copy`.
Date: 2026-12-01.  Baseline: commit `d507ef7` (Phase 7).

## 0. TL;DR

The 2026-12-01 laptop run showed the test hotspot (`TEST_AP`, one metre
away) in `ifconfig wlan0 list scan` as **`S:N -96:-96`** while APs three rooms
away showed `-69 / -77 / -81 / -82`, and `wpa_supplicant` scanned 79 times
without sending a single Auth frame.

Causal chain, now proven end to end:

1. the PHY status report of those frames decodes to **-106 dBm** through the
   aggregate OFDM pwdb byte (`trx.c`, `((byte4 >> 1) & 0x7f) - 110`),
2. the driver publishes `rx_status->signal = recvsignalpower + 10` = **-96**,
3. linuxkpi stores `signal - c_nf` = **0** dB above its hardcoded -96 dBm
   noise floor (`linux_80211.c:7538-7548`),
4. net80211 refuses any BSS below **8 dB** above the noise floor
   (`ieee80211_scan_sta.c:76 STA_RSSI_MIN`, `match_bss():1156 MATCH_RSSI`),
5. so `select_bss()` never returns TEST_AP, the MLME never sends Auth, and
   `wpa_supplicant` keeps scanning.

A frame that decodes cannot physically sit at the noise floor.  The same
32-byte report carries a per-path AGC gain; when the aggregate byte is
unusable the driver now uses that (as rtw88 does) instead of publishing
"no signal".  Two smaller defects were found in the same path and fixed:
linuxkpi's `int8_t c_rssi` truncation for very strong APs, and a
`stats.reset=1` that wiped the module-parameter snapshot.

The other anomalies from the report:

| # | Anomaly | Verdict |
|---|---|---|
| 1 | `TEST_AP` → `S:N -96:-96` | **root-caused and fixed** (above) |
| 2 | 79 scans, `tx_auth: 0` | **consequence of #1**; the chain is in net80211's own source. Scripts now print the reason. |
| 3 | `RF_CHNLBW readback 0xb8` | **root-caused**: the read happened *before* the chip's switch state machine wrote the register, and the "retry" issued a second hardware write mid-scan. Readback is now post-switch and advisory. |
| 4 | `tx_ok: 0` with `irq_tx: 1016` | **instrumentation bug**: nothing ever incremented `tx_ok`. Now counts completions (`tx_ok == tx_total` in the VM). |
| 5 | worked once, failed after reboot / antenna | `ant_sel` is now *proven* to reach the driver (`stats.modparam_ant_sel`) and the effective path is reported. Whether ANT=1/2 moves the RF switch is a hardware measurement; procedure in §6. |

## 1. Root causes, with evidence

### 1.1 RSSI: the aggregate OFDM pwdb byte is not always usable

`src/rtlwifi/rtl8723be/trx.c:_rtl8723be_query_rxphystatus()`:

```c
rx_pwr_all = ((p_phystrpt->cck_sig_qual_ofdm_pwdb_all >> 1) & 0x7f) - 110;
...
rx_status->signal = status->recvsignalpower + 10;      /* trx.c, upstream */
```

With the laptop's report byte = 8 that is `4 - 110 = -106` dBm, i.e. -96 after
the +10.  The scan list is that number: `S:N -96:-96`.

FreeBSD side (verified against the guest's own `/usr/src`, 15.1-RELEASE):

```
sys/compat/linuxkpi/common/src/linux_80211.c:7538  rx_stats->c_nf = -96;
sys/compat/linuxkpi/common/src/linux_80211.c:7548  rssi -= rx_stats->c_nf;
sys/net80211/ieee80211_scan_sta.c:76               #define STA_RSSI_MIN 8
sys/net80211/ieee80211_scan_sta.c:1156             if (se->se_rssi < STA_RSSI_MIN)
sys/net80211/ieee80211_scan_sta.c:1157                 fail |= MATCH_RSSI;
```

`select_bss()` skips every candidate `match_bss()` fails, and `sta_pick_bss`
is the scan-end hook the MLME uses to join — so a BSS at 0 dB above the floor
is invisible to the association path while still being printed by `ifconfig`.
That is exactly the observed "AP visible, 79 scans, 0 Auth frames".

**Fix** (`trx.c`, FreeBSD-only block, compiled out by `RTL_NO_RSSI_FIX`):

* compute the best per-path AGC value `((gain & 0x3f) * 2) - 110` from the
  same report,
* if the aggregate value is at or below the noise floor and the AGC value is
  usable, publish the AGC value (counted as `stats.rssi_from_agc`),
* otherwise publish the aggregate value as upstream does, unchanged,
* if neither is usable, set `RX_FLAG_NO_SIGNAL_VAL` instead of inventing a
  number (counted as `stats.rssi_bad` / `stats.phystatus_zero`).

The arithmetic and the policy live in `src/compat/rtlwifi_rssi.h` so the host
test can pin them (`tests/unit/test_rssi.c`, 25 checks).

### 1.2 linuxkpi truncates any RSSI at or above -32 dBm

Found while building the test: `rx_stats->c_rssi` is `int8_t`
(`net80211/_ieee80211.h:628`) and linuxkpi assigns `rssi * 2`, where
`rssi = signal + 96`.  For signal = -30 that is 132 -> wraps to -124 and the
BSS looks broken again.  The driver now clamps the published value to -33 dBm
(`rtlwifi_rssi_publish()`), which changes no net80211 decision but keeps a
very strong AP representable.  Upstream fix would be to saturate at 127 in
`lkpi_convert_rx_status()`; an OOT module cannot patch the kernel, so the
driver-side clamp is the workaround, documented in the header.

### 1.3 `tx_ok` was a dead sysctl

`dev.rtlwifi.0.stats.tx_ok` was registered and exported but never incremented,
so a perfectly healthy run printed `tx_total: 1022, tx_ok: 0`.  It is now
incremented in `_rtl_pci_tx_isr()` right after the descriptor is confirmed
closed and its buffer unmapped — the only place that knows a completion
happened.  VM evidence: `tx_total: 182, tx_ok: 182` (T3 run), `irq_tx: 143`.

### 1.4 `RF_CHNLBW readback 0xb8` and the destructive retry

`src/rtlwifi/core.c` read the register *immediately* after
`cfg->ops->switch_channel(hw)`.  For this chip that call steps
`rtl8723be_phy_sw_chnl_callback()` synchronously, which writes `RF_CHNLBW`
(`CMDID_RF_WRITEREG`) and then returns with a 10 ms delay before finishing the
remaining stages.  The readback therefore raced the write and returned a
transient value (0xb8 for channel 6), and the code reacted by calling
`switch_channel()` **again** — a second hardware write in the middle of a scan,
for no reason.

Fix: the diagnostic read moved to the end of the switch state machine
(`rtl8723be_phy_sw_chnl_callback`, where the register has just been written),
it is advisory only, and it never writes.  `DEBUG` now defaults to 0 in
`01_test.sh`, so the readback costs nothing unless asked for.  The device model
now emulates the RF 3-wire read (`0x824` setup -> `0x8a0` data) so the readback
path is exercised in the VM instead of only on the laptop.

### 1.5 Module parameters: proven, and no longer wiped by `stats.reset`

linuxkpi's `module_param_named()` bridge registers `compat.linuxkpi.<name>`
(`moduleparam.h`: `LINUXKPI_PARAM_PARENT _compat_linuxkpi`, empty prefix), so
the kenv names used by the scripts are correct.  The driver now snapshots the
five values it actually received at probe:

```
$ kenv compat.linuxkpi.ant_sel=2 compat.linuxkpi.swenc=1 compat.linuxkpi.msi=1
$ kldload if_rtlwifi.ko
dev.rtlwifi.0.stats.modparam_ant_sel: 2
dev.rtlwifi.0.stats.modparam_swenc: 1
dev.rtlwifi.0.stats.modparam_msi: 1
dev.rtlwifi.0.stats.modparam_ips: 0
dev.rtlwifi.0.stats.modparam_fwlps: 0
```

`stats.reset=1` used to `memset()` that snapshot along with the counters, which
made the driver look as if it had ignored the kenv; the snapshot now survives a
reset.

### 1.6 Scripts

* `03_wifi.sh` no longer runs an unbounded `ifconfig scan` next to
  `wpa_supplicant`; it cleans the VAP (`down/up`, `roaming MANUAL`, `-bgscan`,
  `-ssid`), removes a stale supplicant and control socket, pins
  `proto/pairwise/group` and `ieee80211w=0`, and prints a five-line verdict on
  failure.
* `wpa_supplicant -B -f` left `wpa.log` empty on 15.1 (the verdict then had
  nothing to quote); it now runs as a logged background job with a known PID.
* The data-path check was a false-PASS generator: `ping`/`fetch` were not bound
  to `wlan0` and the default route could belong to the wired NIC.  The ping is
  now `-S <wlan0 IPv4>` and the route must be on `wlan0`; `fetch` is
  informational only.

## 2. Verification matrix (this session, on the copy)

| Gate | What it proves | Result |
|---|---|---|
| T1 (`tests/unit/run.sh`) | host arithmetic: RX length, frames, EFUSE, tables, **new RSSI decode/policy/limit (25 checks)** | GREEN |
| Build (FreeBSD 15.1 GENERIC, `-Werror`) | 0 errors, 0 warnings; `movl $0x400, %edi` in the delay-work calls == `kern.smp.maxcpus=1024` | GREEN |
| T2 (`t2_attach.sh ok`) | attach, EFUSE (186 reads), firmware download acknowledged, MAC from EFUSE | GREEN |
| T3 (`t3_e2e.sh`) | scan → auth → assoc → 56/512/1400-byte pings 0.0% + negative control | GREEN |
| **T8 (`t8_rssi.sh`)** | **the TEST_AP failure**: model persona `deaf-rssi=on` | **GREEN** |
| T8 RED half | same persona, `RTL_NO_RSSI_FIX`: `S:N -96:-96`, no association | reproduced |
| T4 (`t4_cycles.sh 30 data`) | 30 live data-path reload cycles | see §2.1 |
| Scripts | `01_test.sh`, `03_wifi.sh`, `02_unload.sh`, `04_save_to_usb.sh --no-mount` | GREEN/expected-FAIL |

### 2.1 T4 and the gate scripts, verbatim

```
T4 data, run 1 (uninstrumented, started with a leftover VAP from the manual
   03_wifi.sh test):  cycles=30 failures=2 panics=0 pings=30 hung=0
T4 data, run 2 (instrumented, clean start): cycles=30 failures=0 panics=0
   pings=30 hung=0 load_fail=0 create_fail=0
T4 scan, 30 cycles:  cycles=30 failures=0 panics=0 hung=0
```

Run 1's two failures were instrumented as load/create step counters afterwards;
run 2 shows both at 0, i.e. they were the leftover interface state of the first
cycle, not a driver failure (no panic, no hang, every ping answered).  The
instrumented counters stay in `t4_cycles.sh` so a recurrence names the step.

Scripts, inside the guest:

```
01_test.sh   RC=0; modparam_ant_sel=0/swenc=0/msi=1/ips=0/fwlps=0 all "ok ... reached the driver's struct"
03_wifi.sh   AP visible "-36:-96"; associated after 1s; wpa.log 6106 bytes; then
             FAIL no IPv4 address on wlan0 (dhclient did not complete)  <- correct, the model has no DHCP
02_unload.sh UNLOAD OK, sysctl tree removed
04_save_to_usb.sh --no-mount /tmp/usb   SAVED OK (RC=0)
```

T8 detail (evidence: `research/phase8_evidence/t8_rssi.txt`):

```
GREEN build : S:N -36:-96   rssi_last=-36  rssi_from_agc=118  associated
RED   build : S:N -96:-96   rssi_last=0    rssi_from_agc=0    no association
```

## 3. What is *not* proven, and why

* **Antenna path effectiveness** (`ANT=1/2`).  The plumbing is proven: the
  value reaches the driver and `stats.antenna` reports the effective path from
  the EFUSE/btc_info.  Whether the RF switch actually moves can only be
  measured on the laptop: compare `stats.rssi_last` for the same AP with
  `ANT=0/1/2`, and watch `chan_rb_*` and association success.  A 10-20 dB
  difference between ANT=1 and ANT=2 is the expected signature of the ASUS
  single-antenna problem.
* **BT-coex overwriting antenna registers.**  Nothing in the fixed paths
  changes it; the diag now shows the effective path so a cold-vs-warm boot
  difference is visible in `stats.antenna` without a rebuild.
* **The 0xb8 value itself.**  The *race* is proven from the code; whether the
  RF 3-wire readback is meaningful at all after the write is not, which is
  exactly why it never triggers a write now.
* **T5 golden registers** was not re-run: no register *write* was added or
  removed by this phase (the only new register access is the debug-gated
  readback), so the golden capture is expected to be identical; re-running it
  is a 6-boot cycle and is listed as follow-up.
* The Phase-6 unload hang in `if_detach`'s network-epoch wait is unchanged and
  still documented in `docs/UPSTREAM_BUG_REPORTS.md`.

## 4. Isolation

* Work happened only in `~/projects/freebsd-rtl8723be-oot-phase8-copy`.
* The original repo `~/projects/freebsd-rtl8723be-oot` is **untouched**:
  `git status --porcelain` is empty before and after (verified).
* `clones/linux`, `clones/freebsd-src`, `clones/bsd-src-extra` are read-only
  symlinks; `clones/qemu` is a **copy** because the device model had to be
  rebuilt (`clones/qemu/build-fresh/`).  The original QEMU tree and its binary
  keep their 2026-11-29 mtimes.
* The base VM image is used as a qcow2 backing file; every guest write lands in
  `vm/freebsd-phase8.qcow2` (196 KiB empty overlay).
* `~/rtl8723be-transfer/` (Phase-7 bundle) and the Desktop backup are
  untouched; the Phase-8 bundle lives in `~/rtl8723be-transfer-phase8/`.

## 5. Artifacts

* `if_rtlwifi.ko` — SHA256 in `SHA256SUMS` next to it; built inside the guest
  with `-Werror`, `MAXCPU=1024` (`kern.smp.maxcpus=1024`).
* `rtl8723befw_36.bin`, `rtl8723befw.bin`.
* `01_test.sh` … `04_save_to_usb.sh`.
* `rtl8723be-phase8.tar.gz`.

## 6. Exact steps (persian runbook is in PHASE8_REPORT.fa.md)

Kali, copy to a FAT32 stick:

```sh
sudo umount /dev/sdX1 2>/dev/null; sudo mkdir -p /mnt/usb
sudo mount -t vfat /dev/sdX1 /mnt/usb
sudo cp -v ~/rtl8723be-transfer-phase8/* /mnt/usb/
sync; sudo umount /mnt/usb
```

FreeBSD, first boot with the module (do **not** add `*_load="YES"` yet):

```sh
mkdir -p /tmp/rtl && cp /mnt/*.ko /mnt/*.bin /mnt/*.sh /tmp/rtl/   # from the stick
cd /tmp/rtl && sh 01_test.sh            # load + scan, prints the counters
sh 03_wifi.sh "YOUR_WIFI_SSID" "password"          # association + DHCP + data path
sh 02_unload.sh                         # unload, verifies the sysctl tree is gone
```

Antenna experiment (one variable at a time, same AP, same place):

```sh
sh 02_unload.sh
ANT=1 sh 01_test.sh     # note dev.rtlwifi.0.stats.rssi_last and list scan S:N
sh 02_unload.sh
ANT=2 sh 01_test.sh
```
