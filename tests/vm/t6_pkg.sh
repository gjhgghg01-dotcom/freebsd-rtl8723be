#!/bin/sh
# Phase 6 gate -- package build, real install, load, use, remove.
#
# Runs packaging/build_pkg.sh inside the guest (pkg(8) is in the base system),
# installs the resulting .pkg, drives the driver from the installed path, then
# removes it and checks that every file is gone.
#
# Usage: sh tests/vm/t6_pkg.sh
# Evidence: research/phase6_evidence/t6_pkg.txt
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/vm/lib.sh"

EVID="$ROOT/research/phase6_evidence"
OUT="$EVID/t6_pkg.txt"
mkdir -p "$EVID"
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }

guest true >/dev/null 2>&1 || start_vm "" 1 || { echo "FAIL guest not reachable"; exit 1; }
guest 'test -f /root/rtlwifi-oot/src/if_rtlwifi.ko' || {
	res=$(sync_and_build)
	case "$res" in *BUILD=0*) ok "driver built" ;; *) bad "driver build" ;; esac
}

: > "$OUT"
{
	echo "# Phase 6 packaging ($(date -u '+%Y-%m-%dT%H:%M:%SZ'))"
	echo "# guest: $(guest 'uname -v' 2>/dev/null)"
	echo
} >> "$OUT"

# --- build the package ----------------------------------------------------
tar -C "$ROOT" -cf - packaging README.md 2>/dev/null | \
    guest "mkdir -p /root/proj && tar -C /root/proj -xf -" || {
	tar -C "$ROOT" -cf - packaging | guest "mkdir -p /root/proj && tar -C /root/proj -xf -"
}
res=$(guest 'cd /root/proj && sh packaging/build_pkg.sh /root/rtlwifi-oot/src /root/pkgout 2>&1')
{
	echo "=== build_pkg.sh ==="
	echo "$res"
	echo
} >> "$OUT"
case "$res" in
*"built: "*".pkg"*) ok "package built" ;;
*)                  bad "package build" ;;
esac
pkgfile=$(echo "$res" | sed -n 's/^built: //p' | tail -1)

# --- install --------------------------------------------------------------
# Idempotent: a previous run may have left the package installed.
guest "kldunload if_rtlwifi 2>/dev/null; ifconfig wlan0 destroy 2>/dev/null; \
    pkg delete -y 'rtl8723be-kmod*' >/dev/null 2>&1; \
    rm -f /boot/modules/rtl8723be.ko /boot/loader.conf.d/rtl8723be.conf" >/dev/null 2>&1
res=$(guest "pkg add -f $pkgfile 2>&1; echo RC=\$?")
{
	echo "=== pkg add ==="
	echo "$res"
	echo
} >> "$OUT"
case "$res" in *RC=0*) ok "pkg add installed the package" ;; *) bad "pkg add" ;; esac

for f in /boot/modules/rtl8723be.ko /boot/loader.conf.d/rtl8723be.conf; do
	if guest "test -f $f"; then ok "installed $f"; else bad "missing $f"; fi
done

# --- load + use the installed module -------------------------------------
res=$(guest 'kldunload if_rtlwifi 2>/dev/null
    kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko
    kldstat -q -n rtl8723be || kldload /boot/modules/rtl8723be.ko
    kldstat -q -n rtl8723be && echo LD=0 || echo LD=1
    ifconfig wlan0 create wlandev rtlwifi0; echo CREATE=$?
    ifconfig wlan0 up; echo UP=$?
    sleep 2
    ifconfig wlan0 list scan | tail -2' 2>&1)
{
	echo "=== load from /boot/modules ==="
	echo "$res"
	echo
} >> "$OUT"
case "$res" in *LD=0*) ok "installed module loads" ;; *) bad "installed module does not load" ;; esac
case "$res" in *CREATE=0*) ok "wlan0 created from the installed module" ;; *) bad "wlan0 create" ;; esac
case "$res" in *SIM_RTL8723BE*) ok "scan works from the installed module" ;; *) bad "scan" ;; esac

# --- remove ---------------------------------------------------------------
res=$(guest 'ifconfig wlan0 destroy 2>/dev/null
    kldunload if_rtlwifi 2>/dev/null; kldunload rtl8723be 2>/dev/null
    pkg delete -y rtl8723be-kmod 2>&1; echo RC=$?' 2>&1)
{
	echo "=== pkg delete ==="
	echo "$res"
	echo
} >> "$OUT"
case "$res" in *RC=0*) ok "pkg delete" ;; *) bad "pkg delete" ;; esac
for f in /boot/modules/rtl8723be.ko /boot/loader.conf.d/rtl8723be.conf; do
	if guest "test -f $f"; then bad "$f survived pkg delete"; else ok "removed $f"; fi
done

echo "--- failures=$fail ---"
[ "$fail" -eq 0 ] && echo "T6 PACKAGING GREEN" || echo "T6 PACKAGING RED"
exit "$fail"
