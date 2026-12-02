#!/bin/sh
# T8 gate -- the TEST_AP RSSI failure, end to end in QEMU.
#
# 2026-12-01, ASUS laptop: the test hotspot ("TEST_AP", one metre away) was
# listed in `ifconfig wlan0 list scan` as "S:N -96:-96" while APs three rooms
# away showed -69 / -77 / -81 / -82.  net80211 stores 0.5 dB units above a
# hardcoded -96 dBm noise floor (linuxkpi lkpi_convert_rx_status) and refuses
# any BSS below 8 dB above it (ieee80211_scan_sta.c STA_RSSI_MIN -> MATCH_RSSI),
# so select_bss() never returned TEST_AP and the station scanned 79 times without
# ever sending an Auth frame.
#
# The model persona deaf-rssi=on reproduces the report: a legacy-OFDM frame
# whose aggregate pwdb byte decodes to -106 dBm while the per-path AGC in the
# same 32-byte PHY status says -40 dBm.
#
#   GREEN (default build): sane S:N, rssi_from_agc > 0, association completes.
#   RED   (RTL_NO_RSSI_FIX): S:N -96:-96, no association, rssi_from_agc == 0.
#
# The RED half is the point: without it a green scan only proves the model
# injects frames.
#
# Usage: sh tests/vm/t8_rssi.sh          (it boots the guest itself)
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/vm/lib.sh"

EVID="$ROOT/research/phase8_evidence"
mkdir -p "$EVID"
OUT="$EVID/t8_rssi.txt"
AP_SSID="SIM_RTL8723BE"
AP_BSSID="02:11:22:33:44:55"
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }

# --- boot with the persona (every gate owns its guest) --------------------
if qemu_running; then
	stop_vm
fi
start_vm ",deaf-rssi=on" 1 || { echo "FAIL guest did not boot"; exit 1; }
guest true >/dev/null 2>&1 || { echo "FAIL guest not reachable"; exit 1; }

build_with() {	# $1 = extra make arguments ("" for the shipped build)
	guest "cd /root/rtlwifi-oot/src && make clean >/dev/null 2>&1; \
	    make -j2 $1 >/tmp/build.log 2>&1; echo BUILD=\$?; \
	    test -s /root/rtlwifi-oot/src/if_rtlwifi.ko && echo ARTIFACT=1 || echo ARTIFACT=0"
}

prepare_vap() {
	guest 'kldunload if_rtlwifi 2>/dev/null
	    ifconfig wlan0 destroy 2>/dev/null
	    kldload /root/rtlwifi-oot/src/if_rtlwifi.ko; echo DRVLD=$?
	    ifconfig wlan0 create wlandev rtlwifi0; echo CREATE=$?
	    ifconfig wlan0 up; echo UP=$?
	    sleep 2
	    timeout 20 ifconfig wlan0 scan >/dev/null 2>&1
	    timeout 20 ifconfig wlan0 list scan' > /tmp/t8_scan.txt 2>&1
}

s_n_of_ap() {
	awk -v s="$AP_SSID" '$0 ~ s { for (i = 1; i <= NF; i++)
	    if ($i ~ /^-?[0-9]+:-?[0-9]+$/) { print $i; exit } }' /tmp/t8_scan.txt
}

associate() {
	guest "ifconfig wlan0 ssid $AP_SSID" >/dev/null 2>&1
	_i=0
	while [ "$_i" -lt 20 ]; do
		if guest 'ifconfig wlan0' 2>/dev/null | grep -q 'status: associated'; then
			return 0
		fi
		sleep 1
		_i=$((_i + 1))
	done
	return 1
}

{
	echo "# T8 RSSI regression ($(date -u '+%Y-%m-%dT%H:%M:%SZ'))"
	echo "# persona: rtl8723be-sim,deaf-rssi=on (aggregate -106 dBm, AGC -40 dBm)"
	echo
} > "$OUT"

# --- 1. GREEN -------------------------------------------------------------
echo "=== GREEN build (Phase-8 fix) ==="
res=$(sync_and_build)
case "$res" in
*BUILD=0*)   ok "if_rtlwifi.ko builds" ;;
*)           bad "driver build"; echo "$res" ;;
esac
case "$res" in
*ARTIFACT=1*) ok "module artefact exists" ;;
*)            bad "module artefact missing" ;;
esac

