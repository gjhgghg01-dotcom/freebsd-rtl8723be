#!/bin/sh
# Internal qcow2 snapshots (crash-consistent; run while VM is stopped unless
# you accept inconsistent state). Usage:
#   sh scripts/vm/snapshot.sh create <name>
#   sh scripts/vm/snapshot.sh list
#   sh scripts/vm/snapshot.sh revert <name>
#   sh scripts/vm/snapshot.sh delete <name>
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
DISK="$ROOT/vm/freebsd.qcow2"
cmd="$1"; name="${2:-}"
case "$cmd" in
  create)  exec qemu-img snapshot -c "$name" "$DISK" ;;
  list)    exec qemu-img snapshot -l "$DISK" ;;
  revert)  exec qemu-img snapshot -a "$name" "$DISK" ;;
  delete)  exec qemu-img snapshot -d "$name" "$DISK" ;;
  *) echo "usage: $0 {create|list|revert|delete} [name]" >&2; exit 2 ;;
esac
