#!/bin/sh
#
# 03_wifi.sh -- WPA2-Personal association, DHCP, ping and a TCP fetch, with a
#              live 5-line verdict on screen when association fails.
#
#   sh 03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
#   sh 03_wifi.sh "open-network"          # no password -> key_mgmt=NONE
#   VERBOSE=1 sh 03_wifi.sh "YOUR_WIFI_SSID" "pw"    # also dump the whole wpa log
#
# Phase 8 changes, all of them paid for by the 2026-12-01 laptop run:
#   * the interface is reset before wpa_supplicant starts (down/up, roaming
#     MANUAL, -bgscan, -ssid), so a leftover SSID/join from 01_test.sh cannot
#     fight the new association;
#   * a stale wpa_supplicant and its control socket are removed first;
#   * the pre-association scan is bounded (timeout 20) and is the ONLY scan we
#     start -- wpa_supplicant does its own, and two scanners is what produced
#     the "79 scans, 0 auth frames" telemetry;
#   * the config pins proto/pairwise/group and sets ieee80211w=0 explicitly, so
#     wpa_supplicant's own log says why a BSS was skipped instead of silently
#     rescanning;
#   * on failure exactly five lines are printed to the terminal: the reason,
#     the target AP's S:N, the auth/assoc/EAPOL/OK counters, the driver's RSSI
#     range and the module parameters that were actually applied.
#
# Evidence written next to report.txt:
#   wpa.log        wpa_supplicant -dd output (scan -> auth -> assoc -> 4-way)
#   dhclient.log   dhclient -v output
#   wifi_stats.txt dev.rtlwifi.0.stats after the run
#
# Exit status is 0 only if the station associated *and* the gateway answered.
#
set -u

SRCDIR="$(cd "$(dirname "$0")" && pwd)"
WORKDIR="/root/rtl8723be-test"
REPORT="$WORKDIR/report.txt"
WPALOG="$WORKDIR/wpa.log"
DHL="$(command -v dhclient || echo /sbin/dhclient)"

say() { echo "$*" | tee -a "$REPORT"; }
st() { sysctl -n "dev.rtlwifi.0.stats.$1" 2>/dev/null || echo "?"; }

if [ "$(id -u)" -ne 0 ]; then
	echo "ERROR: run as root"
	exit 1
fi
if [ "$#" -lt 1 ]; then
	echo "Usage: sh $0 \"SSID\" [\"PASSWORD\"]"
	exit 1
fi
SSID="$1"
PASS="${2:-}"
mkdir -p "$WORKDIR"

if ! ifconfig wlan0 >/dev/null 2>&1; then
	say "FAIL wlan0 missing; run 01_test.sh first"
	exit 1
fi

say ""
say "=== WIFI CONNECT TEST ($(date)) ==="
say "ssid=\"$SSID\" auth=$([ -n "$PASS" ] && echo WPA2-PSK || echo OPEN)"

# --- 1. clean slate --------------------------------------------------------
# A previous run (or 01_test.sh) may have left a supplicant, a control socket,
# a join or a bgscan behind.  Every one of those was on the suspect list for
# the "scan forever, never authenticate" symptom, so none is left to chance.
if [ -f /tmp/wpa_test.pid ]; then
	kill "$(cat /tmp/wpa_test.pid)" 2>/dev/null
	rm -f /tmp/wpa_test.pid
fi
# -x: exact process name.  A pattern like "-f wpa_supplicant" would also match
# the shell running this script.
pkill -x wpa_supplicant 2>/dev/null || true
rm -f /var/run/wpa_supplicant/wlan0 2>/dev/null || true
service dhclient stop wlan0 >/dev/null 2>&1 || true
ifconfig wlan0 down 2>/dev/null || true
ifconfig wlan0 up 2>/dev/null || true
ifconfig wlan0 roaming MANUAL 2>/dev/null || true
ifconfig wlan0 -bgscan 2>/dev/null || true
ifconfig wlan0 -ssid 2>/dev/null || true
sleep 1

