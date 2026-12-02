#!/bin/sh
# T7 - one-vCPU scan-end / delayed-work gate (Phase 6.2).
#
# Root cause this gate pins down: WORK_CPU_UNBOUND is MAXCPU.  An OOT module
# compiled without the kernel's option headers sees the !SMP default MAXCPU=1,
# while a GENERIC amd64 kernel has MAXCPU=1024.  queue_delayed_work() then
# passes cpu=1 to linuxkpi's linux_queue_delayed_work_on(); that is not the
# kernel's WORK_CPU_UNBOUND, so callout_reset_sbt_on() migrates the callout to
# CPU 1.  On a 1-vCPU guest CPU 1 does not exist: dpcpu_off[1] == 0, CC_CPU(1)
# is the zeroed DPCPU linker-set entry, cc_callwheel == NULL, and
# callout_cc_add() faults at cc_callwheel[bucket] (fault address == bucket*8).
#
# The gate checks two independent things:
#   1. mechanically, that the built module passes the same CPU sentinel the
#      running kernel uses (objdump immediate == sysctl kern.smp.maxcpus);
#   2. dynamically, that N load -> create -> up -> scan-end -> down -> unload
#      cycles on a 1-vCPU guest produce no panic and no hung unload.
#
# Usage: sh tests/vm/t7_smp1_cycles.sh [cycles]        (default 60)
# RED:   RTL_NO_OPT_FIRST=1 sh tests/vm/t7_smp1_cycles.sh 5
#        (rebuilds with the pre-fix include order; expect the callout panic)
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/vm/lib.sh"
N="${1:-60}"
EVID="$ROOT/research/phase6_evidence"
KNOB=""
TAG="green"
if [ "${RTL_NO_OPT_FIRST:-0}" = "1" ]; then
	KNOB="RTL_NO_OPT_FIRST=1"
	TAG="red"
fi
OUT="$EVID/t7_smp1_cycles_$TAG.txt"
mkdir -p "$EVID"
fail=0

guest true >/dev/null 2>&1 || { echo "FAIL guest not reachable (boot it first)"; exit 1; }
ncpu=$(guest 'sysctl -n hw.ncpu' 2>/dev/null | tr -d '\r')
[ "$ncpu" = "1" ] || { echo "FAIL this gate needs a 1-vCPU guest (hw.ncpu=$ncpu); boot with SMP=1"; exit 1; }

# --- build (always clean: bmake does not track CFLAGS or knobs) -------------
python3 "$ROOT/tests/vm/gen_fw_module.py" >/dev/null || { echo "FAIL generator"; exit 1; }
tar -C "$ROOT" -cf - src | guest "mkdir -p /root/rtlwifi-oot && tar -C /root/rtlwifi-oot -xf -" || exit 1
tar -C "$ROOT/vm/run" -cf - rtlwifi_fwtest | guest "mkdir -p /root/fwtest && tar -C /root/fwtest -xf -" || exit 1
build=$(guest "cd /root/rtlwifi-oot/src && make clean >/dev/null 2>&1 && make -j2 $KNOB >/tmp/t7_build.log 2>&1; echo BUILD=\$?; test -s if_rtlwifi.ko && echo ARTIFACT=1 || echo ARTIFACT=0; cd /root/fwtest/rtlwifi_fwtest && make -j2 >/tmp/t7_fwbuild.log 2>&1; echo FWBUILD=\$?; test -s rtlwifi_fwtest.ko && echo FWARTIFACT=1 || echo FWARTIFACT=0" | tr '\n' ' ')
case "$build" in
*BUILD=0*ARTIFACT=1*FWBUILD=0*FWARTIFACT=1*) : ;;
*) echo "FAIL build: $build"; exit 1 ;;
esac

# --- 1. mechanical: module sentinel == kernel MAXCPU -----------------------
kmax=$(guest 'sysctl -n kern.smp.maxcpus' 2>/dev/null | tr -d '\r')
maddr=$(guest 'nm /root/rtlwifi-oot/src/if_rtlwifi.ko | awk "/ rtl_ips_nic_off\$/{print \$1}"' 2>/dev/null | tr -d '\r')
mstop=$(printf '0x%x' $((0x${maddr:-0} + 0x80)))
msent=$(guest "objdump -d --start-address=0x$maddr --stop-address=$mstop /root/rtlwifi-oot/src/if_rtlwifi.ko" 2>/dev/null |
	tr -d '\r' | sed -n 's/.*movl[[:space:]]*\$0x\([0-9a-f][0-9a-f]*\),[[:space:]]*%edi.*/\1/p' | tail -1)
