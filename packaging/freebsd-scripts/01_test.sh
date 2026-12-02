#!/bin/sh
#
# 01_test.sh -- RTL8723BE (10ec:b723) bring-up + scan test on FreeBSD 15.1.
#
#   sh 01_test.sh
#   ANT=1 sh 01_test.sh          # force antenna path 1 (0 = auto/efuse)
#   SWENC=1 sh 01_test.sh        # software encryption
#   MSI=0 sh 01_test.sh          # legacy INTx instead of MSI
#   DEBUG=0 sh 01_test.sh        # no per-channel diagnostic output
#   SCANS=5 sh 01_test.sh        # more scan passes
#
# Everything lands in /root/rtl8723be-test/report.txt (and is copied to the
# FAT32 stick by 04_save_to_usb.sh if one is mounted there).
#
# The tunables are loader tunables (kenv) because linuxkpi's module_param
# bridge reads them at module load: they must be set before kldload.
#
set -u

SRCDIR="$(cd "$(dirname "$0")" && pwd)"
WORKDIR="/root/rtl8723be-test"
REPORT="$WORKDIR/report.txt"
STATS="$WORKDIR/stats.txt"

MSI="${MSI:-1}"
ANT="${ANT:-0}"
SWENC="${SWENC:-0}"
DEBUG="${DEBUG:-0}"		# bit 0: per-channel RF readback, see README
SCANS="${SCANS:-3}"
FW_SRC="$SRCDIR/rtl8723befw_36.bin"
FW_DST="/boot/firmware/rtlwifi/rtl8723befw_36.bin"

say() { echo "$*" | tee -a "$REPORT"; }

if [ "$(id -u)" -ne 0 ]; then
	echo "ERROR: run as root"
	exit 1
fi

mkdir -p "$WORKDIR" /boot/firmware/rtlwifi
: > "$REPORT"

# --- 0. bundle integrity ---------------------------------------------------
if [ -f "$SRCDIR/SHA256SUMS" ]; then
	if (cd "$SRCDIR" && sha256 -c SHA256SUMS >/dev/null 2>&1); then
		say "ok   bundle SHA256SUMS verified"
	else
		say "FAIL bundle SHA256SUMS mismatch -- do not trust this run"
		(cd "$SRCDIR" && sha256 -c SHA256SUMS) | tee -a "$REPORT"
		exit 1
	fi
else
	say "WARN no SHA256SUMS next to the scripts; integrity not verified"
fi

# --- 1. kernel contract ----------------------------------------------------
REL="$(uname -r)"
IDENT="$(sysctl -n kern.ident)"
MAXCPU="$(sysctl -n kern.smp.maxcpus)"
say "kernel: release=$REL ident=$IDENT maxcpus=$MAXCPU"
case "$REL" in
15.1-RELEASE*) : ;;
*)
	say "STOP: this module is built for 15.1-RELEASE (any patch level); found $REL."
	exit 1
	;;
esac
if [ "$IDENT" != "GENERIC" ]; then
	say "STOP: kern.ident is '$IDENT', expected GENERIC (the module's MAXCPU and"
	say "      linuxkpi ABI must match the running kernel)."
	exit 1
fi
if [ "$MAXCPU" != "1024" ]; then
	say "STOP: kern.smp.maxcpus is $MAXCPU, module was built for 1024."
	exit 1
fi
say "ok   kernel is a supported 15.1-RELEASE GENERIC with MAXCPU=1024"

# --- 2. hardware -----------------------------------------------------------
say "--- pciconf (10ec:b723) ---"
pciconf -lv | grep -B1 -A3 -iE 'b723|8723' | tee -a "$REPORT" || {
	say "WARN RTL8723BE not found in pciconf"
}

say "--- firmware ---"
if [ -f "$FW_SRC" ]; then
	cp "$FW_SRC" "$FW_DST" || exit 1
	chmod 644 "$FW_DST"
fi
ls -l "$FW_DST" 2>&1 | tee -a "$REPORT"
[ -f "$FW_DST" ] || { say "FAIL no firmware at $FW_DST"; exit 1; }

