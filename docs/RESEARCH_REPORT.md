# Phase 1 Research Report — Linux rtlwifi/rtl8723be → FreeBSD 15.1 (OOT linuxkpi_wlan)

Status: DRAFT for 3-family review. Every claim cites a verified source from this
session (file:line in the session clones, commit hashes, or recorded tool output).
Clones (gitignored, under clones/): freebsd-src @ releng/15.1 (bb03631f,
"Add UPDATING entries and bump version"), torvalds/linux @ b6a9fa3 (7.4-rc4).

## 1. Verified sources

| Artifact | Verification |
|---|---|
| FreeBSD releng/15.1 exists | GitHub API refs/heads/releng/15.1 → SHA bb03631f (matches clone HEAD) |
| Linux rtlwifi activity | GitHub API commits?path=.../rtlwifi → 2025-2026 commits are cosmetic (typos, dead-code, min/max, constify). rtl8723be: last substantive 2026-06-09 (irq save/restore cleanup) |
| linuxkpi_wlan(4) | gsp.com man mirror, footer "FreeBSD 15.1-RELEASE-p7"; local clone share/man/man4/linuxkpi_wlan.4 |
| linuxkpi(4) | local clone share/man/man4/linuxkpi.4 (dated 2025-06-13) |
| rtw88(4) / rtw89(4) | local clone share/man/man4/rtw88.4 |
| Fleet | hermes-fleet v5.0 --check-models → 8/8 roles OK, 4 families (docs/ROSTER.md) |
| QEMU device model | deepwiki qemu/qemu (session transcript) |

## 2. FreeBSD 15.1 reality check

- Target branch: releng/15.1 (release branch, verified above). GENERIC
  (sys/amd64/conf/GENERIC) has `options COMPAT_LINUXKPI` + wlan devices;
  rtw88/rtw89 are NOT compiled in — they are loadable modules (sys/modules/).
- linuxkpi_wlan(4): 802.11 compat layer translating Linux mac80211 drivers to
  native net80211; first appeared 13.1; HT (11n) + VHT (11ac) support since 14.3;
  supported drivers listed: iwlwifi, rtw88, rtw89. HW crypto is behind tunable
  `compat.linuxkpi.80211.hw_crypto`. Parts of cfg80211 exist but net80211 does
  not drive them.
- linuxkpi(4): limited KPI to compile Linux drivers on FreeBSD "with little or
  no modification" (modest but the official wording).
- linuxkpi header surface: sys/compat/linuxkpi/common/include/linux/ has 246
  headers incl. pci.h, workqueue.h, timer.h, semaphore.h, spinlock.h, skbuff.h,
  interrupt.h, io.h, moduleparam.h, netdevice.h.

## 3. Reference port idiom (rtw88/rtw89 on 15.1)

- FreeBSD imports the Linux driver source nearly verbatim under
  sys/contrib/dev/rtw88 (84+ files: main.c, pci.c, mac80211.c, coex.c,
  rtw8723x.c, rtw8723de.c ...) and adds `#if defined(__FreeBSD__)` glue blocks
  (29 files carry them; pci.c has 14+ sites). No copy under sys/dev/.
- sys/modules/rtw88/Makefile: `.include <kmod.opts.mk>`, KMOD=if_rtw88, SRCS
  taken via `.PATH: ${SRCTOP}/sys/contrib/dev/rtw88`, plus
  `opt_wlan.h opt_inet6.h opt_inet.h ${LINUXKPI_GENSRCS}`; CFLAGS add
  `-I${DEVRTW88DIR} ${LINUXKPI_INCLUDES} -DCONFIG_RTW88_DEBUG
  -DKBUILD_MODNAME='"rtw88"' -DLINUXKPI_VERSION=70000`.
- Baseline: rtw88(4) says "derived from ... based on Linux version 7.0" and the
  Makefile pins LINUXKPI_VERSION=70000 → linuxkpi_wlan targets Linux ~7.0; our
  7.4-rc4 rtlwifi baseline is compatible (rtlwifi changes are cosmetic, see §1).
