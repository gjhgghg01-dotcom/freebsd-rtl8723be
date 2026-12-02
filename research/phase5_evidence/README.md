# Phase 5 evidence — T2 gate (2026-11-26)

All outputs are real runs against a locally built QEMU 11.1.91 carrying
`sim/qemu/rtl8723be_sim.c`, guest = FreeBSD 15.1-RELEASE GENERIC
(`15.1-RELEASE releng/15.1-n283562-96841ea08dcf`), driver = the Phase-4
`if_rtlwifi.ko` with the Phase-5 step-0 fixes.

## T2 gate — GREEN on both personas

| persona | result | evidence |
|---|---|---|
| `ok` | **T2 GREEN**, 9/9 checks | `t2_load.txt`, `t2_pciconf.txt`, `t2_efuse.txt`, `t2_iface.txt`, `t2_trace.txt`, `t2_dmesg_ok.txt` |
| `fw-broken` | **T2 GREEN**, 11/11 checks | `t2_nofw.txt`, `t2_dmesg_fw-broken.txt`, `t2_trace.txt` |

What the runs prove (`ok` persona):

```
ok   if_rtlwifi.ko loaded
ok   PCI 10ec:b723 visible
ok   autoload not marked broken
ok   EFUSE window exercised (2 reads in trace)
ok   wlan0 created
ok   wlan0 up
ok   wlan0 in interface list
trace: fw download finished: 16368 bytes, checksum_acked=1
ok   firmware download acknowledged by the model
ok   no panic
```

`fw-broken` persona:

```
trace: fw download finished: 8184 bytes, checksum_acked=0
ok   fw-broken persona: model withholds the checksum
ok   driver took the no-firmware path      (pr_err "Firmware is not ready to run!")
ok   wlan0 created / up / no panic
```

`t2_iface.txt` shows `CREATE=0`, `UP=0`, `em0 lo0 wlan0`.

## Method note (why the trace file is the evidence)

The driver's `rtl_dbg()` output is unreadable on this linuxkpi: `pr_info("%pV",
&vaf)` prints the address of the va_format, not the message. So EFUSE and
firmware-progress assertions are taken from the **model's own QEMU trace
events** (`rtl8723be_sim_efuse_read`, `rtl8723be_sim_fw_done`), and only
`pr_err`/`pr_info` lines are used from dmesg. This is a linuxkpi formatting
limitation, not a driver bug — noted for Phase 6.

## Still open in Phase 5

- T3 (descriptor rings, beacon/probe/assoc injection, scan finds the SSID),
- T4 (INVARIANTS+WITNESS kernel build, late-IRQ / ring-overflow / reload stress),
- T5 (golden register traces + replay),
- 2-family review of the simulator.
