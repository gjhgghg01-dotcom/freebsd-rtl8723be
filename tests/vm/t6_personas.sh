#!/bin/sh
# T6 hardening gate: the two personas added in the Phase-6 re-review.
#
#   rx-burst    the model fills every free RX descriptor in one shot (512/512)
#               and raises IMR_RDU: a genuine "no free descriptor" event.  The
#               driver must recover -- association and ICMP have to work.
#   late-frame  the model writes one frame into the ring at the moment the
#               driver masks interrupts, and never raises an interrupt for it.
#               The pre-unregister drain must report a result and must not
#               warn that a descriptor was left owned by the device.
#
# Both write their evidence under research/phase6_evidence/.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/vm/lib.sh"
EVID="$ROOT/research/phase6_evidence"
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }

guest true >/dev/null 2>&1 || start_vm "" 1 || { echo "FAIL guest not reachable"; exit 1; }

# The driver must be rebuilt without RTL_NO_RX_DRAIN: the RED run uses that
# knob and a stale .ko would silently weaken this gate.
if ! guest 'test -f /root/rtlwifi-oot/src/if_rtlwifi.ko'; then
	res=$(sync_and_build)
	case "$res" in *BUILD=0*) ok "driver built" ;; *) bad "driver build" ;; esac
fi
guest 'cat > /tmp/persona_cycle.sh' < "$ROOT/tests/vm/persona_cycle.sh"
guest 'cat > /tmp/late_frame_cycle.sh' < "$ROOT/tests/vm/late_frame_cycle.sh"

# The late-frame check asserts the drain's own log line, so this gate builds a
# DIAGNOSTIC module (RTL_DEBUG_DRAIN=1).  That is stated in the evidence file:
# it is the only way to see that the drain ran, and the knob only adds a
# pr_info (no behaviour change).
guest 'cd /root/rtlwifi-oot/src && make clean >/dev/null 2>&1 && \
    make -j2 RTL_DEBUG_DRAIN=1 >/tmp/b_drain.log 2>&1; echo DRAINBUILD=$?; \
    test -s if_rtlwifi.ko && echo ARTIFACT=1 || echo ARTIFACT=0' >/tmp/db.txt 2>&1
case "$(cat /tmp/db.txt)" in
*DRAINBUILD=0*ARTIFACT=1*) ok "diagnostic module built (RTL_DEBUG_DRAIN=1)" ;;
*) bad "diagnostic module build failed: $(cat /tmp/db.txt)" ;;
esac

# --- rx-burst -------------------------------------------------------------
stop_vm
TRACE_FILTER="rtl8723be_sim_*" start_vm ",rx-burst=on" 1 || { echo "FAIL boot"; exit 1; }
res=$(guest 'sh /tmp/persona_cycle.sh' 2>&1)
burst=$(grep -c "rx-burst filled" "$TRACE" 2>/dev/null || echo 0)
n=$(sed -n 's/.*rx-burst filled \([0-9]*\) descriptors.*/\1/p' "$TRACE" 2>/dev/null | head -1)
{
	echo "== rx-burst persona ($(date -u '+%Y-%m-%dT%H:%M:%SZ')) =="
	echo "trace: $burst burst event(s), first filled ${n:-0} descriptors"
	echo "$res"
} > "$EVID/persona_rx_burst.txt"
case "$res" in *"ASSOC=1"*) ok "rx-burst: associated with a full ring" ;; *) bad "rx-burst: no association" ;; esac
case "$res" in *" 0.0% packet loss"*) ok "rx-burst: ICMP works after the ring was exhausted" ;; *) bad "rx-burst: ping failed" ;; esac
case "$res" in *"UNLOAD_RC=0"*) ok "rx-burst: clean unload" ;; *) bad "rx-burst: unload failed" ;; esac
[ "${n:-0}" -ge 500 ] && ok "rx-burst: ring was really full ($n descriptors)" \
    || bad "rx-burst: only ${n:-0} descriptors were taken"

# --- late-frame -----------------------------------------------------------
stop_vm
TRACE_FILTER="rtl8723be_sim_*" start_vm ",late-frame=on" 1 || { echo "FAIL boot"; exit 1; }
res=$(guest 'sh /tmp/late_frame_cycle.sh' 2>&1)
lf=$(grep -c "late-frame injected" "$TRACE" 2>/dev/null || echo 0)
{
	echo "== late-frame persona ($(date -u '+%Y-%m-%dT%H:%M:%SZ')) =="
	echo "module built with RTL_DEBUG_DRAIN=1 (diagnostic: adds the drain pr_info only)"
	echo "trace: $lf late-frame event(s)"
	echo "$res"
} > "$EVID/persona_late_frame.txt"
case "$res" in *"UNLOAD_RC=0"*) ok "late-frame: clean unload" ;; *) bad "late-frame: unload failed" ;; esac
case "$res" in *"pre-unregister RX drain"*) ok "late-frame: drain ran" ;; *) bad "late-frame: no drain line" ;; esac
case "$res" in *"still owned by the device"*) bad "late-frame: a descriptor was abandoned" ;; *) ok "late-frame: nothing left owned by the device" ;; esac
[ "$lf" -ge 1 ] && ok "late-frame: the model did inject the frame" || bad "late-frame: no injection observed"

stop_vm
TRACE_FILTER="rtl8723be_sim_*" start_vm "" 1 >/dev/null 2>&1

echo "--- failures=$fail ---"
[ "$fail" -eq 0 ] && echo "T6 PERSONAS GREEN" || echo "T6 PERSONAS RED"
exit "$fail"