- OPEN QUESTION OQ-1: both rtw88/rtw89 Makefiles carry the comment
  "PCI parts; PCI needs to be compiled into the kernel and cannot be loaded."
  (gated on ${KERN_OPTS:MDEV_PCI}). Needs a Phase 3/4 live test: does
  `kldload if_rtw88` work on 15.1, or is the PCI transport kernel-only?
  A similar commit on main ("0f7b9777f8f3 rtw88: split driver up into a core
  and pci part", module if_rtw88_pci.ko) suggests main FIXED module-loading;
  releng/15.1 may still be restricted.

## 4. Linux rtlwifi audit (symbol inventory, ast-grep + text-grep)

Method: ast-grep 0.51.3 pattern battery (research/inventory_rtlwifi.sh) over
clones/linux/.../rtlwifi; raw JSON per pattern in research/data/rtl_*.json;
aggregate in research/data/rtlwifi_symbols.md; hardware constants in
research/data/rtl8723be_hw_facts.md.
Parser caveat (verified this session): in C, `fn($$$)` and 1-arg `fn($A)`
patterns parse as macro_type_specifier at file scope → those counted by
word-boundary text-grep instead (labeled "text-grep" in the symbols table).

Key counts (ast-grep unless noted):
- module_param_named: 77 sites, 12 unique params: ant_sel, aspm, debug_level,
  debug_mask, disable_watchdog, dma64, fwlps, int_clear, ips, msi, swenc, swlps
- ieee80211_ops: exactly 1 struct (rtl_ops, core.c:1879), 30 fields
- IRQ: request_irq 2 (IRQF_SHARED, handler _rtl_pci_interrupt), free_irq 1
- tasklets: tasklet_setup 3; work: INIT_WORK 4, schedule_work 5 (text)
- timers: timer_setup 3, mod_timer 14
- locking: spin_lock_irqsave 61, mutex_lock 20 (text), sema_init 0
- DMA: dma_alloc_coherent 4 / dma_free_coherent 4 / dma_map_single 17 /
  dma_set_mask 2 / dma_sync_* 0
- data plane: tx_status_irqsafe 4, rx_irqsafe 3, dev_alloc_skb 16 (text),
  skb_put 2, wake/stop_queues 0 (text)
- PCI: pci_iomap 1, pci_set_drvdata 2, pci_enable_device 1 (text),
  pcie_capability_read_word 3, pci_register_driver 1 (text), readl/writel 1+1
  (IO wrapped in rtl_read/write accessors, pci.h)

## 5. RTL8723BE hardware facts (for the simulator)

- PCI 10ec:b723; REG_MCUFWDL=0x0080 (fw download control); EFUSE content 256B;
  TX_DESC_SIZE=40B, RX_DESC_SIZE=32B.
- Firmware files rtlwifi/rtl8723befw.bin + rtl8723befw_36.bin; download entry
  rtl8723_download_fw (rtl8723com/fw_common.c:165, called from rtl8723be/hw.c:1368
  with FW_8723B_POLLING_TIMEOUT_COUNT polling); on failure init continues
  WITHOUT fw (hw.c:1371) — the simulator can exercise both paths.
- IRQ: IRQF_SHARED + MSI variants; simulator must emulate MSI delivery +
  legacy INTx (both request_irq variants exist in pci.c:2025/2046).

## 6. Firmware packaging (fwget idiom)

- sys/contrib/dev/rtw88/zzz_fw_ports_fwget.sh (BSD-2-Clause, Bjoern Zeeb 2024)
  generates (a) a wifi-firmware-<drv>-kmod ports template from
  MODULE_FIRMWARE("...") lines in the driver sources against a linux-firmware
  checkout, and (b) the fwget(8) case table mapping PCI device IDs to
  `wifi-firmware-<drv>-kmod-<chip>` packages (from
  PCI_DEVICE(PCI_VENDOR_ID_REALTEK,...) lines).
- fwget(8) exists since FreeBSD 14 (Phoronix coverage + Bugzilla 289862 shows
  its limits for Realtek Ethernet — WiFi Realtek packages exist:
  wifi-firmware-rtw8[89]-kmod on freshports).
- Port plan for us: a wifi-firmware-rtlwifi-kmod(-rtl8723be) package carrying
  rtl8723befw.bin(_36) + a fwget table row for 10ec:b723.

## 7. QEMU simulator research (Phase 1 scope: no clone, deepwiki/hound only)

deepwiki on qemu/qemu confirmed the e1000e-style device skeleton:
- QOM: OBJECT_DECLARE_SIMPLE_TYPE(DevState, TYPE_...); TypeInfo with
  .parent = TYPE_PCI_DEVICE (+ INTERFACE_PCIE_DEVICE), .class_init →
  PCIDeviceClass fields realize/exit/vendor_id/device_id/class_id.
- MMIO: memory_region_init_io + pci_register_bar with MemoryRegionOps
  (valid/impl min/max access sizes; pcnet-pci.c shows explicit 1-4 byte sizing).
- IRQs: msi_notify / msix_notify / pci_set_irq (declarations in
  include/hw/pci/msi.h, msix.h).
- DMA: pci_dma_read/pci_dma_write per-device AddressSpace; dma_memory_read/
  write with DMA barrier.
- NOT covered: out-of-tree device module loading rules (QEMU -device module
  discovery) → carried as OQ-2 for Phase 2 (may require in-tree device file +
  QEMU rebuild, or a module build of QEMU itself).

## 8. Prior FreeBSD rtl8723be/rtlwifi efforts

hound searches ("FreeBSD rtl8723be Bugzilla linuxkpi", "linuxkpi_wlan mac80211
porting guide") found NO existing rtlwifi/rtl8723be FreeBSD port — only
LinuxKPI wiki (via Wayback snapshot 2026-08-05: linuxkpi targets no specific
kernel version; man pages are the development reference due to GPLv2),
linuxkpi_wlan(4), and the rtw88/rtw89 ports. The field is open.

## 9. References for Phase 2

- docs/GAP_MATRIX.md (this repo) — hook/API-by-API gap table
- research/data/rtlwifi_symbols.md, rtl8723be_hw_facts.md, rtl_*.json
- clones: freebsd-src@bb03631f (releng/15.1), linux@b6a9fa3
- Wayback LinuxKPI wiki snapshot 2026-08-05 (cited as archived; not live)
- QEMU deepwiki session answer (QOM/MMIO/IRQ/DMA skeleton)

