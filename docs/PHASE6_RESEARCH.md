# Phase 6.1 — direct source research (verified, with URLs)

Everything here was read from the named source during this session.  Items that
were only seen in a search result and not opened are marked **unverified** and
are not used as evidence anywhere else in the tree.

## 1. FreeBSD bug 298369 — the quote the port relies on

<https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=298369>

- Summary (REST API, read 2026-11-27):
  `LinuxKPI/iwlwifi: TX task drains itself in lkpi_lsta_free, blocking unload
  and causing a deadlkres panic`
- Status: Open, Product Base System, Component wireless, Version 16.0-CURRENT,
  created 2026-09-10T16:32:31Z.
- Reporter's own description: the LinuxKPI Wi-Fi transmit task waits
  synchronously for its own completion during station destruction, holding the
  wiphy mutex; `kldunload if_iwlwifi` hung and the deadlock watchdog later
  panicked.  The deadlock message is
  `deadlres_td_sleep_q: possible deadlock detected ... (iwlwifi0 net80211 t)`.
- **bz@ (linuxkpi_wlan maintainer), comment 2026-09-10T19:02:14Z, verbatim:**

  > There's actually two issues here:
  >
  > (a) the net80211 ieee80211_ifdetach() has a problem by itself previously
  > observed over the last years by many.  That's a net80211 tech debt part and
  > will likely be addressed at some time.
  >
  > (b) for the LinuxKPI TX callback I had previous private reports; I do have a
  > local patch which will fix that problem; the patch also changes data
  > structures and locks in order to be able to get closer Linux expectations of
  > drivers (rtw89 has assertions triggered without it).  I am done through 2 of
  > three of the list and lock changes and it'll likely be out in a week or so...

  A later comment (2026-09-11) marks bug 298381 as a duplicate.

**What this does and does not prove.**  It proves that a FreeBSD wireless
maintainer considers `ieee80211_ifdetach()` itself problematic and calls it
long-standing net80211 tech debt.  It does **not** prove that this port's hang
is that bug: 298369's concrete defect is an iwlwifi/LinuxKPI TX-task self-drain,
not `_if_delgroup_locked()`.  The port's report must therefore say "this is the
area bz@ calls tech debt", not "this is bug 298369".

## 2. FreeBSD bug 298238 — not what the task description assumed

<https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=298238>

- Summary (REST API): `[rtw88] RTL8822CE TX ring stall under load, hw_scan
  returns -16, requires full poweroff to recover`
- Status: Open, Version 15.1-RELEASE, created 2026-09-06.
- The report is about TX stalls and the software-scan fallback on an RTL8822CE,
  not about INTx-vs-MSI unload hangs.  The only MSI statement is the reporter's
  loader.conf line `compat.linuxkpi.rtw88_pci_disable_msi: 0 # MSI must be ON
  for TX to work` — a per-driver rtw88 tunable, not a generic linuxkpi one.
- bz@'s reply (2026-09-06) confirms: no BGSCAN support in LinuxKPI, `-bgscan`
  is the default; Realtek drivers return a specific value when HW scan is
  unavailable so the stack falls back to software scan, "a massive pain in the
  LinuxKPI compat code"; 11n/11ac code exists but is not enabled because the
  driver is not stable.

**Consequence for this project:** do not cite 298238 as evidence for an
"INTx vs MSI" teardown bug.  There is no such statement in that bug.  The MSI
question for this port is tested directly (`compat.linuxkpi.msi=0/1`), not
inferred from 298238.

## 3. Bug 283903 — rtw88 skb leak (closed, fixed)

<https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=283903>

