# RTL8723BE hardware facts (from Linux rtl8723be sources, linux @ b6a9fa3)

All values verified directly against the clone this session (no guessing).

## Device identity
- PCI ID: 10ec:b723 (Realtek RTL8723BE, PCIe WLAN+BT combo)
- Driver entry: `rtl8723be/sw.c` (`rtl8723be_init_sw_vars` / pci driver glue)

## Register / memory facts
- `REG_MCUFWDL = 0x0080` (8051 MCU firmware download control reg, rtl8723be/reg.h)
- EFUSE: `EFUSE_REAL_CONTENT_LEN = 256` (rtl8723be/reg.h)
- TX descriptor: `TX_DESC_SIZE = 40` bytes (rtl8723be/trx.h:7)
- RX descriptor: `RX_DESC_SIZE = 32` bytes (rtl8723be/trx.h:10)

## Firmware
- Files: `rtlwifi/rtl8723befw.bin`, `rtlwifi/rtl8723befw_36.bin`
  (MODULE_FIRMWARE, rtl8723be/sw.c:358-359)
- Download entry point: `rtl8723_download_fw(hw, true, FW_8723B_POLLING_TIMEOUT_COUNT)`
  called from rtl8723be/hw.c:1368; HW selfreset via `rtl8723be_firmware_selfreset`
  (rtl8723be/hw.c:1166); H2C cmd path reports "Fw download fail" via fw.c:205.
- On failure the driver continues init WITHOUT firmware (hw.c:1371 message).

## Interrupt / DMA model (pci.c, rtlwifi core)
- 2 `request_irq` sites, IRQF_SHARED, handler `_rtl_pci_interrupt`
  (pci.c:2025/2046, both are the MSI/INTx variants)
- 4 `dma_alloc_coherent` sites (TX ring desc + buffer desc, RX ring desc +
  buffer desc; pci.c:1170/1188/1232/1255)
- 17 `dma_map_single` sites (per-TX-packet mapping), 61 `spin_lock_irqsave`
  (irqsave discipline around ring/queue state), 14 `mod_timer` (watchdog,
  ps, rfkill, stats)
- skb data plane: `ieee80211_tx_status_irqsafe` (4), `ieee80211_rx_irqsafe` (3),
  `dev_alloc_skb` (16), `skb_put` (2)

## ieee80211_ops (rtl_ops, rtlwifi core.c:1879)
30 fields assigned; full list in research/data/rtlwifi_symbols.md
(includes chanctx ops, sw_scan_start/complete, ampdu_action, set_key,
bss_info_changed, suspend/resume, sta_add/remove, set_tim).

## Module params (12 unique, 77 module_param_named sites)
ant_sel, aspm, debug_level, debug_mask, disable_watchdog, dma64, fwlps,
int_clear, ips, msi, swenc, swlps
- ant_sel: antenna selection (S1/S2) — required deliverable per directive
- msi, aspm, dma64, int_clear: PCIe/IRQ config knobs (simulator must honor)
- ips/swlps/fwlps: power-save modes (disabled-by-default candidates for the port)
