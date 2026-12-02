# Security Policy

This is an out-of-tree kernel module. A bug here runs in kernel context, so
crashes and memory-safety problems are security issues, not just stability
issues.

## Supported versions

| Version | Supported |
|---|---|
| `0.2.x` (branch `main`) | yes |
| anything older | no — rebuild from `main` |

Only FreeBSD `15.1-RELEASE` (any patch level) on `amd64` with the stock
`GENERIC` kernel is supported. Reports from other versions are welcome but
cannot be treated as regressions.

## What counts as a security issue

- A kernel panic, fault or hang reachable from a received frame, a scan, an
  association, or `kldunload`.
- Out-of-bounds access, use-after-free, double-free, or an unbalanced
  epoch/lock in `src/`.
- A path where the driver writes to a register outside its documented contract
  in a way the device can trigger.
- Anything that lets an adjacent 802.11 transmitter influence the host beyond
  normal frame processing.

Ordinary bugs (wrong RSSI, a scan that misses an AP, a failed association) are
**not** security issues — open a normal issue for those.

## Reporting

**Do not open a public issue for a suspected security bug.** Instead e-mail the
maintainer listed in `packaging/Makefile`, or use GitHub's private
"Report a vulnerability" flow (Security → Advisories) once the repository is
public.

Include:

- `uname -a`, and `sysctl kern.ident kern.smp.maxcpus`
- the module hash: `sha256 if_rtlwifi.ko`
- the exact command sequence that triggers it
- `dmesg` output around the fault, and `procstat -kk <pid>` if it hangs
- whether `INVARIANTS` / `WITNESS` was enabled (`tests/kern/RTLDEBUG`)

You will get an acknowledgement within a few days. Please give a reasonable
window for a fix before publishing details.

## Scrub your logs before you send them

A `dmesg`, `wpa_supplicant` log, `report.txt`, `dhclient.leases` or
`ifconfig` dump contains **your** network details. Before attaching anything:

| Remove | Why |
|---|---|
| **SSIDs** | your home and phone hotspot names are personally identifying |
| **PSK / password** | `wpa_supplicant -dd` prints the 4-way handshake material; never send a raw log containing a `psk=` line |
| **MAC / BSSID** | the station MAC is burned into your card; neighbour BSSIDs are other people's devices |
| **IP addresses and gateway** | your LAN layout |
| **hostname and `/root` paths** | who and where you are |

Practical minimum:

```sh
# keep the driver lines, drop the identity
dmesg | grep -i rtlwifi | sed -E 's/([0-9a-f]{2}:){5}[0-9a-f]{2}/02:00:00:00:00:01/g'
```

Replace SSIDs with `TEST_AP` and `Neighbor_AP_1..n`, and MACs with
`02:00:00:00:00:01` onwards (locally administered). The project's own evidence
files under `research/` were sanitized exactly this way — match that style.

If you are unsure, send the report with the log replaced by the *shape* of the
failure (which counter was zero, which call path) and offer the log privately.

## Scope

In scope: this repository's `src/`, `sim/`, `tests/`, `scripts/` and
`packaging/`.

Out of scope: bugs in FreeBSD's `linuxkpi`, `net80211` or the firmware blob
itself. The known `linuxkpi` issues are listed in `README.md` §11 and
`CHANGELOG.md`; they cannot be fixed from an out-of-tree module. Report those
upstream to the FreeBSD project.