if kldstat -q -n if_rtlwifi; then
	say "STOP: if_rtlwifi is already loaded; run: sh $SRCDIR/02_unload.sh"
	exit 1
fi
if ! [ -f "$SRCDIR/if_rtlwifi.ko" ]; then
	say "FAIL if_rtlwifi.ko missing next to the scripts"
	exit 1
fi
say "ko_sha256=$(sha256 -q "$SRCDIR/if_rtlwifi.ko")"

# --- 3. tunables (before load) --------------------------------------------
say "--- kenv (loader tunables, this boot only; loader.conf untouched) ---"
say "params: MSI=$MSI ANT=$ANT SWENC=$SWENC DEBUG=$DEBUG SCANS=$SCANS"
kenv compat.linuxkpi.ips=0		# no inactive power save
kenv compat.linuxkpi.fwlps=0		# no firmware LPS (RF must stay awake)
kenv compat.linuxkpi.aspm=0		# ASPM is unstable on this chip
kenv compat.linuxkpi.msi="$MSI"
kenv compat.linuxkpi.ant_sel="$ANT"
kenv compat.linuxkpi.swenc="$SWENC"
for t in ips fwlps aspm msi ant_sel swenc; do
	printf '%s=%s\n' "$t" "$(kenv compat.linuxkpi.$t 2>/dev/null)" | tee -a "$REPORT"
done

# --- 4. load ---------------------------------------------------------------
say "--- kldload ---"
if ! kldload "$SRCDIR/if_rtlwifi.ko"; then
	say "FAIL kldload"; dmesg | tail -30 | tee -a "$REPORT"; exit 1
fi
kldstat -n if_rtlwifi | tee -a "$REPORT"

say "--- tunables as seen by linuxkpi ---"
sysctl compat.linuxkpi.ips compat.linuxkpi.fwlps compat.linuxkpi.aspm \
    compat.linuxkpi.msi compat.linuxkpi.ant_sel compat.linuxkpi.swenc \
    2>&1 | tee -a "$REPORT" || true

# Phase 8: the sysctl above only proves linuxkpi registered the name.  The
# question that decides real-hardware behaviour is whether THIS module's
# rtl8723be_mod_params received the value, which the driver snapshots at
# probe.  A mismatch here means the kenv name/perm is wrong.
chk_param() {	# $1 = stats field, $2 = expected value
	_v=$(sysctl -n "dev.rtlwifi.0.stats.$1" 2>/dev/null)
	if [ "$_v" = "$2" ]; then
		say "ok   $1=$_v (kenv value reached the driver's struct)"
	else
		say "FAIL $1=${_v:-missing}, expected $2 (kenv did NOT reach the driver)"
	fi
}
chk_param modparam_ant_sel "$ANT"
chk_param modparam_swenc "$SWENC"
chk_param modparam_msi "$MSI"
chk_param modparam_ips 0
chk_param modparam_fwlps 0

say "--- diagnostics ---"
sysctl dev.rtlwifi.0.debug >/dev/null 2>&1 || {
	say "FAIL dev.rtlwifi.0.debug missing (wrong module?)"; }
sysctl dev.rtlwifi.0.debug="$DEBUG" 2>&1 | tee -a "$REPORT" || true
sysctl dev.rtlwifi.0.stats.reset=1 >/dev/null 2>&1 || true

say "--- dmesg after kldload ---"
dmesg | tail -40 | tee -a "$REPORT"

# --- 5. interface, regdomain, scan ---------------------------------------
say "--- creating wlan0 ---"
ifconfig wlan0 create wlandev rtlwifi0 || { say "FAIL wlan0 create"; exit 1; }
# Channel 1-13 (ETSI/DE).  Done while the interface is still down: net80211
# rebuilds its channel list from the regulatory domain here, and that list is
# exactly what a scan walks.
ifconfig wlan0 regdomain etsi country DE 2>&1 | tee -a "$REPORT" || \
	say "WARN regdomain/country not accepted"