prepare_vap
echo "$(cat /tmp/t8_scan.txt)" >> "$OUT"
SN=$(s_n_of_ap)
[ -n "$SN" ] && ok "scan lists the AP (S:N $SN)" || bad "AP not in the scan list"
case "$SN" in
""|"-96:-96")	bad "S:N is '$SN' (MATCH_RSSI will reject this BSS)" ;;
*)		ok "S:N $SN is a real signal value" ;;
esac
RSSI_LAST=$(guest 'sysctl -n dev.rtlwifi.0.stats.rssi_last' 2>/dev/null)
AGC=$(guest 'sysctl -n dev.rtlwifi.0.stats.rssi_from_agc' 2>/dev/null)
PHZ=$(guest 'sysctl -n dev.rtlwifi.0.stats.phystatus_zero' 2>/dev/null)
echo "green: rssi_last=$RSSI_LAST rssi_from_agc=$AGC phystatus_zero=$PHZ" >> "$OUT"
[ "$RSSI_LAST" != "" ] && [ "$RSSI_LAST" != "-96" ] \
	&& ok "rssi_last=$RSSI_LAST dBm (not the noise floor)" \
	|| bad "rssi_last=${RSSI_LAST:-missing}, want a real dBm value"
[ "${AGC:-0}" -ge 1 ] 2>/dev/null \
	&& ok "rssi_from_agc=$AGC (the AGC fallback fired)" \
	|| bad "rssi_from_agc=${AGC:-missing}, want >= 1"

if associate; then
	ok "associated (net80211 accepted the BSS -> sent Auth)"
else
	bad "not associated with the GREEN build"; guest 'ifconfig wlan0' >> "$OUT" 2>&1
fi
[ "$(guest 'sysctl -n dev.rtlwifi.0.stats.tx_auth')" -ge 1 ] 2>/dev/null \
	&& ok "tx_auth > 0 (an Auth frame actually left the driver)" \
	|| bad "tx_auth is 0: the MLME never started"

# --- 2. RED ---------------------------------------------------------------
echo "=== RED build (RTL_NO_RSSI_FIX: phase-7 behaviour) ==="
res=$(build_with "RTL_NO_RSSI_FIX=1")
case "$res" in
*BUILD=0*)   ok "RED build compiles" ;;
*)           bad "RED build failed"; echo "$res" ;;
esac
prepare_vap
echo "$(cat /tmp/t8_scan.txt)" >> "$OUT"
SN_RED=$(s_n_of_ap)
case "$SN_RED" in
"-96:-96")	ok "RED: S:N -96:-96 (the laptop's symptom is reproduced)" ;;
*)		bad "RED: S:N '${SN_RED:-missing}', the test does not reproduce the bug" ;;
esac
AGC_RED=$(guest 'sysctl -n dev.rtlwifi.0.stats.rssi_from_agc' 2>/dev/null)
echo "red: rssi_last=$(guest 'sysctl -n dev.rtlwifi.0.stats.rssi_last' 2>/dev/null) rssi_from_agc=$AGC_RED" >> "$OUT"
[ "${AGC_RED:-1}" = "0" ] && ok "RED: AGC fallback absent (as expected)" \
	|| bad "RED: rssi_from_agc=${AGC_RED:-missing}, want 0"
if associate; then
	bad "RED: associated anyway -- MATCH_RSSI did not reject the BSS"
else
	ok "RED: no association (MATCH_RSSI rejected the -96 dBm BSS)"
fi

# --- 3. leave the guest's object tree clean -------------------------------
# bmake does not track CFLAGS: a later gate that reuses these objects would
# measure the RED module.  Force a from-scratch build next time.
guest 'cd /root/rtlwifi-oot/src && make clean >/dev/null 2>&1; true' >/dev/null 2>&1

echo "--- failures=$fail ---"
if [ "$fail" -eq 0 ]; then
	echo "T8 GREEN"
	echo "T8 GREEN" >> "$OUT"
else
	echo "T8 RED ($fail failure(s))"
	echo "T8 RED ($fail failure(s))" >> "$OUT"
fi
exit "$fail"