- `rtw88: possible skb leak`; the c2h queue grew without bound after memory
  pressure (`lkpiskb` reached 2 GB in a reporter's `vmstat -m`).
- Fixed by commit `2ab4a41956159e7c974979693cb0b13cf552128e`
  ("LinuxKPI: skbuff: add synchronization primitives and missing bits",
  bz@, 2025-02-23, PR 283903) and MFC'd to stable/14 as
  `e00588ed9cc572d1ec02a00b6d9006982ea1ce83`.
- Relevance: 15.1 contains this fix; the port's skb handling is built on the
  fixed linuxkpi skbuff.  It is not the cause of the `rtlwifi0` thread leak.

## 4. Bug 285228 — rtw89 panic (closed by a vendor import)

<https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=285228>

- `rtw89 Kernel panic after few packets over WiFi (apprently in
  lkpi_wiphy_work)`; panic in `lkpi_wiphy_work+0x157` from
  `linuxkpi_short_wq_N`, reached by `ifconfig wlan0 up`.
- Root cause per the reporters: concurrent access to `rtwdev->c2h_queue`.
- Fixed by importing Linux v6.19-rc6: commit
  `10f91d9ff7b827aac6035e224e6ddc2c79f3a0cd` (main) and
  `0d9a154fe73ba61951708f277bf9aee992588545` (stable/15), both PR 285228.

## 5. Phabricator D57429 — LinuxKPI PCI detach/release ordering

<https://reviews.freebsd.org/D57429> — **Closed**, authored by bz@ 2026-06-04,
commits `rG19a8d8f55f07` and `rG66b25ddf9125`.

Summary read from the revision page: the old `linux_pci_detach_device()`
tore down resources that the devres cleanup still needed, panicking in
`lkpi_dma_unmap < lkpi_dmam_free_coherent < lkpi_devres_release_free_list).
The fix moves most cleanup into the `(*release)` callback, runs the driver's
remove first, and clears the release callback when it cannot know whether
`pci_dev_put()` dropped the last reference.

Relevance: this is the correct place to look for "detach tears down something
the later devres pass still needs".  It is **not** an epoch/net80211 fix and does
not explain `_if_delgroup_locked()`.

## 6. `sys/kern/subr_taskqueue.c` (releng/15.1) — why the leak is not `ic_tq`

Fetched from
<https://cgit.freebsd.org/src/plain/sys/kern/subr_taskqueue.c?h=releng/15.1>.
`taskqueue_free()` is the only destroy path:

```c
void
taskqueue_free(struct taskqueue *queue)
{
	TQ_LOCK(queue);
	queue->tq_flags &= ~TQ_FLAGS_ACTIVE;
	taskqueue_terminate(queue->tq_threads, queue);
	KASSERT(LIST_EMPTY(&queue->tq_active), ("Tasks still running?"));
	KASSERT(queue->tq_callouts == 0, ("Armed timeout tasks"));
	mtx_destroy(&queue->tq_mutex);
	free(queue->tq_threads, M_TASKQUEUE);
	free(queue->tq_name, M_TASKQUEUE);
	free(queue, M_TASKQUEUE);
}
```

`taskqueue_terminate()` ends the threads created by
`taskqueue_start_threads()`.  So a `taskqueue_free()` on `ic->ic_tq`
(`net80211/ieee80211.c:418`) or on the driver's own workqueue
(`linux_work.c: linux_destroy_workqueue() -> taskqueue_free()`) cannot leak a
thread — and the live measurement agrees: after every unload there are zero
`rtlwifi0 net80211 taskq` and zero `rtl8723be_pci_N` threads.

## 7. `linux_80211.c` (releng/15.1) — the actual thread leak

Fetched from
<https://cgit.freebsd.org/src/plain/sys/compat/linuxkpi/common/src/linux_80211.c?h=releng/15.1>.
In `linuxkpi_ieee80211_ifattach()`:

```c
	/* We do it this late as wiphy->dev should be set for the name. */
	lhw->workq = alloc_ordered_workqueue(wiphy_name(hw->wiphy), 0);
	if (lhw->workq == NULL)
		return (-EAGAIN);
```

`grep -n workq linux_80211.c` returns only lines 6903/6904 (create),
8690 and 8703 (queue work).  There is **no** `destroy_workqueue(lhw->workq)`
anywhere in the file, including `linuxkpi_ieee80211_iffree()` /
`linuxkpi_ieee80211_free_hw()`.  `linux_create_workqueue_common()` in
`linux_work.c` starts one thread named exactly the workqueue name
(`taskqueue_start_threads(..., "%s", name)`), which is why the leaked thread is
named `rtlwifi0` — `wiphy_name()` for this device.

Live confirmation (clean boot, `research/phase6_evidence/thread_leak_diagnosis.txt`):

```
rtlwifi0=0  net80211=0  rtl8723be_pci=0
after load   0: rtlwifi0=1  net80211=1  rtl8723be_pci=4
after unload 0: rtlwifi0=1  net80211=0  rtl8723be_pci=0
after load   1: rtlwifi0=2  net80211=1  rtl8723be_pci=4
after unload 1: rtlwifi0=2  net80211=0  rtl8723be_pci=0
after load   2: rtlwifi0=3  net80211=1  rtl8723be_pci=4
after unload 2: rtlwifi0=3  net80211=0  rtl8723be_pci=0
```

Exactly one `rtlwifi0` thread per load, never released.  This is a linuxkpi
defect, not a defect of the OOT module, and it cannot be fixed from the module
(no public API exposes `lhw->workq`).

## 8. `compat.linuxkpi.msi` — it is the driver's own module parameter

`sys/compat/linuxkpi/common/src/linux_pci.c` (releng/15.1) contains no
`compat.linuxkpi.msi` tunable (`grep TUNABLE` is empty).  The sysctl exists
only after the driver is loaded, because
`module_param_named(msi, rtl8723be_mod_params.msi_support, bool, 0444)`
(sw.c) is bridged by linuxkpi's moduleparam.h into `compat.linuxkpi.<name>`.
That is why `t2_matrix.sh` reads it back only after `kldload`.

## 9. Searches that returned nothing usable

- StackOverflow / FreeBSD forums / freebsd-wireless archive / r/freebsd:
  searched for `_if_delgroup_locked NET_EPOCH_WAIT`, `epoch_wait_preempt
  if_detach`, `sched_ule_bind epoch`.  No report with a matching stack was
  found in the material reachable from this host; those queries remain
  **unverified** and are not cited.
- The claim "75 idle threads have no effect on the epoch" could not be traced
  to any test in the previous sessions; it is treated as unproven, and this
  session measured the opposite direction instead (100 leaked threads and no
  hang in a 100-cycle run — see the phase report).

## خلاصهٔ فارسی

- باگ ۲۹۸۳۶۹ واقعی است و نقل‌قول bz@ دربارهٔ «بدهی فنی net80211 در
  `ieee80211_ifdetach()`» دقیقاً همان است که نقل شده؛ ولی موضوع اصلی آن باگ
  self-drain تسک TX در iwlwifi است، نه `_if_delgroup_locked`.
- باگ ۲۹۸۲۳۸ دربارهٔ INTx/MSI و kldunload نیست؛ دربارهٔ استال رینگ TX در
  RTL8822CE و بازگشت `-16` از hw_scan است.  استناد قبلی به آن اشتباه بود.
- نشتی رشته از `ic_tq` یا workqueue درایور نیست (هر دو با
  `taskqueue_free()` درست نابود می‌شوند و اندازه‌گیری زنده هم صفر می‌دهد)؛
  از `alloc_ordered_workqueue(wiphy_name(...))` در
  `linuxkpi_ieee80211_ifattach()` است که هیچ‌جا destroy نمی‌شود.
- `compat.linuxkpi.msi` توّنابل خود درایور است، نه linuxkpi؛ فقط بعد از
  kldload دیده می‌شود.

## 10. Phase 6.2 — `WORK_CPU_UNBOUND` is a compile-time `MAXCPU` (root cause of
the 1-vCPU scan-end panic)

Everything in this section was read on 2026-11-28 from `releng/15.1` (and
`main` where stated) via cgit; the URLs are inline.  It closes the "root cause
unknown" entry of §7 of the ledger.

### 10.1 Kernel side

- `sys/amd64/include/param.h:60-66`
  (<https://cgit.freebsd.org/src/plain/sys/amd64/include/param.h?h=releng/15.1>):

  ```c
  #ifdef SMP
  #ifndef MAXCPU
  #define MAXCPU          1024
  #endif
  #else
  #define MAXCPU          1
  #endif
  ```

- `sys/compat/linuxkpi/common/include/linux/workqueue.h:44` and `:144-145`
  (<https://cgit.freebsd.org/src/plain/sys/compat/linuxkpi/common/include/linux/workqueue.h?h=releng/15.1>):

  ```c
  #define WORK_CPU_UNBOUND MAXCPU
  #define queue_delayed_work(wq, dwork, delay) \
          linux_queue_delayed_work_on(WORK_CPU_UNBOUND, wq, dwork, delay)
  ```

  So the "unbound" sentinel is a **compile-time constant**, not a runtime
  value.

- `linux_work.c:214-260`
  (<https://cgit.freebsd.org/src/plain/sys/compat/linuxkpi/common/src/linux_work.c?h=releng/15.1>):

  ```c
  } else if (unlikely(cpu != WORK_CPU_UNBOUND)) {
          callout_reset_on(&dwork->timer.callout, delay,
              &linux_delayed_work_timer_fn, dwork, cpu);
  } else {
          callout_reset(&dwork->timer.callout, delay,
              &linux_delayed_work_timer_fn, dwork);
  }
  ```

  The kernel compares with **its own** `WORK_CPU_UNBOUND` and otherwise treats
  the value as a real CPU id.  There is no range validation.

- `sys/kern/kern_timeout.c` (releng/15.1):
  `callout_reset_sbt_on()` at line 939; the guard
  `KASSERT(cpu >= 0 && cpu <= mp_maxid && !CPU_ABSENT(cpu), ...)` at line 966
  is compiled out on GENERIC (no INVARIANTS).  `callout_cpu_switch()` at line
  341 does:

  ```c
  c->c_cpu = CPUBLOCK;
  spinlock_enter();
  CC_UNLOCK(cc);
  new_cc = CC_CPU(new_cpu);
  CC_LOCK(new_cc);
  spinlock_exit();
  c->c_cpu = new_cpu;
  ```

  with no validation of `new_cpu`.

- `sys/sys/pcpu.h:128` and `sys/kern/subr_pcpu.c:116`:
  `DPCPU_ID_PTR(i, n)` is `dpcpu_off[i] + &DPCPU_NAME(n)`, and `dpcpu_off[i]`
  is written only for CPUs initialized by `pcpu_init()`.  For a CPU that does
  not exist the array entry stays 0, so `CC_CPU(i)` is the **linker-set entry
  itself** (`pcpu_entry_cc_cpu`), a zeroed object with `cc_callwheel == NULL`.

### 10.2 Build side

- `sys/conf/kmod.mk:129-133`
  (<https://cgit.freebsd.org/src/plain/sys/conf/kmod.mk?h=releng/15.1>):

  ```make
  .if defined(KERNBUILDDIR)
  CFLAGS+= -DHAVE_KERNEL_OPTION_HEADERS -include ${KERNBUILDDIR}/opt_global.h
  .else
  SRCS+=          opt_global.h
  CFLAGS+=        -include ${.OBJDIR}/opt_global.h
  .endif
  ```

  The force-include is appended at the **end** of `CFLAGS`.

- `sys/conf/config.mk:8-11` generates that `opt_global.h` (no KERNBUILDDIR)
  with `#define SMP 1` (`touch` + `echo`).

