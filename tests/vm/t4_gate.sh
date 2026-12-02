#!/bin/sh
# T4 gate -- lifecycle stress on the simulator, run on either the stock
# GENERIC kernel or the INVARIANTS+WITNESS `RTLDEBUG` kernel (tests/kern/).
#
# What it does, all inside the guest, all evidence written to
# research/phase5_evidence/:
#   1. N reload cycles with a live data path (up -> scan -> assoc -> ping ->
#      unload), asserting rc=0, no panic, no leaked module and no WITNESS/LOR
#      report in dmesg;
#   2. M unload-during-scan cycles (tests/vm/t4_scan_unload.sh);
#   3. error injection: boot with the simulator persona ",late-irq=on" (an
#      interrupt posted after the driver masked everything) and
#      ",ring-overflow=on" (RX descriptor-unavailable/overflow), then repeat a
#      short cycle and require a clean recovery.
#
# Usage: sh tests/vm/t4_gate.sh [generic|rtldebug] [cycles] [scan-cycles]
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/vm/lib.sh"

KERNEL="${1:-generic}"
CYCLES="${2:-100}"
SCANCYCLES="${3:-10}"
EVID="$ROOT/research/phase5_evidence"
TAG="t4_${KERNEL}"
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }

set_kernel() {	# $1 = generic|rtldebug
	case "$1" in
	rtldebug)
		# loader(8) selects the kernel with the `kernel` variable, and
		# its value is a DIRECTORY under /boot (it looks for
		# <kernel>/kernel).  kern.bootfile is informational only; a
		# path like "kernel.debug/kernel" does not work.
		guest "sed -i '' '/^kernel=/d' /boot/loader.conf; \
		    echo 'kernel="kernel.debug"' >> /boot/loader.conf"
		;;
	*)
		guest "sed -i '' '/^kernel=/d' /boot/loader.conf"
		;;
	esac
}

guest true >/dev/null 2>&1 || start_vm "" 1 || { echo "FAIL guest not reachable"; exit 1; }

# --- make sure the requested kernel is what is running --------------------
want="$KERNEL"
if [ "$KERNEL" = "rtldebug" ]; then
	running=$(guest 'sysctl -n kern.ident 2>/dev/null' 2>/dev/null | tr -d '\r')
	case "$running" in
	*RTLDEBUG*) : ;;
	*)
		# install the kernel built from tests/kern/RTLDEBUG (if the build
		# tree has it) and point the loader at it, then reboot
		if guest 'test -f /usr/obj/usr/src/amd64.amd64/sys/RTLDEBUG/kernel'; then
			guest 'cd /usr/src && make installkernel KERNCONF=RTLDEBUG \
			    INSTKERNNAME=kernel.debug MODULES_OVERRIDE= \
			    MK_DEBUG_FILES=no' >/tmp/installk.log 2>&1
			if ! guest 'test -f /boot/kernel.debug/kernel'; then
				bad "installkernel kernel.debug failed (see /tmp/installk.log)"
			else
				ok "RTLDEBUG kernel installed as /boot/kernel.debug"
			fi
		else
			bad "no RTLDEBUG kernel built (run make buildkernel first)"
		fi
		set_kernel rtldebug
		stop_vm
		start_vm "" 1 || { echo "FAIL boot"; exit 1; }
		;;
	esac
	if ! guest 'sysctl -n kern.ident 2>/dev/null' | grep -q RTLDEBUG; then
		bad "not running the RTLDEBUG kernel"
	else
		ok "running RTLDEBUG kernel ($(guest 'uname -v' | cut -c1-60))"
	fi
else
	set_kernel generic >/dev/null 2>&1
	ok "running $(guest 'uname -v' | cut -c1-60)"
fi

# --- modules present? (a reverted snapshot has no /root) ------------------
# Always rebuild: a gate that only builds when the artefact is missing cannot
# prove anything about a fresh snapshot, and a stale .ko built with a test knob
# silently weakens every check that follows.
res=$(sync_and_build)
case "$res" in *BUILD=0*ARTIFACT=1*) ok "driver rebuilt from src/" ;; *) bad "driver build: $res" ;; esac
case "$res" in *FWBUILD=0*) ok "firmware provider rebuilt" ;; *) bad "firmware provider build" ;; esac

