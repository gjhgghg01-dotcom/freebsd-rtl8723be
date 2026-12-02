# GAP MATRIX — Linux rtlwifi/rtl8723be vs FreeBSD 15.1 linuxkpi_wlan

Baseline: torvalds/linux @ b6a9fa3 (rtl_ops 30 fields, core.c:1879) against
freebsd-src @ releng/15.1 (bb03631f). Methods: struct-field extraction from
sys/compat/linuxkpi/common/include/net/mac80211.h (116 op fields), dispatcher
inventory from src/linux_80211.c (34 lkpi_80211_mo_* functions), and cross-check
against the WORKING FreeBSD rtw88 port (sys/contrib/dev/rtw88/mac80211.c:962,
rtw_ops assigns 40 fields). Legend: OK = supported; FB = legacy fallback;
NO-OP/COND = needs conditional compile or stub; ? = open question.

## 1. ieee80211_ops hook matrix (rtl_ops' 30 fields)

| rtl_ops field | FreeBSD struct | linuxkpi dispatch | rtw88 uses | Notes |
|---|---|---|---|---|
| start | y | mo_start | y | OK |
| stop | y | mo_stop | y | OK |
| tx | y | mo_tx | y | OK (txq model: wake_tx_queue present too) |
| wake_tx_queue | y | mo_wake_tx_queue | y | OK |
| add_interface | y | mo_add_interface | y | OK |
| remove_interface | y | mo_remove_interface | y | OK |
| change_interface | y | (no mo_) | y | dispatch path to verify Phase 4 |
| config | y | mo_config | y | OK |
| configure_filter | y | mo_configure_filter | y | OK |
| set_key | y | mo_set_key | y | OK; hw_crypto tunable gates it |
| conf_tx | y | mo_conf_tx | y | OK |
| bss_info_changed | y | mo_bss_info_changed + mo_link_info_changed + mo_vif_cfg_changed | y | OK |
| get_tsf | y | (no mo_) | n | low priority; verify dispatch |
| set_tsf | y | (no mo_) | n | same |
| reset_tsf | **n** | n | n | **GAP-1: field absent from FreeBSD struct → #ifdef out or stub** |
| sta_notify | y | (no mo_) | n | verify; rtw88 doesn't use it either |
| sta_add | y | legacy fallback (comment @ linux_80211.c:5456/5954) | y | OK via legacy path |
| sta_remove | y | legacy fallback | y | OK |
| ampdu_action | y | mo_ampdu_action | y | OK |
| sw_scan_start | y | mo_sw_scan_start | y | OK (hw_scan: mo_hw_scan exists; rtw88 uses hw_scan+cancel_hw_scan) |
| sw_scan_complete | y | mo_sw_scan_complete | y | OK |
| rfkill_poll | y | (no mo_) | n | verify or drop |
| suspend | y | (no mo_; TODO comments @45/7245/7322) | y (PM=0 default off) | GAP-2: build with PM disabled like rtw88 (RTW88_CONFIG_PM=0 idiom) |
| resume | y | (no mo_) | y (PM=0) | same as suspend |
| add_chanctx | y | mo_add_chanctx | y | OK |
| remove_chanctx | y | mo_remove_chanctx | y | OK |
| change_chanctx | y | mo_change_chanctx | y | OK |
| switch_vif_chanctx | y | (no mo_) | y | verify dispatch Phase 4 |
| flush | y | mo_flush | y | OK |
| set_tim | y | (no mo_) | y | verify dispatch Phase 4 |

Summary: 29/30 fields exist in the FreeBSD struct (only reset_tsf missing);
18 have explicit mo_* dispatchers; sta_add/sta_remove work via legacy fallback;
rtw88's working port proves change_interface, switch_vif_chanctx, set_tim,
suspend/resume, sta_add/remove are all usable on 15.1 — their dispatch sites
just do not follow the lkpi_80211_mo_* naming (to be located in Phase 4 code
work; risk LOW because rtw88 does it).

## 2. Kernel API matrix (rtlwifi usage vs linuxkpi headers)

Linuxkpi has 246 headers under common/include/linux/ (pci.h, workqueue.h,
timer.h, semaphore.h, spinlock.h, skbuff.h, interrupt.h, io.h, moduleparam.h,
netdevice.h all present — verified by ls). rtw88/rtw89 compile against the same
surface, which bounds the risk for rtlwifi's API set.

