# Upstream bug reports (ready to file)

Two defects found by this port that are NOT driver defects.  Both were
reproduced on FreeBSD 15.1-RELEASE GENERIC amd64 with the in-tree linuxkpi, and
both are still present in `main` as fetched on 2026-11-28.  File them under
Product: Base System, Component: kern (or wireless for the second one).

---

## Report A — linuxkpi: WORK_CPU_UNBOUND is a compile-time MAXCPU; an OOT
module built without the kernel's opt_global.h makes callout_reset_sbt_on()
migrate a callout to a non-existent CPU

**Summary**

An out-of-tree kmod built with `/usr/src/sys/conf/kmod.mk` but without
`KERNBUILDDIR` gets a generated `opt_global.h` that is force-included *after*
linuxkpi's `kconfig.h` and the module's own glue headers.  If any of those
includes `<sys/param.h>` first, `MAXCPU` is frozen at the `!SMP` default of 1
while the kernel was built with `MAXCPU=1024`.  `WORK_CPU_UNBOUND` is
`MAXCPU`, so `queue_delayed_work()` in the module passes `cpu=1` to
`linux_queue_delayed_work_on()`.  The kernel compares it with its own
`WORK_CPU_UNBOUND` (1024), concludes the caller wants a real CPU, and
`callout_reset_sbt_on()` -> `callout_cpu_switch()` migrates the callout to
CPU 1.  On a 1-vCPU machine CPU 1 does not exist: `dpcpu_off[1] == 0`, so
`CC_CPU(1)` is the zeroed DPCPU linker-set entry `pcpu_entry_cc_cpu`, whose
`cc_callwheel` is NULL, and `callout_cc_add()` faults at
`cc_callwheel[bucket]` (fault address == bucket * 8).

**Environment**

- FreeBSD 15.1-RELEASE GENERIC amd64, QEMU `-smp 1` (1 vCPU), 768 MB.
- Out-of-tree rtlwifi/rtl8723be port, module built inside the guest from
  `/usr/src` with the stock `kmod.mk`; no `KERNBUILDDIR`.
- `kern.smp.maxcpus = 1024`.

**Observed**

```
Fatal trap 12: page fault while in kernel mode
fault virtual address   = 0x1e228
instruction pointer     = 0x20:0xffffffff80ba469b
current process         = 0 (rtlwifi0 net80211 t)
rdi: fffffe00494eaa90 rsi: ffffffff819775c0 rdx: 0000000000003c45
rax: 0000000000003c45 rbx: ffffffff819775c0
KDB: stack backtrace:
#5 0xffffffff80ba43a1 at callout_reset_sbt_on+0x1a1
#6 0xffffffff80e253e2 at linux_queue_delayed_work_on+0x2a2
#7 0xffffffff82c292f3 at rtl_op_config+0x103
#8 0xffffffff80dfacb7 at lkpi_ic_scan_end+0x117
#9 0xffffffff80d37c87 at scan_curchan_task+0x3c7
```

Mechanical facts (all from the same build):

- Faulting instruction is in `callout_cc_add()`:
  `movq 0xc8(%rsi),%rcx; movq (%rcx,%rax,8),%rcx` with `rsi=cc`,
  `rax=bucket`; `0x3c45 * 8 = 0x1e228`, so `cc->cc_callwheel == NULL`.
- `rsi` is exactly `nm`'s `pcpu_entry_cc_cpu`
  (`ffffffff819775c0 d pcpu_entry_cc_cpu`).  `DPCPU_ID_PTR(i,n)` is
  `dpcpu_off[i] + &DPCPU_NAME(n)`, so this proves `dpcpu_off[cpu] == 0`,
  i.e. the callout was moved to a CPU that was never initialised.
- `callout_cpu_switch()` (kern_timeout.c) does
  `new_cc = CC_CPU(new_cpu); CC_LOCK(new_cc); c->c_cpu = new_cpu;`
  with no validation of `new_cpu`.
- The module's `rtl_ips_nic_off()` tail-calls `linux_queue_delayed_work_on`
  with `movl $1,%edi`; the kernel's copy disassembles to
  `cmpl $0x400,%edi` (1024) and takes the `callout_reset_on(..., cpu=edi)`
  branch.
- With the module's exact CFLAGS the preprocessor reports
  `#define MAXCPU 1`; force-including `opt_global.h` first reports
  `#define MAXCPU 1024`.  `kern.smp.maxcpus=1024`.

**Why only SMP=1**

On 2+ vCPUs CPU 1 exists and the migrated callout lands in a real
`callout_cpu`.  On a 1-vCPU guest it lands in the zeroed linker-set entry.
Five captures, three different buckets (0x952, 0x4633, 0x3c45), always
`fault == bucket * 8` with a NULL `cc_callwheel`.

**Precedent**

Bug 241697 is the mirror image (kernel MAXCPU < 256, drm-kmod MAXCPU 256):
`panic: Invalid CPU in callout 256` at `callout_reset_sbt_on+0x36a` <-
`linux_queue_delayed_work_on+0x1db` <-
`intel_dp_init_connector`.  hselasky@ there: "drm-kms modules need default
values for some kernel parameters, because when building these we don't use
the config file used by the kernel."  emaste@ (2022-03-03): "There is a broad
issue with out-of-tree kernel modules not picking up kernel configuration
options; we need to develop a holistic solution for this."