# --- 1. reload cycles with a live data path -------------------------------
echo "== reload cycles ($CYCLES) =="
res=$(guest "i=0; bad=0; panic=0; witness=0; pingok=0
while [ \$i -lt $CYCLES ]; do
	dmesg -c >/dev/null 2>&1
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || bad=\$((bad+1))
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || bad=\$((bad+1))
	ifconfig wlan0 ether 02:11:22:33:44:66 >/dev/null 2>&1
	ifconfig wlan0 up >/dev/null 2>&1 || bad=\$((bad+1))
	ifconfig wlan0 ssid SIM_RTL8723BE >/dev/null 2>&1
	for w in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
		ifconfig wlan0 | grep -q 'status: associated' && break
		sleep 0.5
	done
	ifconfig wlan0 inet 10.0.0.2/24 up >/dev/null 2>&1
	if ping -c 1 -t 2 10.0.0.1 >/dev/null 2>&1; then pingok=\$((pingok+1)); fi
	ifconfig wlan0 down >/dev/null 2>&1
	kldunload if_rtlwifi >/dev/null 2>&1 || bad=\$((bad+1))
	if dmesg | grep -qE 'panic:|Fatal trap'; then panic=\$((panic+1)); break; fi
	if dmesg | grep -qiE 'WITNESS|lock order reversal|LOR'; then witness=\$((witness+1)); fi
	i=\$((i+1))
done
echo \"cycles=\$i load_failures=\$bad panics=\$panic witness_reports=\$witness pings=\$pingok\"")
{
	echo "== reload cycles on $KERNEL ($(date -u '+%Y-%m-%dT%H:%M:%SZ')) =="
	echo "$res"
} > "$EVID/${TAG}_reload.txt"
echo "$res"
cycles=$(echo "$res" | sed -n 's/.*cycles=\([0-9]*\).*/\1/p')
[ "${cycles:-0}" -ge "$CYCLES" ] && ok "$CYCLES reload cycles completed" \
    || bad "only ${cycles:-0}/$CYCLES reload cycles"
case "$res" in *panics=0*) ok "no panic across reload cycles" ;; *) bad "panic" ;; esac
case "$res" in *witness_reports=0*) ok "no WITNESS/lock-order report" ;; *) bad "WITNESS report" ;; esac
case "$res" in *load_failures=0*) ok "every load/unload returned success" ;; *) bad "load/unload failure" ;; esac
case "$res" in *"pings=$CYCLES"*) ok "data path alive in every cycle" ;; *) bad "ping failed in some cycles" ;; esac

# --- 2. unload during an active scan --------------------------------------
echo "== unload during scan ($SCANCYCLES) =="
res=$(SH_SKIP=1 sh "$ROOT/tests/vm/t4_scan_unload.sh" "$SCANCYCLES" 2>&1)
{
	echo "== unload during scan on $KERNEL =="
	echo "$res"
} > "$EVID/${TAG}_scan_unload.txt"
echo "$res" | tail -3
case "$res" in *panics=0*) ok "no panic unloading during a scan" ;; *) bad "scan/unload panic" ;; esac
case "$res" in *failures=0*) ok "every scan/unload cycle returned success" ;; *) bad "scan/unload failure" ;; esac

# --- 3. error injection (needs a reboot with the persona) -----------------
for persona in "late-irq" "ring-overflow"; do
	echo "== persona $persona =="
	stop_vm
	TRACE_FILTER="rtl8723be_sim_*" start_vm ",$persona=on" 1 || { bad "boot $persona"; continue; }
	res=$(guest "bad=0; panic=0
for i in 1 2 3; do
	dmesg -c >/dev/null 2>&1
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || bad=\$((bad+1))
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || bad=\$((bad+1))
	ifconfig wlan0 ether 02:11:22:33:44:66 >/dev/null 2>&1
	ifconfig wlan0 up >/dev/null 2>&1
	ifconfig wlan0 ssid SIM_RTL8723BE >/dev/null 2>&1
	for w in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
		ifconfig wlan0 | grep -q 'status: associated' && break
		sleep 0.5
	done
	ifconfig wlan0 inet 10.0.0.2/24 up >/dev/null 2>&1
	ping -c 1 -t 2 10.0.0.1 >/dev/null 2>&1
	ifconfig wlan0 down >/dev/null 2>&1
	kldunload if_rtlwifi >/dev/null 2>&1 || bad=\$((bad+1))
	if dmesg | grep -qE 'panic:|Fatal trap'; then panic=\$((panic+1)); break; fi
done
echo \"persona=$persona cycles=3 failures=\$bad panics=\$panic\"
dmesg | grep -icE 'panic:|Fatal trap'")
	{
		echo "== persona $persona on $KERNEL =="
		echo "$res"
	} > "$EVID/${TAG}_${persona}.txt"
	echo "$res" | head -1
	case "$res" in *panics=0*) ok "$persona: no panic" ;; *) bad "$persona: panic" ;; esac
	case "$res" in *failures=0*) ok "$persona: clean cycles" ;; *) bad "$persona: cycle failure" ;; esac
done

# back to the default device for the next gate
stop_vm
TRACE_FILTER="rtl8723be_sim_*" start_vm "" 1 >/dev/null 2>&1

echo "--- failures=$fail ---"
[ "$fail" -eq 0 ] && echo "T4 GREEN ($KERNEL)" || echo "T4 RED ($KERNEL)"
exit "$fail"
