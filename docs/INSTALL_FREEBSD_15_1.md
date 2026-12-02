# First boot on physical RTL8723BE hardware — safe procedure

This document is for the **first run of `if_rtlwifi.ko` on a real RTL8723BE
card** (`10ec:b723`).  Everything in this tree has so far been tested only
against the QEMU device model (`sim/qemu/rtl8723be_sim.c`).  Treat the first
boot as an experiment on a machine you can recover.

Maturity warning: this is **advanced alpha**.  The unload path has a known,
occasional hang in `if_detach`'s network-epoch wait; a wedged unload cannot be
killed and needs a reboot.  Do not install this on a machine you cannot
physically reach.

## Changes in Phase 8 (2026-12-01)

Read this before the first scan; three of the four scripts print different
things than the Phase-7 bundle did.

- **`DEBUG` now defaults to 0.**  Bit 0 adds a post-switch `RF_CHNLBW`
  readback.  On the laptop that readback returned `0xb8` for channel 6 even
  though the switch had worked, and the old code "retried" the switch on that
  basis -- a second hardware write in the middle of a scan.  The readback is
  now advisory only (it is counted in `stats.chan_rb_ok/bad` and never
  writes).  Turn it on with `DEBUG=1` only when chasing a channel problem.
- **`03_wifi.sh` prints a five-line verdict on failure**: the exact
  `wpa_supplicant` reason, the target AP's `S:N`, `tx_auth`/`tx_assoc_req`/
  `tx_eapol`/`tx_ok`/`rx_probe_resp`, the driver's RSSI range and the module
  parameters that were actually applied.  No more hunting through files.
- **`03_wifi.sh` reports FAIL when `wlan0` has no IPv4 address.**  Phase 7
  could print PASS while the traffic left through the wired NIC; the ping is
  now source-bound to the DHCP address and the default route must belong to
  `wlan0`.
- **New counters** under `dev.rtlwifi.0.stats`: `rssi_last`, `rssi_min`,
  `rssi_max`, `rssi_from_agc`, `rssi_bad`, `phystatus_zero`, `chan_rb_ok`,
  `chan_rb_bad`, `modparam_ant_sel/swenc/ips/fwlps/msi`, and `tx_ok` now
  actually counts TX completions.
- **`01_test.sh` proves the kenv bridge end to end**: it compares each
  `dev.rtlwifi.0.stats.modparam_*` value with what you asked for on the
  command line (`ANT=`, `SWENC=`, `MSI=`), so a silently ignored tunable is a
  `FAIL` instead of a mystery.

## 0. Prerequisites

- FreeBSD 15.1-RELEASE (GENERIC), `uname -r` = `15.1-RELEASE` **or any patch
  level** (`15.1-RELEASE-p6` is what the Phase-7 hardware run used).  The
  module is patch-level independent; only the major/minor release and
  `kern.ident=GENERIC` must match.
- Matching kernel sources are **not** needed to load the module, only to build
  it.  Build it on the same 15.1 userland you will load it on.
- A **live USB** of the same release, and a backup of `/boot/loader.conf`,
  `/etc/rc.conf` and any working network configuration.
- The card must be visible: `pciconf -lv | grep -A2 10ec` shows
  `device = 'RTL8723BE PCIe Wireless Network Adapter'`.
- Keep the wired/onboard NIC working as the recovery path.  Do **not**
  configure `wlan0` as the only network interface on the first boot.

## 1. Never auto-load on the first boot

Do **not** put `if_rtlwifi_load="YES"` (or any `*_load="YES"` for this module)
in `/boot/loader.conf` before the card has been tested manually.  A panic in
`probe`/`attach` at boot time leaves the machine without a console and without
its previous network.

Add only the tunables (they do not load anything by themselves):

```
# /boot/loader.conf — tunables only, no *_load line
compat.linuxkpi.ips=0          # disable inactive power save
compat.linuxkpi.fwlps=0        # disable firmware LPS
compat.linuxkpi.aspm=0         # ASPM off
compat.linuxkpi.msi=1          # start with MSI; fall back to 0 only if MSI fails
debug.debugger_on_panic=0      # do not drop into DDB on a panic
```

`compat.linuxkpi.*` are the driver's `module_param_named()` values; they are
read **when the module loads**, so they must be in `loader.conf` (or set from a
root shell with `kenv` or `set` at the loader prompt) before `kldload`.  On the running system they
appear as read-only sysctls, e.g. `sysctl compat.linuxkpi.fwlps`.

## 2. Firmware

The driver requests `rtlwifi/rtl8723befw_36.bin` (and falls back to
`rtl8723befw.bin`).  Install the firmware package:

```sh
pkg install wifi-firmware-kmod
ls /boot/firmware/rtlwifi/rtl8723befw*.bin
```

If the files are elsewhere, copy them to `/boot/firmware/rtlwifi/` — that is
where FreeBSD's `firmware(9)`/linuxkpi `request_firmware()` looks.  A missing
image is reported in `dmesg` and the driver stays in firmware-less mode; it
does not panic.

## 2b. The Phase-7 bundle (recommended)

`packaging/freebsd-scripts/` contains four scripts meant to be copied to the
laptop together with `if_rtlwifi.ko` and `rtl8723befw_36.bin`
(`packaging/make_transfer_bundle.sh` assembles `~/rtl8723be-transfer/`):

