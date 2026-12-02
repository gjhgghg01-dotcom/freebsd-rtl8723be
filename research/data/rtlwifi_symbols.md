# rtlwifi AST/text symbol inventory (linux @ b6a9fa3, 2026-11-23)

| API | method | count |
|---|---|---|
| mod_param_named | ast-grep | 77 |
| spin_lock_irqs | ast-grep | 61 |
| mutex_lock | text-grep | 20 |
| dma_map_single | ast-grep | 17 |
| dev_alloc_skb | text-grep | 16 |
| mod_timer | ast-grep | 14 |
| schedule_work | text-grep | 5 |
| dma_alloc_coh | ast-grep | 4 |
| dma_free_coh | ast-grep | 4 |
| init_work2 | ast-grep | 4 |
| tx_status_irqsafe | ast-grep | 4 |
| pcie_cap_read_w | ast-grep | 3 |
| rx_irqsafe | ast-grep | 3 |
| tasklet_setup | ast-grep | 3 |
| timer_setup | ast-grep | 3 |
| dma_set_mask | ast-grep | 2 |
| pci_set_drvdata | ast-grep | 2 |
| request_irq | ast-grep | 2 |
| skb_put | ast-grep | 2 |
| free_irq | ast-grep | 1 |
| free_irq | text-grep | 1 |
| ops_struct | ast-grep | 1 |
| pci_enable_device | text-grep | 1 |
| pci_iomap | ast-grep | 1 |
| pci_register_driver | text-grep | 1 |
| readl | text-grep | 1 |
| writel | ast-grep | 1 |
| del_timer_sync | ast-grep | 0 |
| del_timer_sync | text-grep | 0 |
| dev_alloc_skb | ast-grep | 0 |
| dma_sync_cpu | ast-grep | 0 |
| dma_sync_dev | ast-grep | 0 |
| dma_sync_single | ast-grep | 0 |
| ieee80211_stop_queues | text-grep | 0 |
| ieee80211_wake_queues | text-grep | 0 |
| init_work | ast-grep | 0 |
| init_work3 | ast-grep | 0 |
| mod_param | ast-grep | 0 |
| mod_param_bool | ast-grep | 0 |
| mutex_init | ast-grep | 0 |
| mutex_lock | ast-grep | 0 |
| pci_alloc_irq | ast-grep | 0 |
| pci_cfg_read | ast-grep | 0 |
| pci_cfg_write | ast-grep | 0 |
| pci_disable | ast-grep | 0 |
| pci_driver_struct | ast-grep | 0 |
| pci_enable | ast-grep | 0 |
| pci_reg_driver | ast-grep | 0 |
| pci_set_master | ast-grep | 0 |
| pcie_cap_read_d | ast-grep | 0 |
| pcie_capability | ast-grep | 0 |
| queue_work | ast-grep | 0 |
| readl | ast-grep | 0 |
| sched_work | ast-grep | 0 |
| sema_init | ast-grep | 0 |
| sema_init | text-grep | 0 |
| spin_lock_init | ast-grep | 0 |
| stop_queues | ast-grep | 0 |
| tasklet_kill | ast-grep | 0 |
| tasklet_sched | ast-grep | 0 |
| wake_queues | ast-grep | 0 |

## module_param_named names (first arg)
```
ant_sel
aspm
debug_level
debug_mask
disable_watchdog
dma64
fwlps
int_clear
ips
msi
swenc
swlps
```
(77 sites, 12 unique)

## rtl_ops (ieee80211_ops) fields assigned, core.c:1879
```
add_chanctx, remove_chanctx, change_chanctx, switch_vif_chanctx, start, stop, tx, wake_tx_queue, add_interface, remove_interface, change_interface, suspend, resume, config, configure_filter, set_key, conf_tx, bss_info_changed, get_tsf, set_tsf, reset_tsf, sta_notify, ampdu_action, sw_scan_start, sw_scan_complete, rfkill_poll, sta_add, sta_remove, flush, set_tim
```