# --- 2. is the AP even visible? -------------------------------------------
# One bounded scan.  rc=124 is reported, not hidden: on an already-joined VAP
# net80211 can leave a scan pending, and a bare `ifconfig scan` then waits for
# a completion event that never comes.
say "--- scan before connecting (timeout 20) ---"
timeout 20 ifconfig wlan0 scan > /tmp/rtl_scan.out 2>&1
SCAN_RC=$?
case "$SCAN_RC" in
0)	;;
124)	say "WARN scan did not complete within 20 s (net80211 scan state)" ;;
*)	say "WARN scan failed rc=$SCAN_RC" ;;
esac
timeout 20 ifconfig wlan0 list scan > /tmp/rtl_list.out 2>&1 || true
cat /tmp/rtl_list.out | tee -a "$REPORT"
APLINE=$(grep -F "$SSID" /tmp/rtl_list.out 2>/dev/null | head -1)
if [ -n "$APLINE" ]; then
	say "ok   AP visible: $APLINE"
else
	say "WARN AP \"$SSID\" is not in the scan list; association will most likely fail"
fi

# --- 3. wpa_supplicant configuration --------------------------------------
umask 077
if [ -n "$PASS" ]; then
	# Two network blocks for the same SSID: WPA2 (RSN/CCMP) first, then a
	# WPA1 (TKIP) fallback for an older hotspot.  proto/pairwise/group are
	# spelled out on purpose -- the default lets wpa_supplicant accept
	# combinations net80211 cannot do, and the failure then looks like an
	# endless scan instead of a clear "no suitable network".
	# ieee80211w=0: net80211 has no PMF/802.11w support, so an AP that
	# requires it can never work; saying so up front makes the log verdict
	# explicit ("RSN: PMF required") instead of a silent re-scan.
	cat > /tmp/wpa_test.conf <<EOF
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=wheel
ap_scan=1
update_config=0
network={
	ssid="$SSID"
	key_mgmt=WPA-PSK
	proto=RSN
	pairwise=CCMP
	group=CCMP
	ieee80211w=0
	scan_ssid=1
	bgscan=""
	psk="$PASS"
}
network={
	ssid="$SSID"
	key_mgmt=WPA-PSK
	proto=WPA
	pairwise=TKIP
	group=TKIP
	scan_ssid=1
	bgscan=""
	psk="$PASS"
}
EOF
else
	cat > /tmp/wpa_test.conf <<EOF
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=wheel
ap_scan=1
update_config=0
network={
	ssid="$SSID"
	key_mgmt=NONE
	scan_ssid=1
	bgscan=""
}
EOF
fi

# --- 4. run wpa_supplicant -------------------------------------------------
: > "$WPALOG"
say "--- wpa_supplicant (-dd) ---"
# `-B -f` daemonises and left wpa.log empty on 15.1 (observed in the VM run:
# the verdict then has no reason to quote).  A background job with its own
# redirection always logs, and the PID is ours to kill.
wpa_supplicant -dd -i wlan0 -c /tmp/wpa_test.conf > "$WPALOG" 2>&1 &
WPA_PID=$!
echo "$WPA_PID" > /tmp/wpa_test.pid
sleep 2
if ! kill -0 "$WPA_PID" 2>/dev/null; then
	say "FAIL wpa_supplicant exited during startup"
	tail -30 "$WPALOG" | tee -a "$REPORT"
	# A config parse error is the one reason the 5-line verdict cannot see
	# from the counters, so print it here as well.
	say "VERDICT: wpa_supplicant refused the configuration (see the lines above)"
	exit 1
fi
say "wpa_supplicant pid=$WPA_PID (log: $WPALOG)"

# --- 5. wait for association ----------------------------------------------
i=0
ASSOC=0
while [ "$i" -lt 30 ]; do
	if ifconfig wlan0 2>/dev/null | grep -q 'status: associated'; then
		ASSOC=1
		break
	fi
	sleep 1
	i=$((i + 1))
done
ifconfig wlan0 | tee -a "$REPORT"

