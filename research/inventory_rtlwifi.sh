#!/bin/sh
# AST symbol inventory for Linux rtlwifi (baseline: torvalds/linux @ b6a9fa3).
# NOTE: `fn($$$)` patterns parse as macro_type_specifier in C at file scope
# (ast-grep 0.51.3) — use explicit named-arg arities instead.
# Raw JSON per pattern: research/data/rtl_<name>.json
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/clones/linux/drivers/net/wireless/realtek/rtlwifi"
OUT="$ROOT/research/data"
export PATH="$HOME/.npm-global/bin:$PATH"
BIN="$(command -v ast-grep)"
mkdir -p "$OUT"

run() { # run <name> <pattern> [dirs...]
  name="$1"; pat="$2"; shift 2
  "$BIN" run -p "$pat" --lang c --json=compact "$@" > "$OUT/rtl_${name}.json" 2>"$OUT/rtl_${name}.err"
  rc=$?
  if [ $rc -eq 0 ] || [ $rc -eq 1 ]; then
    printf "%-24s %s\n" "$name" "$(python3 -c "import json;print(len(json.load(open('$OUT/rtl_${name}.json'))))" 2>/dev/null || echo PARSE_ERR)"
  else
    printf "%-24s SG_ERR(%d): %s\n" "$name" "$rc" "$(head -c 120 "$OUT/rtl_${name}.err")"
  fi
}

# --- module params (ant_sel/ips/lps/fwlps/swenc/aspm ...) ---
run mod_param_named  'module_param_named($A, $N, $T, $P)'   "$SRC"

# --- ieee80211_ops / pci_driver ---
run ops_struct       'const struct ieee80211_ops $N = { $$$ }' "$SRC"
run pci_driver_struct 'struct pci_driver $N = { $$$ }'        "$SRC"

# --- PCI / bus ---
run pci_enable       'pci_enable_device($A)'                 "$SRC"
run pci_disable      'pci_disable_device($A)'                "$SRC"
run pci_iomap        'pci_iomap($A, $B, $C)'                 "$SRC"
run pci_set_drvdata  'pci_set_drvdata($A, $B)'               "$SRC"
run pci_set_master   'pci_set_master($A)'                    "$SRC"
run pci_reg_driver   'pci_register_driver($A)'               "$SRC"
run pci_alloc_irq    'pci_alloc_irq_vectors($A, $B, $C, $D)' "$SRC"
run pcie_cap_read_w  'pcie_capability_read_word($A, $B, $C)' "$SRC"
run pcie_cap_read_d  'pcie_capability_read_dword($A, $B, $C)' "$SRC"

# --- IRQ / bottom half ---
run request_irq      'request_irq($A, $B, $C, $D, $E)'       "$SRC"
run free_irq         'free_irq($A, $B)'                      "$SRC"
run tasklet_setup    'tasklet_setup($A, $B)'                 "$SRC"
run tasklet_sched    'tasklet_schedule($A)'                  "$SRC"
run tasklet_kill     'tasklet_kill($A)'                      "$SRC"

# --- work / timer ---
run init_work2       'INIT_WORK($A, $B)'                     "$SRC"
run init_work3       'INIT_WORK($A, $B, $C)'                 "$SRC"
run sched_work       'schedule_work($A)'                     "$SRC"
run queue_work       'ieee80211_queue_work($A, $B)'          "$SRC"
run timer_setup      'timer_setup($A, $B, $C)'               "$SRC"
run mod_timer        'mod_timer($A, $B)'                     "$SRC"
run del_timer_sync   'del_timer_sync($A)'                    "$SRC"

# --- locking ---
run spin_lock_init   'spin_lock_init($A)'                    "$SRC"
run spin_lock_irqs   'spin_lock_irqsave($A, $B)'             "$SRC"
run mutex_init       'mutex_init($A)'                        "$SRC"
run mutex_lock       'mutex_lock($A)'                        "$SRC"
run sema_init        'sema_init($A, $B)'                     "$SRC"

# --- DMA / memory ---
run dma_alloc_coh    'dma_alloc_coherent($A, $B, $C, $D)'    "$SRC"
run dma_free_coh     'dma_free_coherent($A, $B, $C, $D)'     "$SRC"
run dma_map_single   'dma_map_single($A, $B, $C, $D)'        "$SRC"
run dma_set_mask     'dma_set_mask($A, $B)'                  "$SRC"
run dma_sync_cpu     'dma_sync_single_for_cpu($A, $B, $C, $D)'     "$SRC"
run dma_sync_dev     'dma_sync_single_for_device($A, $B, $C, $D)'  "$SRC"

# --- skb / 80211 data plane ---
run dev_alloc_skb    'dev_alloc_skb($A)'                     "$SRC"
run skb_put          'skb_put($A, $B)'                       "$SRC"
run tx_status_irqsafe  'ieee80211_tx_status_irqsafe($A, $B)' "$SRC"
run rx_irqsafe       'ieee80211_rx_irqsafe($A, $B)'          "$SRC"
run wake_queues      'ieee80211_wake_queues($A)'             "$SRC"
run stop_queues      'ieee80211_stop_queues($A)'             "$SRC"

# --- io ---
run writel           'writel($A, $B)'                        "$SRC"
run readl            'readl($A)'                             "$SRC"

echo "DONE -> $OUT"
