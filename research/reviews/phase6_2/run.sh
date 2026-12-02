#!/bin/sh
# Phase 6.2: run the healthy wus roles concurrently against the causal and
# build-system claims.  Never dispatch dahl/nvidia.
set -u
cd "$(dirname "$0")"
(
  timeout 300 hermes-fleet wus_ui_qwen "Skeptical FreeBSD kernel reviewer. <=200 words, plain text. Attack the claim; answer in the requested SUSPECT/WHY/VERDICT format." "$(cat p1_causal.txt)" --out out_ui_qwen_causal.txt > log_ui_qwen_causal.txt 2>&1
  echo "ui_qwen EXIT=$?" >> log_ui_qwen_causal.txt
) &
(
  timeout 300 hermes-fleet wus_fast_mimo "Skeptical FreeBSD build-system reviewer. <=200 words, plain text. Attack the fix; answer in the requested SUSPECT/WHY/VERDICT format." "$(cat p2_build.txt)" --out out_fast_mimo_build.txt > log_fast_mimo_build.txt 2>&1
  echo "fast_mimo EXIT=$?" >> log_fast_mimo_build.txt
) &
(
  timeout 300 hermes-fleet wus_lowlevel "Skeptical kernel locking reviewer. <=200 words, plain text. Answer in the requested SUSPECT/WHY/VERDICT format." "$(cat p1_causal.txt)" --out out_lowlevel_causal.txt > log_lowlevel_causal.txt 2>&1
  echo "lowlevel EXIT=$?" >> log_lowlevel_causal.txt
) &
(
  timeout 300 hermes-fleet wus_tdd_glm "Skeptical kernel locking reviewer. <=200 words, plain text. Answer in the requested SUSPECT/WHY/VERDICT format." "$(cat p3_lock.txt)" --out out_tdd_lock.txt > log_tdd_lock.txt 2>&1
  echo "tdd_glm EXIT=$?" >> log_tdd_lock.txt
) &
wait
echo ALLDONE
wc -c out_*.txt 2>/dev/null
