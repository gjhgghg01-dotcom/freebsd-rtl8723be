#!/bin/sh
# T1 runner: host-side unit tests for the OOT rtlwifi port.
#   sh tests/unit/run.sh
# No VM, no FreeBSD headers, no bmake. Exit != 0 on any failure.
set -u
DIR="$(cd "$(dirname "$0")" && pwd)"
OUT="${TMPDIR:-/tmp}/rtlwifi_t1.$$"
fail=0

echo "--- T1.1 compat values (host cc) ---"
if cc -std=c99 -Wall -Wextra -Wno-unused-parameter -o "$OUT" \
	"$DIR/test_compat_values.c"; then
	"$OUT" || fail=$((fail+1))
else
	echo "FAIL test_compat_values.c does not compile"
	fail=$((fail+1))
fi
rm -f "$OUT"

echo "--- T1.2 Makefile invariants ---"
sh "$DIR/test_makefile_rules.sh" || fail=$((fail+1))

echo "--- T1.3 EFUSE image vs the driver's PG-packet walk ---"
if cc -std=c11 -Wall -Wextra -Werror -o "$OUT" "$DIR/test_efuse.c"; then
	"$OUT" || fail=$((fail+1))
else
	echo "FAIL test_efuse.c does not compile"
	fail=$((fail+1))
fi
rm -f "$OUT"

echo "--- T1.4 802.11 frame construction ---"
if cc -std=c11 -Wall -Wextra -Werror -o "$OUT" "$DIR/test_frames.c"; then
	"$OUT" || fail=$((fail+1))
else
	echo "FAIL test_frames.c does not compile"
	fail=$((fail+1))
fi
rm -f "$OUT"

echo "--- T1.5 simulator queue tables vs the driver headers ---"
sh "$DIR/test_tables.sh" || fail=$((fail+1))

echo "--- T1.6 RX descriptor length accounting (Phase 7) ---"
if cc -std=c11 -Wall -Wextra -Werror -o "$OUT" "$DIR/test_rxlen.c"; then
	"$OUT" || fail=$((fail+1))
else
	echo "FAIL test_rxlen.c does not compile"
	fail=$((fail+1))
fi
rm -f "$OUT"

echo "--- T1.7 RX RSSI decode + AGC fallback (Phase 8) ---"
if cc -std=c11 -Wall -Wextra -Werror -o "$OUT" "$DIR/test_rssi.c"; then
	"$OUT" || fail=$((fail+1))
else
	echo "FAIL test_rssi.c does not compile"
	fail=$((fail+1))
fi
rm -f "$OUT"

if [ "$fail" -eq 0 ]; then
	echo "T1 GREEN"
	exit 0
fi
echo "T1 RED ($fail suite(s) failed)"
exit 1
