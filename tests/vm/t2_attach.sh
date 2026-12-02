#!/bin/sh
# T2 gate - attach + EFUSE + firmware download, inside the VM.
#
# Preconditions: guest booted with the simulator and tracing on, e.g.
#   QEMU_BIN=clones/qemu/build/qemu-system-x86_64 SIM_DEV=1 TRACE=1 \
#       HEADLESS=1 sh scripts/vm/boot.sh
# Usage: sh tests/vm/t2_attach.sh [ok|fw-broken|no-efuse]
#
# Evidence that does not depend on the driver's log formatting (linuxkpi's
# %pV is broken, so rtl_dbg output is unreadable): the simulator's own QEMU
# trace events in vm/run/trace.log record how many firmware bytes arrived and
# whether the model acknowledged the checksum.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PERSONA="${1:-ok}"
EVID="$ROOT/research/phase5_evidence"
TRACE="$ROOT/vm/run/trace.log"
mkdir -p "$EVID"
SSH="ssh -p 2222 -i $ROOT/vm/ssh_key -o IdentitiesOnly=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 root@127.0.0.1"
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail+1)); }

$SSH true 2>/dev/null || { echo "FAIL guest not reachable"; exit 1; }
[ -f "$TRACE" ] || { echo "FAIL no trace log (boot with TRACE=1)"; exit 1; }

# --- build the driver + the synthetic firmware provider in the guest -------
if [ "${SKIP_BUILD:-0}" = "1" ]; then
	ok "build skipped (SKIP_BUILD=1, guest already has the modules)"
else
python3 "$ROOT/tests/vm/gen_fw_module.py" >/dev/null || { echo "FAIL generator"; exit 1; }
tar -C "$ROOT" -cf - src | $SSH "mkdir -p /root/rtlwifi-oot && tar -C /root/rtlwifi-oot -xf -" || exit 1
tar -C "$ROOT/vm/run" -cf - rtlwifi_fwtest | $SSH "mkdir -p /root/fwtest && tar -C /root/fwtest -xf -" || exit 1
$SSH 'cd /root/rtlwifi-oot/src && make -j2 >/tmp/t2_build.log 2>&1; echo BUILD=$?; cd /root/fwtest/rtlwifi_fwtest && make -j2 >/tmp/fw_build.log 2>&1; echo FWBUILD=$?' > "$EVID/t2_build.txt" 2>&1
grep -q 'BUILD=0' "$EVID/t2_build.txt" && ok "if_rtlwifi.ko builds" || bad "if_rtlwifi build"
grep -q 'FWBUILD=0' "$EVID/t2_build.txt" && ok "fwtest provider builds" || bad "fwtest build"
fi

# --- modules ---------------------------------------------------------------
# Idempotent: the provider may already be loaded (its unload can fail with
# EBUSY while the driver still holds a firmware reference), so only load it if
# kldstat does not list it, and always unload the driver first.
$SSH 'kldunload if_rtlwifi 2>/dev/null
kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko
echo FWLD=$?
kldstat -q -n rtlwifi_fwtest && echo FW_PRESENT=1 || echo FW_PRESENT=0
kldload /root/rtlwifi-oot/src/if_rtlwifi.ko; echo DRVLD=$?' > "$EVID/t2_load.txt" 2>&1
grep -q 'DRVLD=0' "$EVID/t2_load.txt" && ok "if_rtlwifi.ko loaded" || bad "kldload if_rtlwifi"
grep -q 'FW_PRESENT=1' "$EVID/t2_load.txt" && ok "firmware provider registered" || bad "fwtest provider not loaded"

# --- device ----------------------------------------------------------------
$SSH 'pciconf -l | grep -i b723' > "$EVID/t2_pciconf.txt" 2>&1
grep -qi 'b723' "$EVID/t2_pciconf.txt" && ok "PCI 10ec:b723 visible" || bad "device missing in pciconf"

# --- EFUSE ----------------------------------------------------------------
sleep 1
$SSH 'dmesg | grep -i "Autoload ERR\|Autoload OK"' > "$EVID/t2_efuse.txt" 2>&1
if [ "$PERSONA" = "no-efuse" ]; then
	grep -qi 'Autoload ERR' "$EVID/t2_efuse.txt" && ok "no-efuse persona: Autoload ERR logged" || bad "no-efuse persona not observed"