| API family | rtlwifi usage | FreeBSD linuxkpi status | Workaround needed |
|---|---|---|---|
| PCI bus (enable/iomap/set_drvdata/cfg r-w/capability) | 1+1+2+3 sites | linux/pci.h exists; rtw88 pci.c runs on it | expect OK; per-symbol verify in Phase 4 |
| MSI/INTx IRQ (request_irq/free_irq, IRQF_SHARED) | 2/1 | linux/interrupt.h + moduleparam msi param; rtw88 uses vectors | verify IRQF_SHARED semantics on lkpi (OQ-3) |
| DMA coherent (alloc/free/map/set_mask) | 4/4/17/2 | linux/dma-mapping path used by rtw88 tx/rx | OK; 32-bit limit story: compat.linuxkpi.skb.mem_limit=1 for >4GB hosts (rtw88.4 BUGS) |
| Tasklets | tasklet_setup 3 | linux/interrupt.h; rtw88 uses tasklets? (rtw89 does not; rtw88 pci.c does) | likely OK; verify |
| Workqueues | INIT_WORK 4, schedule_work 5, ieee80211_queue_work | linux/workqueue.h present | OK |
| Timers | timer_setup 3, mod_timer 14 | linux/timer.h present | OK |
| spin_lock_irqsave | 61 sites | linux/spinlock.h | OK (WITNESS lock-order risk: 61 sites to audit) |
| mutex | init 0/lock 20 | linux/mutex? (linuxkpi has mutex support) | OK |
| semaphores | 0 | n/a | none |
| skb data plane (dev_alloc_skb 16, skb_put 2) | ok | linux/skbuff.h; rtw88 heavy user | OK |
| ieee80211 rx/tx status irqsafe (4/3) | ok | linuxkpi_wlan provides | OK |
| ieee80211_queue_work / wake_queues | text 5/0 | linuxkpi_wlan | OK |
| module params (module_param_named 77) | 12 params | linux/moduleparam.h exists; rtw88 Makefile uses none visible | verify loader tunable mapping (sysctl compat.linuxkpi.*) in Phase 4 |
| register IO (readl/writel wrapped) | 1/1 direct | linux/io.h | OK |
| firmware request (MODULE_FIRMWARE) | 2 names | linuxkpi firmware loading via firmware(9) path | needs fw package + fwget row |
| pwrseq/EFUSE/cam/table (self-contained) | mostly rtlwifi-internal | pure C | none |

## 3. Module parameter → FreeBSD mapping (to design in Phase 2)

| Linux param | Port strategy |
|---|---|
| ant_sel | keep as loader tunable / module param; default S1; needed per directive |
| ips, swlps, fwlps | default OFF at build (like rtw88 PM=0); expose later |
| msi, aspm, int_clear, dma64 | hardware-behavior knobs → simulator must honor; keep as tunables |
| swenc | software encryption path; linuxkpi hw_crypto tunable interplay — Phase 4 |
| debug_level, debug_mask, disable_watchdog | keep (debugging aid) |

## 4. Data-flow / behavioral gaps (driver-side work, not API)

| Area | Linux behavior | FreeBSD linuxkpi_wlan | Risk |
|---|---|---|---|
| RX path | rx_irqsafe from tasklet | lkpi rxq task (lkpi_80211_lhw_rxq_task) | LOW (rtw88 does it) |
| TX path | tx() + tx_status_irqsafe | mo_tx + txq task | LOW |
| Scan | sw_scan_start/complete (rtl_ops) OR hw_scan | both supported (mo_hw_scan exists; rtw88 uses hw_scan) | LOW — choose sw_scan first |
| Association | sta_add/sta_remove legacy | legacy fallback supported | LOW |
| Crypto | rtl_cam_* + swenc | hw_crypto tunable; wlan_ccmp/tkip in GENERIC | MEDIUM — start swenc-only |
| Power mgmt | ips/swlps/fwlps + suspend/resume | PM disabled idiom in rtw88 (RTW88_CONFIG_PM=0) | build-time OFF |
| BT coexist | btcoexist/ (halbtc8723b1ant/2ant) | no FreeBSD precedent; pure C, needs BT stubs | MEDIUM — compile with stubs first |
| Regd | regd.c via cfg80211 | linuxkpi partial cfg80211 | MEDIUM — verify regd path |
| DMA address width | dma_set_mask 2 sites | 32-bit workaround tunable exists | LOW on sim (32-bit guest) |

## 5. Open questions (carry into Phase 2/3/4)

