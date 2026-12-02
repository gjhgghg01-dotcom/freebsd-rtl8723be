#!/bin/sh
# T3 gate -- real wireless path end to end in QEMU:
#   scan -> authentication -> association -> ARP -> ICMP (56/512/1400 bytes)
#
# The simulator is a single-channel AP (BSSID 02:11:22:33:44:55, channel 6).
# The EFUSE image hands the station 02:11:22:33:44:66 (distinct from the BSSID
# since Phase 6.1), so this gate deliberately does NOT overwrite the MAC: a
# successful association here proves the model and the driver agree on it.
#
# Usage: sh tests/vm/t3_e2e.sh            (assumes the VM is already booted
#                                          with SIM_DEV=1; see docs/HANDOFF.md)
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/vm/lib.sh"

EVID="$ROOT/research/phase5_evidence"
OUT="$EVID/t3_ping.txt"
STA_MAC="02:11:22:33:44:66"
AP_BSSID="02:11:22:33:44:55"
AP_SSID="SIM_RTL8723BE"
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }

guest true >/dev/null 2>&1 || { echo "FAIL guest not reachable"; exit 1; }

# --- build + load ---------------------------------------------------------
if [ "${SKIP_BUILD:-0}" != "1" ]; then
	res=$(sync_and_build)
	case "$res" in
	*BUILD=0*)   ok "if_rtlwifi.ko builds" ;;
	*)           bad "driver build"; echo "$res" ;;
	esac
	case "$res" in
	*FWBUILD=0*) ok "firmware provider builds" ;;
	*)           bad "fwtest build" ;;
	esac
fi
guest 'kldunload if_rtlwifi 2>/dev/null; true' >/dev/null 2>&1
res=$(load_driver)
case "$res" in *DRVLD=0*) ok "driver loaded" ;; *) bad "kldload" ;; esac

# --- VAP ------------------------------------------------------------------
guest "ifconfig wlan0 destroy 2>/dev/null; \
    ifconfig wlan0 create wlandev rtlwifi0; echo CREATE=\$?; \
    ifconfig wlan0 up; echo UP=\$?; \
    ifconfig wlan0; echo IFACE=\$?" > /tmp/t3_vap.txt 2>&1
grep -q 'CREATE=0' /tmp/t3_vap.txt && ok "wlan0 created" || bad "wlan0 create"
# The MAC must come from the EFUSE image (no ifconfig ether workaround).
if grep -qi "ether $STA_MAC" /tmp/t3_vap.txt; then
	ok "station MAC is the EFUSE address ($STA_MAC), distinct from the BSSID"
else
	bad "station MAC is not $STA_MAC"; grep -i ether /tmp/t3_vap.txt
fi
grep -q 'UP=0' /tmp/t3_vap.txt && ok "wlan0 up" || bad "wlan0 up"

# --- 1. scan --------------------------------------------------------------
# Bounded: on an already-joined VAP net80211 can leave a scan pending and a
# bare `ifconfig scan` then waits for a completion event forever.
guest 'timeout 20 ifconfig wlan0 scan' > /tmp/t3_scan.txt 2>&1
guest 'timeout 20 ifconfig wlan0 list scan' >> /tmp/t3_scan.txt 2>&1
if grep -q "$AP_SSID.*$AP_BSSID" /tmp/t3_scan.txt; then
	ok "scan lists $AP_SSID ($AP_BSSID)"
else
	bad "scan does not list the AP"; cat /tmp/t3_scan.txt
fi
chan=$(grep "$AP_BSSID" /tmp/t3_scan.txt | head -1 | awk '{print $3}')
[ "$chan" = "6" ] && ok "BSS is reported on channel 6" || bad "channel is '$chan' (want 6)"

# --- 2. authenticate + associate ------------------------------------------
guest "ifconfig wlan0 ssid $AP_SSID" >/dev/null 2>&1
i=0
while [ $i -lt 20 ]; do
	if guest 'ifconfig wlan0' 2>/dev/null | grep -q 'status: associated'; then
		break
	fi
	sleep 1
	i=$((i + 1))
done
guest 'ifconfig wlan0' > /tmp/t3_ifconfig.txt 2>&1
if grep -q 'status: associated' /tmp/t3_ifconfig.txt; then
	ok "associated (auth + assoc completed)"
else
	bad "not associated after 20 s"; cat /tmp/t3_ifconfig.txt
fi
grep -q "bssid $AP_BSSID" /tmp/t3_ifconfig.txt && ok "associated to $AP_BSSID" \
    || bad "bssid mismatch"

# --- 3. data path: ARP + ICMP at three sizes ------------------------------
guest 'ifconfig wlan0 inet 10.0.0.2/24 up; sleep 1; arp -d 10.0.0.1 2>/dev/null; true' >/dev/null 2>&1

: > "$OUT"
{
	echo "# T3 end-to-end (QEMU rtl8723be-sim, $(date -u '+%Y-%m-%dT%H:%M:%SZ'))"
	echo "# guest: $(guest 'uname -v' 2>/dev/null)"
	echo "# AP: ssid=$AP_SSID bssid=$AP_BSSID chan=6 station=$STA_MAC"
	echo
} >> "$OUT"

for sz in 56 512 1400; do
	res=$(guest "ping -c 3 -s $sz -t 8 -S 10.0.0.2 10.0.0.1" 2>&1)
	{
		echo "=== ping -s $sz (source 10.0.0.2) ==="
		echo "$res"
		echo
	} >> "$OUT"
	case "$res" in
	*" 0.0% packet loss"*) ok "ping $sz bytes via wlan0: 0.0% loss" ;;
	*)                    bad "ping $sz bytes" ;;
	esac
done

# Negative control: with wlan0 down the same source-bound ping MUST fail.
# Without this, ping can silently leave through another interface (the VM's
# em0 NAT) and "0% packet loss" proves nothing -- observed in the Phase-7 RED
# run: wlan0 had no carrier and ping still reported success.
guest 'ifconfig wlan0 down' >/dev/null 2>&1
sleep 1
neg=$(guest "ping -c 1 -t 2 -S 10.0.0.2 10.0.0.1" 2>&1)
case "$neg" in
*"100.0% packet loss"*|*"100% packet loss"*|*"No route to host"*|*"Can't assign requested address"*)
	ok "negative control: no traffic once wlan0 is down" ;;
*)	bad "negative control: ping succeeded with wlan0 down (packets leak via another interface)"; echo "$neg" ;;
esac
guest 'ifconfig wlan0 up' >/dev/null 2>&1

# --- 4. counters + no panic ----------------------------------------------
{
	echo "=== netstat -I wlan0 -b -n ==="
	guest 'netstat -I wlan0 -b -n' 2>&1
	echo
} >> "$OUT"
guest 'dmesg | tail -20' > /tmp/t3_dmesg.txt 2>&1
cp /tmp/t3_dmesg.txt "$EVID/t3_dmesg.txt"
if guest 'dmesg | grep -qiE "^panic|Fatal trap"'; then
	bad "panic in dmesg"
else
	ok "no panic"
fi

echo "--- failures=$fail ---"
[ "$fail" -eq 0 ] && echo "T3 GREEN" || echo "T3 RED"
exit "$fail"
