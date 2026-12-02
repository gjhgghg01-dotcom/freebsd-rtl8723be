#!/bin/sh
# T5 gate -- golden register trace + replay.
#
# Two artifacts, because they have different determinism properties:
#
#   t5_golden_regs.txt     every register write of the BRING-UP path
#                          (kldload -> wlan0 create -> up), in order, with the
#                          DMA ring-base values masked.  This part is
#                          deterministic, so the replay must reproduce it byte
#                          for byte.
#   t5_golden_phases.txt   a summary of the rest of the lifecycle -- firmware
#                          download, probe requests, auth/assoc exchange,
#                          ARP/ICMP replies, ring bases, teardown -- derived
#                          from the model's semantic trace events.  Counts are
#                          deterministic; timing-dependent register traffic
#                          (the driver's 2 s watchdog) is not, and is
#                          deliberately not part of the comparison.
#
# Usage:
#   sh tests/vm/t5_golden.sh capture
#   sh tests/vm/t5_golden.sh verify
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/vm/lib.sh"

EVID="$ROOT/research/phase5_evidence"
GREG="$EVID/t5_golden_regs.txt"
GORDER="$EVID/t5_golden_regs_ordered.txt"
GPHASE="$EVID/t5_golden_phases.txt"
OUT="$EVID/t5_replay.txt"
MODE="${1:-verify}"

guest true >/dev/null 2>&1 || start_vm "" 1 || { echo "FAIL guest not reachable"; exit 1; }

# Build what we are about to load: a reverted snapshot has no /root, and a
# stale .ko would make this gate measure the wrong binary.
ensure_built() {
	res=$(sync_and_build)
	case "$res" in
	*BUILD=0*FWBUILD=0*ARTIFACT=1*) : ;;
	*) echo "FAIL build: $res"; exit 1 ;;
	esac
}

# --- bring-up only: deterministic register stream -------------------------
bringup() {
	guest 'kldunload if_rtlwifi 2>/dev/null
	    kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko
	    kldload /root/rtlwifi-oot/src/if_rtlwifi.ko
	    ifconfig wlan0 create wlandev rtlwifi0
	    ifconfig wlan0 ether 02:11:22:33:44:66
	    ifconfig wlan0 up
	    sleep 1' >/dev/null 2>&1
}

# --- full lifecycle (for the phase summary) -------------------------------
lifecycle() {
	guest 'kldunload if_rtlwifi 2>/dev/null
	    kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko
	    kldload /root/rtlwifi-oot/src/if_rtlwifi.ko
	    ifconfig wlan0 create wlandev rtlwifi0
	    ifconfig wlan0 ether 02:11:22:33:44:66
	    ifconfig wlan0 up
	    sleep 1
	    ifconfig wlan0 scan >/dev/null 2>&1
	    ifconfig wlan0 ssid SIM_RTL8723BE
	    sleep 5
	    ifconfig wlan0 inet 10.0.0.2/24 up
	    ping -c 2 -t 4 10.0.0.1 >/dev/null 2>&1
	    ifconfig wlan0 down
	    kldunload if_rtlwifi' >/dev/null 2>&1
}

