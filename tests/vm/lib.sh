#!/bin/sh
# Shared helpers for the VM gate scripts.  Source it:
#   . "$(dirname "$0")/lib.sh"
#
# Every gate script must be runnable on a reverted snapshot: the guest has no
# /root state after a revert, so scripts that build must rebuild first
# (SYNC=1 by default here).
set -u
# Resolve the project root: gate scripts live in tests/vm/, but this file is
# also sourced from an interactive shell where $0 is not a path we can use.
if [ -n "${PROJECT_ROOT:-}" ]; then
	ROOT="$PROJECT_ROOT"
elif [ -f "$(dirname "$0" 2>/dev/null)/../../docs/LEDGER.md" ]; then
	ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
elif [ -f "$PWD/docs/LEDGER.md" ]; then
	ROOT="$PWD"
else
	echo "lib.sh: cannot locate the project root (set PROJECT_ROOT)" >&2
	exit 1
fi
QEMU="${QEMU:-$ROOT/clones/qemu/build/qemu-system-x86_64}"
EVID="$ROOT/research/phase5_evidence"
TRACE="$ROOT/vm/run/trace.log"
CONSOLE="$ROOT/vm/run/console.log"

guest() {
	# The ssh options are spelled out here on purpose.  Keeping them in a
	# shared string and relying on word splitting (`ssh $SSH_OPTS ...`)
	# breaks when the variable comes back from an exported shell snapshot:
	# `-p` then receives the whole string and ssh dies with
	# `Bad port ' 2222 -i ...'` (seen in two background jobs).
	ssh -p 2222 -i "$ROOT/vm/ssh_key" \
	    -o IdentitiesOnly=yes \
	    -o StrictHostKeyChecking=no \
	    -o UserKnownHostsFile=/dev/null \
	    -o ConnectTimeout=8 \
	    root@127.0.0.1 "$@"
}

wait_ssh() {	# $1 = tries (default 150), 2 s each -- an INVARIANTS+WITNESS
		# kernel boots noticeably slower than GENERIC
	_i=0
	while [ "$_i" -lt "${1:-150}" ]; do
		guest true >/dev/null 2>&1 && return 0
		sleep 2
		_i=$((_i + 1))
	done
	return 1
}

stop_vm() {
	guest 'shutdown -p now' >/dev/null 2>&1
	_i=0
	while [ "$_i" -lt 40 ]; do
		ps -eo comm | grep -q '^qemu-system-x86' || return 0
		sleep 1
		_i=$((_i + 1))
	done
	# last resort: the guest is wedged (panic); kill only our qemu.
	# NB: no `pkill -f` here.  A pattern like "qemu-system-x86_64.*freebsd"
	# also matches the shell running this script (its argv contains the
	# heredoc/command line), so it can take the calling session down with
	# it.  Match the executable name exactly and kill by pid.
	for _p in $(pgrep -x qemu-system-x86 2>/dev/null); do
		kill "$_p" 2>/dev/null
	done
	sleep 2
	return 0
}

start_vm() {	# $1 = extra -device persona args, $2 = trace (1/0)
	rm -f "$CONSOLE" "$TRACE"
	QEMU_BIN="$QEMU" SIM_DEV=1 SIM_PERSONA="${1:-}" TRACE="${2:-1}" HEADLESS=1 \
	    sh "$ROOT/scripts/vm/boot.sh" >"$ROOT/vm/run/boot.log" 2>&1 &
	wait_ssh 150
}

qemu_running() {
	ps -eo comm | grep -q '^qemu-system-x86'
}

# Rebuild the driver + firmware provider inside the guest.  Works from a
# reverted snapshot: tars src/ and the generated provider, then makes both.
sync_and_build() {
	python3 "$ROOT/tests/vm/gen_fw_module.py" >/dev/null || return 1
	tar -C "$ROOT" -cf - src | guest "mkdir -p /root/rtlwifi-oot && tar -C /root/rtlwifi-oot -xf -" || return 1
	tar -C "$ROOT/vm/run" -cf - rtlwifi_fwtest | guest "mkdir -p /root/fwtest && tar -C /root/fwtest -xf -" || return 1
	# ARTIFACT is checked separately on purpose: bmake has been observed to
	# return 0 with a failed object in the tree, and a gate that trusts the
	# exit status alone then measures a stale (or missing) .ko.
	guest 'cd /root/rtlwifi-oot/src && make -j2 >/tmp/build.log 2>&1; echo BUILD=$?; \
	    cd /root/fwtest/rtlwifi_fwtest && make -j2 >/tmp/fwbuild.log 2>&1; echo FWBUILD=$?; \
	    test -s /root/rtlwifi-oot/src/if_rtlwifi.ko && echo ARTIFACT=1 || echo ARTIFACT=0; \
	    test -s /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko && echo FWARTIFACT=1 || echo FWARTIFACT=0'
}

load_driver() {
	guest 'kldunload if_rtlwifi 2>/dev/null
	kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko
	kldload /root/rtlwifi-oot/src/if_rtlwifi.ko; echo DRVLD=$?'
}
