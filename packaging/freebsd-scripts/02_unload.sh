#!/bin/sh
#
# 02_unload.sh -- stop everything, capture final counters, unload, verify.
#
#   sh 02_unload.sh
#
# Prints the same counters 01_test.sh collects, so a failing association or a
# silent scan can be compared before/after.  A clean unload must print
# "rtlwifi0: detached" in dmesg and leave no if_rtlwifi in kldstat; the
# linuxkpi wiphy workqueue thread leak (one "rtlwifi0" thread per load) is a
# kernel bug documented in docs/UPSTREAM_BUG_REPORTS.md, not a driver leak.
#
set -u

SRCDIR="$(cd "$(dirname "$0")" && pwd)"
WORKDIR="/root/rtl8723be-test"
REPORT="$WORKDIR/report.txt"

say() { echo "$*" | tee -a "$REPORT"; }

if [ "$(id -u)" -ne 0 ]; then
	echo "ERROR: run as root"
	exit 1
fi
mkdir -p "$WORKDIR"

if [ -f /tmp/wpa_test.pid ]; then
	kill "$(cat /tmp/wpa_test.pid)" 2>/dev/null
	rm -f /tmp/wpa_test.pid
fi
rm -f /tmp/wpa_test.conf
service dhclient stop wlan0 >/dev/null 2>&1 || true

say ""
say "=== UNLOAD ($(date)) ==="
if sysctl dev.rtlwifi.0.stats >/dev/null 2>&1; then
	say "--- final counters ---"
	sysctl dev.rtlwifi.0.stats 2>&1 | tee -a "$REPORT"
	sysctl dev.rtlwifi.0.stats > "$WORKDIR/stats_final.txt" 2>&1 || true
fi

THREADS_BEFORE=$(procstat -kk -a 2>/dev/null | grep -c 'rtlwifi0')
say "linuxkpi wiphy threads before unload: $THREADS_BEFORE (kernel leak, expected)"

if ifconfig wlan0 >/dev/null 2>&1; then
	ifconfig wlan0 down
	ifconfig wlan0 destroy
fi
sleep 1

if kldstat -q -n if_rtlwifi; then
	kldunload if_rtlwifi || { say "FAIL kldunload"; exit 1; }
fi

say "--- dmesg tail after unload ---"
dmesg | tail -20 | tee -a "$REPORT"

if kldstat -n if_rtlwifi >/dev/null 2>&1; then
	say "FAIL if_rtlwifi is still loaded"
	exit 1
fi
if dmesg | tail -40 | grep -q 'rtlwifi0: detached'; then
	say "ok   rtlwifi0: detached"
else
	say "WARN no 'rtlwifi0: detached' in the last 40 dmesg lines"
fi
if sysctl dev.rtlwifi.0.debug >/dev/null 2>&1; then
	say "FAIL dev.rtlwifi.0 sysctls survived the unload"
	exit 1
fi
say "ok   sysctl tree removed (no stale dev.rtlwifi.0)"

THREADS_AFTER=$(procstat -kk -a 2>/dev/null | grep -c 'rtlwifi0')
say "linuxkpi wiphy threads after unload: $THREADS_AFTER"

if [ -d /mnt/rtl8723be-transfer ] && [ -w /mnt/rtl8723be-transfer ]; then
	cp "$REPORT" /mnt/rtl8723be-transfer/report.txt 2>/dev/null && sync
fi
say "UNLOAD OK"
