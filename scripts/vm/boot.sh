#!/bin/sh
# Boot the FreeBSD 15.1 VM with the RTL8723BE simulator device (later) or
# without it. Serial console (-nographic), KVM, e1000 mgmt NIC with SSH
# hostfwd. RAM auto-sized from free -m (host must keep Camoufox server alive).
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
DL="$ROOT/vm/downloads"
# Phase 8 runs on an isolated copy: the base image is a read-only backing file
# and every write lands in the copy's own qcow2 overlay.  DISK=... overrides.
DISK="${DISK:-}"
if [ -z "$DISK" ]; then
	if [ -f "$ROOT/vm/freebsd-phase8.qcow2" ]; then
		DISK="$ROOT/vm/freebsd-phase8.qcow2"
	else
		DISK="$ROOT/vm/freebsd.qcow2"
	fi
fi
IMG="$DL/FreeBSD-15.1-RELEASE-amd64-ufs.qcow2"
LOG="$ROOT/vm/run/console.log"

AVAIL_MB=$(free -m | awk '/^Mem:/{print $7}')
if [ "$AVAIL_MB" -ge 1400 ]; then GUEST_MB=1024; else GUEST_MB=768; fi
SMP="${SMP:-2}"	# SMP=1 boots a uniprocessor guest (Phase-6.1 sched_ule test)
echo "host available=${AVAIL_MB}MB -> guest RAM=${GUEST_MB}MB smp=${SMP}"

# Binary and optional simulator device (Phase 5).  QEMU_BIN lets us boot with
# the locally built QEMU that carries hw/net/rtl8723be_sim.c; SIM_DEV=1 adds the
# device.  SIM_PERSONA passes extra -device options, e.g. ",fw-broken=on".
QEMU_BIN="${QEMU_BIN:-qemu-system-x86_64}"
SIM_ARGS=""
if [ "${SIM_DEV:-0}" = "1" ]; then
  SIM_ARGS="-device rtl8723be-sim${SIM_PERSONA:-}"
fi
# TRACE=1 records the simulator's own trace events (firmware download, EFUSE
# reads) to vm/run/trace.log -- host-side evidence that does not depend on the
# guest's (broken) %pV log formatting.
TRACE_ARGS=""
if [ "${TRACE:-0}" = "1" ]; then
  rm -f "$ROOT/vm/run/trace.log"
  TRACE_ARGS="-trace enable=${TRACE_FILTER:-rtl8723be_sim_*} -D $ROOT/vm/run/trace.log"
fi
echo "qemu=${QEMU_BIN} sim='${SIM_ARGS}' trace='${TRACE_ARGS}'"

mkdir -p "$ROOT/vm/run"
[ -f "$DISK" ] || {
  echo "creating 10G qcow2 from base image"
  unxz -kc "$IMG.xz" > "$ROOT/vm/run/base.img"
  qemu-img convert -O qcow2 "$ROOT/vm/run/base.img" "$DISK"
  qemu-img resize -f qcow2 "$DISK" 10G   # growfs expands on first boot
  rm -f "$ROOT/vm/run/base.img"
}

if [ "${HEADLESS:-0}" = "1" ]; then
  # graphics=off enables SeaBIOS sercon -> loader output lands on the serial
  # file log too (plain -display none does NOT; verified empirically).
  # -display none keeps the desktop windowless.
  exec "$QEMU_BIN" \
    -enable-kvm -cpu host -smp "$SMP" -m "$GUEST_MB" \
    -machine graphics=off \
    -display none \
    -drive file="$DISK",if=virtio,format=qcow2 \
    -device e1000,netdev=n0 -netdev user,id=n0,hostfwd=tcp:127.0.0.1:2222-:22 \
    $SIM_ARGS $TRACE_ARGS \
    -serial file:"$LOG" \
    -monitor unix:"$ROOT/vm/run/monitor.sock",server=on,wait=off
fi

exec "$QEMU_BIN" \
  -enable-kvm -cpu host -smp "$SMP" -m "$GUEST_MB" \
  -drive file="$DISK",if=virtio,format=qcow2 \
  -device e1000,netdev=n0 -netdev user,id=n0,hostfwd=tcp:127.0.0.1:2222-:22 \
  $SIM_ARGS $TRACE_ARGS \
  -nographic 2>&1 | tee "$LOG"
# -nographic: guest serial (comconsole) multiplexed on stdio; monitor = ctrl-a c
