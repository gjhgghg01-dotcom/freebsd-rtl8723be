# Contributing

Thanks for taking the time to work on this driver. It is an out-of-tree
FreeBSD `linuxkpi` module, so the rules are a little different from a normal
userland project: the code is compiled by the FreeBSD kernel build system, and
half of the test suite needs a virtual machine.

Read §3 of [`README.md`](README.md) first — it maps every directory. This file
covers how to build, how to test, and what a pull request must contain.

## 1. What lives where

| Path | What it is | Do you build it on Linux? |
|---|---|---|
| `src/` | the kernel module: `rtlwifi` core + `rtl8723be` + `btcoexist` + PCI glue | no — FreeBSD only |
| `src/compat/` | linuxkpi shims, the `module_param` bridge, the diag sysctls, and the pure headers the host tests compile | partly (headers only) |
| `sim/qemu/` | a register-level QEMU device model for `10ec:b723` | yes, inside a QEMU clone |
| `tests/unit/` | T1: host tests, plain `cc` + `sh`, no VM, no FreeBSD headers | **yes** |
| `tests/vm/` | T2–T8: gate scripts that boot a guest and drive it over SSH | they *run* from Linux, the guest is FreeBSD |
| `tests/modules/hello_lkpi/` | minimal module that proves the OOT build chain | inside the guest |
| `tests/kern/RTLDEBUG` | kernel config for the T4 gates (`INVARIANT_SUPPORT`) | inside the guest |
| `scripts/vm/` | boot / ssh / snapshot / sync helpers | from Linux |
| `packaging/` | FreeBSD port skeleton, `.pkg` builder, and `freebsd-scripts/01..04` | inside the guest |
| `docs/` | install guides (EN/FA), architecture, ledger, phase reports | n/a |
| `research/` | evidence file for every gate claim | n/a |

**Do not** add a build system that compiles `src/` on Linux. `src/Makefile`
needs `bsd.kmod.mk`, the kernel headers and `opt_global.h`; a host `make` there
is expected to fail.

## 2. Host unit tests (run these first — they take seconds)

```sh
sh tests/unit/run.sh            # T1: 7 suites, must print "T1 GREEN"
sh tests/unit/evidence_audit.sh # every file the docs cite must exist
sh -n packaging/freebsd-scripts/*.sh
sh -n tests/vm/*.sh scripts/vm/*.sh
```

`tests/unit/run.sh` compiles six standalone C programs with the system `cc`
and runs three shell checkers. It needs no VM, no network and no FreeBSD
headers. If it fails, nothing else is worth running.

When you change a constant that both the driver and a test depend on, put it in
one includable header under `src/compat/` and assert it from the test — that is
why `rtlwifi_rssi.h`, `rtlwifi_rxlen.h` and `rtlwifi_bsd_values.h` exist.

## 3. Building on FreeBSD 15.1

Build **inside** a FreeBSD 15.1-RELEASE machine or VM with kernel sources
matching `uname -r`:

```sh
cd src
make clean
make -j2 KERNBUILDDIR=/usr/obj/usr/src/amd64.amd64/sys/GENERIC
```

Rules that will bite you:

- **`MAXCPU=1024`.** `WORK_CPU_UNBOUND` is a compile-time `MAXCPU`. `src/Makefile`
  force-includes `opt_global.h` **before** `${LINUXKPI_INCLUDES}`, because
  linuxkpi's `kconfig.h` pulls in `<sys/param.h>` and freezes `MAXCPU` at the
  `!SMP` default of 1. If the module and the kernel disagree, `queue_delayed_work()`
  passes `cpu=1`, the kernel treats it as a real CPU and `callout_cc_add()`
  dereferences a zeroed DPCPU entry. Verify with:

  ```sh
  objdump -d if_rtlwifi.ko | grep -c '\$0x400,'
  ```

  The count must be non-zero and must match `sysctl -n kern.smp.maxcpus`.

- **`-Werror` is on.** A clean build prints zero warnings. `WERROR=` in your
  own Makefile will not turn it off — `sys/conf/kmod.mk` owns that variable.

- **`bmake` does not track `CFLAGS`.** After building with a knob
  (`make RTL_NO_RSSI_FIX=1`) a plain `make` reuses the objects, so a RED/GREEN
  pair silently compares the same binary. Run `make clean` between variants.

- **Check the artefact, not the exit status.** `bmake` has been seen returning 0
  while printing a `-Werror` error and leaving no `.ko`.

## 4. QEMU gates (T2–T8)

The gate scripts live in `tests/vm/`. They boot the guest themselves, build
what they load, and write their own evidence file — nothing may depend on state
a previous gate left behind.

```sh
sh tests/vm/t3_e2e.sh          # scan + assoc + ping against the device model
sh tests/vm/t8_rssi.sh         # the RSSI / MATCH_RSSI regression
```

Requirements: a QEMU built with `--enable-slirp` (see `sim/qemu/README.md`), a
FreeBSD 15.1 image, and the guest reachable on port 2222.

House rules learned the hard way:

- Bound every blocking guest step (`timeout 20 kldunload`, kill a background
  scan after unload). A process in **D** state cannot be killed by `timeout` —
  use `procstat -kk <pid>` to get the kernel stack.
- Never `pkill -f qemu...`; the pattern matches the shell's own command line.
  Use `pgrep -x qemu-system-x86` + `kill`.
- Revert to a base snapshot and re-run from zero before claiming a teardown fix.
  30 clean cycles is not proof; 100 is the current bar.

## 5. Pull request rules

1. **No proprietary blobs.** Never commit `rtl8723befw*.bin`, any `.ko`, or any
   firmware image. The binary and its licence belong in `release-assets/`
   (GitHub Releases), never in the Git tree.
2. **No personal data.** No real SSIDs, no real MAC/BSSID addresses, no Wi-Fi
   passwords, no `/home/<user>` paths, no hostnames. Use the placeholders the
   tree already uses: `TEST_AP`, `YOUR_WIFI_SSID`, `YOUR_WIFI_PASSWORD`,
   `Neighbor_AP_n`, and locally-administered MACs (`02:...`). If you paste a
   `dmesg` or `wpa_supplicant` log, scrub it first — it contains your MAC.
3. **`-Werror` clean.** State the compiler and kernel you built with in the PR
   description.
4. **Tests.** `sh tests/unit/run.sh` must be green. If you change the data path,
   also run the relevant `tests/vm/` gate and attach the evidence file.
5. **Evidence over assertion.** A claim in a doc or commit message needs a file
   under `research/` or a command in the PR that reproduces it. "Works on my
   machine" is not evidence.
6. **One logical change per commit.** Porting fixes and doc fixes do not share a
   commit.

## 6. Reporting a bug

Open an issue with: FreeBSD version (`uname -a`), `sysctl kern.ident
kern.smp.maxcpus`, the module hash (`sha256 if_rtlwifi.ko`), and the relevant
`dmesg` lines. **Scrub SSIDs, PSKs and MAC addresses before pasting** — see
[`SECURITY.md`](SECURITY.md).

## 7. Licence

By contributing you agree that your changes are licensed under GPL-2.0, the
licence already declared in `src/Makefile` and shipped in `LICENSE`. You must
have the right to submit the code you send.