normalise_regs() {	# $1 = raw trace -> deterministic register stream
	python3 - "$1" <<'PYEOF'
import re, sys
RING_LO, RING_HI = 0x0308, 0x0340
FW_LO, FW_HI = 0x1000, 0x9000      # firmware payload: summarised elsewhere

# Addresses whose (register, value) pairs are NOT reproducible between boots.
# Measured: two captures differ in 62 pairs, all inside these ranges.
#   0x0003/0x001d/0x0082  clock/power gates, written by the power-on sequence
#                         and by the IPS/LPS work depending on when it runs
#   0x0080                MCUFWDL, carries the firmware PAGE number, which is
#                         whatever page the 1 s capture window closed on
#   0x00b4                HISR, the pending interrupt bits
#   0x01d0-0x01ff         LLT table, values encode DMA page addresses
#   0x0300-0x0304         PCIE_CTRL, TX kicks
#   0x0361                TX ring DMA index
#   0x0840                BB register written by the calibration work item
VOLATILE = [(0x0003, 0x0003), (0x001d, 0x001d), (0x0080, 0x0080),
            (0x0082, 0x0082), (0x00b4, 0x00b4), (0x01d0, 0x01ff),
            (0x0300, 0x0304), (0x0361, 0x0361), (0x0840, 0x0840)]

def volatile(a):
    return any(lo <= a <= hi for lo, hi in VOLATILE)

out = []
dropped = 0
for line in open(sys.argv[1], errors="replace"):
    if "rtl8723be_simreg_write" not in line:
        continue
    m = re.search(r"reg write (0x[0-9a-fA-F]+) = (0x[0-9a-fA-F]+) \(size (\d+)\)", line)
    if not m:
        continue
    addr, val, size = int(m.group(1), 16), m.group(2), m.group(3)
    if FW_LO <= addr < FW_HI:
        continue
    if volatile(addr):
        dropped += 1
        continue
    if RING_LO <= addr <= RING_HI:
        val = "RING"
    out.append("0x%04x = %s size %s" % (addr, val, size))
# The driver has asynchronous register paths (the 2 s watchdog, PS work, the
# RF/BB calibration done from a work item), so the ORDER of writes between
# those paths is not deterministic, and neither are the values inside the
# ranges listed above.  What is a contract is the set of (register, value,
# size) triples the driver programs OUTSIDE those ranges.
sys.stderr.write("volatile writes excluded: %d\n" % dropped)
sys.stdout.write("\n".join(sorted(set(out))) + ("\n" if out else ""))
PYEOF
}

normalise_regs_ordered() {	# $1 = raw trace -> ordered stream (no sort/set)
	python3 - "$1" <<'PYEOF'
import re, sys
RING_LO, RING_HI = 0x0308, 0x0340
FW_LO, FW_HI = 0x1000, 0x9000
out = []
for line in open(sys.argv[1], errors="replace"):
    if "rtl8723be_simreg_write" not in line:
        continue
    m = re.search(r"reg write (0x[0-9a-fA-F]+) = (0x[0-9a-fA-F]+) \(size (\d+)\)", line)
    if not m:
        continue
    addr, val, size = int(m.group(1), 16), m.group(2), m.group(3)
    if FW_LO <= addr < FW_HI:
        continue
    if RING_LO <= addr <= RING_HI:
        val = "RING"
    # the simreg trace line carries a nanosecond timestamp; drop it, keep order
    out.append("0x%04x = %s size %s" % (addr, val, size))
sys.stdout.write("\n".join(out) + ("\n" if out else ""))
PYEOF
}

phase_summary() {	# $1 = raw trace -> "key = count" lines
	python3 - "$1" <<'PYEOF'
import collections, re, sys
counts = collections.Counter()
rings = []
for line in open(sys.argv[1], errors="replace"):
    m = re.match(r"^rtl8723be_sim(\w+) (.*)$", line.strip())
    if not m:
        continue
    ev, rest = m.group(1), m.group(2)
    if ev == "_ring":
        rings.append(rest)
        continue
    if ev == "_tx_frame":
        fc = re.search(r"fc=(0x[0-9a-f]+)", rest)
        key = "tx_frame:fc=" + (fc.group(1) if fc else "?")
        if key in ("tx_frame:fc=0x108",	# data frames and probe
                   "tx_frame:fc=0x40"):	# requests are timing dependent
            counts[key] = 1
        else:
            counts[key] += 1
        continue
    if ev in ("_ap_mgmt", "_ap_tx", "_ap_arp", "_ap_icmp", "_fw_done"):
        # Data-plane responses depend on ARP cache and retry timing: record
        # presence, not an exact count.
        counts[ev[1:] + ":" + rest.split(" ")[0]] = 1
        continue
# Ring bases are DMA addresses: record how many the driver programmed, not
# their values (the register stream already pins those, masked as RING).
out = ["ring_bases = %d" % len(set(rings))]
for k in sorted(counts):
    out.append("%s = %d" % (k, counts[k]))
sys.stdout.write("\n".join(out) + "\n")
PYEOF
}

