# Realtek RTL8723BE Wi-Fi Driver for FreeBSD 15.1 (Out-of-Tree / LinuxKPI)

[![FreeBSD](https://img.shields.io/badge/FreeBSD-15.1--RELEASE%20(amd64)-AB2B28?logo=freebsd)](#1-prerequisites-and-compatibility)
[![Hardware](https://img.shields.io/badge/PCI%20ID-10ec%3Ab723%20(RTL8723BE)-0071C5)](#1-prerequisites-and-compatibility)
[![Status](https://img.shields.io/badge/Hardware%20Verified-WPA2%20%2B%20DHCP%20%2B%200%25%20Packet%20Loss-2EA44F)](#2-hardware-verification-and-technical-fixes)

An out-of-tree FreeBSD `linuxkpi` port of the Linux `rtlwifi` / `rtl8723be` PCIe Wi-Fi driver for **FreeBSD 15.1-RELEASE (`amd64`, `GENERIC`)**.

This driver brings real, stable 2.4 GHz Wi-Fi (multi-channel scanning, WPA2-Personal authentication, DHCP, and sustained internet traffic) to laptops equipped with the Realtek RTL8723BE (`10ec:b723`) PCIe controller.

---

## Table of Contents
1. [Prerequisites and Compatibility](#1-prerequisites-and-compatibility)
2. [Hardware Verification and Technical Fixes](#2-hardware-verification-and-technical-fixes)
3. [Repository Architecture & Directory Guide](#3-repository-architecture--directory-guide)
4. [Step 1: Prepare the USB Transfer Drive (Linux & Windows)](#4-step-1-prepare-the-usb-transfer-drive-linux--windows)
5. [Step 2: Copy the Driver Bundle into FreeBSD](#5-step-2-copy-the-driver-bundle-into-freebsd)
6. [Step 3: Load the Driver and Connect to Wi-Fi](#6-step-3-load-the-driver-and-connect-to-wi-fi)
   - [Method A: Automated Scripts (Recommended)](#method-a-automated-scripts-recommended)
   - [Method B: Manual CLI Setup (Without Scripts)](#method-b-manual-cli-setup-without-scripts)
7. [Step 4: Permanent Installation (Auto-Connect on Boot)](#7-step-4-permanent-installation-auto-connect-on-boot)
   - [Method A: Automatic Boot Connection (`loader.conf` + `rc.conf`)](#method-a-automatic-boot-connection-recommended)
   - [Method B: On-Demand Connection Script (No Boot Config Changes)](#method-b-on-demand-connection-without-modifying-boot-files)
8. [Step 5: Building from Source on FreeBSD](#8-step-5-building-from-source-on-freebsd)
9. [Troubleshooting Guide](#9-troubleshooting-guide)
10. [Live Driver Telemetry (`sysctl`)](#10-live-driver-telemetry-sysctl)
11. [Known Limitations and Upstream Kernel Issues](#11-known-limitations-and-upstream-kernel-issues)
12. [License & Third-Party Firmware Notice](#12-license--third-party-firmware-notice)
---

## 1. Prerequisites and Compatibility

| Requirement | Supported Value |
| :--- | :--- |
| **Wi-Fi Controller** | Realtek RTL8723BE PCIe (`vendor=0x10ec`, `device=0xb723`) |
| **Operating System** | FreeBSD `15.1-RELEASE` (any patch level, e.g. `-p0` through `-p6+`) |
| **Architecture & Kernel** | `amd64`, stock `GENERIC` kernel (`kern.smp.maxcpus = 1024`) |
| **Firmware Binary** | Uncompressed `rtl8723befw_36.bin` placed at `/boot/firmware/rtlwifi/rtl8723befw_36.bin` |
| **Privileges** | `root` shell (`#` prompt) |

> **Firmware Licensing Notice:** `rtl8723befw_36.bin` is proprietary Realtek firmware. It is **not** in the Git source repository and is **not** GPL-2.0. It ships only as a GitHub Release asset, next to its own verbatim licence `LICENCE.rtlwifi_firmware.txt`. You can equally obtain it from any Linux installation (`/lib/firmware/rtlwifi/rtl8723befw_36.bin`) or, on FreeBSD, with `pkg install wifi-firmware-kmod`. Read §12 before redistributing it.

> **Stability Notice:** Treat this driver as **Advanced Alpha**. Always test loading and connecting manually (Step 3) before adding `if_rtlwifi_load="YES"` to `/boot/loader.conf`.

### Verified Phase 8 Prebuilt Binary Checksum
```text
SHA256 (if_rtlwifi.ko) = 0be2a6e0cc58b663617c70099ad9d435c5bd03083cb1855f38a267491027aa26
```

---

## 2. Hardware Verification and Technical Fixes

Verified on physical hardware (ASUS laptop, Intel Celeron Bay Trail, Realtek RTL8723BE `10ec:b723`, FreeBSD `15.1-RELEASE-p6 GENERIC`):
- Clean `kldload` / `kldunload` with zero kernel panics.
- Firmware loading (`rtlwifi/rtl8723befw_36.bin`), EFUSE MAC address readout, and dedicated MSI interrupt assignment.
- Multi-channel 2.4 GHz scanning (channels 1–13 under ETSI/DE regulatory domain).
- Full WPA2-Personal 4-way handshake, DHCP lease acquisition, and sustained `ping 8.8.8.8` with **0.0% packet loss**.

### Key Engineering Fixes Included in This Port
1. **`MAXCPU=1024` ABI Alignment (`src/Makefile`):** Force-includes `opt_global.h` first so `WORK_CPU_UNBOUND` compiles as `1024` (`movl $0x400, %edi`) instead of `1`, preventing `callout_reset_sbt_on` panics on single-CPU / SMP transitions.
2. **RX Descriptor Length Accounting (`src/rtlwifi/pci.c`, `src/compat/rtlwifi_rxlen.h`):** RTL8723BE `PKT_LEN` counts only the 802.11 frame + FCS and excludes the 32-byte PHY driver-info header. Because FreeBSD `linuxkpi`'s `skb_pull()` reduces `skb->len` (unlike Linux's `skb_reserve()`), the driver now executes `skb_put(skb, pkt_len + pull_len)` followed by `skb_pull(skb, pull_len)`, eliminating 32-byte frame truncation and `short RX frame` drops.
3. **Unload Teardown Safety (`src/rtlwifi/base.c`, `src/rtlwifi/pci.c`):** Drains pending `tx_report->queue` entries via `rtl_drain_ack_queue()` before `ieee80211_unregister_hw()` so `linuxkpi_ieee80211_tx_status()` never dereferences freed `net80211` nodes during `kldunload`.
4. **RSSI / `MATCH_RSSI` & `linuxkpi` `int8_t` Overflow Fix (`src/compat/rtlwifi_rssi.h`, `src/rtlwifi/rtl8723be/trx.c`):**
   - FreeBSD `net80211` rejects any AP below `STA_RSSI_MIN` (`8 dB` above `-96 dBm`), causing endless scan loops with `tx_auth: 0`.
   - FreeBSD `linuxkpi` doubles `rssi` into a signed `int8_t c_rssi`, causing strong signals above `-32 dBm` (such as a nearby mobile hotspot) to wrap negative.
   - The driver now falls back to the per-path AGC gain whenever the aggregate OFDM PWDB byte decodes below the noise floor, and clamps published RSSI to the safe representable window `[-95, -33] dBm`.
5. **Non-Destructive Channel Readback & TX Accounting (`src/rtlwifi/core.c`, `phy.c`, `pci.c`):** Removed mid-scan retry writes on spurious `RF_CHNLBW` readbacks (`DEBUG=0` default) and wired `tx_ok` completion counters inside `_rtl_pci_tx_isr`.

---

## 3. Repository Architecture & Directory Guide

The project has two independent deliverables. `source-repo/` is the GPL-2.0
source tree that goes to GitHub. `release-assets/` is the prebuilt bundle that
goes to GitHub Releases and is **never** committed to the repository.

```text
source-repo/
├── src/                      the kernel module (compiled on FreeBSD, never here)
│   ├── Makefile              bsd.kmod.mk wrapper; force-includes opt_global.h (the MAXCPU rule)
│   ├── compat/               FreeBSD/linuxkpi glue + logic shared with the host tests
│   │   ├── rtlwifi_compat.[ch]    shims, module_param bridge, alloc_workqueue
│   │   ├── rtlwifi_diag.[ch]      dev.rtlwifi.0 sysctl tree (stats.*, debug)
│   │   ├── rtlwifi_rssi.h         RSSI decode + AGC fallback   (host-testable)
│   │   ├── rtlwifi_rxlen.h        RX descriptor length maths   (host-testable)
│   │   └── rtlwifi_bsd_values.h   constants pinned by T1.1
│   ├── rtlwifi/              ported rtlwifi core: base, core, pci, cam, efuse, ps, regd, stats, debug
│   │   ├── rtl8723be/        chip code: hw, phy, rf, trx, fw, dm, led, table, pwrseq
│   │   ├── rtl8723com/       routines shared by the 8723 family
│   │   └── btcoexist/        Bluetooth coexistence
├── sim/qemu/                 QEMU device model for 10ec:b723 (register file, DMA rings, AP)
├── tests/
│   ├── unit/                 T1: host tests — plain cc + sh, no VM, no FreeBSD headers
│   ├── vm/                   T2..T8: gate scripts that boot and drive a QEMU guest
│   ├── modules/hello_lkpi/   minimal module proving the build chain
│   └── kern/RTLDEBUG         kernel config used by the T4 gates
├── scripts/vm/               boot / ssh / snapshot / sync helpers for the guest
├── packaging/
│   ├── freebsd-scripts/      01_test.sh .. 04_save_to_usb.sh  (also shipped as release assets)
│   ├── Makefile              FreeBSD port skeleton (USES=kmod)
│   └── build_pkg.sh          builds a .pkg without a ports tree
├── docs/                     install guides (EN/FA), architecture, ledger, phase reports
├── research/                 sanitized evidence for every gate
├── LICENSE                   GPL-2.0
├── CONTRIBUTING.md           build, test and pull-request rules
├── CHANGELOG.md              release history
└── SECURITY.md               how to report a bug without leaking your network details
```

```text
release-assets/               GitHub Releases only — never in the Git tree
├── if_rtlwifi.ko               prebuilt module, 15.1-RELEASE GENERIC, amd64
├── rtl8723befw_36.bin          proprietary Realtek firmware (see §12)
├── LICENCE.rtlwifi_firmware.txt  verbatim upstream licence for that blob
├── 01_test.sh .. 04_save_to_usb.sh
├── SHA256SUMS                  FreeBSD format, verified with `sha256 -c SHA256SUMS`
└── README-RELEASE.md           release notes + licence compliance statement
```

**Why the split.** `source-repo/` is GPL-2.0 and holds only code that can be
licensed that way. The firmware blob and its licence live exclusively in
`release-assets/`, so the Git history never contains a proprietary binary.

**The porting path.** Linux `rtlwifi/rtl8723be` was copied into `src/rtlwifi/`
with as few edits as possible — 60 of 67 files are byte-identical to upstream at
`b6a9fa3`. Everything the port cannot shim lives in `src/compat/`; anything that
can be tested without a kernel was factored into headers so `tests/unit/` can
compile it natively.

## 4. Step 1: Prepare the USB Transfer Drive (Linux & Windows)

Format a USB flash drive as **FAT32** (`vfat` / `msdosfs`) so FreeBSD can mount it out of the box without extra packages. Ensure your bundle folder (`release-assets/`) contains:
- `if_rtlwifi.ko`
- `rtl8723befw_36.bin`
- `LICENCE.rtlwifi_firmware.txt` (the firmware's own licence — keep it beside the blob)
- `01_test.sh`, `02_unload.sh`, `03_wifi.sh`, `04_save_to_usb.sh`
- `SHA256SUMS`
- `README-RELEASE.md`

### Option 1A: Copy to USB on Linux (Using `sudo`)
1. Identify your USB partition (for example, `/dev/sdb1`):
   ```bash
   lsblk -o NAME,SIZE,FSTYPE,LABEL,MOUNTPOINT
   ```
2. Mount the USB drive, copy the bundle, verify the checksum, and unmount safely (replace `/dev/sdb1` with your actual partition):
   ```bash
   sudo mkdir -p /mnt/usb
   sudo mount /dev/sdb1 /mnt/usb
   sudo rm -rf /mnt/usb/rtl8723be-phase8
   sudo cp -r ./rtl8723be-phase8 /mnt/usb/rtl8723be-phase8
   sha256sum /mnt/usb/release-assets/if_rtlwifi.ko
   sync
   sudo umount /mnt/usb
   ```
   *Verification:* The `sha256sum` output must match `0be2a6e0cc58b663617c70099ad9d435c5bd03083cb1855f38a267491027aa26`.

### Option 1B: Copy to USB on Linux (Without `sudo` via `udisksctl`)
1. Mount the USB partition in user space:
   ```bash
   udisksctl mount -b /dev/sdb1
   ```
   Note the printed mount path (typically `/run/media/$USER/<LABEL>`).
2. Copy the bundle, verify the checksum, flush writes, and unmount:
   ```bash
   cp -r ./rtl8723be-phase8 /run/media/$USER/YOUR_USB_LABEL/
   sha256sum /run/media/$USER/YOUR_USB_LABEL/release-assets/if_rtlwifi.ko
   sync
   udisksctl unmount -b /dev/sdb1
   ```
   *Verification:* `udisksctl` prints `Unmounted /dev/sdb1.` with no errors.

### Option 1C: Copy to USB on Windows
1. Format the USB drive as **FAT32** and copy the `release-assets` folder to the root of the drive.
2. Open PowerShell and verify the binary hash (replace `E:` with your USB drive letter):
   ```powershell
   Get-FileHash E:\rtl8723be-phase8\if_rtlwifi.ko -Algorithm SHA256
   ```
3. Use **Safely Remove Hardware (Eject)** before unplugging the drive.

---

## 5. Step 2: Copy the Driver Bundle into FreeBSD

Boot into FreeBSD 15.1 and plug in the USB flash drive.

1. **Switch to the `root` user:**
   Check your prompt. If it ends with `%` or `$`, you are a regular user and must switch to `root`:
   ```sh
   su -
   ```
   *(If `su -` prints `su: Sorry`, your user is not in the `wheel` group. Run `exit` and log in directly as `root`.)*
   *Verification:* Your shell prompt must end with `#` (e.g., `root@host:~ #`).

2. **Identify the USB partition:**
   ```sh
   ls /dev/da*
   ```
   *Verification:* Look for your USB partition, usually `/dev/da0s1` (or `/dev/da0` / `/dev/da1s1`).

3. **Mount the FAT32 USB drive and copy the files locally:**
   *(Do not add a trailing slash `/` to `/dev/da0s1`.)*
   ```sh
   mount_msdosfs /dev/da0s1 /mnt
   mkdir -p /root/rtl8723be-p8
   cp -rf /mnt/release-assets/* /root/rtl8723be-release/
   umount /mnt
   ```
   *Verification:* Run `ls -lh /root/rtl8723be-release/` and confirm `if_rtlwifi.ko`, `rtl8723befw_36.bin`, `SHA256SUMS`, and `01_test.sh`–`04_save_to_usb.sh` are present. You can now safely unplug the USB drive.

---

## 6. Step 3: Load the Driver and Connect to Wi-Fi

### Method A: Automated Scripts (Recommended)

1. **Load the module, verify integrity, configure channels 1–13, and scan:**
   ```sh
   sh /root/rtl8723be-release/01_test.sh
   ```
   This script verifies `SHA256SUMS`, checks `15.1-RELEASE*` / `GENERIC` / `MAXCPU=1024`, installs the firmware into `/boot/firmware/rtlwifi/`, sets `kenv` tunables, confirms the module received every tunable via `sysctl`, creates `wlan0`, sets `regdomain etsi country DE`, and runs 3 bounded scan passes.
   *Verification:* Output ends with `=== TEST DONE ===`, and your target Wi-Fi SSID appears in the scan table with a valid `S:N` value (e.g., `-35:-96` to `-80:-96`, not `-96:-96`).

2. **Connect to a WPA2-Personal network:**
   ```sh
   sh /root/rtl8723be-release/03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
   ```
   *(For an open network with no password, omit the second argument: `sh /root/rtl8723be-release/03_wifi.sh "YOUR_OPEN_SSID"`.)*
   *Verification:* `ifconfig wlan0` shows `status: associated` with an assigned IPv4 address. If association fails, the script prints a 5-line diagnostic verdict directly on screen.

3. **Verify internet connectivity:**
   ```sh
   ping -c 4 8.8.8.8
   ```
   *Verification:* All 4 packets return with `0.0% packet loss`.

4. **Cleanly unload the driver (when finished testing or before retrying with different options):**
   ```sh
   sh /root/rtl8723be-release/02_unload.sh
   ```
   *Verification:* Output prints `ok   rtlwifi0: detached` and `ok   sysctl tree removed`.

5. **Optional — Save all logs and telemetry back to a FAT32 USB drive:**
   ```sh
   sh /root/rtl8723be-release/04_save_to_usb.sh /dev/da0s1
   ```
   *Verification:* Output confirms `report.txt`, `wpa.log`, `dmesg.txt`, and `SHA256SUMS` were written and verified on the USB stick.

---

### Method B: Manual CLI Setup (Without Scripts)

Use this method if you prefer full manual control over each command:

1. **Install the firmware binary:**
   ```sh
   mkdir -p /boot/firmware/rtlwifi
   cp /root/rtl8723be-release/rtl8723befw_36.bin /boot/firmware/rtlwifi/rtl8723befw_36.bin
   ```

2. **Set required `linuxkpi` tunables before loading the module:**
   ```sh
   kenv compat.linuxkpi.ips=0
   kenv compat.linuxkpi.fwlps=0
   kenv compat.linuxkpi.aspm=0
   kenv compat.linuxkpi.msi=1
   kenv compat.linuxkpi.ant_sel=0
   kenv compat.linuxkpi.swenc=0
   ```

3. **Load the driver and bring up `wlan0`:**
   ```sh
   kldload /root/rtl8723be-release/if_rtlwifi.ko
   ifconfig wlan0 create wlandev rtlwifi0
   ifconfig wlan0 regdomain etsi country DE up
   ```
   *Verification:* Run `dmesg | tail -15` and confirm `successfully loaded firmware image 'rtlwifi/rtl8723befw_36.bin'` and `wireless switch is on`.

4. **Scan for networks:**
   ```sh
   timeout 20 ifconfig wlan0 scan
   ifconfig wlan0 list scan
   ```
   *Verification:* Nearby 2.4 GHz SSIDs appear in the scan table.

5. **Create a `wpa_supplicant` configuration and authenticate:**
   ```sh
   cat <<'EOF' > /tmp/wpa_manual.conf
   ctrl_interface=/var/run/wpa_supplicant
   ctrl_interface_group=wheel
   ap_scan=1

   network={
       ssid="YOUR_WIFI_SSID"
       psk="YOUR_WIFI_PASSWORD"
       key_mgmt=WPA-PSK
       proto=RSN
       pairwise=CCMP
       group=CCMP
       ieee80211w=0
   }
   EOF
   chmod 600 /tmp/wpa_manual.conf
   wpa_supplicant -i wlan0 -c /tmp/wpa_manual.conf > /tmp/wpa.log 2>&1 &
   ```

6. **Request an IP address via DHCP and test connectivity:**
   ```sh
   sleep 5
   dhclient wlan0
   ifconfig wlan0
   ping -c 4 8.8.8.8
   ```
   *Verification:* `ifconfig wlan0` shows `status: associated` and an `inet` address, and `ping` reports `0.0% packet loss`.

---

## 7. Step 4: Permanent Installation (Auto-Connect on Boot)

Only perform this section **after** confirming that Step 3 works cleanly on your hardware.

### Method A: Automatic Boot Connection (Recommended)

1. **Install the kernel module and firmware into standard system directories:**
   ```sh
   cp /root/rtl8723be-release/if_rtlwifi.ko /boot/modules/if_rtlwifi.ko
   chmod 555 /boot/modules/if_rtlwifi.ko
   mkdir -p /boot/firmware/rtlwifi
   cp /root/rtl8723be-release/rtl8723befw_36.bin /boot/firmware/rtlwifi/rtl8723befw_36.bin
   ```

2. **Configure `/boot/loader.conf`:**
   *(If your laptop required `ANT=1`, `ANT=2`, `SWENC=1`, or `MSI=0` during testing, adjust those values below.)*
   ```sh
   cat <<'EOF' >> /boot/loader.conf
   if_rtlwifi_load="YES"
   compat.linuxkpi.ips="0"
   compat.linuxkpi.fwlps="0"
   compat.linuxkpi.aspm="0"
   compat.linuxkpi.msi="1"
   compat.linuxkpi.ant_sel="0"
   compat.linuxkpi.swenc="0"
   EOF
   ```

3. **Save your Wi-Fi credentials in `/etc/wpa_supplicant.conf`:**
   ```sh
   cat <<'EOF' > /etc/wpa_supplicant.conf
   ctrl_interface=/var/run/wpa_supplicant
   ctrl_interface_group=wheel
   ap_scan=1

   network={
       ssid="YOUR_WIFI_SSID"
       psk="YOUR_WIFI_PASSWORD"
       key_mgmt=WPA-PSK
       proto=RSN
       pairwise=CCMP
       group=CCMP
       ieee80211w=0
   }
   EOF
   chmod 600 /etc/wpa_supplicant.conf
   ```

4. **Enable automatic `wlan0` creation and DHCP in `/etc/rc.conf`:**
   ```sh
   sysrc wlans_rtlwifi0="wlan0"
   sysrc create_args_wlan0="regdomain etsi country DE"
   sysrc ifconfig_wlan0="WPA DHCP"
   ```
   > Using `WPA DHCP` (instead of `SYNCDHCP`) ensures FreeBSD boots normally even if your router or hotspot is turned off, and connects automatically once the network becomes available.

5. **Reboot and verify:**
   ```sh
   reboot
   ```
   After logging back in, run `ifconfig wlan0` and `ping -c 3 8.8.8.8` to confirm automatic connection.

### Method B: On-Demand Connection Without Modifying Boot Files

If you prefer to keep `/boot/loader.conf` untouched (e.g., to avoid any boot-time module loading risk), leave the files in `/root/rtl8723be-release/` and run these two commands whenever you need Wi-Fi after booting:
```sh
sh /root/rtl8723be-release/01_test.sh
sh /root/rtl8723be-release/03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
```

---

## 8. Step 5: Building from Source on FreeBSD

If you run a custom kernel or a different FreeBSD 15.x release, build the module directly inside FreeBSD with `/usr/src` installed:

1. **Ensure FreeBSD kernel sources match your running kernel (`uname -r`):**
   ```sh
   ls /usr/src/sys/conf/Makefile.amd64
   ```
2. **Build `if_rtlwifi.ko`:**
   ```sh
   cd source-repo/src
   make clean
   make -j2 KERNBUILDDIR=/usr/obj/usr/src/amd64.amd64/sys/GENERIC
   ```
   *(If `/usr/obj/.../GENERIC` does not exist, ensure `opt_global.h` matches `sysctl -n kern.smp.maxcpus` before building.)*
3. **Verify zero errors and `MAXCPU=1024` inside the binary:**
   ```sh
   ls -lh if_rtlwifi.ko
   sha256 if_rtlwifi.ko
   objdump -d if_rtlwifi.ko | grep -c '\$0x400,'
   ```
   *Verification:* `if_rtlwifi.ko` exists, and `objdump` shows multiple `$0x400` (`1024`) immediates matching `kern.smp.maxcpus`.

---

## 9. Troubleshooting Guide

### Weak Signal on Single-Antenna Laptops (ASUS / HP)
Many laptops with RTL8723BE only wire one physical antenna to either port 1 or port 2. Test both antenna selections:
```sh
sh /root/rtl8723be-release/02_unload.sh
ANT=1 sh /root/rtl8723be-release/01_test.sh
sh /root/rtl8723be-release/03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
```
If signal strength (`S:N`) does not improve, repeat with `ANT=2`. Keep whichever value gives the stronger RSSI (e.g., `-40:-96` to `-65:-96`) and set `compat.linuxkpi.ant_sel` accordingly in `/boot/loader.conf`.

### Association Hangs During WPA2 4-Way Handshake
Bypass hardware encryption by enabling software crypto (`SWENC=1`):
```sh
sh /root/rtl8723be-release/02_unload.sh
SWENC=1 sh /root/rtl8723be-release/01_test.sh
sh /root/rtl8723be-release/03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
```

### MSI Interrupt Failure or System Freeze
Fall back to legacy INTx interrupts (`MSI=0`):
```sh
sh /root/rtl8723be-release/02_unload.sh
MSI=0 sh /root/rtl8723be-release/01_test.sh
```

### Mobile Hotspot (Android 14/15) Appears in Scan but Fails to Associate
- Set the phone hotspot band explicitly to **2.4 GHz** (RTL8723BE does not support 5 GHz).
- Set hotspot security to **WPA2-Personal** (not WPA3-Only, as FreeBSD 15.1 `net80211` lacks full native SAE/PMF support).
- Inspect the 5-line verdict printed by `03_wifi.sh` and the full log at `/root/rtl8723be-test/wpa.log`.

### `ping 8.8.8.8` Works, Yet `03_wifi.sh` Prints `WIFI TEST FAIL`
`03_wifi.sh` checks both DHCP IPv4 assignment and default gateway ping from `netstat -rn -f inet`. Some phone hotspots block ICMP to the gateway IP or format the route differently. If `ifconfig wlan0` shows `status: associated` with an IPv4 address and `ping -c 4 8.8.8.8` succeeds with `0.0% packet loss`, your Wi-Fi connection is fully operational.

### `mount_msdosfs: Operation not permitted`
You are running as a non-root user (`%` prompt). Switch to `root` (`su -` or direct `root` login) and ensure there is no trailing `/` on `/dev/da0s1`.

### Channels 12 and 13 Not Visible
Ensure regulatory domain is configured for ETSI/DE (`ifconfig wlan0 regdomain etsi country DE up`), which `01_test.sh` applies automatically.

---

## 10. Live Driver Telemetry (`sysctl`)

All driver diagnostics are exposed lock-free under `dev.rtlwifi.0`:
```sh
sysctl dev.rtlwifi.0.stats
```
Key diagnostic counters:
- **Loaded tunables:** `modparam_ant_sel`, `modparam_swenc`, `modparam_msi`, `modparam_ips`, `modparam_fwlps` (proves `kenv` values reached the driver).
- **RSSI health:** `rssi_last`, `rssi_min`, `rssi_max`, `rssi_from_agc`, `rssi_bad`, `phystatus_zero`.
- **TX / Auth pipeline:** `tx_probe_req`, `tx_auth`, `tx_assoc_req`, `tx_eapol`, `tx_data`, `tx_ok`, `tx_dma_err`.
- **RX pipeline:** `rx_beacon`, `rx_probe_resp`, `rx_auth`, `rx_assoc_resp`, `rx_short`, `rx_crc`, `rx_icv`.
- **Channel switching:** `chan_cfg`, `chan_sw`, `chan_req`, `chan_hw`, `chan_rb_ok`, `chan_rb_bad`.
- **Reset counters before a new test:**
  ```sh
  sysctl dev.rtlwifi.0.stats.reset=1
  ```
- **Optional verbose channel readback logging (off by default):**
  ```sh
  sysctl dev.rtlwifi.0.debug=1
  ```

---

## 11. Known Limitations and Upstream Kernel Issues

1. **Upstream `linuxkpi` `wiphy` Thread Leak:** Each `kldload`/`kldunload` cycle leaves one `rtlwifi0` workqueue thread allocated by `linux_80211.c` in FreeBSD 15.1. This cannot be fixed from an out-of-tree module and has no impact under normal usage (loading once at boot).
2. **Rare `epoch_wait` Unload Hang:** Repeated rapid `kldunload` loops on FreeBSD `net80211` can occasionally block inside `if_detach` network-epoch wait, requiring a reboot.
3. **Upstream `linuxkpi` `int8_t c_rssi` Wrap:** Signals stronger than `-32 dBm` wrap negative inside `linuxkpi` (`net80211/_ieee80211.h`). This driver works around the kernel bug by clamping published RSSI to `-33 dBm`.

---

## 12. License & Third-Party Firmware Notice

### 12.1 This project: GPL-2.0

The driver source in `src/`, the simulator in `sim/` and the tests in `tests/`
are distributed under the **GNU General Public License, version 2** (see
`LICENSE`), matching the `LICENSE= GPLv2` declaration in `src/Makefile`. The
port is derived from the Linux kernel `rtlwifi` driver, which is GPL-2.0.

### 12.2 Firmware is proprietary and is NOT in this repository

`rtl8723befw_36.bin` is proprietary firmware owned by Realtek Semiconductor
Corporation. It is **not** part of this Git repository, is **not** covered by
the GPL, and is **not** built by `src/Makefile`. It is distributed only as a
GitHub Release asset, together with its own licence text
`LICENCE.rtlwifi_firmware.txt`, which sits in the same directory.

If you build from source you do not need this repository to obtain it: install
it on FreeBSD with `pkg install wifi-firmware-kmod`, or copy it from any Linux
`linux-firmware` installation (`/lib/firmware/rtlwifi/rtl8723befw_36.bin`).

```
SHA256 (rtl8723befw_36.bin) = adba42ade555a5e4383373b76706443f27bf0f006fbc296a640c7155192febf2
SHA256 (LICENCE.rtlwifi_firmware.txt) = a61351665b4f264f6c631364f85b907d8f8f41f8b369533ef4021765f9f3b62e
```

The binary is redistributed **unmodified**. Its hash above is byte-identical to
`rtlwifi/rtl8723befw_36.bin` in upstream `linux-firmware`, whose `WHENCE` entry
reads:

```text
Driver: rtl8723be - Realtek 802.11n WLAN driver for RTL8723BE

Info: From Vendor's realtek/rtlwifi_linux_mac80211_0019.0320.2014V628 driver
File: rtlwifi/rtl8723befw.bin
Info: Update to version 36 - Sent by Realtek
File: rtlwifi/rtl8723befw_36.bin

Licence: Redistributable. See LICENCE.rtlwifi_firmware.txt for details.
SPDX-License-Identifier: LicenseRef-LICENCE.rtlwifi_firmware.txt
```

### 12.3 Non-endorsement

This is an **independent, unofficial community port**. It is **not affiliated
with, sponsored by, or endorsed by Realtek Semiconductor Corporation**. The
name "Realtek", "RTL8723BE" and the Realtek marks are used only to describe
hardware compatibility, as required for the driver to identify the device it
supports. Neither the name of Realtek Semiconductor Corporation nor the names
of its suppliers may be used to endorse or promote products derived from this
software without specific prior written permission.

### 12.4 No reverse engineering

The firmware is redistributed as a black box. **No reverse engineering,
decompilation, or disassembly of `rtl8723befw_36.bin` is permitted** by its
licence, and none was performed: the driver loads the blob with
`request_firmware()` and treats it as opaque. Portions of the driver source
were derived from Realtek's own published Linux driver, which is a different
artefact released under the GPL.

### 12.5 Limited patent licence and OSI-approved operating systems

Realtek grants a world-wide, royalty-free, non-exclusive patent licence to
make, use, import, offer to sell and sell the firmware **solely** to the extent
necessary to use it alone or in combination with an operating system licensed
under an approved Open Source Initiative licence. **FreeBSD qualifies**: it is
released under the BSD-2-Clause licence, which is OSI-approved. No patent
licence is granted for any other combination, and **no hardware is licensed
hereunder**.

### 12.6 Copyright notice and full disclaimer (as required for redistribution)

```text
Copyright (c) 2010, Realtek Semiconductor Corporation
All rights reserved.

Redistribution.  Redistribution and use in binary form, without
modification, are permitted provided that the following conditions are
met:

* Redistributions must reproduce the above copyright notice and the
  following disclaimer in the documentation and/or other materials
  provided with the distribution.
* Neither the name of Realtek Semiconductor Corporation nor the names of its
  suppliers may be used to endorse or promote products derived from this
  software without specific prior written permission.
* No reverse engineering, decompilation, or disassembly of this software
  is permitted.

Limited patent license. Realtek Semiconductor Corporation grants a world-wide,
royalty-free, non-exclusive license under patents it now or hereafter
owns or controls to make, have made, use, import, offer to sell and
sell ("Utilize") this software, but solely to the extent that any
such patent is necessary to Utilize the software alone, or in
combination with an operating system licensed under an approved Open
Source license as listed by the Open Source Initiative at
http://opensource.org/licenses.  The patent license shall not apply to
any other combinations which include this software.  No hardware per
se is licensed hereunder.

DISCLAIMER.  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND
CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING,
BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE
USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH
DAMAGE.
```

Attribution for the ported source is retained in each file's SPDX header
(`Copyright(c) 2009-2012  Realtek Corporation`, `GPL-2.0`), and the upstream
kernel authors are credited in the file headers exactly as they are in Linux.