if [ "$ASSOC" -ne 1 ]; then
	say "FAIL not associated after 30 s"
	# --- the five lines the operator actually needs ----------------------
	REASON=$(grep -E 'PMF required|Skip RSN IE|ASSOC-REJECT|Authentication with|4-Way Handshake failed|reason=|No suitable network|deauthenticated|WRONG_KEY' "$WPALOG" 2>/dev/null | tail -1)
	say "--- VERDICT (5 lines) ---"
	say "1. reason     : ${REASON:-no explicit wpa_supplicant reason; set VERBOSE=1 for the full log}"
	say "2. target AP  : ${APLINE:-NOT in the scan list (AP off? wrong band? too weak?)}"
	say "3. frames     : tx_auth=$(st tx_auth) tx_assoc_req=$(st tx_assoc_req) tx_eapol=$(st tx_eapol) tx_ok=$(st tx_ok) rx_probe_resp=$(st rx_probe_resp)"
	say "4. rssi       : last=$(st rssi_last) min=$(st rssi_min) max=$(st rssi_max) from_agc=$(st rssi_from_agc); net80211 needs >= 8 dB above -96 dBm"
	say "5. params     : ant_sel=$(st modparam_ant_sel) swenc=$(st modparam_swenc) msi=$(st modparam_msi) chan_rb_bad=$(st chan_rb_bad)"
	if [ "${VERBOSE:-0}" = "1" ]; then
		say "--- wpa.log (last 60 lines) ---"
		tail -60 "$WPALOG" | tee -a "$REPORT"
	fi
	say "--- counters ---"
	sysctl dev.rtlwifi.0.stats 2>&1 | tee -a "$REPORT"
	exit 1
fi
say "ok   associated after ${i}s"

# The four-way handshake must be visible in the log: message 1..4 and the
# PTK/GTK installation.  Only meaningful for a PSK network -- an open BSS has
# no EAPOL at all, so warning about it there is noise.
if [ -n "$PASS" ]; then
for pat in 'RX message 1 of 4-Way Handshake' 'RX message 3 of 4-Way Handshake' \
	   'Sending EAPOL-Key message 2/4' 'Sending EAPOL-Key message 4/4' \
	   'WPA: Key negotiation completed'; do
	if grep -q "$pat" "$WPALOG"; then
		say "ok   4-way: $pat"
	else
		say "WARN 4-way: not found: $pat"
	fi
done
fi

# --- 6. DHCP ---------------------------------------------------------------
say "--- dhclient -v ---"
"$DHL" -v wlan0 > "$WORKDIR/dhclient.log" 2>&1
DH_RC=$?
say "dhclient rc=$DH_RC"
tail -20 "$WORKDIR/dhclient.log" | tee -a "$REPORT"
ifconfig wlan0 | tee -a "$REPORT"

GW="$(netstat -rn -f inet 2>/dev/null | awk '$1 == "default" && $NF ~ /^wlan0/ {print $2; exit}')"
IP="$(ifconfig wlan0 | awk '/inet /{print $2; exit}')"
say "ip=${IP:-none} gateway=${GW:-none}"

# --- 7. data path ----------------------------------------------------------
# Everything below is bound to wlan0: netstat for the route (so em0's default
# route cannot answer for us) and ping -S on the DHCP address.  Phase 7's
# script used an unbound ping/fetch and reported PASS in the VM while wlan0 had
# no address at all -- the traffic left through em0.
RC=0
if [ -n "$IP" ] && [ -n "$GW" ]; then
	if ping -c 3 -t 5 -S "$IP" "$GW" | tee -a "$REPORT"; then :; else
		say "WARN gateway ping via wlan0 failed"; RC=1
	fi
elif [ -z "$IP" ]; then
	say "FAIL no IPv4 address on wlan0 (dhclient did not complete)"
	RC=1
else
	say "FAIL no default route on wlan0 (dhclient did not install one)"
	RC=1
fi
# Informational only: fetch(1) cannot source-bind, so this line must never
# decide the verdict.
if fetch -q -T 8 -o /dev/null http://1.1.1.1/ 2>/dev/null; then
	say "info TCP fetch succeeded (not interface-bound; informational)"
else
	say "info TCP fetch failed"
fi

# --- 8. evidence -----------------------------------------------------------
say "--- counters after the run ---"
sysctl dev.rtlwifi.0.stats 2>&1 | tee -a "$REPORT"
sysctl dev.rtlwifi.0.stats > "$WORKDIR/wifi_stats.txt" 2>&1 || true
say "--- dmesg tail ---"
dmesg | tail -30 | tee -a "$REPORT"

if [ -d /mnt/rtl8723be-transfer ] && [ -w /mnt/rtl8723be-transfer ]; then
	cp "$REPORT" /mnt/rtl8723be-transfer/report.txt 2>/dev/null
	cp "$WPALOG" /mnt/rtl8723be-transfer/wpa.log 2>/dev/null
	sync
fi

if [ "$RC" -eq 0 ]; then
	say "=== WIFI TEST PASS ==="
else
	say "=== WIFI TEST FAIL (see FAIL/WARN above) ==="
fi
exit "$RC"