- Our `src/Makefile` puts `${LINUXKPI_INCLUDES}` (which carries
  `-include .../linux/kconfig.h`) and `-include compat/rtlwifi_compat.h`
  **before** kmod.mk's `opt_global.h`.  One of those headers includes
  `<sys/param.h>` while `SMP` is still undefined, so `MAXCPU` is frozen at 1
  for every translation unit.  Measured in the guest with the exact flags:

  ```
  current order    : #define MAXCPU 1     #define SMP 1
  opt_global first : #define MAXCPU 1024  #define SMP 1
  ```

- The running kernel disagrees: `kern.smp.maxcpus: 1024`, and
  `linux_queue_delayed_work_on` disassembles to `cmpl $0x400,%edi`
  (0x400 = 1024) followed by `jne` to
  `movl %edi,%r9d` before the shared `callout_reset_sbt_on` call.

### 10.3 Consequence, measured

`rtl_ips_nic_off()` (a tail call, so its frame is absent from the KDB
backtrace) passes `movl $1,%edi`; the kernel takes the "real CPU" branch and
`callout_cpu_switch()` moves the callout to CPU 1 on a 1-vCPU guest.  The
fault is exactly `cc_callwheel[bucket]` with `cc == &pcpu_entry_cc_cpu`; the
fault address equals `bucket * 8` in all five captures (0x952 -> 0x4a90,
0x4633 -> 0x23198, 0x3c45 -> 0x1e228).  On SMP=2 CPU 1 exists and the same
code is harmless, which is why 300 consecutive SMP=2 cycles were clean while
SMP=1 panicked in 4/4 runs.

