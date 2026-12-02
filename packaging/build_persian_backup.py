#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Build the Persian, tree-structured backup of the freebsd-rtl8723be-oot project.

Non-destructive: refuses to touch an existing non-empty target directory.
Heavy rebuildable content (clones/, vm/freebsd.qcow2, vm/downloads) is copied
by exception only: the source tree, model, tests, packaging, docs, evidence,
the final module + firmware + SHA256SUMS + tarball, plus a git bundle.
"""
import hashlib
import os
import shutil
import subprocess
import sys

HOME = os.path.expanduser("~")
P = os.path.join(HOME, "projects", "freebsd-rtl8723be-oot")
TRANSFER = os.path.join(HOME, "rtl8723be-transfer")
Z = "\u200c"  # ZWNJ

ROOT = os.path.join(
    HOME, "Desktop",
    f"پروژه-درایور-وای{Z}فای-RTL8723BE-فری{Z}بی{Z}اس{Z}دی")
D_SRC = os.path.join(ROOT, "01-کد-منبع-درایور")
D_PKG = os.path.join(ROOT, "02-بسته-نصب-آماده-FreeBSD")
D_DOC = os.path.join(ROOT, "03-مستندات-و-گزارش" + Z + "ها")
D_TST = os.path.join(ROOT, "04-تست" + Z + "ها-و-شبیه" + Z + "ساز-QEMU")
D_EVI = os.path.join(ROOT, "05-شواهد-و-لاگ" + Z + "ها")
D_LOG = os.path.join(D_EVI, "لاگ" + Z + "های-QEMU")
MANIFEST = os.path.join(ROOT, "فهرست-پروژه.md")
CHECKSUMS = os.path.join(ROOT, "SHA256SUMS-بکاپ.txt")

DIRS = [D_SRC, D_PKG, D_DOC, D_TST, D_EVI, D_LOG]


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def need(path):
    if not os.path.exists(path):
        sys.exit(f"missing input: {path}")
    return path


def main():
    if os.path.exists(ROOT) and os.listdir(ROOT):
        sys.exit(f"refusing to overwrite non-empty {ROOT}")
    for d in DIRS:
        os.makedirs(d, exist_ok=True)

    # 01 — driver sources (verbatim) + full git history as a bundle.
    shutil.copytree(os.path.join(P, "src"), os.path.join(D_SRC, "src"),
                    symlinks=True)
    subprocess.run(["git", "-C", P, "bundle", "create",
                    os.path.join(D_SRC, "تاریخچه-گیت.bundle"), "--all"],
                   check=True, stdout=subprocess.DEVNULL)

    # 02 — ready-to-run FreeBSD bundle (module, firmware, scripts, sums, tar).
    for name in ("if_rtlwifi.ko", "rtl8723befw_36.bin", "rtl8723befw.bin",
                 "SHA256SUMS", "rtl8723be-final.tar.gz"):
        shutil.copy2(need(os.path.join(TRANSFER, name)), D_PKG)
    for name in sorted(os.listdir(TRANSFER)):
        if name.startswith("0") and name.endswith(".sh"):
            shutil.copy2(os.path.join(TRANSFER, name), D_PKG)
    for name in ("INSTALL_FREEBSD_15_1.md", "INSTALL_FREEBSD_15_1.fa.md"):
        shutil.copy2(os.path.join(P, "docs", name), D_PKG)

    # 03 — docs and phase reports (en + fa).
    shutil.copytree(os.path.join(P, "docs"), os.path.join(D_DOC, "docs"),
                    symlinks=True)
    for name in ("README.md", "README.fa.md"):
        shutil.copy2(os.path.join(P, name), D_DOC)

    # 04 — model, tests, gate scripts, packaging.
    for name in ("sim", "tests", "scripts", "packaging"):
        shutil.copytree(os.path.join(P, name), os.path.join(D_TST, name),
                        symlinks=True)

    # 05 — every evidence file + the small QEMU logs (not the 43 MB trace).
    shutil.copytree(os.path.join(P, "research"), os.path.join(D_EVI, "research"),
                    symlinks=True)
    for name in ("console_smp1_panic.log", "t2_phase7.log",
                 "t2_matrix_61.txt", "t2_matrix_62.log",
                 "t4_generic_62.log", "t4_generic_62b.log"):
        src = os.path.join(P, "vm", "run", name)
        if os.path.exists(src):
            shutil.copy2(src, D_LOG)
    trace = os.path.join(P, "vm", "run", "trace.log")
    if os.path.exists(trace):
        with open(trace, encoding="utf-8", errors="replace") as f, \
                open(os.path.join(D_LOG, "کانال-RF-در-اسکن.txt"), "w",
                     encoding="utf-8") as out:
            for line in f:
                if "rf_chnl" in line:
                    out.write(line)

    # Manifest with the tree, the hardware status and how to use the bundle.
    ko = os.path.join(D_PKG, "if_rtlwifi.ko")
    ko_sha = sha256(ko)
    entries = {
        "01-کد-منبع-درایور": "کد کامل درایور (src/) + تاریخچهٔ گیت به‌صورت bundle (بدون .git کاری).",
        "02-بسته-نصب-آماده-FreeBSD": "ماژول نهایی if_rtlwifi.ko، فریمور، اسکریپت‌های 01..04، SHA256SUMS، آرشیو rtl8723be-final.tar.gz و راهنمای نصب.",
        "03-مستندات-و-گزارش" + Z + "ها": "همهٔ docs/ (معماری، دفتر وضعیت، گزارش فازهای ۶ و ۷ فارسی/انگلیسی، نصب) + README دو زبان.",
        "04-تست" + Z + "ها-و-شبیه" + Z + "ساز-QEMU": "شبیه‌ساز sim/qemu، گیت‌های tests/، اسکریپت‌های vm و packaging (ساخت بسته و باندل).",
        "05-شواهد-و-لاگ" + Z + "ها": "تمام research/ (شواهد فازهای ۳ تا ۷) + لاگ‌های کوچک QEMU و خلاصهٔ کانال RF در اسکن.",
    }
    lines = [
        "# فهرست پروژه — درایور وای‌فای RTL8723BE برای FreeBSD",
        "",
        f"تاریخ بکاپ: 2026-11-30  ",
        "وضعیت: **روی سخت‌افزار واقعی تأیید شد** (لود، WPA2-Personal، DHCP، اینترنت)  ",
        f"هش ماژول نهایی (SHA256): `{ko_sha}`  ",
        "قرارداد کرنل: FreeBSD `15.1-RELEASE*`، `GENERIC`، `kern.smp.maxcpus=1024`",
        "",
        "## چیدمان",
        "",
        "```",
        os.path.basename(ROOT) + "/",
    ]
    for d in sorted(entries):
        lines.append(f"├── {d}/")
        lines.append(f"│   └── {entries[d]}")
    lines += [
        "└── فهرست-پروژه.md   (همین فایل)",
        "```",
        "",
        "## چه چیزی عمداً داخل بکاپ نیست",
        "",
        "- `clones/` (~1.8G): کلون‌های freebsd-src / linux / qemu؛ با",
        "  `sh sim/qemu/install_into_qemu.sh` و اسکریپت‌های documented دوباره ساخته می‌شوند.",
        "- `vm/freebsd.qcow2` و `vm/downloads/` (~5.5G): دیسک و دانلودهای ماشین مجازی؛",
        "  با `scripts/vm/bootstrap_guest.py` و snapshot بازسازی می‌شوند.",
        "- `vm/run/trace.log` (۴۳ مگابایت): فقط خلاصهٔ کانال RF در `05-.../لاگ‌های-QEMU/` آمده است.",
        "- `.git` کاری: به‌جای آن `01-.../تاریخچه-گیت.bundle` (کل تاریخچه) قرار دارد.",
        "",
        "## نحوهٔ استفاده",
        "",
        "1. بستهٔ نصب را روی FreeBSD کپی کنید (پوشهٔ `02-...`) و طبق",
        "   `INSTALL_FREEBSD_15_1.md` عمل کنید.",
        "2. اجرای سریع: `sh 01_test.sh` → `sh 03_wifi.sh \"SSID\" \"PASS\"` →",
        "   `sh 02_unload.sh`.",
        "3. بازگرداندن تاریخچهٔ گیت:",
        "   `git clone 01-کد-منبع-درایور/تاریخچه-گیت.bundle rtl8723be-oot`",
        "",
        "## صحت فایل‌ها",
        "",
        f"- `SHA256SUMS` داخل `02-...` توسط خود FreeBSD (`sha256 -c`) بررسی می‌شود.",
        "- `SHA256SUMS-بکاپ.txt` در ریشه، هش فایل‌های کلیدی همین بکاپ است.",
        "",
    ]
    with open(MANIFEST, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

    # Checksums over the key artefacts (paths relative to ROOT).
    key = [
        "02-بسته-نصب-آماده-FreeBSD/if_rtlwifi.ko",
        "02-بسته-نصب-آماده-FreeBSD/rtl8723befw_36.bin",
        "02-بسته-نصب-آماده-FreeBSD/SHA256SUMS",
        "02-بسته-نصب-آماده-FreeBSD/rtl8723be-final.tar.gz",
        "02-بسته-نصب-آماده-FreeBSD/01_test.sh",
        "02-بسته-نصب-آماده-FreeBSD/03_wifi.sh",
        "03-مستندات-و-گزارش" + Z + "ها/docs/PHASE7_REPORT.md",
        "03-مستندات-و-گزارش" + Z + "ها/docs/PHASE7_REPORT.fa.md",
        "01-کد-منبع-درایور/تاریخچه-گیت.bundle",
        "فهرست-پروژه.md",
    ]
    with open(CHECKSUMS, "w", encoding="utf-8") as f:
        for rel in key:
            full = os.path.join(ROOT, rel)
            if os.path.exists(full):
                f.write(f"{sha256(full)}  {rel}\n")
            else:
                f.write(f"MISSING  {rel}\n")

    # Summary.
    total_files = 0
    total_bytes = 0
    for base, _dirs, files in os.walk(ROOT):
        for name in files:
            total_files += 1
            total_bytes += os.path.getsize(os.path.join(base, name))
    print(f"root: {ROOT}")
    print(f"files: {total_files}  size: {total_bytes / 1024 / 1024:.2f} MiB")
    print(f"module sha256: {ko_sha}")
    for d in sorted(entries):
        p = os.path.join(ROOT, d)
        n = sum(len(fs) for _b, _d, fs in os.walk(p))
        sz = sum(os.path.getsize(os.path.join(b, f))
                 for b, _d, fs in os.walk(p) for f in fs)
        print(f"  {d}: {n} files, {sz / 1024 / 1024:.2f} MiB")


if __name__ == "__main__":
    main()
