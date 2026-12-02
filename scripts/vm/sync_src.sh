#!/bin/sh
# Push the host-side src/ tree into the running FreeBSD VM (tar over ssh, no
# rsync needed in the guest) and optionally build.
#   sh scripts/vm/sync_src.sh            # sync only
#   sh scripts/vm/sync_src.sh build      # sync + make -j2
# The guest copy is /root/rtlwifi-oot/src (throwaway; the host tree is truth).
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GUEST=/root/rtlwifi-oot
SSH="ssh -p 2222 -i $ROOT/vm/ssh_key -o IdentitiesOnly=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 root@127.0.0.1"

tar -C "$ROOT" -cf - src | $SSH "mkdir -p $GUEST && tar -C $GUEST -xf -" 
echo "synced src/ -> $GUEST/src"

if [ "${1:-}" = "build" ]; then
  $SSH "cd $GUEST/src && make -j2 2>&1" | tail -${BUILD_TAIL:-80}
fi
