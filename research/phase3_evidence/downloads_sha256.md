# Phase 3 evidence — downloads + SHA256 verification (2026-11-24)

## Files (vm/downloads/, gitignored)

| File | Size (bytes) | Official source | SHA256 | Result |
|---|---|---|---|---|
| FreeBSD-15.1-RELEASE-amd64-ufs.qcow2.xz | 664,540,212 | HEAD Content-Length == exact | 25ad16e9d0c037f40a43c6f3c474b5c1ba62eaf9204dbd7f034fdbffe2c3dae5 | MATCH vs CHECKSUM.SHA256 (VM-IMAGES Latest) |
| src.txz | 253,039,000 | HEAD Content-Length == exact | cf5762da53fd52e1eaf0f9ceee9bf58cbe314c821031d0d9ffa76823185a89e1 | MATCH vs MANIFEST.txt (releases/amd64/15.1-RELEASE/MANIFEST) |
| CHECKSUM.VM.txt | 1442 | download.freebsd.org/releases/VM-IMAGES/15.1-RELEASE/amd64/Latest/CHECKSUM.SHA256 | - | saved |
| MANIFEST.txt | 1044 | download.freebsd.org/releases/amd64/15.1-RELEASE/MANIFEST | - | saved |

Total downloaded: ~875 MB (under the user's ~1 GB approval threshold; resumable
curl -L -C - used; download.freebsd.org direct, no mirror fallback needed).

## Sizes measured BEFORE download (curl -sIL Content-Length)

- ufs.qcow2.xz: 664,540,212 (~634 MB)
- BASIC-CLOUDINIT-ufs.qcow2.xz: 664,729,340 (~634 MB) — not used (plain image chosen)
- src.txz: 253,039,000 (~241 MB)

## Notes

- releases/amd64/15.1-RELEASE/ has NO CHECKSUM.SHA256 file (404); official
  hashes come from MANIFEST (verified above).
- Official VM-IMAGES Latest dir contains: ufs/zfs/raw/vhd/vmdk variants +
  BASIC-CLOUDINIT ufs/zfs (dir listing saved in session transcript).
