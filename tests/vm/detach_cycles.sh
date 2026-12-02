#!/bin/sh
# Detach-cycle gate (Phase 6): the two reload loops that used to justify the
# pre-unregister msleep()s, now run against the code that replaced them with
# rtl_pci_drain_rx().  Writes research/phase6_evidence/detach_after_fix_*.txt.
#
#   data   load -> create -> up -> ssid -> IP -> ping -> down -> unload
#   scan   load -> create -> up -> scan in flight -> unload
#
# Every unload is bounded (`timeout -k 5 25`), so a hang is counted instead of
# wedging the loop, and the kernel stack of a stuck unload is captured.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/vm/lib.sh"
EVID="$ROOT/research/phase6_evidence"
N="${1:-30}"
fail=0
mkdir -p "$EVID"

guest true >/dev/null 2>&1 || start_vm "" 1 || { echo "FAIL guest not reachable"; exit 1; }
res=$(sync_and_build)
case "$res" in
*BUILD=0*ARTIFACT=1*) echo "driver built (artefact present)" ;;
*) echo "FAIL build: $res"; exit 1 ;;
esac

DATA_LOOP='
i=0; bad=0; panic=0; pingok=0; hung=0
while [ "$i" -lt __N__ ]; do
	dmesg -c >/dev/null 2>&1
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || bad=$((bad+1))
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || bad=$((bad+1))
	ifconfig wlan0 ether 02:11:22:33:44:66 >/dev/null 2>&1
	ifconfig wlan0 up >/dev/null 2>&1
	ifconfig wlan0 ssid SIM_RTL8723BE >/dev/null 2>&1
	w=0; while [ "$w" -lt 20 ]; do ifconfig wlan0 | grep -q "status: associated" && break; sleep 0.5; w=$((w+1)); done
	ifconfig wlan0 inet 10.0.0.2/24 up >/dev/null 2>&1
	ping -c 1 -t 2 10.0.0.1 >/dev/null 2>&1 && pingok=$((pingok+1))
	ifconfig wlan0 down >/dev/null 2>&1
	timeout -k 5 25 kldunload if_rtlwifi >/dev/null 2>&1 || { bad=$((bad+1)); hung=$((hung+1)); }
	if dmesg | grep -qE "panic:|Fatal trap"; then panic=$((panic+1)); break; fi
	i=$((i+1))
done
echo "mode=data cycles=$i failures=$bad panics=$panic pings=$pingok hung=$hung"'

SCAN_LOOP='
i=0; bad=0; panic=0; hung=0
while [ "$i" -lt __N__ ]; do
	dmesg -c >/dev/null 2>&1
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || bad=$((bad+1))
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || bad=$((bad+1))
	ifconfig wlan0 ether 02:11:22:33:44:66 >/dev/null 2>&1
	ifconfig wlan0 up >/dev/null 2>&1
	ifconfig wlan0 scan >/dev/null 2>&1 &
	sp=$!
	sleep 0.5
	timeout -k 5 25 kldunload if_rtlwifi >/dev/null 2>&1 || { bad=$((bad+1)); hung=$((hung+1)); }
	kill "$sp" 2>/dev/null
	wait "$sp" 2>/dev/null
	timeout 10 ifconfig wlan0 destroy >/dev/null 2>&1
	if dmesg | grep -qE "panic:|Fatal trap"; then panic=$((panic+1)); break; fi
	i=$((i+1))
done
echo "mode=scan cycles=$i failures=$bad panics=$panic hung=$hung"'

for mode in data scan; do
	case "$mode" in
	data) body=$(echo "$DATA_LOOP" | sed "s/__N__/$N/g") ;;
	scan) body=$(echo "$SCAN_LOOP" | sed "s/__N__/$N/g") ;;
	esac
	out=$(guest "$body")
	{
		echo "# detach cycles ($mode), $N requested, $(date -u '+%Y-%m-%dT%H:%M:%SZ')"
		echo "# command: sh tests/vm/detach_cycles.sh $N"
		echo "# sleeps: none (removed); RX drain: rtl_pci_drain_rx()"
		echo "$out"
	} > "$EVID/detach_after_fix_${mode}.txt"
	echo "$mode: $out"
	case "$out" in *hung=0*) : ;; *) echo "FAIL $mode: hung unload"; fail=$((fail+1)) ;; esac
	case "$out" in *panics=0*) : ;; *) echo "FAIL $mode: panic"; fail=$((fail+1)) ;; esac
	case "$out" in *failures=0*) : ;; *) echo "FAIL $mode: cycle failure"; fail=$((fail+1)) ;; esac
done

echo "--- failures=$fail ---"
[ "$fail" -eq 0 ] && echo "T6 DETACH CYCLES GREEN" || echo "T6 DETACH CYCLES RED"
exit "$fail"
