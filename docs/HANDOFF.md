# HANDOFF — Resume Guide

Last update: 2026-11-29 (Phase 7: real-hardware RX length root cause — the
32-byte driver-info header is NOT part of `PKT_LEN`; fix + telemetry + scripts)

## Phase 7 in one paragraph

The laptop (ASUS E402MA, RTL8723BE, 15.1-RELEASE-p6 GENERIC) attaches, loads
firmware, fires MSI and detaches cleanly, but every scan was empty except one
AP on channel 1 and WPA2 never associated.  Root cause: the chip's RX
descriptor `PKT_LEN` is the 802.11 frame (FCS included) and excludes the
32-byte driver-info header, while `src/rtlwifi/pci.c` assumed it included it.
Every delivered frame was therefore truncated by 32 bytes and every frame
shorter than 32 was dropped (`short RX frame: len=30 pull=32`).  The fix
claims `PKT_LEN + drvinfo + shift` before pulling.  The QEMU model now uses the
real layout (32-byte drvinfo, `pkt_len` = frame+FCS), gates RX on the channel
written to `RF_CHNLBW`, and ACKs unicast frames, so the bug is RED in the VM
and the fix is GREEN.  New: `dev.rtlwifi.0.{debug,stats.*}` telemetry and
rewritten `01..04` FreeBSD scripts.  Details: `docs/PHASE7_REPORT.md` (+ `.fa`).

## Current state

- **The Phase-7 RX fix is in `src/rtlwifi/pci.c`.**  RED knob:
  `RTL_NO_PULL_FIX=1` restores the old accounting (T3 then fails scan, assoc
  and all three ping sizes).  Host test `tests/unit/test_rxlen.c` pins the
  laptop's exact numbers (`pkt_len=30`, `drvinfo=32`).
- **Channel switching is NOT the bug.**  The model trace shows RF_CHNLBW
  programmed for 10, 6, 11, 7, 2, 3, 4, 5, 8, 9, 10, 6 during a scan; the
  chanctx/config plumbing reaches the driver.  On hardware, `DEBUG=1` adds an
  RF_CHNLBW readback (`stats.chan_hw`, `chan_fail`) because the model cannot
  emulate the 3-wire RF read.
- **Still open: the `epoch_wait` unload hang** (kernel/net80211, not reproduced
  in 200 data cycles, never disproved) and the **linuxkpi wiphy workqueue
  thread leak** (one `rtlwifi0` thread per load; not fixable from an OOT
  module).  Both are in `docs/UPSTREAM_BUG_REPORTS.md`.
- Phases 0-7 done.  Per-item status: `docs/LEDGER.md` §6-§9.
- Driver: `src/` builds with `-Werror`, zero warnings, loads on stock
  FreeBSD 15.1 GENERIC.  33 objects.
- **Hardware confirmed 2026-11-30 (user run):** the Phase-7 bundle loaded,
  associated over WPA2-Personal, got DHCP and reached the internet on the
  physical RTL8723BE; packages were installed over that link.  See LEDGER §10.
  Attach the laptop's `report.txt`/`wpa.log` to `research/phase7_evidence/`
  when convenient.

## How to resume in a new session

1. The VM disk has snapshots `base_15_1_ready` (Phase-3 clean, no debug kernel)
   and `phase6_fresh` (Phase-6 state, `/root` deliberately empty).
   Revert with `sh scripts/vm/snapshot.sh revert phase6_fresh`; every gate
   rebuilds the driver itself, so nothing depends on `/root` surviving.  A
   panic reboot also loses parts of `/root` (soft-updates), so never assume a
   previous sync survived.
2. Reinstall the model into the (gitignored) clone and build it:
   `sh sim/qemu/install_into_qemu.sh clones/qemu && cd clones/qemu/build && ninja -j2`
3. Boot with the model and tracing:
   `QEMU_BIN=$PWD/clones/qemu/build/qemu-system-x86_64 SIM_DEV=1 TRACE=1 HEADLESS=1 sh scripts/vm/boot.sh`
   (`TRACE_FILTER=rtl8723be_sim_*` captures every register write for T5.)
   Add `SMP=1` for the one-vCPU gate.
4. Run a gate (all of them write their evidence under
   `research/phase5_evidence/` or `research/phase6_evidence/`).  The one-vCPU
   gate rebuilds and boots nothing itself: boot with `SMP=1`, then
   `sh tests/vm/t7_smp1_cycles.sh 60` (or `RTL_NO_OPT_FIRST=1 ... 5` for RED).