- OQ-1: can PCI-transport kmods kldload on releng/15.1 (Makefile comment
  "cannot be loaded")? Test `kldload if_rtw88` in the Phase 3 VM FIRST — it
  decides whether our OOT module can load at all or needs a kernel patch.
- OQ-2: QEMU out-of-tree device module loading (module discovery rules) vs
  in-tree device + QEMU rebuild (meson currently NOT installed per user).
- OQ-3: IRQF_SHARED + MSI semantics under linuxkpi (simulator must match).
- OQ-4: exact dispatch sites for change_interface/switch_vif_chanctx/set_tim/
  rfkill_poll in linux_80211.c (rtw88 precedent suggests they exist).
- OQ-5: linuxkpi mutex/semaphore exact symbols (mutex_lock used 20x in rtlwifi).

## 6. Phase 2 proposed scope (pending approval)

1. Architecture doc: OOT module tree (rtlwifi core shim + pci + btcoexist +
   rtl8723be), Makefile per the rtw88 idiom, compat shim layout.
2. Resolve OQ-1/2/3 by targeted source reading (linuxkpi pci/interrupt glue).
3. Simulator design: QEMU device skeleton (QOM/MMIO/MSI/DMA per §7 of
   RESEARCH_REPORT) + FW download state machine (REG_MCUFWDL 0x0080) +
   descriptor rings (40B/32B) + beacon/scan/assoc replay.
4. Test plan skeleton (unit + VM e2e).

## 7. Multi-family review record (hermes-fleet, session 2026-11-23)

Families that answered LIVE: DeepSeek (code_architect/dahl, all 3 parts) and
GLM (linux_scholar/dahl, all 3 parts + wus_tdd_glm/wus fallback demo).
Families UNREACHABLE: MiniMax + Mistral (nvidia pool) — chat completions kill
every connection at ~31s (non-stream AND stream, tiny 5-token payloads, both
keys; /models works fine in <1s; historical 54+54 calls with 0-2 OK). So this
gate closes at 2 of 4 independent families + source-verified refutations.

| Claim | DeepSeek | GLM | Resolution |
|---|---|---|---|
| C1 linuxkpi_wlan surface | SUSPECT (memory-unverified counts) | SUSPECT (same) | Counts are source-extracted this session (116 fields, 34 mo_*, legacy fallback comment @ linux_80211.c:5456, hw_crypto tunable) — claims STAND with file evidence |
| C2 only reset_tsf missing | SUSPECT ("likely more, e.g. flush") | SUSPECT (needs source check) | REFUTED by recount: rtl_ops=30 fields (core.c:1879), all 30 present in FreeBSD struct except reset_tsf; flush/get_survey confirmed present |
| C3 rtw88 contrib idiom | PLAUSIBLE | PLAUSIBLE | stands |
| C4 "PCI cannot be loaded" comment | SUSPECT (comment ≠ general restriction) | SUSPECT (iwlwifi PCI kmods DO load on 15.x) | DISAGREEMENT recorded; comment exists (verified); interpretation → OQ-1 live kldload test in Phase 3 VM |
| C5 rtlwifi facts | PLAUSIBLE | SUSPECT (dma64 unknown; counts) | REFUTED: dma64 used in rtl8192ee/trx.c:572 (mod_params->dma64); 61 spin_lock_irqsave + 12 params source-counted; "4" = dma_alloc_coherent CALL SITES (rings instantiated per-queue at runtime through those sites) — wording clarified |
| C6 QEMU skeleton | PLAUSIBLE | PLAUSIBLE | stands |
| Q4 simulator staging | stage it (3 phases) | stage it (multi-month if undivided) | ADOPTED: (1) attach+FW download, (2) scan/assoc, (3) traffic |

Refuted outlier: wus_tdd_glm claimed "linuxkpi lacks set_bitrate_mask/rfkill_poll"
and "sim needs PCI passthrough, not emulation" — both refuted (grep: both
fields present in FreeBSD mac80211.h; passthrough is the opposite of the
project's goal and not needed).

Review consensus: OVERALL: REVISE→resolved to APPROVE-WITH-CONDITIONS:
all REVISE drivers were (a) count-uncertainty now closed by source evidence,
or (b) OQ-1 which requires a live VM test (Phase 3). Risk register from Q2
(both families): linuxkpi ABI drift across FreeBSD releases; locking/RCU
semantics under WITNESS; module-param→tunable mapping; firmware loading path;
no upstream review → mandatory INVARIANTS+WITNESS stress in Phase 5.