### 10.4 Upstream status — is it a known bug?

- **Bug 241697** (opened 2019-11-04, still **Open**)
  <https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=241697> is the mirror
  image: a custom kernel with `MAXCPU < 256` loading `i915kms.ko` (built with
  MAXCPU 256) panics with `Invalid CPU in callout 256` in
  `callout_reset_sbt_on+0x36a` <- `linux_queue_delayed_work_on+0x1db` <-
  `intel_dp_init_connector`.  hselasky@ in that bug: the drm-kms modules "need
  default values for some kernel parameters, because when building these we
  don't use the config file used by the kernel".  emaste@ (2022-03-03):
  "There is a broad issue with out-of-tree kernel modules not picking up
  kernel configuration options; we need to develop a holistic solution for
  this."  That is exactly our class of bug; the difference is only the
  direction of the mismatch (module 1 < kernel 1024 instead of module > kernel)
  and the fact that on GENERIC the KASSERT is absent, so instead of a clean
  panic the callout is migrated to an absent CPU and dereferences NULL.
- **`main` still has it** (fetched 2026-11-28): `WORK_CPU_UNBOUND` is still
  `MAXCPU`, the `callout_reset_on(..., cpu)` branch is unchanged, and
  `callout_cpu_switch()` still does not validate `new_cpu`.
