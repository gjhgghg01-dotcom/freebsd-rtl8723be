#!/bin/sh
# SSH into the FreeBSD 15.1 VM with the project key (boot.sh must be running:
# hostfwd 2222->22). Usage: sh scripts/vm/ssh.sh [command...]
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
exec ssh -p 2222 \
  -i "$ROOT/vm/ssh_key" \
  -o IdentitiesOnly=yes \
  -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
  -o ConnectTimeout=10 \
  root@127.0.0.1 "$@"
