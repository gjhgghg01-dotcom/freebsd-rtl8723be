#!/bin/sh
# Gate: unload while an `ifconfig wlan0 scan` is still in flight.
# Regression for the callout panic (handleevents -> cpu_activeclock) recorded in
# research/phase5_evidence/panic_callout_after_unload.txt.
#
# Usage: sh tests/vm/t4_scan_unload.sh [cycles] [module-dir]
#   module-dir defaults to /root/rtlwifi-oot/src (override to test a RED build,
#   e.g. /root/red_scan built with make RTL_NO_SCAN_ABORT=1).
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
N="${1:-5}"
MOD="${2:-/root/rtlwifi-oot/src}"
SSH="ssh -p 2222 -i $ROOT/vm/ssh_key -o IdentitiesOnly=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 root@127.0.0.1"
$SSH true 2>/dev/null || { echo "FAIL guest not reachable"; exit 1; }

echo "module=$MOD cycles=$N"
$SSH "i=0; bad=0; panic=0
while [ \$i -lt $N ]; do
	dmesg -c >/dev/null 2>&1
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
	kldload $MOD/if_rtlwifi.ko 2>/dev/null || bad=\$((bad+1))
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || bad=\$((bad+1))
	ifconfig wlan0 up >/dev/null 2>&1 || bad=\$((bad+1))
	# start a scan and unload while it is still running
	ifconfig wlan0 scan >/dev/null 2>&1 &
	scanpid=\$!
	sleep 0.3
	kldunload if_rtlwifi 2>/dev/null || bad=\$((bad+1))
	wait \$scanpid 2>/dev/null
	ifconfig wlan0 destroy >/dev/null 2>&1
	if dmesg | grep -qE 'panic:|Fatal trap'; then panic=\$((panic+1)); break; fi
	i=\$((i+1))
done
echo \"cycles_done=\$i failures=\$bad panics=\$panic\"
uptime"