- **History reviewed** (`linux_work.c`, `releng/15.1` and `main`):
  `05fe82455f26` "linuxkpi: races between linux_queue_delayed_work_on() and
  linux_cancel_delayed_work_sync()", `b58cf1cb35ab` "Fix race condition in
  linuxkpi workqueue", `2ff9182d8921` "LinuxKPI: account for delayed work
  cancelled after taskqueue dequeue".  All three are about the queue/cancel
  state machine, none about the CPU sentinel.  `kern_timeout.c` history shows
  no validation change in `callout_cpu_switch`.
- **In-tree drivers** (rtw88, rtw89, iwlwifi) are built as part of the kernel
  tree and use the same `opt_global.h`, so their `WORK_CPU_UNBOUND` always
  matches.  No SMP=1 bug report for them was found; bug 241697 is the
  out-of-tree precedent (drm-kmod/i915), which is the same build pattern as
  this port.

### 10.5 What this does and does not prove

- **Proved:** the module's `WORK_CPU_UNBOUND` was 1 and the kernel's 1024; the
  callout was migrated to CPU 1; `CC_CPU(1)` was the zeroed linker-set entry;
  `cc_callwheel` was NULL; the fault address is `bucket * 8`.  The fix
  (force-include `opt_global.h` first) changes the module constant to 1024
  and the RED knob restores 1 and reproduces the panic.
