#!/bin/sh
# Host test: the simulator's TX-queue tables must match the driver's own
# hw_queue order (src/rtlwifi/pci.h) and IMR bits (rtl8723be/reg.h).
#
# This is the regression test for the Phase-5 off-by-one: sim_desa_of[] had
# 0x0318 (MGNT) at index 5 and 0x0310 (HIGH) at index 6, and sim_tx_ok_bit[]
# made HIGH share IMR_MGNTDOK.  A queue index that points at another queue's
# ring base silently completes the wrong ring.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SIM="$ROOT/sim/qemu/rtl8723be_sim.c"
PCIH="$ROOT/src/rtlwifi/pci.h"
REGH="$ROOT/src/rtlwifi/rtl8723be/reg.h"
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }

value_of() {	# $1 file, $2 macro name  -> prints the numeric value
	sed -n "s/^#define[[:space:]]*$2[[:space:]]*\(0x[0-9A-Fa-f][0-9A-Fa-f]*\|[0-9][0-9]*\).*/\1/p" "$1" | head -1
}
# Resolve a BIT(n) macro defined in the simulator itself -> n.
model_bit() {
	sed -n "s/^#define[[:space:]]*$1[[:space:]]*BIT(\([0-9][0-9]*\)).*/\1/p" "$SIM" | head -1
}
# Resolve a macro name defined in the simulator itself.
model_macro() {
	sed -n "s/^#define[[:space:]]*$1[[:space:]]*\(0x[0-9A-Fa-f][0-9A-Fa-f]*\|[0-9][0-9]*\).*/\1/p" "$SIM" | head -1
}
idx_of() {	# $1 macro name, $2 index  -> prints the model's table entry
	awk -v m="$1" -v i="$2" '
		$0 ~ "static const uint32_t " m { inb = 1; n = 0; next }
		inb && /^};/ { exit }
		inb {
			line = $0
			sub(/\/\*.*/, "", line)
			sub(/^[ \t]+/, "", line)
			sub(/,.*/, "", line)
			if (line == "") next
			if (n == i) { print line; exit }
			n++
		}' "$SIM"
}

# --- queue order (pci.h: BK=0 BE=1 VI=2 VO=3 BCN=4 TXCMD=5 MGNT=6 HIGH=7) --
for pair in "BK_QUEUE:0" "BE_QUEUE:1" "VI_QUEUE:2" "VO_QUEUE:3" \
	    "BEACON_QUEUE:4" "MGNT_QUEUE:6" "HIGH_QUEUE:7"; do
	name=${pair%:*}; want=${pair#*:}
	got=$(value_of "$PCIH" "$name")
	[ -n "$got" ] || { bad "pci.h has no $name"; continue; }
	[ "$((got))" = "$want" ] && ok "pci.h $name == $want" \
	    || bad "pci.h $name is $got, expected $want"
done

# --- DESA register per queue ---------------------------------------------
check_desa() {	# $1 index, $2 reg.h macro, $3 simulator macro (or empty)
	want=$(value_of "$REGH" "$2")
	got=$(idx_of sim_desa_of "$1")
	[ -n "$got" ] || { bad "sim_desa_of[$1] missing"; return; }
	case "$got" in
	0x*|[0-9]*) ;;
	*) got=$(model_macro "$got") ;;
	esac
	if [ -z "$got" ]; then
		bad "sim_desa_of[$1] resolves to nothing"
	elif [ "$((got))" = "$((want))" ]; then
		ok "sim_desa_of[$1] == $2 ($want)"
	else
		bad "sim_desa_of[$1] = $got, $2 is $want"
	fi
}
check_desa 0 REG_BKQ_DESA R_BKQ_DESA
check_desa 1 REG_BEQ_DESA R_BEQ_DESA
check_desa 2 REG_VIQ_DESA R_VIQ_DESA
check_desa 3 REG_VOQ_DESA R_VOQ_DESA
check_desa 4 REG_BCNQ_DESA R_BCNQ_DESA
check_desa 5 REG_HDAQ_DESA_NODEF	# TXCMD: unused on 8723be (0x0000)
check_desa 6 REG_MGQ_DESA R_MGQ_DESA
check_desa 7 REG_HQ_DESA R_HQ_DESA

# --- interrupt bit per queue ---------------------------------------------
bitnum_of() {	# resolve "BIT(n)" in a header
	sed -n "s/^#define[[:space:]]*$2[[:space:]]*BIT(\([0-9][0-9]*\)).*/\1/p" "$1" | head -1
}
check_bit() {	# $1 index, $2 macro
	want=$(value_of "$REGH" "$2")
	if [ -z "$want" ]; then
		want=$(bitnum_of "$REGH" "$2")
		[ -n "$want" ] && want=$((1 << want))
	fi
	got=$(idx_of sim_tx_ok_bit "$1")
	[ -n "$got" ] || { bad "sim_tx_ok_bit[$1] missing"; return; }
	case "$got" in
	1u\ \<\<\ *) num=${got#1u << }; num=${num%)}; num=$((num)) ;;
	0) num=0 ;;
	*)
		# a named macro from the model, e.g. IMR_BKDOK -> BIT(5)
		num=$(model_bit "$got")
		[ -n "$num" ] || num=-1
		;;
	esac
	if [ "$num" -ge 0 ] 2>/dev/null; then
		[ "$((1 << num))" = "$((want))" ] \
		    && ok "sim_tx_ok_bit[$1] == $2 (BIT($num))" \
		    || bad "sim_tx_ok_bit[$1] is BIT($num), $2 is $want"
	else
		bad "sim_tx_ok_bit[$1] = '$got' (unparsable)"
	fi
}
check_bit 0 IMR_BKDOK
check_bit 1 IMR_BEDOK
check_bit 2 IMR_VIDOK
check_bit 3 IMR_VODOK
check_bit 4 IMR_TBDOK
check_bit 6 IMR_MGNTDOK
check_bit 7 IMR_HIGHDOK

# HIGH must NOT reuse the MGNT bit.
high=$(idx_of sim_tx_ok_bit 7)
mgnt=$(idx_of sim_tx_ok_bit 6)
[ "$high" != "$mgnt" ] && ok "HIGH and MGNT have distinct interrupt bits" \
    || bad "HIGH and MGNT share '$mgnt'"

echo "--- failures=$fail ---"
[ "$fail" -eq 0 ] && echo "QUEUE TABLE TEST GREEN" || echo "QUEUE TABLE TEST RED"
exit "$fail"
