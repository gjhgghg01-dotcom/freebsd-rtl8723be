#!/bin/sh
# Evidence audit: every file the docs point at must exist and be non-empty.
#
# Two checks:
#   1. a fixed list of the artefacts each gate is required to produce;
#   2. every `research/phaseN_evidence/<file>` reference that appears in
#      docs/*.md, README*.md and research/reviews/*.md must resolve.
#
# Exit != 0 on any missing or empty file.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT" || exit 1
fail=0
missing=0
checked=0

need() {
	checked=$((checked + 1))
	if [ ! -f "$1" ]; then
		echo "MISSING  $1"
		missing=$((missing + 1)); fail=$((fail + 1))
	elif [ ! -s "$1" ]; then
		echo "EMPTY    $1"
		missing=$((missing + 1)); fail=$((fail + 1))
	fi
}

echo "--- required gate artefacts ---"
for f in \
	research/phase3_evidence/downloads_sha256.md \
	research/phase3_evidence/gates_1_4.md \
	research/phase4_evidence/build_load_unload.md \
	research/phase4_evidence/param_binding_proof.md \
	research/phase4_evidence/t1_output.txt \
	research/phase5_evidence/t2_matrix.txt \
	research/phase5_evidence/t2_cell_msi_0_ok.txt \
	research/phase5_evidence/t2_cell_msi_1_ok.txt \
	research/phase5_evidence/t2_cell_msi_0_fw-broken.txt \
	research/phase5_evidence/t2_cell_msi_0_no-efuse.txt \
	research/phase5_evidence/t2_cell_msi_0_efuse-blank.txt \
	research/phase5_evidence/t3_ping.txt \
	research/phase5_evidence/t4_generic_scan_cycles.txt \
	research/phase5_evidence/t4_generic_data_cycles.txt \
	research/phase5_evidence/t4_rtldebug_scan_cycles.txt \
	research/phase5_evidence/t4_rtldebug_data_cycles.txt \
	research/phase5_evidence/t4_rtldebug_late-irq.txt \
	research/phase5_evidence/t4_rtldebug_ring-overflow.txt \
	research/phase5_evidence/t5_golden_regs.txt \
	research/phase5_evidence/t5_golden_phases.txt \
	research/phase5_evidence/t5_replay.txt \
	research/phase6_evidence/t6_pkg.txt \
	research/phase6_evidence/t7_smp1_cycles_green.txt \
	research/phase6_evidence/t7_smp1_cycles_red.txt \
	research/phase6_evidence/scan_end_panic_smp1_maxcpu.txt
do
	need "$f"
done

echo "--- references found in the docs ---"
refs=$(grep -ohE '(research/phase[3-6]_evidence|phase[3-6]_evidence)/[A-Za-z0-9._*-]+' \
	docs/*.md README.md README.fa.md research/reviews/*.md 2>/dev/null |
	sed 's|^phase|research/phase|' | sort -u)
for r in $refs; do
	# globs ("t4_*_reload.txt") are patterns, not artefacts
	case "$r" in *'*'*) continue ;; esac
	need "$r"
done

echo "--- summary ---"
echo "checked=$checked missing=$missing"
[ "$fail" -eq 0 ] && echo "EVIDENCE AUDIT GREEN" || echo "EVIDENCE AUDIT RED"
exit "$fail"
