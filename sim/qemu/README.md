# QEMU RTL8723BE device model (stage 1)

`rtl8723be_sim.c` is the register-level simulator the Phase-5 tests run against.
It is a QEMU device (vendor `10ec`, device `b723`, class `028000`) that models
only what the FreeBSD rtlwifi port touches during probe and `ifconfig up`:

- 32 KiB register file on **BAR 2** (the driver's `bar_id` is 2, see
  `rtl8723be_hal_cfg`), 256-byte I/O BAR 0 that absorbs writes, one MSI vector;
- EFUSE window (`REG_EFUSE_CTRL` 0x0030: address in CTRL+1/CTRL+2, start-read
  by clearing CTRL+3 bit 7, data in CTRL) backed by 256 bytes, blank (0xFF) by
  default;
- power-on handshake for `APS_FSMCO` (0x0004): `0x04[17]` "power ready"
  asserted from reset, self-clearing request bits 0/1 in byte 0x05, HWPDN drops
  the ready bit;
- LLT table window (`REG_LLT_INIT` 0x01E0), op field cleared immediately so the
  driver's poll succeeds;
- 8051 firmware download: `REG_MCUFWDL` 0x0080 (bit0 enable, bit1 RDY,
  bit2 checksum report, bit6 WINTINI_RDY), pages selected by MCUFWDL+2[2:0],
  payload written byte-wise to `START_ADDRESS` 0x1000..; on the enable→disable
  edge the model reports `FWDL_CHKSUM_RPT` and then `WINTINI_RDY`.

Personas (properties): `fw-broken=on` withholds the checksum (driver must log
"Firmware is not ready" and keep going), `no-efuse=on` clears the 9346CR
autoload bit.

## Installing it into a QEMU tree

QEMU has no stable out-of-tree device ABI (Phase 2, OQ-2), so the file is copied
into a shallow qemu clone; `install_into_qemu.sh` does that plus the two small
build-list edits:

```
sh sim/qemu/install_into_qemu.sh clones/qemu
cd clones/qemu/build && ninja -j2
```

`install_into_qemu.sh` is idempotent: it copies the source, appends
`system_ss.add(files('rtl8723be_sim.c'))` to `hw/net/meson.build` and the three
`rtl8723be_sim_*` trace events to `hw/net/trace-events` if they are missing.

## What it does not model yet (stage 2/3 work)

Descriptor rings (TX 40 B / RX 32 B), DMA, beacon/probe/assoc injection and the
data path. Until those exist `wlan0` attaches and comes up, but scan finds no
SSID -- that is the T3 gate, still open.