<https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=241697>

**Suggested kernel-side hardening (any one is enough to turn the silent
NULL dereference into a clean failure)**

1. In `linux_queue_work_on()` / `linux_queue_delayed_work_on()`, validate the
   explicit `cpu` argument (`cpu >= 0 && cpu <= mp_maxid && !CPU_ABSENT(cpu)`)
   and fall back to the unbound path (or return false) instead of forwarding
   an impossible CPU.
2. In `callout_cpu_switch()`, `MPASS(new_cpu >= 0 && new_cpu <= mp_maxid &&
   !CPU_ABSENT(new_cpu))` unconditionally, not only under INVARIANTS.
3. Add `KASSERT(cpu <= mp_maxid ...)` parity to the `KASSERT` in
   `callout_reset_sbt_on()` for GENERIC kernels, or make the existing one a
   runtime check that returns an error.
4. Longer term: make `WORK_CPU_UNBOUND` a runtime value (or `-1`) so it cannot
   be confused across a module boundary.

**Module-side workaround (what this port does)**

`src/Makefile` now force-includes the module's `opt_global.h` before
`${LINUXKPI_INCLUDES}` and the compat glue, so `MAXCPU` matches the kernel
(1024) and `WORK_CPU_UNBOUND` is the same constant on both sides.  The
trade-off is that a kernel built with a non-default `options MAXCPU` needs the
module rebuilt against that kernel's `opt_global.h`/`KERNBUILDDIR`; this is
documented in `docs/INSTALL_FREEBSD_15_1.md`.

---

## Report B — linuxkpi: linuxkpi_ieee80211_ifattach() leaks lhw->workq (one
thread per load)

**Summary**

`sys/compat/linuxkpi/common/src/linux_80211.c` (releng/15.1, line 6903;
unchanged in main) creates an ordered workqueue named after the wiphy:

```c
lhw->workq = alloc_ordered_workqueue(wiphy_name(hw->wiphy), 0);
```

No `destroy_workqueue(lhw->workq)` exists anywhere in the file, including
`linuxkpi_ieee80211_iffree()` / `linuxkpi_ieee80211_free_hw()`.  Each
load/unload cycle therefore leaks one kernel thread.

**Measured (FreeBSD 15.1, rtl8723be port, clean boot)**

```
after load   0: rtlwifi0=1  net80211=1  rtl8723be_pci=4
after unload 0: rtlwifi0=1  net80211=0  rtl8723be_pci=0
after load   1: rtlwifi0=2  net80211=1  rtl8723be_pci=4
after unload 1: rtlwifi0=2  net80211=0  rtl8723be_pci=0
after load   2: rtlwifi0=3  net80211=1  rtl8723be_pci=4
after unload 2: rtlwifi0=3  net80211=0  rtl8723be_pci=0
```

Exactly +1 `rtlwifi0` thread per load, never released.  net80211's `ic_tq` and
the driver's own workqueue are freed every cycle (0 threads), so this is the
only leak.  `linux_create_workqueue_common()` starts one taskqueue thread named
exactly the workqueue name, which is why the leaked thread is `rtlwifi0`.

**Impact**

Unloading/reloading a linuxkpi wireless driver (or a suspend/resume cycle that
re-attaches it) leaks a kthread and its stack every time; a few hundred cycles
exhaust the thread limit.  It also makes the driver's own teardown look leaky.

**Suggested fix**

Destroy `lhw->workq` in `linuxkpi_ieee80211_iffree()` (or wherever the wiphy
is freed), after draining it.  Evidence file for this port:
`research/phase6_evidence/thread_leak_diagnosis.txt`.

## خلاصهٔ فارسی

- **گزارش A:** در linuxkpi مقدار `WORK_CPU_UNBOUND` برابر `MAXCPU` کامپایل‌تایم است.
  ماژول OOT که بدون `KERNBUILDDIR` و بدون `opt_global.h` اولیه ساخته شود،
  `MAXCPU=1` می‌گیرد؛ در حالی که کرنل GENERIC ۱۰۲۴ است.  نتیجه: `cpu=1` به
  `callout_reset_sbt_on` می‌رسد، کال‌اوت به CPU ۱ منتقل می‌شود و روی مهمان
  ۱-vCPU `cc_callwheel == NULL` باعث page fault در `bucket*8` می‌شود.
  باگ ۲۴۱۶۹۷ (i915kms / `Invalid CPU in callout 256`) همان کلاس است و
  emaste@ آن را مسئلهٔ فراگیر ماژول‌های OOT می‌داند.  پیشنهادِ سخت‌سازی کرنل:
  اعتبارسنجی `cpu` در `linux_queue_delayed_work_on`/`callout_cpu_switch`.
- **گزارش B:** تابع `linuxkpi_ieee80211_ifattach()` (linux_80211.c:6903) یک
  `alloc_ordered_workqueue(wiphy_name(...))` می‌سازد و هیچ‌جا
  `destroy_workqueue(lhw->workq)` وجود ندارد؛ هر load/unload یک رشته نشت
  می‌دهد (اندازه‌گیری: ۰→۱→۲→۳→۴).

این دو گزارش مستقل از درایور rtlwifi هستند و از ماژول خارج‌ازدرخت قابل رفع
نیستند؛ نسخهٔ انگلیسی آمادهٔ ارسال به Bugzilla در همین فایل است.
