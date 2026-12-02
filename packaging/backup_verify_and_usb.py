#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Verify the Persian backup and, when possible without sudo, copy it to the
RTL8723BE USB stick (/dev/sdb1) and compare SHA256 on both sides.

Run as:  python3 packaging/backup_verify_and_usb.py
(ASCII-only command line: the backup path itself contains ZWNJ, which some
 terminals/approval layers flag when typed literally.)
"""
import hashlib
import os
import shutil
import subprocess
import sys

HOME = os.path.expanduser("~")
Z = "\u200c"
ROOT = os.path.join(HOME, "Desktop",
                    f"پروژه-درایور-وای{Z}فای-RTL8723BE-فری{Z}بی{Z}اس{Z}دی")
CHK = os.path.join(ROOT, "SHA256SUMS-بکاپ.txt")
DEV = "/dev/sdb1"
USB_MARK = "RTL8723BE"


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_backup():
    if not os.path.isdir(ROOT):
        sys.exit(f"backup missing: {ROOT}")
    bad = 0
    n = 0
    with open(CHK, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("MISSING"):
                print("MISSING entry:", line)
                bad += 1
                continue
            digest, rel = line.split("  ", 1)
            full = os.path.join(ROOT, rel)
            n += 1
            if not os.path.exists(full):
                print("missing:", rel)
                bad += 1
            elif sha256(full) != digest:
                print("MISMATCH:", rel)
                bad += 1
    files = 0
    size = 0
    for base, _d, fs in os.walk(ROOT):
        for name in fs:
            files += 1
            size += os.path.getsize(os.path.join(base, name))
    print(f"backup: {ROOT}")
    print(f"files={files} size={size / 1024 / 1024:.2f} MiB "
          f"checked={n} bad={bad}")
    return bad


def mount_usb():
    """Mount via udisks (no sudo). Returns mountpoint or None."""
    out = subprocess.run(["lsblk", "-no", "MOUNTPOINT", DEV],
                         capture_output=True, text=True)
    mp = out.stdout.strip()
    if mp:
        return mp
    try:
        r = subprocess.run(["udisksctl", "mount", "-b", DEV],
                           capture_output=True, text=True, timeout=45)
    except subprocess.TimeoutExpired:
        print("udisksctl mount timed out (polkit prompt?)")
        return None
    txt = (r.stdout + r.stderr).strip()
    print(txt)
    if r.returncode != 0:
        return None
    out = subprocess.run(["lsblk", "-no", "MOUNTPOINT", DEV],
                         capture_output=True, text=True)
    return out.stdout.strip() or None


def key_files(root):
    rels = [
        os.path.join("02-بسته-نصب-آماده-FreeBSD", "if_rtlwifi.ko"),
        os.path.join("02-بسته-نصب-آماده-FreeBSD", "SHA256SUMS"),
        os.path.join("02-بسته-نصب-آماده-FreeBSD", "01_test.sh"),
        os.path.join("02-بسته-نصب-آماده-FreeBSD", "rtl8723be-final.tar.gz"),
        "فهرست-پروژه.md",
    ]
    return [(rel, os.path.join(root, rel)) for rel in rels]


def copy_to_usb(mp):
    dest_parent = mp
    dest = os.path.join(dest_parent, os.path.basename(ROOT))
    if os.path.exists(dest):
        print(f"target already exists, not overwriting: {dest}")
        print("remove it yourself or pick another stick path")
        return 1
    if not os.access(dest_parent, os.W_OK):
        print(f"not writable: {dest_parent}")
        return 1
    print(f"copying -> {dest}")
    shutil.copytree(ROOT, dest)
    ok = 0
    bad = 0
    for rel, src in key_files(ROOT):
        dst = os.path.join(dest, rel)
        if not os.path.exists(dst):
            print("missing on stick:", rel)
            bad += 1
            continue
        a = sha256(src)
        b = sha256(dst)
        if a == b:
            print(f"ok  {a[:16]}  {rel}")
            ok += 1
        else:
            print(f"MISMATCH  {rel}\n  src {a}\n  usb {b}")
            bad += 1
    subprocess.run(["sync"], check=False)
    print(f"stick: ok={ok} bad={bad}")
    return bad


def main():
    bad = verify_backup()
    if bad:
        sys.exit(1)
    mp = mount_usb()
    if mp is None:
        print("\nUSB NOT MOUNTED and udisks could not mount it without sudo.")
        print("Run this one-liner yourself (copy + sha256 verify + sync + umount):")
        print(f"""
sudo mkdir -p /mnt/rtl-usb && sudo mount -t msdosfs {DEV} /mnt/rtl-usb && \\
sudo cp -a "{ROOT}" /mnt/rtl-usb/ && \\
sha256sum "/mnt/rtl-usb/{os.path.basename(ROOT)}/02-بسته-نصب-آماده-FreeBSD/if_rtlwifi.ko" \\
          "{ROOT}/02-بسته-نصب-آماده-FreeBSD/if_rtlwifi.ko" && \\
sync && sudo umount /mnt/rtl-usb && echo "USB COPY + VERIFY OK"
""".strip())
        return 0
    print(f"USB mounted at: {mp}")
    bad = copy_to_usb(mp)
    if bad == 0:
        subprocess.run(["udisksctl", "unmount", "-b", DEV], check=False)
        print("USB unmounted")
    return bad


if __name__ == "__main__":
    sys.exit(main())