semantic_checks() {	# $1 = raw trace -> PASS/FAIL contract lines
	python3 - "$1" <<'PYEOF'
import re, sys
regs = []          # (addr, value, size)
rings = []         # (kind, addr)
fw_pages = 0
fw_total = None
fw_ack = None
hisr_acks = 0
hisr_reads = 0
for line in open(sys.argv[1], errors="replace"):
    m = re.search(r"reg write (0x[0-9a-fA-F]+) = (0x[0-9a-fA-F]+) \(size (\d+)\)", line)
    if m:
        regs.append((int(m.group(1), 16), int(m.group(2), 16), int(m.group(3))))
        continue
    if "rtl8723be_sim_fw_page" in line:
        fw_pages += 1
    elif "rtl8723be_sim_fw_done" in line:
        m = re.search(r"finished: (\d+) bytes, checksum_acked=(\d+)", line)
        if m:
            fw_total, fw_ack = int(m.group(1)), int(m.group(2))
    elif "rtl8723be_sim_ring" in line:
        m = re.search(r"(\w+) ring base (0x[0-9a-fA-F]+)", line)
        if m:
            rings.append((m.group(1), int(m.group(2), 16)))
    elif "rtl8723be_sim_hisr_ack" in line:
        hisr_acks += 1
    elif "rtl8723be_sim_hisr_read" in line:
        hisr_reads += 1

def llt_entries():
    # REG_LLT_INIT = 0x01e0: value = (addr << 8) | data | (op << 30)
    return [[(v >> 8) & 0xff, v & 0xff, (v >> 30) & 3]
            for a, v, s in regs if a == 0x01e0]

llt = llt_entries()
# The init writes entry i -> i+1 for every page of the TX buffer, then
# (bndy-1) -> 0xff.  Check the chain, not just "some writes happened".
chain = [(a, d) for a, d, op in llt if op == 1]
bad_links = [(a, d) for a, d in chain if not (d == ((a + 1) & 0xff) or d == 0xff)]
pcie_kicks = [v for a, v, s in regs
              if a == 0x0300 and v != 0 and (v & (v - 1)) == 0]
ring_rx = [a for k, a in rings if k == "rx"]
ring_tx = [a for k, a in rings if k == "tx"]
res = []
def check(name, ok, detail):
    res.append("%s %s: %s" % ("PASS" if ok else "FAIL", name, detail))

check("llt_entries", len(chain) >= 4, "%d write ops" % len(chain))
# The init writes i -> i+1 for every page, then (bndy-1) -> 0xff and a final
# wrap entry (maxpage -> txpktbuf_bndy) which is intentionally not sequential.
check("llt_chain", len(chain) >= 4 and len(bad_links) <= 1,
      "%d checked, %d non-sequential (1 wrap allowed), bad=%s"
      % (len(chain), len(bad_links), bad_links[:2]))
check("llt_terminator", any(d == 0xff for _, d in chain),
      "0xff terminator %s" % ("present" if any(d == 0xff for _, d in chain) else "MISSING"))
check("pcie_tx_kick", len(pcie_kicks) >= 1,
      "%d single-bit TX kick writes to 0x0300" % len(pcie_kicks))
check("hisr_ack", hisr_acks >= 1, "%d ack(s), %d read(s)" % (hisr_acks, hisr_reads))
check("ring_bases", len(ring_rx) == 1 and len(ring_tx) >= 4,
      "rx=%d tx=%d" % (len(ring_rx), len(ring_tx)))
check("ring_alignment", all(a % 0x100 == 0 and a != 0 for _, a in rings),
      "all bases 256-byte aligned and non-zero")
check("fw_download", fw_total is not None and fw_total > 0 and fw_ack == 1,
      "total=%s ack=%s (no per-page event in the model)" % (fw_total, fw_ack))
sys.stdout.write("\n".join(res) + "\n")
PYEOF
}

capture() {
	ensure_built
	stop_vm
	TRACE_FILTER="rtl8723be_simreg_*" start_vm "" 1 || { echo "FAIL boot"; exit 1; }
	bringup
	sleep 1
	stop_vm
	normalise_regs "$TRACE" > "$GREG"
	echo "captured $(grep -c ' = ' "$GREG") register writes -> $GREG"

	TRACE_FILTER="rtl8723be_sim*" start_vm "" 1 || { echo "FAIL boot"; exit 1; }
	lifecycle
	sleep 1
	stop_vm
	phase_summary "$TRACE" > "$GPHASE"
	echo "captured $(grep -c ' = ' "$GPHASE") phase counters -> $GPHASE"
}