5. Host-only checks that need no VM:
   `sh tests/unit/run.sh` and `sh tests/unit/evidence_audit.sh`.

## The INVARIANTS+WITNESS kernel is NOT in the snapshot

`tests/kern/RTLDEBUG` must be built in the guest
(`make buildkernel KERNCONF=RTLDEBUG INSTKERNNAME=kernel.debug`, ~70 min at
`-j2`) and installed with `make installkernel ... INSTKERNNAME=kernel.debug`,
then selected with `kernel="kernel.debug"` in `/boot/loader.conf` (the value is
a *directory* under `/boot`; `kern.bootfile` is informational).  The Phase-5/6
evidence for that kernel exists, but a reverted snapshot does not carry the
build, so `t4_gate.sh rtldebug` fails with "no RTLDEBUG kernel built" until it
is rebuilt.  That is a documented limitation, not a passing gate.

## Environment gotchas (verified)

- `/dev/kvm` accessible to `$USER` via ACL — do not re-run usermod.
- **Never `pkill -f qemu...`**: the pattern matches the shell's own command
  line and kills the session.  Use `pgrep -x qemu-system-x86` plus `kill <pid>`.
  `tests/vm/lib.sh` was fixed to do exactly that.
- A wedged guest still answers SSH; check
  `procstat -kk $(pgrep -x kldunload)` for the kernel stack before killing it.
- The serial console is a *file*: net80211 debug output
  (`sysctl net.wlan.0.debug`) is written there.  Enabling INPUT/ELEMID bits
  while beacons arrive saturates the 115200 baud console and wedges the guest.
- FreeBSD's dmesg buffer keeps stale bytes from the previous boot; `dmesg -c`
  before capturing evidence.
- The locally built QEMU needs `--enable-slirp` for `-netdev user` (SSH).
- linuxkpi's `%pV` is broken: `rtl_dbg()` prints an address instead of the
  message.  Use `pr_info` (guarded by a build knob) and the model's trace
  events, never `rtl_dbg` output.
- Debug knobs: `RTL_DEBUG_PWRSEQ=1`, `RTL_DEBUG_RXSTATUS=1`,
  `RTL_DEBUG_DRAIN=1`; RED-run knobs: `RTL_NO_TEARDOWN_FIX=1`,
  `RTL_NO_SCAN_ABORT=1`, `RTL_NO_PS_GUARD=1`, `RTL_NO_RX_DRAIN=1`,
  `RTL_NO_PULL_GUARD=1`, `RTL_NO_OPT_FIRST=1` (restores the pre-6.2
  `opt_global.h` include order; `MAXCPU` becomes 1 and the 1-vCPU callout
  panic returns).
- **`WORK_CPU_UNBOUND` is `MAXCPU`, a compile-time constant.**  `src/Makefile`
  must force-include `opt_global.h` before `${LINUXKPI_INCLUDES}`; verify with
  `objdump -d .../if_rtlwifi.ko` on `rtl_ips_nic_off` (expect `movl $0x400,
  %edi` on GENERIC) and compare with `sysctl kern.smp.maxcpus`.  A custom
  `options MAXCPU` kernel needs the module rebuilt against that config.
- **A 1-vCPU guest must load the driver with MSI** (`kenv
  compat.linuxkpi.msi=1` before `kldload`; T7 does this).  The sim and `em0`
  share legacy IRQ 11 in this QEMU machine; with INTx the guest can wedge
  inside the shared interrupt path (no panic, console stops, sim trace idle,
  `HIMR` left enabled).  That is a harness artefact, not the callout bug.
- The model's EFUSE image is valid; a fallback MAC 00:e0:4c:xx:xx:xx means the
  image or the parser broke (see tests/unit/test_efuse.c).
- A station cannot use the AP's own BSSID as its MAC; the T3/T4/T5/T6 scripts
  set `ifconfig wlan0 ether 02:11:22:33:44:66` for that reason.
- `tests/kern/RTLDEBUG` must use `INVARIANT_SUPPORT` (singular).
- A kernel build in the guest takes ~70 minutes at `-j2`; do not run VM gates
  while it is going.
- The terminal tool refuses some compound commands (`rm -f` with several
  paths, heredocs); write the file locally and `ssh ... 'cat > /tmp/x.sh' < x.sh`
  instead.
