#!/bin/sh
# Install sim/qemu/rtl8723be_sim.c into a QEMU source tree.
#   sh sim/qemu/install_into_qemu.sh <path-to-qemu-clone>
# Idempotent: safe to re-run after editing the model.
set -eu
QEMU="${1:?usage: install_into_qemu.sh <qemu-src>}"
HERE="$(cd "$(dirname "$0")" && pwd)"

[ -f "$QEMU/hw/net/meson.build" ] || { echo "not a qemu tree: $QEMU" >&2; exit 1; }

cp "$HERE/rtl8723be_sim.c" "$QEMU/hw/net/rtl8723be_sim.c"
cp "$HERE/rtl8723be_efuse_image.h" "$QEMU/hw/net/rtl8723be_efuse_image.h"
cp "$HERE/rtl8723be_frames.h" "$QEMU/hw/net/rtl8723be_frames.h"
echo "copied rtl8723be_sim.c + efuse/frames headers -> hw/net/"

if ! grep -q "rtl8723be_sim.c" "$QEMU/hw/net/meson.build"; then
	cat >> "$QEMU/hw/net/meson.build" <<'EOF'

# RTL8723BE register-level simulator (project: freebsd-rtl8723be-oot)
system_ss.add(files('rtl8723be_sim.c'))
EOF
	echo "registered in hw/net/meson.build"
else
	echo "hw/net/meson.build already lists the device"
fi

# Rewrite the project's trace-event block from scratch so the list always
# matches the model (an event that is traced but not declared fails the build,
# a stale declared event just bloats the log).
sed -i '/^# rtl8723be_sim.c (project: freebsd-rtl8723be-oot)$/,$d' \
    "$QEMU/hw/net/trace-events"
cat >> "$QEMU/hw/net/trace-events" <<'EOF'
# rtl8723be_sim.c (project: freebsd-rtl8723be-oot)
rtl8723be_sim_fw_page(uint32_t page, uint32_t total) "fw page %" PRIu32 " written, %" PRIu32 " bytes total"
rtl8723be_sim_fw_done(uint32_t total, uint32_t chksum) "fw download finished: %" PRIu32 " bytes, checksum_acked=%" PRIu32
rtl8723be_sim_efuse_read(uint32_t addr, uint32_t val) "efuse[0x%" PRIx32 "] -> 0x%" PRIx32
rtl8723be_sim_ring(const char *kind, uint32_t addr) "%s ring base 0x%" PRIx32
rtl8723be_sim_tx_desc(uint32_t q, uint32_t len, uint32_t addr) "tx desc q=%" PRIu32 " len=%" PRIu32 " buf=0x%" PRIx32
rtl8723be_sim_tx_frame(uint32_t q, uint32_t fc, uint32_t len) "tx frame q=%" PRIu32 " fc=0x%" PRIx32 " len=%" PRIu32
rtl8723be_sim_rf_chnl(uint32_t ch, uint32_t val) "RF_CHNLBW -> channel %" PRIu32 " (0x%" PRIx32 ")"
rtl8723be_sim_rx_desc(uint32_t idx, uint32_t d0, uint32_t addr, uint32_t len) "rx desc[%" PRIu32 "] d0=0x%" PRIx32 " buf=0x%" PRIx32 " len=%" PRIu32
rtl8723be_sim_rx_beacon(uint32_t len) "injected %" PRIu32 "-byte beacon into the RX ring"
rtl8723be_sim_rx_burst(uint32_t n) "rx-burst filled %" PRIu32 " descriptors until none was free"
rtl8723be_sim_late_frame(uint32_t ok) "late-frame injected after HIMR=0, delivered=%" PRIu32
rtl8723be_sim_ap_tx(uint32_t ethertype, uint32_t len) "AP data response ethertype=0x%" PRIx32 " len=%" PRIu32
rtl8723be_sim_ap_mgmt(uint32_t subtype, uint32_t len) "AP mgmt response subtype=0x%" PRIx32 " len=%" PRIu32
rtl8723be_sim_arp(uint32_t target) "AP ARP reply for 0x%" PRIx32
rtl8723be_sim_icmp(uint32_t len) "AP ICMP echo reply, %" PRIu32 " bytes"
rtl8723be_sim_himr(uint32_t mask) "driver enabled HIMR=0x%" PRIx32
rtl8723be_sim_hisr_read(uint32_t val, uint32_t mask) "ISR read HISR=0x%" PRIx32 " (HIMR=0x%" PRIx32 ")"
rtl8723be_sim_hisr_ack(uint32_t val, uint32_t before) "driver acked HISR bits=0x%" PRIx32 " (was 0x%" PRIx32 ")"
rtl8723be_simreg_write(uint32_t addr, uint32_t val, uint32_t size) "reg write 0x%" PRIx32 " = 0x%" PRIx32 " (size %" PRIu32 ")"
EOF
echo "trace-events rewritten"