| script | what it does |
|---|---|
| `01_test.sh` | verifies `SHA256SUMS`, accepts `15.1-RELEASE*`, requires `GENERIC` + `maxcpus=1024`, sets the loader tunables, loads, creates `wlan0`, sets `regdomain etsi country DE`, runs `SCANS` bounded scan passes, dumps `dev.rtlwifi.0.stats` into `report.txt` |
| `03_wifi.sh SSID PASS` | captures `wpa_supplicant -dd` (scan/auth/assoc/4-way), `dhclient -v`, `ifconfig`, gateway + 1.1.1.1 ping, TCP fetch, post-run counters |
| `02_unload.sh` | final counters, unload, `rtlwifi0: detached` check, sysctl-tree removal, wiphy-thread count |
| `04_save_to_usb.sh /dev/da0s1` | copies report/stats/wpa/dmesg + the module to a FAT32 stick, writes and re-verifies `SHA256SUMS` |

Knobs: `ANT=0/1/2` (antenna path), `SWENC=0/1` (software crypto),
`MSI=0/1`, `DEBUG=<bitmask>` (`1` = per-channel RF_CHNLBW readback + retry;
this is the only link the QEMU model cannot prove), `SCANS=<n>`.
A timed-out scan is reported as `WARN`, not hidden.

## 3. Build and load manually

```sh
cd src
make -j2                                   # must print no warnings; if_rtlwifi.ko
sudo kldload ./if_rtlwifi.ko
kldstat -n if_rtlwifi                      # must list the module
dmesg | tail -40                           # probe, EFUSE MAC, firmware download
```

Expected in `dmesg`: the PCI id `10ec:b723`, a MAC address that is **not**
`00:e0:4c:…` (that value means the EFUSE image was not parsed), and a firmware
download completion.  A failure here is a stop: collect `dmesg`, `pciconf -lv`,
`sysctl compat.linuxkpi` and unload.

**Build against the kernel you will load it on.**  linuxkpi's
`WORK_CPU_UNBOUND` is `MAXCPU`, a *compile-time* constant (GENERIC amd64:
1024).  Since Phase 6.2 `src/Makefile` force-includes `opt_global.h` before
anything that pulls in `<sys/param.h>`, so the module gets 1024 as well.  If
you boot a kernel built with a different `options MAXCPU`, rebuild the module
in that kernel's build context (`KERNBUILDDIR=/usr/obj/.../sys/<CONF>`, or copy
that kernel's `opt_global.h` into `src/`).  A mismatch makes
`queue_delayed_work()` treat the sentinel as a real CPU id and migrate a
callout to a CPU the kernel may not have — the 1-vCPU panic fixed in 6.2.
`tests/vm/t7_smp1_cycles.sh` compares the built module's constant with
`kern.smp.maxcpus` before it runs a single cycle.

## 4. Interface bring-up, one step at a time

```sh
sudo ifconfig wlan0 create wlandev rtlwifi0
sudo ifconfig wlan0 up
ifconfig wlan0 list scan          # the radio must see your AP
```

Then, and only then, associate.  Open network first:

```sh
sudo ifconfig wlan0 ssid <SSID>
```

WPA2 (the usual case):

```sh
sudo sysctl net.wlan.devices
# /etc/wpa_supplicant.conf with your network, then:
sudo wpa_supplicant -B -i wlan0 -c /etc/wpa_supplicant.conf
sudo dhclient wlan0
```

If association completes but no data passes, try software encryption before
changing anything else:

```sh
sudo ifconfig wlan0 swenc 1
```

Antenna selection: the 8723BE has two antenna paths and a known
antenna-misconfiguration problem.  If the link is up but the signal is
terrible, try the other selection **before** load (it is a module parameter):

```
compat.linuxkpi.ant_sel=1     # 0 = default/auto, 1 = main, 2 = aux
```

Reboot or unload/reload after changing it.

## 5. Teardown (the risky step)

Always destroy the VAP **before** unloading; the module does not own the
clone:

```sh
sudo ifconfig wlan0 destroy
sudo kldunload if_rtlwifi
```

Known defect: with traffic in flight the unload can hang in
`_if_delgroup_locked() -> NET_EPOCH_WAIT()` inside `ieee80211_vap_destroy()`.
The process is in D state, `timeout`/`kill -9` cannot stop it, and the machine
must be rebooted.  If that happens, capture the evidence before rebooting:

```sh
procstat -kk -a > /tmp/hang.txt
procstat -kk $(pgrep -x kldunload) >> /tmp/hang.txt
vmstat -i >> /tmp/hang.txt
```

## 6. If the machine panics

`debug.debugger_on_panic=0` keeps the machine from dropping into DDB.  On the
next boot collect `/var/crash/*` (or the serial console log) and
`dmesg -a`.  Remove the `compat.linuxkpi.*` lines from `/boot/loader.conf`
before trying again so the next boot is the stock kernel.

## 7. Rollback

1. Boot the live USB.
2. Mount the root filesystem, remove the `compat.linuxkpi.*` lines from
   `/boot/loader.conf`.
3. Remove `/boot/modules/if_rtlwifi.ko` (or `pkg delete rtl8723be-kmod`).
4. Reboot.  The stock kernel does not reference the module, so nothing else is
   needed.

## 8. Checklist (print this)

```
[ ] live USB + loader.conf/rc.conf backup
[ ] no *_load="YES" for if_rtlwifi
[ ] compat.linuxkpi.ips=0 fwlps=0 aspm=0 msi=0, debug.debugger_on_panic=0
[ ] firmware in /boot/firmware/rtlwifi/
[ ] kldload by hand, kldstat shows it, dmesg clean
[ ] ifconfig wlan0 create -> up -> scan
[ ] assoc (open, then WPA2), swenc=1 if needed
[ ] ant_sel=0/1/2 tried if RSSI is bad
[ ] ifconfig wlan0 destroy BEFORE kldunload
[ ] on hang: procstat -kk -a saved, then reboot
```