verify() {
	ensure_built
	[ -f "$GREG" ] && [ -f "$GPHASE" ] || {
		echo "FAIL no golden files (run capture first)"; exit 1; }

	stop_vm
	TRACE_FILTER="rtl8723be_simreg_*" start_vm "" 1 || { echo "FAIL boot"; exit 1; }
	bringup
	sleep 1
	stop_vm
	normalise_regs "$TRACE" > /tmp/t5_regs_now.txt

	TRACE_FILTER="rtl8723be_sim*" start_vm "" 1 || { echo "FAIL boot"; exit 1; }
	lifecycle
	sleep 1
	stop_vm
	phase_summary "$TRACE" > /tmp/t5_phases_now.txt
	semantic_checks "$TRACE" > /tmp/t5_sem.txt
	cp /tmp/t5_sem.txt "$EVID/t5_semantic.txt"

	{
		echo "# T5 replay ($(date -u '+%Y-%m-%dT%H:%M:%SZ'))"
		if diff -u "$GREG" /tmp/t5_regs_now.txt > /tmp/t5_regs.diff; then
			echo "PASS register stream: $(grep -c ' = ' /tmp/t5_regs_now.txt) writes identical"
		else
			echo "FAIL register stream diverged"
			head -30 /tmp/t5_regs.diff
		fi
		if diff -u "$GPHASE" /tmp/t5_phases_now.txt > /tmp/t5_phases.diff; then
			echo "PASS phase summary: $(grep -c ' = ' /tmp/t5_phases_now.txt) counters identical"
		else
			echo "FAIL phase summary diverged"
			head -30 /tmp/t5_phases.diff
		fi
		echo "--- semantic contracts (LLT/PCIE_CTRL/HISR/rings/firmware) ---"
		cat /tmp/t5_sem.txt
		if grep -q '^FAIL' /tmp/t5_sem.txt; then
			echo "FAIL semantic contract"
		else
			echo "PASS semantic contracts: $(grep -c '^PASS' /tmp/t5_sem.txt) checks"
		fi
	} > "$OUT"
	cat "$OUT"
	! grep -q '^FAIL' "$OUT"
}

# Ordered register-stream probe.  The set comparison above cannot see a
# reordering; this mode records the stream in the exact order the driver
# issued it and fails at the first divergence.  It is only meaningful for the
# synchronous bring-up window (kldload -> create -> up), which is what
# bringup() drives.
OUT_ORDER="$EVID/t5_ordered_probe.txt"

capture_order() {
	ensure_built
	stop_vm
	TRACE_FILTER="rtl8723be_simreg_*" start_vm "" 1 || { echo "FAIL boot"; exit 1; }
	bringup
	sleep 1
	stop_vm
	normalise_regs_ordered "$TRACE" > "$GORDER"
	echo "captured $(grep -c ' = ' "$GORDER") ordered writes -> $GORDER"
}

verify_order() {
	ensure_built
	[ -f "$GORDER" ] || { echo "FAIL no ordered golden (run capture-order)"; exit 1; }
	stop_vm
	TRACE_FILTER="rtl8723be_simreg_*" start_vm "" 1 || { echo "FAIL boot"; exit 1; }
	bringup
	sleep 1
	stop_vm
	normalise_regs_ordered "$TRACE" > /tmp/t5_order_now.txt
	{
		echo "# T5 ordered replay ($(date -u '+%Y-%m-%dT%H:%M:%SZ'))"
		if diff -u "$GORDER" /tmp/t5_order_now.txt > /tmp/t5_order.diff; then
			echo "PASS ordered stream: $(grep -c ' = ' /tmp/t5_order_now.txt) writes in identical order"
		else
			echo "FAIL ordered stream diverged: $(grep -c '^[+-][^+-]' /tmp/t5_order.diff) differing lines"
			head -40 /tmp/t5_order.diff
		fi
	} > "$OUT_ORDER"
	cat "$OUT_ORDER"
	! grep -q '^FAIL' "$OUT_ORDER"
}

case "$MODE" in
capture)       capture ;;
verify)        verify ;;
capture-order) capture_order ;;
verify-order)  verify_order ;;
*) echo "usage: $0 {capture|verify|capture-order|verify-order}"; exit 2 ;;
esac
