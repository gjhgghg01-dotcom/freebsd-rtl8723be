#!/bin/sh
#
# 04_save_to_usb.sh -- copy every artefact of this run to a FAT32 stick.
#
#   sh 04_save_to_usb.sh                 # mounts /dev/da0s1
#   sh 04_save_to_usb.sh /dev/da0s2      # explicit partition
#   sh 04_save_to_usb.sh --no-mount DIR  # already mounted at DIR
#
# Copies: report.txt, stats*.txt, wpa.log, dhclient.log, dmesg.txt, the module,
# the firmware, the scripts and the docs.  Writes SHA256SUMS for the copy and
# reads it back, so a silent truncation on the FAT32 stick is caught here.
#
set -u

SRCDIR="$(cd "$(dirname "$0")" && pwd)"
WORKDIR="/root/rtl8723be-test"
USB_NAME="rtl8723be-transfer"

if [ "$(id -u)" -ne 0 ]; then
	echo "ERROR: run as root"
	exit 1
fi

DEST=""
if [ "${1:-}" = "--no-mount" ]; then
	DEST="${2:-/mnt}"
else
	DEV="${1:-/dev/da0s1}"
	if ! mount | grep -q " on /mnt "; then
		mount_msdosfs "$DEV" /mnt || {
			echo "FAIL mount $DEV"
			echo "--- block devices ---"
			ls /dev/da* 2>/dev/null
			exit 1
		}
	fi
	DEST="/mnt"
fi

OUT="$DEST/$USB_NAME"
mkdir -p "$OUT" || { echo "FAIL mkdir $OUT"; exit 1; }

echo "--- saving to $OUT ---"
cp "$SRCDIR"/*.sh "$OUT"/ 2>/dev/null
cp "$SRCDIR/if_rtlwifi.ko" "$OUT"/ 2>/dev/null
cp "$SRCDIR"/rtl8723befw*.bin "$OUT"/ 2>/dev/null
cp "$SRCDIR"/*.md "$OUT"/ 2>/dev/null
cp "$WORKDIR"/report.txt "$OUT"/ 2>/dev/null
cp "$WORKDIR"/stats*.txt "$OUT"/ 2>/dev/null
cp "$WORKDIR"/wpa.log "$OUT"/ 2>/dev/null
cp "$WORKDIR"/dhclient.log "$OUT"/ 2>/dev/null
dmesg > "$OUT/dmesg.txt" 2>/dev/null
uname -a > "$OUT/uname.txt" 2>/dev/null
sysctl kern.ident kern.smp.maxcpus > "$OUT/sysctl_kernel.txt" 2>/dev/null

# Summary: the first thing to read when the stick comes back.
{
	echo "# RTL8723BE run summary ($(date))"
	echo "# guest: $(uname -a)"
	echo "# kernel: ident=$(sysctl -n kern.ident) maxcpus=$(sysctl -n kern.smp.maxcpus)"
	echo "# module sha256: $(sha256 -q "$SRCDIR/if_rtlwifi.ko" 2>/dev/null)"
	echo
	if [ -f "$WORKDIR/report.txt" ]; then
		grep -E '^(ok|FAIL|WARN|STOP|kernel:|params:|ko_sha256|ip=|gateway=)' \
		    "$WORKDIR/report.txt" 2>/dev/null
	fi
} > "$OUT/summary.txt"

# Hash what we copied, verify the copy, only then unmount.
(
	cd "$OUT" || exit 1
	sha256 if_rtlwifi.ko rtl8723befw_36.bin *.sh 2>/dev/null > SHA256SUMS
	if sha256 -c SHA256SUMS >/dev/null 2>&1; then
		echo "ok   SHA256SUMS verified on the stick"
	else
		echo "FAIL checksum mismatch on the stick"
		exit 1
	fi
)

sync
ls -lh "$OUT"

if [ "${1:-}" != "--no-mount" ]; then
	umount /mnt && echo "SAVED & UNMOUNTED OK"
else
	echo "SAVED OK (left mounted at $DEST)"
fi
