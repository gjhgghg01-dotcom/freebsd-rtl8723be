# rtl8723be hardware notes (verified from linux @ b6a9fa3, 2026-11-23)

All paths relative to clones/linux/drivers/net/wireless/realtek/rtlwifi/.

## Firmware download protocol (simulator must implement)
- `REG_MCUFWDL = 0x0080` (rtl8723be/reg.h:55) — MCU fw download control reg.
- `FW_8192C_START_ADDRESS = 0x1000` (rtl8723be/fw.h:8) — fw image load address.
- Entry: `rtl8723_download_fw(hw, true, FW_8723B_POLLING_TIMEOUT_COUNT)`
  (rtl8723be/hw.c:1368); 8051 reset via `rtl8723be_firmware_selfreset(hw)`
  (hw.c:1166); reserved pages via `_rtl8723be_download_rsvd_page(hw)` (hw.c:343).
- System enable reg: `REG_SYS_FUNC_EN = 0x0002` (rtl8723be/reg.h:12).
- H2C command path follows fw download; failure path: "H2C cmd because of
  Fw download fail" (rtl8723be/fw.c:205).

## Descriptor format (simulator TX/RX rings)
- `TX_DESC_SIZE = 40` bytes (rtl8723be/trx.h:7).
- `RX_DESC_SIZE = 32` bytes (rtl8723be/trx.h:10).
- `clear_pci_tx_desc_content(pdesc, TX_DESC_SIZE)` used per descriptor
  (rtl8723be/trx.c:603).

## EFUSE
- `EFUSE_REAL_CONTENT_LEN = 256` (rtl8723be/reg.h) — 256-byte EFUSE map,
  exported via maps[EFUSE_REAL_CONTENT_SIZE] in sw.c:358.

## Firmware files (driver expects, MODULE_FIRMWARE)
- `rtlwifi/rtl8723befw.bin` (rtl8723be/sw.c:358)
- `rtlwifi/rtl8723befw_36.bin` (rtl8723be/sw.c:359)
- FreeBSD packaging idiom: wifi-firmware-*-kmod port + fwget(8) table
  (PCI_DEVICE(PCI_VENDOR_ID_REALTEK, <id>) -> addpkg), per
  sys/contrib/dev/rtw88/zzz_fw_ports_fwget.sh (releng/15.1).
