#!/bin/sh
# T1 unit test — src/Makefile invariants that Phase 3 gate 4 paid for.
#
# Each check encodes a failure we actually hit inside the FreeBSD 15.1 VM
# (research/phase3_evidence/gates_1_4.md, gate 4) or a review requirement
# (single-kmod layout, PM=0, no firmware blobs, no build artifacts).
# Runs on the HOST: no bmake, no FreeBSD, no VM.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
MK="$ROOT/src/Makefile"
fail=0

# Effective (non-comment) Makefile text: the negative checks below must not
# match the documentation comments that explain WHY a construct is avoided.
MK_CODE="${TMPDIR:-/tmp}/mk_code.$$"
sed 's/#.*$//' "$MK" > "$MK_CODE"
trap 'rm -f "$MK_CODE"' EXIT

ok()   { printf 'ok   %s\n' "$1"; }
bad()  { printf 'FAIL %s (%s)\n' "$1" "$2"; fail=$((fail+1)); }

# have: value must appear anywhere (code or comment is fine).
have() { grep -q -- "$2" "$MK" && ok "$1" || bad "$1" "missing: $2"; }
# have_not: must not appear as actual make syntax.
have_not() { if grep -q -- "$2" "$MK_CODE"; then bad "$1" "must not contain: $2"; else ok "$1"; fi; }

# --- Phase 3 gate-4 build-chain findings -----------------------------------
have_not "no explicit kmod.opts.mk include" ".include <kmod.opts.mk>"
have_not "no <sys/linuxkpi.h>" "sys/linuxkpi.h"
have     "KMOD=if_rtlwifi"                  "KMOD="
have     "SYSDIR override for OOT"          "SYSDIR?="
have     "LINUXKPI_INCLUDES used"           '${LINUXKPI_INCLUDES}'
have     "LINUXKPI_GENSRCS used"            '${LINUXKPI_GENSRCS}'
have     "opt_wlan.h generated header"      "opt_wlan.h"
have     "opt_inet.h generated header"      "opt_inet.h"
have     "opt_inet6.h generated header"     "opt_inet6.h"
have     "KBUILD_MODNAME pinned to rtlwifi" "-DKBUILD_MODNAME='\"rtlwifi\"'"
have     "LINUXKPI_VERSION=70000"           "-DLINUXKPI_VERSION=70000"
have     "compat header force-included"     "-include"

# --- single-kmod composition ----------------------------------------------
for f in base.c core.c pci.c cam.c efuse.c ps.c regd.c stats.c debug.c; do
	have "core src: $f" "$f"
done
have "rc.c excluded (net80211 owns rate control)" "rc.c is intentionally absent"
for f in dm_common.c fw_common.c phy_common.c; do
	have "rtl8723com: $f" "$f"
done
for f in dm.c fw.c hw.c led.c phy.c pwrseq.c rf.c sw.c table.c trx.c; do
	have "rtl8723be: $f" "$f"
done
have "btcoexist dispatcher" "halbtcoutsrc.c"
have "compat TU linked"     "rtlwifi_compat.c"

# --- PM = 0 (no CONFIG_PM_SLEEP anywhere) ---------------------------------
have_not "PM disabled (no -DCONFIG_PM_SLEEP)" "CONFIG_PM_SLEEP"

# --- no firmware blob / artifact leaks into the tree ----------------------
if ls "$ROOT"/src/**/*.bin >/dev/null 2>&1; then bad "no firmware blobs in src/" "*.bin present"; else ok "no firmware blobs in src/"; fi
if find "$ROOT/src" -name '*.ko' -o -name '*.o' | grep -q .; then
	bad "no build artifacts in src/" "*.o/*.ko present"
else
	ok  "no build artifacts in src/"
fi

# --- the module is loadable: kldstat name must match KMOD ------------------
KMOD_NAME=$(sed -n 's/^KMOD=\t*\(.*\)$/\1/p' "$MK" | head -1)
[ "$KMOD_NAME" = "if_rtlwifi" ] && ok "KMOD name is if_rtlwifi" || bad "KMOD name" "got '$KMOD_NAME'"

if [ "$fail" -eq 0 ]; then
	echo "PASS: Makefile invariants hold"
	exit 0
fi
echo "FAILED: $fail check(s)"
exit 1
