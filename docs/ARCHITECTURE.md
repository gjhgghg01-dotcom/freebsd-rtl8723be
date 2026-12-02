# Architecture — OOT FreeBSD 15.1 rtlwifi/rtl8723be kmod + QEMU RTL8723BE simulator

Status: DRAFT for 2-family review (code_architect + wus_fast_mimo) + user judge.
Sources: clones/freebsd-src @ releng/15.1 (bb03631f), clones/linux @ b6a9fa3.
All file:line references verified this session.

## 1. Design goals

1. Out-of-tree kmod set loadable on stock FreeBSD 15.1 (no kernel rebuild):
   `kldload linuxkpi linuxkpi_wlan if_rtlwifi` -> probe PCI 10ec:b723.
2. Linux rtlwifi sources imported with MINIMAL `#if defined(__FreeBSD__)` glue,
   exactly the sys/contrib/dev/rtw88 idiom (29 files carry it there;
   rtw88 mac80211.c:962 proves the ops surface works).
3. No suspend/resume/PM in bring-up (PM=0 idiom: sys/modules/rtw88/Makefile
   RTW88_CONFIG_PM=0, iwlwifi same IWLWIFI_CONFIG_PM=0).
4. Simulator = separate QEMU device built from a shallow qemu clone in-tree
   (OQ-2 closed below) exposing a register-faithful RTL8723BE.

## 2. OOT module tree (src/)

```
src/
  compat/                      # our glue layer (only place with FreeBSD-isms)
    rtlwifi_compat.h           # maps linuxkpi names, stubs (thermal/led/mac80211 bits)
    rtlwifi_compat.c           # bus glue: pci_driver table, module_event
  rtlwifi/                     # copied Linux core (minimal edits, like rtw88)
    base.c core.c cam.c debug.c efuse.c ps.c regd.c rc.c stats.c
    pci.c                      # PCI transport (Linux verbatim + glue ifdefs)
    wifi.h base.h core.h pci.h ... (headers verbatim)
  rtl8723com/                  # shared 8723-family helpers (REQUIRED dep)
    fw_common.c                # rtl8723_download_fw (fw_common.c:165, EXPORT_
                               # SYMBOL_GPL) — called from rtl8723be/hw.c:1368
    dm_common.c phy_common.c + headers (rtl8723com/*.h)
  rtl8723be/                   # chip module (verbatim + glue)
    sw.c hw.c fw.c phy.c dm.c trx.c table.c rf.c led.c pwrseq.c + reg.h ...
  btcoexist/                   # verbatim; BT stubs via compat when BT absent
  Makefile.rtlwifi             # bsd.kmod.mk module build (see §3)
  Makefile.inc1                # shared CFLAGS/includes
```

Single kmod `if_rtlwifi` (core+pci+btcoexist+rtl8723be in one .ko) — mirrors
releng/15.1 rtw88 layout (KMOD=if_rtw88, sys/modules/rtw88/Makefile) rather
than main's later core/pci split (0f7b9777f8f3). One .ko keeps Phase 4 simple;
split can come later if OQ-1-style issues appear.

## 3. Build system (bsd.kmod.mk, verified idiom)

- `.include <kmod.opts.mk>`; `KMOD=if_rtlwifi`;
  `.PATH: ${SRCTOP}/sys/contrib/dev/rtlwifi ${.CURDIR}/rtlwifi ...` — for OOT
  use OUR tree paths (no SRCTOP requirement; we keep local copies).
