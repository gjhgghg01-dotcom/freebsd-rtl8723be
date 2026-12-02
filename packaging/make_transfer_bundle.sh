#!/bin/sh
#
# make_transfer_bundle.sh -- assemble ~/rtl8723be-transfer/ on the Kali host.
#
# The module itself is built INSIDE FreeBSD (bsd.kmod.mk), so this script
# takes the freshly built if_rtlwifi.ko from the VM over ssh, adds the
# firmware, the four FreeBSD-side scripts and the user docs, writes a
# FreeBSD-format SHA256SUMS and tars the lot.
#
#   sh packaging/make_transfer_bundle.sh            # uses the VM at :2222
#   KO=/path/if_rtlwifi.ko sh packaging/make_transfer_bundle.sh
#
set -eu

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# Phase 8 keeps the previous bundle intact: OUT is overridable so a new
# verified drop can land in ~/rtl8723be-transfer-phase8/ while the Phase-7
# bundle stays untouched as a fallback.
OUT="${OUT:-$HOME/rtl8723be-transfer}"
SSH="ssh -p 2222 -i $ROOT/vm/ssh_key -o IdentitiesOnly=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null"

mkdir -p "$OUT"

if [ -n "${KO:-}" ]; then
	cp "$KO" "$OUT/if_rtlwifi.ko"
else
	$SSH root@127.0.0.1 'cat /root/rtlwifi-oot/src/if_rtlwifi.ko' > "$OUT/if_rtlwifi.ko"
fi
test -s "$OUT/if_rtlwifi.ko" || { echo "FAIL empty if_rtlwifi.ko"; exit 1; }

# Firmware is never committed (no vendor blobs in git); it must already be in
# the transfer dir, fetched once by the user or by the port's fwget rule.
for f in rtl8723befw_36.bin rtl8723befw.bin; do
	if [ -f "$ROOT/packaging/firmware/$f" ]; then
		cp "$ROOT/packaging/firmware/$f" "$OUT/"
	fi
done
test -s "$OUT/rtl8723befw_36.bin" || {
	echo "FAIL rtl8723befw_36.bin missing in $OUT"; exit 1; }

cp "$ROOT/packaging/freebsd-scripts/"*.sh "$OUT/"
chmod 755 "$OUT"/*.sh
cp "$ROOT/docs/INSTALL_FREEBSD_15_1.md" "$OUT/INSTALL_FREEBSD_15_1.md"
cp "$ROOT/docs/INSTALL_FREEBSD_15_1.fa.md" "$OUT/INSTALL_FREEBSD_15_1.fa.md"

# FreeBSD's `sha256 -c` format: "SHA256 (name) = hex".  The host is Kali, so
# hash with sha256sum and emit that format explicitly.
(
	cd "$OUT"
	: > SHA256SUMS
	for f in if_rtlwifi.ko rtl8723befw_36.bin *.sh; do
		h=$(sha256sum "$f" | awk '{print $1}')
		printf 'SHA256 (%s) = %s\n' "$f" "$h" >> SHA256SUMS
	done
	tar -czf rtl8723be-final.tar.gz \
	    if_rtlwifi.ko rtl8723befw_36.bin *.sh SHA256SUMS \
	    INSTALL_FREEBSD_15_1.md INSTALL_FREEBSD_15_1.fa.md
)

echo "bundle: $OUT"
ls -lh "$OUT"
echo "ko_sha256=$(sha256sum "$OUT/if_rtlwifi.ko" | awk '{print $1}')"
