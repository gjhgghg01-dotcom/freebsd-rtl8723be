# Phase 3 evidence — gates 1-4 + snapshot (2026-11-24/25)

All outputs below are REAL command results from the live FreeBSD 15.1 VM
(via scripts/vm/ssh.sh, key auth) unless marked otherwise.

## Gate 1 — guest identity

```
$ uname -a
FreeBSD freebsd 15.1-RELEASE FreeBSD 15.1-RELEASE releng/15.1-n283562-96841ea08dcf GENERIC amd64
$ freebsd-version -kru
15.1-RELEASE
15.1-RELEASE
15.1-RELEASE
$ ls /usr/src/sys/compat/linuxkpi   (after src.txz extract)
common
dummy
```

src.txz: 253,039,000 bytes, SHA256 verified against MANIFEST before transfer
(see downloads_sha256.md); scp'd to /tmp, bsdtar -xf into /, /tmp copy removed.

## Gate 2 — LinuxKPI layer

```
$ kldload linuxkpi
kldload: can't load linuxkpi: module already loaded or in kernel
$ kldload linuxkpi_wlan
kldload: can't load linuxkpi_wlan: module already loaded or in kernel
$ kldstat
 1    5 0xffffffff80200000  2351bd0 kernel
 2    1 0xffffffff82c18000     3220 intpm.ko
 3    1 0xffffffff82c1c000     2178 smbus.ko
```

NOTE (better than expected): on 15.1-RELEASE GENERIC, linuxkpi AND
linuxkpi_wlan are compiled INTO the kernel (options COMPAT_LINUXKPI built-in)
— the layer is present without any kldload. kldload returning EEXIST proves it.

## Gate 3 — OQ-1 live closure: if_rtw88 (PCI-transport wifi kmod)

```
$ ls -la /boot/kernel/if_rtw88.ko
-r--r--r--  1 root wheel 1572968 Jun 12 11:48 /boot/kernel/if_rtw88.ko
$ kldload if_rtw88 ; echo RTW88_RC=$?
RTW88_RC=0
$ kldstat | grep -i rtw
 4    1 0xffffffff82c1f000   129670 if_rtw88.ko
$ dmesg | grep -iE "rtw88|rtw"
(no probe messages — no 10ec:b723 PCI device present in this VM yet; expected)
```

CONCLUSION: `kldload if_rtw88` SUCCEEDS on stock 15.1-RELEASE GENERIC ->
the rtw88/rtw89 Makefile comment "PCI needs to be compiled into the kernel
and cannot be loaded" is definitively STALE. OQ-1 CLOSED: OOT PCI-transport
wifi kmods load cleanly. (Matches the iwlwifi Makefile analysis in
ARCHITECTURE.md §4.)

## Gate 4 — OOT build chain (hello_lkpi)

Source: tests/modules/hello_lkpi/ (hello_lkpi.c ~40 lines + Makefile with
SYSDIR?=/usr/src/sys, ${LINUXKPI_INCLUDES}, -DLINUXKPI_VERSION=70000).

Build errors found and fixed during the gate (documented for Phase 4):
1. `.include <kmod.opts.mk>` explicitly fails OOT ("Could not find
   kmod.opts.mk") — bsd.kmod.mk includes ${SYSDIR}/conf/kmod.opts.mk itself;
   do NOT include it directly.
2. `<sys/linuxkpi.h>` DOES NOT EXIST on 15.1 — drivers include <linux/*.h>
   compat headers directly (e.g. <linux/slab.h>, <linux/gfp.h>).
3. LINUXKPI_INCLUDES is defined in sys/conf/kmod.mk:114 (auto-added, includes
   -include kconfig.h + compat include dirs) — no manual include flags needed.

```
$ cd /root/hello_lkpi && make -j2   (last lines)
awk -f /usr/src/sys/conf/kmod_syms.awk hello_lkpi.ko export_syms | xargs -J % objcopy % hello_lkpi.ko
objcopy --strip-debug hello_lkpi.ko
$ ls -la hello_lkpi.ko
-rw-r--r--  1 root wheel 11592 Nov 25 05:30 hello_lkpi.ko
$ kldload ./hello_lkpi.ko ; echo LOAD_RC=$?
LOAD_RC=0
$ kldstat | grep hello
 6    1 0xffffffff82d4d000     20b8 hello_lkpi.ko
$ dmesg | grep hello_lkpi | tail -2
hello_lkpi: LOADED (LINUXKPI_VERSION=70000, kzalloc -> OK)
hello_lkpi: UNLOADED clean
$ kldunload hello_lkpi ; echo UNLOAD_RC=$?
UNLOAD_RC=0
```

kzalloc/kfree EXECUTED from the in-kernel linuxkpi = full symbol-link proof.

## Gate 5 — cleanup + snapshot

- VM shut down cleanly: `shutdown -p now` -> qemu exited (verified via
  `ps -eo pid,comm | grep -i qemu` -> none).
- Base snapshot created: `sh scripts/vm/snapshot.sh create base_15_1_ready`
- `snapshot.sh list`:
```
ID      TAG               VM_SIZE                DATE        VM_CLOCK     ICOUNT
1       base_15_1_ready       0 B 2026-11-25 09:04:10  0000:00:00.000          0
```
- `qemu-img check vm/freebsd.qcow2`: "No errors were found on the image."
  (44.85% allocated, end offset 4,817,158,144)

## Bootstrap trail (per user's corrected plan)

- Native in-guest configuration ONLY (no host sudo, no Linux UFS mount):
  python pty bootstrap (scripts/vm/bootstrap_guest.py) drove:
  loader menu -> SPACE -> 3 -> `set console="comconsole,vidconsole"` ->
  `boot -s` -> single-user on serial -> mount -u -w / -> persistent config
  (loader.conf console+boot_serial, ttys ttyu0 onifconsole kept,
  sysrc ifconfig_DEFAULT="DHCP" + sshd_enable, PermitRootLogin
  prohibit-password, /root/.ssh/authorized_keys from vm/ssh_key.pub,
  perms 700/600 root:wheel) -> exit -> multi-user -> "FreeBSD/amd64 (freebsd)
  (ttyu0)" + login: on serial -> sshd started (log lines: DHCPACK from 10.0.2.2,
  "Starting sshd").
- Key bootstrap bugs fixed en route (kept in script comments): pty echo
  doubling (tty.setraw + per-char typing), 'Enter full pathname' CR timing
  (12s re-send loop), single-user prompt matcher (root@:~ #).
- Camoufox: server left RUNNING the whole phase (never killed); health ok;
  used for the Anubis-protected wiki checks; host RAM checked before every
  boot (guest auto 768/1024MB; ~700-1450MB available during the phase).

## Gotchas learned (for HANDOFF)

- `pkill -f qemu...` / `pgrep -f qemu...` MATCHES MY OWN terminal cmdline
  (the bash -c line contains the string) -> use `ps -eo pid,comm | grep qemu`
  or kill by exact comm.
- SeaBIOS sercon: -nographic enables VGA->serial mirroring; plain -display
  none does NOT (loader invisible in headless) -> boot.sh HEADLESS uses
  -machine graphics=off.