- **Not proved:** that the kernel is wrong to trust its own compile-time
  constant.  The kernel-side hardening (validate the CPU) is a robustness
  improvement, not the root cause.  The root cause is the OOT build not
  carrying the kernel's configuration, which upstream itself calls a broad
  issue (emaste@, bug 241697).
- **Limit of the fix:** it hard-codes the GENERIC amd64 value (1024) via
  `SMP`.  A kernel built with a different `options MAXCPU` requires rebuilding
  the module with that kernel's `opt_global.h` (or `KERNBUILDDIR`).  This is
  documented in the install guide.

## 11. Phase 6.2 — the one-vCPU scan-end panic after the fix

After the include-order fix the module constant matches the kernel and the
panic path is gone.  A new gate, `tests/vm/t7_smp1_cycles.sh`, proves it in two
independent ways: (a) it disassembles the built `rtl_ips_nic_off` and compares
the immediate passed as `WORK_CPU_UNBOUND` with `sysctl kern.smp.maxcpus`;
(b) it runs N data-path cycles on a 1-vCPU guest and counts panics/hangs.
`RTL_NO_OPT_FIRST=1` rebuilds the pre-fix order and reproduces the panic
(`research/phase6_evidence/t7_smp1_cycles_red.txt`); the default build is green
(`t7_smp1_cycles_green.txt`).

## خلاصهٔ فارسی (فاز ۶٫۲)

- ریشهٔ پنیک `callout_reset_sbt_on` روی `SMP=1` پیدا و اثبات شد:
  `WORK_CPU_UNBOUND` در linuxkpi برابر `MAXCPU` **کامپایل‌تایم** است. ماژول
  OOT ما با `MAXCPU=1` کامپایل می‌شد (چون `opt_global.h` که `SMP` را تعریف
  می‌کند، بعد از `kconfig.h` و glue ما force-include می‌شد و `sys/param.h`
  زودتر `MAXCPU=1` را قفل می‌کرد)، ولی کرنل با `MAXCPU=1024` ساخته شده بود.
- در نتیجه `queue_delayed_work` مقدار `cpu=1` را به
  `linux_queue_delayed_work_on` می‌داد، کرنل آن را «CPU واقعی» می‌دید،
  `callout_cpu_switch` کال‌اوت را به CPU 1 منتقل می‌کرد، و روی مهمان
  ۱-vCPU `CC_CPU(1)` برابر `&pcpu_entry_cc_cpu` (آبجکت صفرشده) می‌شد که
  `cc_callwheel` آن NULL است ⇒ خطای صفحه در `callwheel[bucket]`.
  آدرس خطا در هر ۵ کپچر دقیقاً `bucket * 8` بود.
- اصلاح: در `src/Makefile` فایل `opt_global.h` قبل از
  `${LINUXKPI_INCLUDES}` و glue به‌صورت اجباری include می‌شود تا `MAXCPU`
  با کرنل یکی شود (۱۰۲۴). ناوب `RTL_NO_OPT_FIRST` ترتیب قدیمی را برمی‌گرداند
  و برای اجرای RED استفاده می‌شود.
- این باگ در `main` هم (تا تاریخ ۲۰۲۶-۱۱-۲۸) وجود دارد؛ باگ ۲۴۱۶۹۷
  (i915kms / `Invalid CPU in callout 256`) همان کلاس را برای ماژول‌های OOT
  مستند می‌کند و emaste@ آن را «مسئلهٔ فراگیر ماژول‌های خارج‌ازدرخت»
  می‌نامد. گزارش آماده در `docs/UPSTREAM_BUG_REPORTS.md` است.
- گیت جدید `T7` هم تطابق عددی (objdump در برابر `kern.smp.maxcpus`) و هم
  ۶۰ چرخهٔ دادهٔ واقعی روی ۱ vCPU را می‌سنجد.