ifconfig wlan0 up || { say "FAIL wlan0 up"; exit 1; }
sleep 5

say "--- ifconfig wlan0 ---"
ifconfig wlan0 | tee -a "$REPORT"

say "--- ifconfig wlan0 list chan (the list a scan walks) ---"
ifconfig wlan0 list chan 2>&1 | tee -a "$REPORT"

say "--- scan passes ---"
# Always bound the scan: net80211 can leave a scan running (the VAP may have
# auto-associated after the first pass), and a bare `ifconfig wlan0 scan` then
# waits forever for a completion event.  The Phase-7 VM run hit exactly that:
# the driver logged scan_start=3/scan_complete=3 while ifconfig sat in
# soreceive().  A timed-out pass is reported, not hidden.
i=0
while [ "$i" -lt "$SCANS" ]; do
	i=$((i + 1))
	say "=== scan pass $i ==="
	timeout 20 ifconfig wlan0 scan > /tmp/rtl_scan.out 2>&1
	rc=$?
	cat /tmp/rtl_scan.out | tee -a "$REPORT"
	if [ "$rc" -eq 0 ]; then
		say "ok   scan pass $i completed"
	elif [ "$rc" -eq 124 ]; then
		say "WARN scan pass $i did not complete within 20 s (net80211 scan state; see PHASE7_REPORT.md)"
	else
		say "WARN scan pass $i failed (rc=$rc)"
	fi
	sleep 2
	timeout 20 ifconfig wlan0 list scan > /tmp/rtl_list.out 2>&1
	rc=$?
	cat /tmp/rtl_list.out | tee -a "$REPORT"
	[ "$rc" -eq 124 ] && say "WARN list scan timed out"
	say "--- counters after pass $i ---"
	sysctl dev.rtlwifi.0.stats 2>&1 | tee -a "$REPORT"
done

# Keep the counters in their own file: small, greppable, easy to diff.
sysctl dev.rtlwifi.0.stats > "$STATS" 2>&1 || true

# --- 6. final state --------------------------------------------------------
say "--- interrupts ---"
vmstat -i | grep -iE 'rtlwifi|irq' | tee -a "$REPORT" || true

say "--- wlan0 after scans ---"
ifconfig wlan0 | tee -a "$REPORT"

say "--- dmesg tail ---"
dmesg | tail -40 | tee -a "$REPORT"

say "--- RSSI / channel readback (Phase 8) ---"
sysctl dev.rtlwifi.0.stats.rssi_last dev.rtlwifi.0.stats.rssi_min \
    dev.rtlwifi.0.stats.rssi_max dev.rtlwifi.0.stats.rssi_from_agc \
    dev.rtlwifi.0.stats.rssi_bad dev.rtlwifi.0.stats.phystatus_zero \
    dev.rtlwifi.0.stats.chan_rb_ok dev.rtlwifi.0.stats.chan_rb_bad \
    2>&1 | tee -a "$REPORT" || true
say "S:N note: net80211 refuses a BSS with less than 8 dB above its -96 dBm"
say "         noise floor (ieee80211_scan_sta.c MATCH_RSSI).  rssi_last must"
say "         be a real dBm value (e.g. -40..-80), never -96, for a nearby AP."

say "=== TEST DONE ==="
say "Connect : sh $SRCDIR/03_wifi.sh \"SSID\" \"PASSWORD\""
say "Antenna : sh $SRCDIR/02_unload.sh && ANT=1 sh $SRCDIR/01_test.sh   (then ANT=2)"
say "Unload  : sh $SRCDIR/02_unload.sh"
say "Save    : sh $SRCDIR/04_save_to_usb.sh /dev/da0s1"

cat "$REPORT" > "$WORKDIR/last_report.txt" 2>/dev/null || true
if [ -d /mnt/rtl8723be-transfer ] && [ -w /mnt/rtl8723be-transfer ]; then
	cp "$REPORT" /mnt/rtl8723be-transfer/report.txt 2>/dev/null && sync
fi