modcpu=$((0x${msent:-0}))
sent_ok=0
[ "$kmax" = "$modcpu" ] && sent_ok=1

# --- 2. dynamic: N reload/scan cycles --------------------------------------
panics_before=$(grep -c 'panic:' "$CONSOLE" 2>/dev/null || true)
LOOP='
i=0; bad=0; pings=0; hung=0; panics=0; msi=none
# Legacy INTx is shared with em0 on IRQ 11 in this QEMU machine; the sim is a
# level-triggered source and a 1-vCPU guest can wedge in the shared interrupt
# path if the line is left asserted.  MSI is edge-triggered and is also the
# configuration the original 1-vCPU repro used.
kenv compat.linuxkpi.msi=1
while [ "$i" -lt __N__ ]; do
	dmesg -c >/dev/null 2>&1
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || bad=$((bad+1))
	if [ "$i" -eq 0 ]; then msi=$(sysctl -n compat.linuxkpi.msi 2>/dev/null); fi
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || bad=$((bad+1))
	ifconfig wlan0 ether 02:11:22:33:44:66 >/dev/null 2>&1
	ifconfig wlan0 up >/dev/null 2>&1
	ifconfig wlan0 ssid SIM_RTL8723BE >/dev/null 2>&1
	# the association scan ends here -> lkpi_ic_scan_end ->
	# lkpi_hw_conf_idle -> ->config(CHANGE_IDLE) -> rtl_ips_nic_off
	w=0; while [ "$w" -lt 20 ]; do
		ifconfig wlan0 2>/dev/null | grep -q "status: associated" && break
		sleep 0.5; w=$((w+1))
	done
	ifconfig wlan0 inet 10.0.0.2/24 up >/dev/null 2>&1
	ping -c 1 -t 2 10.0.0.1 >/dev/null 2>&1 && pings=$((pings+1))
	ifconfig wlan0 down >/dev/null 2>&1
	timeout -k 5 25 kldunload if_rtlwifi >/dev/null 2>&1 || { bad=$((bad+1)); hung=$((hung+1)); }
	if dmesg 2>/dev/null | grep -qE "panic:|Fatal trap"; then panics=$((panics+1)); break; fi
	i=$((i+1))
done
echo "RESULT cycles=$i failures=$bad hung=$hung panics=$panics pings=$pings msi=$msi"'
loop=$(echo "$LOOP" | sed "s/__N__/$N/g")
dyn=$(printf '%s\n' "$loop" | timeout $((N * 40 + 180)) \
	ssh -p 2222 -i "$ROOT/vm/ssh_key" -o IdentitiesOnly=yes \
	    -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
	    -o ConnectTimeout=8 root@127.0.0.1 'sh -s' 2>/dev/null | tr -d '\r' | tail -3)
panics_after=$(grep -c 'panic:' "$CONSOLE" 2>/dev/null || true)
new_panics=$((panics_after - panics_before))

{
	echo "# T7 one-vCPU scan-end gate ($TAG run), $(date -u '+%Y-%m-%dT%H:%M:%SZ')"
	echo "# command: ${RTL_NO_OPT_FIRST:+RTL_NO_OPT_FIRST=1 }sh tests/vm/t7_smp1_cycles.sh $N"
	echo "# build: $build"
	echo "# kernel MAXCPU (kern.smp.maxcpus): $kmax"
	echo "# module WORK_CPU_UNBOUND (objdump rtl_ips_nic_off): $modcpu"
	echo "# sentinel_match: $sent_ok"
	echo "# $dyn"
	echo "# console panics during run: $new_panics"
} > "$OUT"

[ "$sent_ok" = "1" ] || fail=$((fail+1))
case "$dyn" in *RESULT*) : ;; *) fail=$((fail+1)) ;; esac
case "$dyn" in *"panics=0"*) : ;; *) fail=$((fail+1)) ;; esac
case "$dyn" in *"msi=1"*) : ;; *) fail=$((fail+1)) ;; esac
[ "$new_panics" -eq 0 ] || fail=$((fail+1))
case "$dyn" in *"hung=0"*) : ;; *) fail=$((fail+1)) ;; esac

echo "sentinel: kernel=$kmax module=$modcpu match=$sent_ok"
echo "$dyn"
if [ "$fail" -eq 0 ]; then
	echo "T7 SMP1 GATE GREEN ($N cycles)"
else
	echo "T7 SMP1 GATE RED (failures=$fail) -- see $OUT"
	[ "$new_panics" -gt 0 ] && grep -A6 'Fatal trap' "$CONSOLE" | tail -20
fi
exit "$fail"
