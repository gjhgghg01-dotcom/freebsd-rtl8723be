# Phase 3 evidence — VM setup path (2026-11-24/25)

## Image + checksums
See downloads_sha256.md (both SHA256 MATCH official sources).

## Serial console investigation (documented trail)

1. First boot attempt (-nographic pty): FreeBSD loader + beastie menu APPEAR
   on stdio, menu states "Cons: Video" -> after loader handoff the KERNEL
   console = video only; serial log stops at "Loading configured modules".
   Evidence: vm/run/console.log (first runs, session transcript).
2. wiki.freebsd.org/VmImages + /CI/VmImages: pages DO NOT EXIST (checked live
   via Camoufox after solving the Anubis PoW challenge — 2 attempts recorded).
3. Handbook serialcomm URL: 404 (docs.freebsd.org restructure).
4. Source-tree evidence (releng/15.1 clones): release/tools/vmimage.subr:196
   writes `growfs_enable="YES"` into the image rc.conf (auto-resize CONFIRMED);
   no console= lines are written by the release tooling; stand/defaults/
   loader.conf ships console="vidconsole" COMMENTED OUT (line 115).
5. DECISION (FINAL, native — supersedes the earlier UFS-mount idea): bootstrap
   INSIDE FreeBSD via python pty (scripts/vm/bootstrap_guest.py): loader menu
   -> SPACE pause -> 3 (loader prompt) -> `set console="comconsole,vidconsole"`
   -> `boot -s` -> single-user on serial -> mount -u -w / -> persistent config
   (loader.conf console + boot_serial, ttys ttyu0 onifconsole kept,
   sysrc ifconfig_DEFAULT="DHCP" + sshd_enable, PermitRootLogin
   prohibit-password, /root/.ssh/authorized_keys from vm/ssh_key.pub,
   perms 700/600 root:wheel) -> exit -> multi-user -> "FreeBSD/amd64 (freebsd)
   (ttyu0)" + login: on serial -> sshd started.
   - The earlier guest_config.sh/UFS-mount approach was REJECTED (root
     password/hash issues, chpasswd unavailable, ufs rw experimental) and
     DELETED. Zero host sudo; zero Linux UFS mounts.
   - ttyu0 default is already `onifconsole` (sbin/init/ttys:40) — serial login
     appears automatically once the kernel console is serial.
   - Debug-key/matcher bugs fixed en route (kept as script comments): pty
     echo doubling (tty.setraw + per-char typing), 'Enter full pathname' CR
     timing (12s re-send loop), single-user prompt matcher (root@:~ #).

## Disk geometry (parsed from pristine image, python GPT)

| # | name | start LBA | byte offset | bytes |
|---|---|---|---|---|
| 1 | bootfs | 34 | 17408 | 61952 |
| 2 | efiboot0 | 155 | 79360 | 34091008 |
| 3 | swapfs | 66739 | 34170368 | 1073741824 |
| 4 | rootfs | 2163891 | 1107912192 | 5368709120 |

Rebuild plan: dd configured rootfs_mod.ufs into a copy of base.raw at offset
1107912192 -> qemu-img convert -O qcow2 + resize 10G -> freebsd.qcow2.

## Camoufox status during Phase 3

- Server stays RUNNING per user order (never kill). Health checked at phase
  start: ok:true, browser idle (29MB RSS), 0 active tabs. Used for the two
  wiki checks (Anubis PoW solved by the browser); closed no tabs (none extra).
- Host RAM before QEMU boots: checked via free -m each time; boot.sh picks
  guest RAM automatically (768MB when available < 1400MB, else 1024MB).
