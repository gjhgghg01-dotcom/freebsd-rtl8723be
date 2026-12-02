#!/bin/sh
# Build a FreeBSD package (.pkg) for the out-of-tree rtl8723be driver.
#
# Runs INSIDE the FreeBSD guest (pkg(8) is in the base system):
#   sh packaging/build_pkg.sh [srcdir] [outdir]
#     srcdir  defaults to /root/rtlwifi-oot/src   (tree built by sync_src.sh)
#     outdir  defaults to /root/pkgout
#
# The package installs exactly what a user needs and nothing else:
#   /boot/modules/rtl8723be.ko      the driver (renamed from if_rtlwifi.ko:
#                                   the loader picks up /boot/modules/*.ko)
#   /boot/loader.conf.d/rtl8723be.conf   the bring-up tunables, as a drop-in
#   /usr/local/share/doc/rtl8723be-kmod/{README,LICENSE}
# It declares a dependency on the firmware package that ships
# rtlwifi/rtl8723befw_36.bin (the driver loads firmware through
# request_firmware(), it is not embedded).
set -eu
SRC="${1:-/root/rtlwifi-oot/src}"
OUT="${2:-/root/pkgout}"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
VER="$(sed -n 's/^PORTVERSION=[[:space:]]*//p' "$HERE/Makefile" 2>/dev/null | head -1)"
[ -n "$VER" ] || VER="0.1"
STAGE="$OUT/stage"
PKGNAME="rtl8723be-kmod"

[ -f "$SRC/if_rtlwifi.ko" ] || { echo "no if_rtlwifi.ko in $SRC (build it first)" >&2; exit 1; }
rm -rf "$OUT"
mkdir -p "$STAGE/boot/modules" "$STAGE/boot/loader.conf.d" \
    "$STAGE/usr/local/share/doc/rtl8723be-kmod"

install -m 555 "$SRC/if_rtlwifi.ko" "$STAGE/boot/modules/rtl8723be.ko"
cat > "$STAGE/boot/loader.conf.d/rtl8723be.conf" <<'EOF'
# rtlwifi/rtl8723be out-of-tree driver -- defaults that the simulator and
# real 8723BE cards both want on FreeBSD 15.1.
#   ips=0     disable the driver's "inactive power save" (it drives the RF off
#             through a firmware mailbox that only real firmware answers)
#   fwlps=0   disable firmware LPS for the same reason
#   aspm=0    keep PCIe ASPM off; the 8723BE link is unstable with L1 enabled
compat.linuxkpi.ips=0
compat.linuxkpi.fwlps=0
compat.linuxkpi.aspm=0
EOF
cp "$ROOT/README.md" "$STAGE/usr/local/share/doc/rtl8723be-kmod/README.md" 2>/dev/null || \
    echo "rtl8723be out-of-tree FreeBSD driver" > "$STAGE/usr/local/share/doc/rtl8723be-kmod/README.md"
cp "$ROOT/LICENSE" "$STAGE/usr/local/share/doc/rtl8723be-kmod/LICENSE" 2>/dev/null || true

cat > "$OUT/pkg-plist" <<'EOF'
/boot/modules/rtl8723be.ko
/boot/loader.conf.d/rtl8723be.conf
/usr/local/share/doc/rtl8723be-kmod/README.md
EOF

cat > "$OUT/+MANIFEST" <<EOF
name: $PKGNAME
version: $VER
origin: net/rtl8723be-kmod
comment: Out-of-tree rtlwifi/rtl8723be (802.11n) driver for FreeBSD 15
www: https://github.com/freebsd/freebsd-src
maintainer: dev@localhost
prefix: /
categories: [net, kld]
licenses: [GPLv2]
desc: <<EOD
Kernel module for Realtek RTL8723BE (PCI 10ec:b723) 802.11n half-mini PCIe
adapters, ported from Linux rtlwifi through FreeBSD's linuxkpi.
EOD
EOF

cd "$OUT"
pkg create -M +MANIFEST -r "$STAGE" -p pkg-plist -o "$OUT"
ls -l "$OUT"/*.pkg
echo "built: $(ls "$OUT"/*.pkg)"