- SRCS = core files + rtl8723com/* (fw_common.c dm_common.c phy_common.c —
  rtl8723_download_fw dependency) + rtl8723be/* + btcoexist/* + compat +
  opt files: `opt_wlan.h opt_inet.h opt_inet6.h ${LINUXKPI_GENSRCS}` (rtw88
  Makefile idiom, sys/modules/rtw88/Makefile).
- CFLAGS: `-I${LINUXKPI_INCLUDES} -I src/compat -DKBUILD_MODNAME='"rtlwifi"'
  -DLINUXKPI_VERSION=70000 -DCONFIG_RTLWIFI_DEBUG` (version pin proven by
  rtw88.4: "based on Linux version 7.0").
- Build needs /usr/src kernel modules tree (buildworld-free: `make kernel-tools`
  or simply build against installed /usr/src/sys via SYSDIR) — Phase 3 decides
  the exact OOT invocation (`make -DNO_MODULES_* SYSDIR=/usr/src/sys ...`).
- bmake 20200710 verified on host for Makefile syntax checks (Phase 2 start).

## 4. Open-question closures (source-verified, Phase 2)

### OQ-1: can PCI-transport wifi kmods kldload on releng/15.1? — CLOSED: YES
- The rtw88/rtw89 Makefile comment "PCI needs to be compiled into the kernel
  and cannot be loaded" (sys/modules/rtw88/Makefile, rtw89 same) is STALE.
- Proof: sys/modules/iwlwifi/Makefile builds `KMOD=if_iwlwifi` WITH the whole
  PCI transport in the loadable module (`SRCS+= pcie/ctxt-info-v2.c
  pcie/ctxt-info.c pcie/drv.c pcie/utils.c pcie/gen1_2/*.c ...`) — iwlwifi is
  the reference linuxkpi PCI WLAN driver and loads as a kmod on 14/15.
- The `${KERN_OPTS:MDEV_PCI}` guard just requires a kernel with PCI support
  (every real kernel; DEV_PCI comes from `device pci` in the kernel config).
- Consequence: our OOT if_rtlwifi.ko with pci.c inside is feasible; bring-up
  order in Phase 3 VM: `kldload linuxkpi linuxkpi_wlan if_rtlwifi`.
- Residual risk (kept): rtw88 on 15.1 may still have a transient reason for
  that comment — Phase 3 first live test is `kldload if_rtw88` itself as a
  control experiment before our module.

### OQ-2: QEMU out-of-tree device module loading? — CLOSED: NOT SUPPORTED
- Debian QEMU 11.1.2 is modular (audio-*.so, block-*.so, accel-qtest.so in
  /usr/lib/x86_64-linux-gnu/qemu/) but all 485 hw devices are built-in
  (`qemu-system-x86_64 -device help`); rtl8139 exists as built-in reference.
- deepwiki qemu/qemu (session answer): modules exist ONLY for sourcesets
  declared in QEMU's own meson tree (block/meson.build, audio/meson.build);
  loader searches QEMU_MODULE_DIR / CONFIG_QEMU_MODDIR / /var/run/qemu but
  there is NO stable external ABI for device modules built outside the tree.
- DECISION: Phase 5 = shallow sparse qemu clone + our device added in-tree
  (hw/net/rtl8723be_sim.c + meson.build edit) + minimal build
  (`--target-list=x86_64-softmmu`, disable tools/docs) of qemu-system-x86_64.
  meson must be installed at Phase 3 (user approval then; ninja already present).

### OQ-3: IRQF_SHARED + MSI semantics under linuxkpi — CLOSED
- `request_irq` maps to lkpi_request_irq (sys/compat/linuxkpi/common/src/
  linux_interrupt.c:113): IRQF_SHARED -> RF_SHAREABLE on
  bus_alloc_resource_any(...SYS_RES_IRQ...) (lines 131-133); the Linux handler
  is bridged via bus_setup_intr(dev, res, INTR_TYPE_NET | INTR_MPSAFE, NULL,
  lkpi_irq_handler, irqe, &tag) (lines 148-149).
- rtlwifi requests its IRQ twice (pci.c:2025 MSI variant / 2046 INTx+SHARED):
  simulator must (a) deliver MSI via msi_notify, (b) keep INTx shared-capable
  (RF_SHAREABLE harmless if device is alone), (c) IRQ resource rid mapping via
  lkpi_irq_rid (linux_interrupt.c:129).
- Driver-side impact: none — semantic bridge is linuxkpi's job; WITNESS sees
  INTR_MPSAFE handler: our spin_lock_irqsave discipline (61 sites) must be
  sleep-free in handler context (same rule as Linux).

### OQ-4: dispatch of change_interface / switch_vif_chanctx / set_tim /
rfkill_poll / get_tsf / set_tsf / sta_notify / suspend / resume — CLOSED
- NO dispatch sites exist in linux_80211.c for these (grep verified; only
  ieee80211_emulate_switch_vif_chanctx helper @ line 9510 and TODO comments
  @ 45/7245/7322 around suspend/resume key ordering).
- They are compile-safe (fields exist in the 116-field struct) but
  runtime-unexercised on linuxkpi_wlan 15.1 — same situation rtw88 lives with
  (rtw_ops assigns them; they are simply not called).
- Consequence: keep the assignments (#ifdef only reset_tsf, GAP-1); do NOT
  expect them to run; behavioral tests must not depend on them.

### OQ-5: mutex symbols in linuxkpi — CLOSED
- include/linux/mutex.h exists: struct mutex { struct sx sx; } (line 43-45);
  mutex_lock -> sx_xlock macro (lines 57-61); mutex_lock_interruptible ->
  linux_mutex_lock_interruptible (SX with signal support, lines 66-79).
- rtlwifi's 20 mutex_lock sites become sx_xlock — WITNESS-visible as sx locks;
  lock-order audit in Phase 5 must treat mutex==sx.

## 5. Module parameter mapping (10 params — CORRECTED in Phase 4 from source)

Phase 2 assumed 12 params and a compat-owned SYSCTL layer. Both were wrong, and
Phase 4 replaced the design with what the sources actually do:

- `rtl8723be/sw.c:361-371` declares exactly **10** `module_param_named()`s:
  `swenc debug_level debug_mask ips swlps fwlps msi aspm disable_watchdog ant_sel`.
  (`int_clear`, `dma64` from the Phase-2 table belong to other chips —
  rtl8192ee/8821ae — and are NOT part of the 8723be module.)
- `sys/compat/linuxkpi/common/include/linux/moduleparam.h:124` is
  `module_param_named(name, var, type, mode) -> LINUXKPI_PARAM_##type(name, var, mode)`,
  and every `LINUXKPI_PARAM_<type>` is a `SYSCTL_*` under `compat.linuxkpi`
  bound to `&(var)`. So **no compat sysctl layer is needed at all**: each
  parameter points straight at its live `rtl8723be_mod_params` field, and
  `MODULE_PARM_DESC()` supplies the sysctl description.
- `LINUXKPI_PARAM_PERM(perm)` maps `perm & 0222 ? RWTUN : RDTUN`; the driver
  uses `0444` for the behaviour knobs (boot-time tunable, read-only after
  load) and `0644` for `debug_level`/`debug_mask` (writable live).
- The one gap: linuxkpi has no `LINUXKPI_PARAM_ullong`, which `debug_mask`
  needs (`u64`). `compat/rtlwifi_compat.h` defines it on `SYSCTL_U64`.

| sysctl (all under `compat.linuxkpi.`) | default in sw.c:236 | after loader tunable |
|---|---|---|
| ant_sel | 0 | **2** (proved live, see research/phase4_evidence/) |
| msi | 0 | **1** (same run) |
| swenc | 0 | 0 |
| ips / swlps / fwlps | 1 / 0 / 1 | unchanged |
| aspm | 1 | unchanged |
| debug_level / debug_mask | 0 / 0 | unchanged |
| disable_watchdog | 0 | unchanged |

Note the Phase-2 doc's "ant_sel default 1" was wrong: `sw.c:236-250` defaults
`ant_sel = 0` and `MODULE_PARM_DESC` says "default 0".

## 6. QEMU RTL8723BE simulator design (sim/, staged per review consensus)

Device: `hw/net/rtl8723be_sim.c` in a shallow qemu clone (10ec:b723,
class_id 0x028000 = NETWORK_OTHER; e1000e-style QOM per RESEARCH_REPORT §7).

### Stage 1 — attach + firmware download (the riskiest, best-documented path)
- BAR0 MMIO 32KB @ MemoryRegionOps (impl.min_access_size=1,
  impl.max_access_size=4; valid 1..4): MAC registers, REG_MCUFWDL=0x0080
  state machine: write MCUFWDL_EN(0x01) -> accept firmware chunks written via
  REG_FW starts, ROM_PGP style commit -> FW_RDY bit -> driver continues init
  WITH fw; timeout path -> init WITHOUT fw (hw.c:1371 behavior, testable both).
- EFUSE emulation: 256B map (EFUSE_REAL_CONTENT_LEN, rtl8723be/reg.h) holding
  a plausible board (MAC addr, ANTSEL pin, 8723B chip id); driver reads it
  during probe; rw through the EFUSE window register protocol.
- MSI/INTx: msi capability + msi_notify for the MSI request_irq variant;
  legacy INTx via pci_set_irq for the IRQF_SHARED path (linux_interrupt.c
  semantics); msi tunable on driver side switches which is exercised.
- Exit criteria: FreeBSD VM kldloads module, PCI probe matches 10ec:b723,
  EFUSE read OK, firmware download completes (and the no-fw timeout path).

### Stage 2 — descriptor rings + scan/assoc
- TX ring: 40B descriptors (TX_DESC_SIZE, rtl8723be/trx.h:7); RX ring: 32B
  (RX_DESC_SIZE, trx.h:10); pci_dma_read/pci_dma_write guest DMA (e1000e
  idiom); ring doorbell registers; own-address/multi-address filter regs.
- Fake RF: beacon/probe-resp/assoc-resp frames injected into RX ring driven by
  an internal timer (mod_timer cadence), 2.4GHz ch6, WPA2-open at first.
- Exit criteria: wlan0 appears, scan lists the sim's SSID, association
  completes through linuxkpi_wlan mo_* path (sw_scan_start/complete + sta_add).

### Stage 3 — traffic + stress
- Data path: driver TX -> sim parses 802.11 data frame, replies (loopback-ish
  echo or ping responder in device) -> RX ring -> tx_status_irqsafe.
- Injectors for INVARIANTS/WITNESS: late-interrupt, ring-overflow,
  descriptor-timeout personas; kldload/kldunload stress loop; INVARIANTS +
  WITNESS + DIAGNOSTICS kernel (Phase 3 image choice).
- Exit criteria: ping over wlan0 both directions, 1000-cycle attach/detach
  clean, no WITNESS warnings, no leaks (vmstat/malloc counters diff).

## 7. Known risks (from review + source reading)

| Risk | Mitigation |
|---|---|
| linuxkpi ABI drift across FreeBSD releases | LINUXKPI_VERSION=70000 pin + build against /usr/src of the SAME 15.1 release in CI/tests |
| WITNESS lock-order violations (61 spin_lock_irqsave + 20 mutex sites) | Phase 5 stress with INVARIANTS+WITNESS; disable_watchdog tunable to isolate |
| tasklet/context assumptions differ (lkpi bridging) | Stage-1 exit test before Stage 2 work starts |
| fw download handshake details (8723b) differ from our register model | model built FROM rtl8723com/fw_common.c + rtl8723be/fw.c source reading; unit tests replay register traces |
| btcoexist needs BT interfaces absent on FreeBSD | stub BT via compat (no-op), compile verbatim; revisit later |
| 32-bit DMA (>4GB hosts) | sim advertises 32-bit mask; real-host note: compat.linuxkpi.skb.mem_limit=1 (rtw88.4) |

## 8. Decisions summary

1. ONE kmod (if_rtlwifi) — core+pci+btcoexist+rtl8723be (rtw88 15.1 layout).
2. PM/suspend/resume: build-time OFF (rtw88/iwlwifi idiom).
3. Sim: in-tree QEMU device, 3 stages, built from shallow sparse qemu clone.
4. Params: compat-owned sysctl/tunables, macro-no-op module_param_named.
5. Review gate: 2 families + user as third judge (ROSTER.md).

## 9. Phase 2 review record (hermes-fleet, 2026-11-23/24)

| Item | DeepSeek (code_architect) | GLM (wus_fast_mimo) | Resolution |
|---|---|---|---|
| A1 rtw88 comment stale (iwlwifi proof) | PLAUSIBLE (risk: rtw88-specific glue may differ) | PLAUSIBLE (same risk) | stands; BOTH flagged residual risk -> Phase 3 gate keeps live `kldload if_rtw88` control test |
| A2 QEMU in-tree device only | PLAUSIBLE | PLAUSIBLE | stands |
| A3 OOT build vs /usr/src/sys | PLAUSIBLE | PLAUSIBLE | stands |
| B1 hooks compile-safe, never dispatched | PLAUSIBLE | PLAUSIBLE (list "not exhaustively verified") | stands (grep evidence in §4) |
| B2 mutex==sx under WITNESS | PLAUSIBLE | PLAUSIBLE | stands |
| B3 sim specifics (0x0080, 40B/32B, staging) | PLAUSIBLE | SUSPECT (unverifiable from memory) | REFUTED by source: REG_MCUFWDL=0x0080 (rtl8723be/reg.h), TX_DESC_SIZE=40 (trx.h:7), RX_DESC_SIZE=32 (trx.h:10) — research/data/rtl8723be_hw_facts.md |
| B4 tunables + no-op macro idiom | PLAUSIBLE | PLAUSIBLE | stands |

Verdict: APPROVE by both families; risks carried: (1) sim fidelity may mask
real-hardware quirks (DeepSeek) -> T5 golden traces + Phase 6 optional
real-hardware calibration on a physical RTL8723BE; (2) rtw88 PCI-glue
residual (both) -> Phase 3 control test. User = third judge (gate pending).

## 10. Phase 4 implementation record (2026-11-25)

### 10.1 Tree

`src/` mirrors the Linux layout so every `#include "../x.h"` stays verbatim:

```
src/Makefile
src/compat/{rtlwifi_compat.h, rtlwifi_bsd_values.h, rtlwifi_compat.c}
src/rtlwifi/{base,core,cam,debug,efuse,pci,ps,regd,stats}.c + headers
src/rtlwifi/rtl8723com/{dm_common,fw_common,phy_common}.c + headers
src/rtlwifi/rtl8723be/{dm,fw,hw,led,phy,pwrseq,rf,sw,table,trx}.c + headers
src/rtlwifi/btcoexist/{rtl_btc,halbtcoutsrc,halbtc8723b1ant,halbtc8723b2ant,
                        halbtc8192e2ant,halbtc8821a1ant,halbtc8821a2ant,
                        halbtc8822bwifionly}.c + headers
src/rtl8723ae/{dm.h,reg.h}       # headers only, pulled by rtl8723com
```

67 files copied from `clones/linux` @ b6a9fa3; **60 are byte-identical**, 7
carry edits (base.c +94 −2, core.c +4, pci.c +5, ps.c +16, debug.c +18,
pci.h +11 −3, halbtc8822bwifionly.c +5). 18 `__FreeBSD__` fences in total.

### 10.2 Deliberately excluded

- `rc.c` — FreeBSD net80211 owns rate control; linuxkpi_wlan exports no
  rate-control API. `compat/rtlwifi_compat.c` stubs
  `rtl_rate_control_register()`/`_unregister()` (return 0 = "use default RC",
  the same outcome as Linux's own failure path at base.c:2716-2717).
- `usb.c` and the 8192/8188/8821 chip dirs — not this chip.
- debugfs half of `debug.c` — the 15.1 GENERIC kernel contains **zero**
  `debugfs_*` symbols (`nm /boot/kernel/kernel | grep -c debugfs` → 0); kldload
  failed with `symbol debugfs_create_dir undefined` until this was fenced.
  `_rtl_dbg_print*` and `rtl_dbg()` are kept.

### 10.3 FreeBSD fences, one line each

| Site | Why |
|---|---|
| base.c ×10 | action-frame union nesting (`u.action.u.<body>`), `alloc_workqueue` arg count, missing `IEEE80211_HW_PS_NULLFUNC_STACK`, `iphdr.ihl` → `ip_hl`, legacy `ieee80211_get_tx_rate()` replacement |
| ps.c ×2 | `hw->conf.ps_dtim_period` absent (compat global fed from the beacon TIM) |
| pci.c ×1 | SMPS action-code read at the nested offset |
| core.c ×1 | GAP-1: `reset_tsf` not in the 116-field `ieee80211_ops` |
| debug.c ×1 | no debugfs in the kernel |
| compat ×2 | the whole glue layer is FreeBSD-only |

### 10.4 Build result

`make -j2` inside the VM: 0 errors, 13 warnings, `if_rtlwifi.ko` linked from 32
objects (31 of ours + `lkpi_iic_if.o` which `bsd.kmod.mk` adds). All 13 warnings
are `-Wcast-qual` (7), `-Wformat` (1), `-Wgnu-pointer-arith` (2),
`-Wunused-variable/function` (2) — every one in upstream rtlwifi code, none in
`compat/`; `WERROR=` is therefore empty for the bring-up and the list is pinned
in LEDGER §Phase 4.


## 11. Simulator as built (Phase 5, supersedes the Stage 1-3 sketch in §6)

The model is one file, `sim/qemu/rtl8723be_sim.c`, plus two headers it shares
with the host tests: `rtl8723be_efuse_image.h` (the EFUSE image and the format
rules) and `rtl8723be_frames.h` (802.11 frame construction).  It is compiled
into a QEMU build through `sim/qemu/install_into_qemu.sh`, which also rewrites
the `rtl8723be_sim*` trace-event block so the declared events always match the
model.

### 11.1 Register file and non-DMA contracts

| Contract | Register(s) | Source |
|---|---|---|
| EFUSE read window | 0x0030 CTRL+1/+2 = address, CTRL+3 bit7 = done | efuse.c:160-200 |
| Power handshake | APS_FSMCO 0x0004, "power ready" = byte 0x06 BIT(1), HWPDN = byte 0x05 BIT(7) | pwrseq.h:65-67, 256-257 |
| LLT table | 0x01E0, op in 31:30, addr 15:8, data 7:0, self-clearing | hw.c:711-735 |
| Firmware download | MCUFWDL 0x0080: EN/RDY/CHKSUM_RPT/WINTINI_RDY, page = +2[2:0], payload at 0x1000 | efuse.c START_ADDRESS |
| Interrupt mask/status | HIMR 0x00B0 / HISR 0x00B4 (write-1-to-clear), HIMRE/HISRE | reg.h:59-62, 543-575 |

The interrupt line is gated by HIMR exactly like silicon: a masked condition
sets HISR but does not assert the line.  This is not cosmetic — asserting
regardless produced an INTx storm that made `kldunload` take minutes inside
`if_detach() -> epoch_wait_preempt()` once the driver had masked interrupts.

### 11.2 DMA rings

TX: seven usable queues indexed exactly like `pci.h` (BK=0, BE=1, VI=2, VO=3,
BEACON=4, MGNT=6, HIGH=7; 8723be has no TXCMD ring).  The DESA register and the
DMA-OK interrupt bit for each index come from `reg.h:141-150` and
`reg.h:543-575`; a kick (`REG_PCIE_CTRL_REG` bit N, trx.c:734-743) makes the
model walk the ring from its read pointer, read the buffer address from dword
10 (trx.h:207), hand the frame to the AP, clear OWN and raise that queue's bit.
Ring depths are the driver's own: 128, 256 for BE, 2 for the beacon queue.

RX: 512 descriptors of 32 bytes (`RTL_PCI_MAX_RX_COUNT`), buffer address in
dword 6 (trx.h:332).  The model searches from its write pointer for a
descriptor with OWN=1 (the driver's "device may fill this" state,
pci.c:1661), writes `[32-byte PHY report][frame][CRC32 FCS]` at that buffer and
sets `pkt_len` to the frame+FCS only, `drvinfo_size = 4` (32 bytes),
`phystatus = 1`, then clears OWN and raises IMR_ROK.  That is the real 8723BE
layout: the laptop reported `pkt_len=30` together with `drv_info_size=32`,
which is only possible if PKT_LEN excludes the driver-info header, and Linux's
rtl8192cu `_rtl_rx_process()` asserts the same relation
(`skb_len >= pkt_len + RX_DESC_SIZE + drvinfo_len`).  RX injection is also
gated on the channel the driver programmed into RF_CHNLBW (decoded from
writes to 0x840), so a scan only finds the AP if it really leaves channel 1;
every unicast frame sent to the AP is acknowledged with a 10-byte ACK, which
exercises the short-control-frame path.  Three details are load-bearing:

- rtlwifi reports `RX_INCLUDES_FCS` (base.c:375), so linuxkpi strips the last
  four bytes of every frame (`ieee80211_hw_check` in
  linuxkpi_ieee80211_rx); without a real FCS the tail of the frame is eaten.
- without the PHY report the driver's `recvsignalpower` stays 0, net80211's
  scan cache records an unusable RSSI and `match_bss()` refuses the candidate
  (`MATCH_RSSI`, scan_sta.c:1156) — the association never starts.

### 11.3 The synthetic AP

Single BSS: SSID `SIM_RTL8723BE`, BSSID 02:11:22:33:44:55, channel 6,
100 TU, ESS|ShortPreamble|ShortSlotTime, b/g rates.  Beacons and probe
responses carry a live timestamp, the DS parameter (net80211 discards a frame
whose DS channel differs from the channel it arrived on,
ieee80211_input.c:699) and a TIM.  On the TX side the model decodes the 802.11
header, answers probe request / authentication / association request from the
MGNT queue, and replies to ARP and ICMP echo requests found behind LLC/SNAP
with a properly checksummed frame from the AP.

### 11.4 Personas and tracing

`fw-broken` (never acknowledge the firmware checksum), `no-efuse` (force the
Autoload-ERR path), `efuse-blank` (blank PG map), `late-irq` (post an interrupt
after the driver masked everything), `ring-overflow` (report descriptor
unavailability).  Trace events cover firmware, EFUSE reads, ring bases, TX
frames, RX descriptor fills, AP responses, HIMR/HISR traffic and — behind the
separate `rtl8723be_simreg_*` prefix — every register write, which is what the
T5 golden-trace replay diffs.
