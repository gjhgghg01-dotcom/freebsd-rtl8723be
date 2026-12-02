#!/bin/sh
# T4 helper: run N reload cycles in the guest and print one summary line.
#
#   sh tests/vm/t4_cycles.sh <count> scan|data
#
# scan: load -> wlan0 create -> up -> scan (in flight) -> unload.  This is the
#       "active reload" case and the harder one: the driver is torn down while
#       net80211's scan callout is armed.  Every blocking step is bounded, so a
#       hung cycle is *counted* instead of wedging the loop.
# data: load -> create -> up -> scan -> join -> ping -> down -> unload, i.e. the
#       whole stack is live when the module goes away.  Much slower under an
#       INVARIANTS+WITNESS kernel, so it runs fewer times.
#
# Print mode (3rd arg = "guest") emits a script meant to be run *inside* the
# guest detached, so an SSH drop cannot lose the result.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
N="${1:-100}"
MODE="${2:-scan}"

SCAN_LOOP='
i=0; bad=0; panic=0; hung=0
while [ $i -lt __N__ ]; do
	dmesg -c >/dev/null 2>&1
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || bad=$((bad+1))
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || bad=$((bad+1))
	ifconfig wlan0 up >/dev/null 2>&1 || bad=$((bad+1))
	ifconfig wlan0 scan >/dev/null 2>&1 &
	sp=$!
	sleep 0.5
	timeout 20 kldunload if_rtlwifi >/dev/null 2>&1 || { bad=$((bad+1)); hung=$((hung+1)); }
	kill $sp 2>/dev/null
	wait $sp 2>/dev/null
	timeout 10 ifconfig wlan0 destroy >/dev/null 2>&1
	if dmesg | grep -qE "panic:|Fatal trap"; then panic=$((panic+1)); break; fi
	i=$((i+1))
done
echo "mode=scan cycles=$i failures=$bad panics=$panic hung=$hung"'

DATA_LOOP='
i=0; bad=0; panic=0; pingok=0; hung=0; fload=0; fcreate=0
while [ $i -lt __N__ ]; do
	dmesg -c >/dev/null 2>&1
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || { bad=$((bad+1)); fload=$((fload+1)); }
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || { bad=$((bad+1)); fcreate=$((fcreate+1)); }
	ifconfig wlan0 ether 02:11:22:33:44:66 >/dev/null 2>&1
	ifconfig wlan0 up >/dev/null 2>&1
	ifconfig wlan0 ssid SIM_RTL8723BE >/dev/null 2>&1
	w=0; while [ $w -lt 20 ]; do
		ifconfig wlan0 | grep -q "status: associated" && break
		sleep 0.5; w=$((w+1))
	done
	ifconfig wlan0 inet 10.0.0.2/24 up >/dev/null 2>&1
	ping -c 1 -t 2 10.0.0.1 >/dev/null 2>&1 && pingok=$((pingok+1))
	ifconfig wlan0 down >/dev/null 2>&1
	timeout 20 kldunload if_rtlwifi >/dev/null 2>&1 || { bad=$((bad+1)); hung=$((hung+1)); }
	if dmesg | grep -qE "panic:|Fatal trap"; then panic=$((panic+1)); break; fi
	i=$((i+1))
done
echo "mode=data cycles=$i failures=$bad panics=$panic pings=$pingok hung=$hung load_fail=$fload create_fail=$fcreate"'

case "$MODE" in
scan) body=$(echo "$SCAN_LOOP" | sed "s/__N__/$N/g") ;;
data) body=$(echo "$DATA_LOOP" | sed "s/__N__/$N/g") ;;
*)    echo "usage: $0 <count> scan|data [guest]" >&2; exit 2 ;;
esac

if [ "${3:-}" = "guest" ]; then
	# run detached inside the guest; the output lands in /tmp/t4_cycles.out
	. "$ROOT/tests/vm/lib.sh"
	guest "cat > /tmp/t4_cycles.sh <<'EOS'
$body
EOS
rm -f /tmp/t4_cycles.out
nohup sh /tmp/t4_cycles.sh > /tmp/t4_cycles.out 2>&1 &
echo started"
else
	. "$ROOT/tests/vm/lib.sh"
	guest "$body"
fi
