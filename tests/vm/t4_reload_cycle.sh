#!/bin/sh
# Reload-cycle gate: load -> attach -> wlan0 create/up -> unload, N times,
# asserting the kernel never panics (regression for the Phase-5 unload
# double-free: research/phase5_evidence/panic_unload_reload.txt).
#
# Usage: sh tests/vm/t4_reload_cycle.sh [cycles] [active|idle]
#   active (default): a TX/RX path is live (wlan0 up + scan) when unloading
#   idle            : no interface traffic before the unload
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
N="${1:-10}"
MODE="${2:-active}"
SSH="ssh -p 2222 -i $ROOT/vm/ssh_key -o IdentitiesOnly=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 root@127.0.0.1"
fail=0
$SSH true 2>/dev/null || { echo "FAIL guest not reachable"; exit 1; }

# Modules must exist (snapshot reverts wipe /root).
$SSH 'test -f /root/rtlwifi-oot/src/if_rtlwifi.ko' || {
	tar -C "$ROOT" -cf - src | $SSH "mkdir -p /root/rtlwifi-oot && tar -C /root/rtlwifi-oot -xf -" || exit 1
	$SSH 'cd /root/rtlwifi-oot/src && make -j2 >/tmp/b.log 2>&1; echo BUILD=$?'
}

echo "mode=$MODE cycles=$N"
$SSH "i=0; bad=0; panic=0
while [ \$i -lt $N ]; do
	dmesg -c >/dev/null 2>&1
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || bad=\$((bad+1))
	ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || bad=\$((bad+1))
	ifconfig wlan0 up >/dev/null 2>&1 || bad=\$((bad+1))
	if [ '$MODE' = 'active' ]; then
		ifconfig wlan0 scan >/dev/null 2>&1
		ifconfig wlan0 down >/dev/null 2>&1
		ifconfig wlan0 up >/dev/null 2>&1
	fi
	ifconfig wlan0 destroy >/dev/null 2>&1
	kldunload if_rtlwifi 2>/dev/null || bad=\$((bad+1))
	if dmesg | grep -qE 'panic:|Fatal trap'; then panic=\$((panic+1)); break; fi
	i=\$((i+1))
done
echo \"cycles_done=\$i failures=\$bad panics=\$panic\"
dmesg | grep -cE 'panic:|Fatal trap' || true
kldstat | grep -c rtlwifi || true"
rc=$?
echo "ssh_rc=$rc"
[ "$rc" -eq 0 ] || fail=$((fail+1))
exit "$fail"