else
	# "Boot from EFUSE" is rtl_dbg (debug-gated, and linuxkpi's %pV mangles
	# those lines), so the protocol itself is the evidence: the driver clocks
	# bytes out of the model's EFUSE window.  A blank EFUSE legitimately
	# stops the PG-packet walk at the first 0xFF header, so >=1 read is the
	# correct expectation here.
	grep -qi 'Autoload ERR' "$EVID/t2_efuse.txt" && bad "unexpected Autoload ERR" || ok "autoload not marked broken"
	n=$(grep -c 'efuse\[0x' "$TRACE" || true)
	[ "${n:-0}" -ge 1 ] && ok "EFUSE window exercised ($n reads in trace)" || bad "no EFUSE reads in trace"
	# The model now carries a valid PG-packet image, so the driver must walk
	# past the first packet: the section-26 extended header lives at physical
	# 0x0a/0x0b and the first MAC octet (0x02) at 0x0c.
	if [ "$PERSONA" = "efuse-blank" ]; then
		ok "efuse-blank persona: blank map, PG walk stops at 0xFF (expected)"
	elif grep -q 'efuse\[0x1\] -> 0x29' "$TRACE" && \
	   grep -q 'efuse\[0x2\] -> 0x81' "$TRACE"; then
		# Layout independent: the first PG packet's word 0 is EEPROM_ID
		# 0x8129, so the walker must clock out 0x29 then 0x81.  (The MAC
		# itself is asserted from ifconfig below.)
		ok "EEPROM_ID 0x8129 read from the EFUSE image"
	else
		bad "driver did not reach the section-26 PG packet"
	fi
fi

# --- interface + firmware download -----------------------------------------
$SSH 'ifconfig wlan0 create wlandev rtlwifi0; echo CREATE=$?; ifconfig wlan0 up; echo UP=$?; sleep 1; ifconfig -l; ifconfig wlan0' > "$EVID/t2_iface.txt" 2>&1
grep -q 'CREATE=0' "$EVID/t2_iface.txt" && ok "wlan0 created" || bad "wlan0 create failed"
grep -q 'UP=0' "$EVID/t2_iface.txt" && ok "wlan0 up" || bad "wlan0 up failed"
grep -qw 'wlan0' "$EVID/t2_iface.txt" && ok "wlan0 in interface list" || bad "wlan0 missing"

# --- station MAC comes from EFUSE, not from the driver's fallback ----------
# The fallback is 00:e0:4c:xx:xx:xx (base.c:437) and only appears when the
# EFUSE PG-packet walk failed; 02:11:22:33:44:55 proves the model's image is
# parsed (EEPROM_ID valid) end to end.
if [ "$PERSONA" = "no-efuse" ] || [ "$PERSONA" = "efuse-blank" ]; then
	if grep -qi 'ether 00:e0:4c' "$EVID/t2_iface.txt"; then
		ok "$PERSONA: fallback MAC 00:e0:4c.. as expected"
	else
		bad "$PERSONA: expected the Realtek fallback MAC"
	fi
else
	if grep -qi 'ether 02:11:22:33:44:66' "$EVID/t2_iface.txt"; then
		ok "station MAC is 02:11:22:33:44:66 (EFUSE parsed, distinct from BSSID)"
	else
		bad "station MAC is not the EFUSE address"
		grep -i 'ether' "$EVID/t2_iface.txt"
	fi
fi

bytes=$(grep -o 'fw download finished: [0-9]* bytes, checksum_acked=[01]' "$TRACE" | tail -1)
echo "trace: ${bytes:-<none>}" | tee -a "$EVID/t2_trace.txt"
case "$PERSONA" in
ok)
	case "$bytes" in
	*"checksum_acked=1") ok "firmware download acknowledged by the model" ;;
	*) bad "no acknowledged firmware download in trace" ;;
	esac
	;;
fw-broken)
	case "$bytes" in
	*"checksum_acked=0") ok "fw-broken persona: model withholds the checksum" ;;
	*) bad "fw-broken persona not observed" ;;
	esac
	$SSH 'dmesg | grep -i "Firmware is not ready"' > "$EVID/t2_nofw.txt" 2>&1
	grep -qi 'Firmware is not ready' "$EVID/t2_nofw.txt" && ok "driver took the no-firmware path" || bad "driver no-fw path not logged"
	;;
esac

# --- no panic --------------------------------------------------------------
if $SSH 'dmesg | grep -qiE "^panic|Fatal trap"'; then bad "panic in dmesg"; else ok "no panic"; fi

$SSH 'dmesg | tail -30' > "$EVID/t2_dmesg_${PERSONA}.txt" 2>&1
echo "--- persona=$PERSONA failures=$fail ---"
[ "$fail" -eq 0 ] && echo "T2 GREEN ($PERSONA)" || echo "T2 RED ($PERSONA)"
exit "$fail"
