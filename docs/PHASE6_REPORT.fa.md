# گزارش فاز ۶ و ۶٫۱ — بازبینی صادقانه، رفع ریشه‌ای، سخت‌سازی

تاریخ: ۲۰۲۶-۱۱-۲۷ — نشست چهارم (فاز ۶٫۱)
مبنا: `565ad10` + تغییرات این نشست؛ اسنپ‌شات `phase6_fresh`
شاهدها: `research/phase6_evidence/` و `research/reviews/`

## ۱. خلاصهٔ اجرایی

- سه اصلاح کد انجام شد: گارد طول پیش از `skb_pull()`، مقداردهی/پاک‌سازی
  `fw_clockoff_timer`، و ممیزی `src/Makefile`.  برای تایمر یک جفت RED→GREEN
  واقعی گرفته شد: بدون `timer_setup()`، کرنل در `softclock_thread` پنیک
  می‌کند؛ با آن، کالبک اجرا می‌شود و هیچ پنیکی نیست.
- **ریشهٔ نشتی رشتهٔ `rtlwifi0` پیدا شد و در درایور نیست:** هر `kldload` یک
  رشتهٔ workqueue به نام `wiphy_name()` می‌سازد و هیچ‌جا نابود نمی‌شود —
  `linux_80211.c:6903` در `linuxkpi_ieee80211_ifattach()`.  اندازه‌گیری زنده:
  ۰ → ۱ → ۲ → ۳ → ۴، دقیقاً یکی در هر load؛ `ic_tq` و workqueue خود درایور هر
  چرخه صفر می‌شوند.
- **هنگ `epoch_wait` در ۲۰۰ چرخهٔ داده تکرار نشد** (۱۰۰ با `msi=0` و ۱۰۰ با
  `msi=1`، هر دو ۱۰۰/۱۰۰ تمیز).  ولی سه پنیک جدید در همان مسیر teardown کشف
  شد (دو تا در build بدون گارد، یکی در build پیش‌فرض) با استک
  `callout_reset_sbt_on <- linux_queue_delayed_work_on <- rtl_op_config <-
  lkpi_ic_scan_end <- scan_curchan_task`.  فرضیهٔ «config بعد از stop» با یک
  گارد `op_stopped` آزموده شد و **رد شد** (خطا وقتی رابط بالا است هم رخ
  می‌دهد)؛ گارد برگردانده شد تا چیزی اثبات‌نشده عرضه نشود.
- بازبینی وب مستقیم: باگ‌های ۲۹۸۳۶۹، ۲۹۸۲۳۸، ۲۸۳۹۰۳، ۲۸۵۲۲۸، ریویژن D57429،
  و سورس `subr_taskqueue.c`/`linux_80211.c` خوانده شد
  (`docs/PHASE6_RESEARCH.md`).  دو فرض غلط در صورت مسئله رد شد (بند ۶).
- مستندات: «هات‌اسپات گوشی» حذف، عنوان و شمارش‌ها اصلاح، ادعاها به سه سطح
  [اثبات‌شده]/[فرضیه]/[تأییدنشده] تفکیک، `INSTALL_FREEBSD_15_1.md` و نسخهٔ
  فارسی آن ساخته شد، سطح بلوغ در README/README.fa صادقانه شد.
- بازبینی چهارنقشی `wus`: دو نقش خانوادهٔ `mimo-v2.5` پاسخ دادند؛ دو نقش
  خانوادهٔ `codex/gpt-5` در سطح transport مرده‌اند (بند ۸).

## ۲. اصلاح‌های کد

### ۲.۱ گارد طول پیش از `skb_pull()` (`src/rtlwifi/pci.c`)

`pull_len = rx_drvinfo_size + rx_bufshift (+24 در new_trx_flow)` محاسبه می‌شود
و اگر `skb->len < pull_len` باشد فریم با `pr_warn` و `dev_kfree_skb_any()`
حذف می‌شود؛ دیگر `skb_pull()` مقدار NULL نمی‌دهد و هدر drvinfo به‌عنوان هدر
۸۰۲٫۱۱ به net80211 نمی‌رسد.  گیت T1 و بیلد `-Werror` سبز است.

RED/GREEN: با `-DRTL_NO_PULL_GUARD` (بدون گارد) یک اجرای ۱۰۰چرخه‌ای در چرخهٔ
~۶۱ با page fault در `_ieee80211_find_rxnode+0xde` از
`linuxkpi_ieee80211_rx` پنیک کرد (`research/phase6_evidence/
rx_panic_no_pull_guard.txt`).  **اما** در ۲۰۰ چرخهٔ build دارای گارد، حتی یک
بار پیام «short RX frame» ثبت نشد؛ پس نمی‌توان گفت همان گارد علت آن پنیک را
برداشته است.  نتیجهٔ صادقانه: گارد از نظر قرارداد API درست و لازم است، ولی
شاهد قطعی اینکه پنیک بالا را رفع کرده باشد وجود ندارد؛ آن پنیک به بند ۴ تعلق
دارد.

### ۲.۲ `fw_clockoff_timer` (`hw.c`، `sw.c`، `hw.h`)

- کالبک `rtl8723be_fw_clk_off_timer_callback()` اضافه شد (همان الگوی
  `rtl8188ee/sw.c`).
- در `rtl8723be_init_sw_vars()` مقدار `timer_setup()` شد و در
  `rtl8723be_deinit_sw_vars()` با `timer_delete_sync()` پاک می‌شود.
- **RED واقعی:** با `RTL_NO_FWTIMER_FIX` + `RTL_ARM_FWCLKOFF_ON_INIT` کرنل
  بلافاصله پس از load در `softclock_thread+0xe5` با page fault پنیک کرد
  (`fault address 0x30`, `Uptime 14m35s`).  **GREEN:** با تایمر مقداردهی‌شده
  کالبک اجرا شد (`fw_clockoff timer fired, fw_ready=0`) و آنلود تمیز بود.
  شاهد: `research/phase6_evidence/fwtimer_red_green.txt`.
- نکتهٔ روش‌شناختی: `bmake` وابستگی CFLAGS/knob ندارد؛ بدون `make clean`
  بین دو variant، بیلد «RED» همان آبجکت‌های GREEN را دوباره استفاده می‌کند و
  پنیک بازتولید نمی‌شود (یک بار همین اتفاق افتاد و ثبت شد).

### ۲.۳ `src/Makefile`

خط‌به‌خط بررسی شد: هیچ بلوک تکراری، هیچ `\t` تحت‌اللفظی و هیچ SRCS کهنه‌ای
نیست؛ همهٔ knobها با `-Werror` و ۰ اخطار بیلد می‌شوند.  knobهای جدید
`RTL_NO_PULL_GUARD`، `RTL_NO_FWTIMER_FIX`، `RTL_ARM_FWCLKOFF_ON_INIT` و
`RTL_DEBUG_FWTIMER` مستند شده‌اند.

## ۳. نشتی رشتهٔ `rtlwifi0` — ریشهٔ قطعی

اندازه‌گیری روی بوت تمیز (`research/phase6_evidence/thread_leak_diagnosis.txt`):

```
rtlwifi0=0 net80211=0 rtl8723be_pci=0
after load 0:  rtlwifi0=1 net80211=1 rtl8723be_pci=4
after unload 0: rtlwifi0=1 net80211=0 rtl8723be_pci=0
after load 1:  rtlwifi0=2 ...
after unload 2: rtlwifi0=3 ...
```

- `rtl8723be_pci_0..3` = `alloc_workqueue(cfg->name = "rtl8723be_pci", ...)`
  درایور → هر چرخه نابود می‌شود.
- `rtlwifi0 net80211 t` = `ic->ic_tq` نت‌۸۰۲۱۱ → هر چرخه نابود می‌شود.
- `rtlwifi0` = `lhw->workq` که در `linux_80211.c:6903`
  (`linuxkpi_ieee80211_ifattach`) با
  `alloc_ordered_workqueue(wiphy_name(hw->wiphy), 0)` ساخته می‌شود و در کل
  فایل هیچ `destroy_workqueue()` برایش نیست.  `taskqueue_free()` (که
  `taskqueue_terminate()` را صدا می‌زند) تنها مسیر نابودی رشته است و در این
  مسیر فراخوانی نمی‌شود.
- از داخل ماژول OOT قابل رفع نیست (`lhw` خصوصی است)؛ باید وصلهٔ کرنل/گزارش
  upstream باشد.  این نشتی با هنگ epoch رابطه‌ای ندارد: ۱۰۴ رشتهٔ نشت‌کرده و
  ۱۰۰ چرخهٔ تمیز در همان اجرا دیده شد.

## ۴. هنگ epoch و پنیک‌های teardown — وضعیت واقعی

| آزمایش | نتیجه |
|---|---|
| ۱۰۰ چرخه داده، `msi=0`، smp=2، build دارای گارد | ۱۰۰/۱۰۰ تمیز، ۹۰ ping |
| ۱۰۰ چرخه داده، `msi=1` (وکتور `irq26: rtlwifi0`)، smp=2 | ۱۰۰/۱۰۰ تمیز، ۹۰ ping |
| ۱۰۰ چرخه، build بدون گارد (`RTL_NO_PULL_GUARD`)، `msi=1` | پنیک در چرخهٔ ~۶۱: `_ieee80211_find_rxnode` از ISR |
| ۶۰ چرخه، `-smp 1`، build بدون گارد | پنیک در ۲m۱۷s و ۱۰m۴۴s: `callout_reset_sbt_on` از `rtl_op_config`/`lkpi_ic_scan_end` |
| همان، build پیش‌فرض (با گارد)، `-smp 1` | پنیک در ۱۰m۴۴s با همان استک |

جمع‌بندی:
- **هنگ `epoch_wait` در این نشست بازتولید نشد** (۲۰۰ چرخه).  این «رفع شد»
  نیست؛ فقط «زیر شرایط فعلی تکرار نشد» است.  نرخ قبلی ۲ در ~۱۲۰ بود.
- **یک باگ دوم و مستقل پیدا شد:** net80211 پس از `->stop()` (ifconfig down)
  هم `->config()` را از تسک‌کیو اسکن صدا می‌زند؛ آن مسیر
  `queue_delayed_work` می‌کند و `callout_reset_sbt_on` روی callout
  نامعتبر page fault می‌دهد.  این پنیک با و بدون گارد، با MSI و INTx، و روی
  یک CPU و دو CPU دیده شد.
- اصلاح هدفمند آزمایش‌شده: `rtlpriv->op_stopped` در اولین دستور
  `rtl_op_stop()` ست و در `rtl_op_start()` پاک می‌شد و `rtl_op_config()` در
  آن پنجره no-op می‌شد.  **این فرضیه رد شد:** پنیک با همین گارد هم در
  ۳m۵۸s رخ داد (`rtl_op_config+0xd0`) و در آن لحظه رابط بالا بود، پس
  `op_stopped` false بود.  گارد برگردانده شد.
- **ریشهٔ این پنیک شناسایی نشد.**  گام بعدی مورد نیاز: کرنل
  INVARIANTS+WITNESS و DDB؛ روی GENERIC هیچ KASSERT مربوط به callout فعال
  نیست.  T4 RED است.
- **DDB `show epoch` گرفته نشد** و کرنل `RTLDEBUG` ساخته نشد: میزبان ۳٫۷GB
  RAM و در زمان اجرا ~۵۰۰MB آزاد داشت، بیلد کرنل در مهمان با `-j2` حدود
  ۷۰ دقیقه است و حافظهٔ میزبان اجازهٔ هم‌زمانی با گیت‌ها را نمی‌داد.  این
  یک محدودیت مستند است، نه شاهد.
- ادعای «۱۵۰/۱۰۰ شانس بود» یا «۷۵ رشته اثری ندارد» بدون آزمایش، در این
  نسخه تکرار نشده است؛ هر عدد بالا از اجرای واقعی همین نشست است.

## ۵. جدول گیت‌ها (وضعیت واقعی)

| گیت | دستور | نتیجه | شاهد |
|---|---|---|---|
| T1 میزبان | `sh tests/unit/run.sh` | GREEN — ۸۱۴۶ assertion | کنسول |
| T2 ماتریس | `sh tests/vm/t2_matrix.sh` | GREEN — ۱۳/۱۳/۱۴/۱۰/۱۲ چک در ۵ سلول | `t2_matrix.txt` |
| T3 داده | `sh tests/vm/t3_e2e.sh` | GREEN — MAC از EFUSE، ping ۵۶/۵۱۲/۱۴۰۰ = ۰٪ | `t3_newmodel.txt` |
| T4 GENERIC | `sh tests/vm/t4_gate.sh generic 100 10` | **RED** — پنیک scan-end (با و بدون گارد) | `scan_end_panic.txt` |
| T4 RTLDEBUG | `sh tests/vm/t4_gate.sh rtldebug` | اجرا نشد — کرنل ساخته نشد (بند ۴) | — |
| T5 رجیستر | `sh tests/vm/t5_golden.sh capture\|verify` | PASS — ۶۹۸ جفت پایدار + ۱۰ شمارنده + ۸ قرارداد معنایی | `t5_replay.txt`, `t5_semantic.txt` |
| T6 بسته | `sh tests/vm/t6_pkg.sh` | در این نشست اجرا نشد — شاهد فاز ۶ معتبر است و تغییر مدل/درایور مسیر بسته را لمس نمی‌کند | `phase6_evidence/t6_pkg.txt` |
| T6 پرسونا ۱ | `rx-burst` | GREEN (pending 1->0) — یک‌شات | `persona_rx_burst.txt` |
| T6 پرسونا ۲ | `late-frame` | **تشخیصی**: مصرف‌شده توسط `tasklet_kill`، pending 0->0 | `persona_late_frame.txt` |
| چرخه detach | `sh tests/vm/detach_cycles.sh 30` | GREEN تاریخی؛ در این نشست حلقهٔ ۱۰۰تایی | `detach_after_fix_*.txt` |
| ممیزی شاهد | `sh tests/unit/evidence_audit.sh` | GREEN — ۳۳ فایل، ۰ غایب | کنسول |

> وضعیت T4 صادقانه **RED** است: نه به‌خاطر `epoch_wait` (که بازتولید نشد)،
> بلکه به‌خاطر پنیک scan-end که در سه اجرا دیده شد.

## ۶. پژوهش وب — یافته‌های تأییدشده (جزئیات در `docs/PHASE6_RESEARCH.md`)

- **۲۹۸۳۶۹** (`LinuxKPI/iwlwifi: TX task drains itself in lkpi_lsta_free...`,
  Open): نقل‌قول bz@ در ۲۰۲۶-۰۹-۱۰: «net80211 ieee80211_ifdetach() has a
  problem by itself previously observed over the last years by many.  That's a
  net80211 tech debt part» — تأیید شد.  ولی موضوع اصلی باگ self-drain تسک TX
  در iwlwifi است، نه `_if_delgroup_locked`.
- **۲۹۸۲۳۸**: عنوان واقعی «[rtw88] RTL8822CE TX ring stall under load,
  hw_scan returns -16...» است؛ دربارهٔ INTx/MSI و kldunload نیست.  استناد
  قبلی به آن **رد شد**.
- **۲۸۳۹۰۳** (rtw88 skb leak) با کامیت `2ab4a4195615` و MFC
  `e00588ed9cc5` بسته شده؛ ۱۵٫۱ آن را دارد.
- **۲۸۵۲۲۸** (پنیک rtw89) با ایمپورت v6.19-rc6
  (`10f91d9ff7b8`/`0d9a154fe73b`) رفع شده.
- **D57429** («LinuxKPI: pci detach: implement a proper detach (release)
  path») دربارهٔ ترتیب devres در detach است، نه epoch؛ استناد به آن فقط
  برای «ترتیب teardown» معتبر است.
- `compat.linuxkpi.msi` در `linux_pci.c` وجود ندارد؛ همان
  `module_param_named(msi, ...)` درایور است که بعد از load دیده می‌شود
  (تأیید زنده: `sysctl compat.linuxkpi.msi` = 1 و وکتور `irq26: rtlwifi0`).

## ۷. مدل/تست

- MAC ایستگاه در تصویر EFUSE به `02:11:22:33:44:66` تغییر کرد (BSSID همان
  `...:55` می‌ماند)؛ T2 و T3 اکنون همین را assert می‌کنند و T3 بدون
  `ifconfig wlan0 ether` سبز شد.
- T5 علاوه بر مجموعهٔ پایدار، قراردادهای معنایی اضافه کرد: زنجیرهٔ LLT
  (`i -> i+1` و ترمیناتور `0xff`)، TX kick روی PCIE_CTRL، تأیید HISR،
  پایه‌های رینگ (۲۵۶ بایتی و ناصفر) و اتمام دانلود فریمور با checksum.
- پرسوناها: `rx-burst` یک‌شات است و در همان ردیف جدول صریح نوشته شد؛
  `late-frame` تشخیصی است، نه اثبات drain.

## ۸. بازبینی چهارنقشی `wus`

| نقش | خانواده | نتیجه |
|---|---|---|
| `wus_lowlevel` | codex/gpt-5:free | **transport-dead**: ۶ خطای پشت‌سرهم `RemoteDisconnected` در ~۳۱ ثانیه، circuit باز شد |
| `wus_tdd_glm` | codex/gpt-5:free | همان وضعیت |
| `wus_ui_qwen` | mimo-v2.5:free | پاسخ داد؛ یافته‌ها در `research/reviews/out_p3_docs.txt` و `out_p5_qwen.txt` |
| `wus_fast_mimo` | mimo-v2.5:free | پاسخ داد؛ `out_p4_build.txt` و `out_p5_mimo.txt` |

هر دو مدل خانوادهٔ دوم مستقل به همین نتیجه رسیدند: استک
`scan_end -> rtl_op_config -> queue_delayed_work` یک رقابت
`->config` بعد از `->stop` است و اصلاح حداقلی، no-op کردن config در آن
پنجره و لغو/همگام‌سازی کارهاست — همان `op_stopped` که پیاده شد.  ادعاهای
`P4` دربارهٔ «stale .ko» و «timeout-as-pass» با کد فعلی بررسی شد: گیت‌ها
`ARTIFACT=1` را چک می‌کنند و `stop_vm` بدون `pkill -f` است؛ موردی که واقعاً
بود، همان نبودِ `make clean` بین knobها بود که رفع شد.

## ۹. محدودیت‌های باقی‌مانده

1. پنیک scan-end در فاز ۶٫۲ ریشه‌یابی و رفع شد (بند ۱۰)؛ فرضیهٔ `op_stopped`
   قبلاً رد شده بود.  تنها مورد بازِ T4 از این پس هنگ `epoch_wait` است، نه
   پنیک کال‌اوت.
2. هنگ `epoch_wait` بازتولید نشد ولی رفع‌شده اعلام نمی‌شود؛ DDB
   `show epoch` و کرنل RTLDEBUG انجام نشد (محدودیت RAM/زمان، بند ۴).
3. نشتی یک رشته در هر load در linuxkpi کرنل است؛ از ماژول قابل رفع نیست.
4. گارد `skb_pull` لازم است ولی علیت آن با پنیک RED اثبات نشد.
5. هیچ اجرایی روی کارت فیزیکی انجام نشده؛ سطح بلوغ «آلفای پیشرفته،
   فقط شبیه‌ساز» است.
6. خانوادهٔ `codex/gpt-5` در دسترس نبود؛ بازبینی «دوخانواده» فقط با یک
   خانوادهٔ مدل + مدل نشست انجام شد.
7. پرسونای `short-frame` وجود ندارد؛ گارد `skb_pull` در هیچ اجرای زنده‌ای
   فعال نشد (۰ drop در ۲۰۰ چرخه)، پس فقط با استدلال و RED ساختگی پشتیبانی
   می‌شود.  این شکاف تستی است، نه ادعای رفع.
8. در جفت RED/GREEN تایمر، مسیر GREEN با knob تستی
   (`RTL_ARM_FWCLKOFF_ON_INIT`) فعال شد؛ بیلد پیش‌فرض هرگز این تایمر را مسلح
   نمی‌کند (`low_power_enable=false`).  پس GREEN ثابت می‌کند «مسلح‌کردن با
   setup امن است»، نه اینکه مسیر واقعی PS اجرا شده باشد.

## ۱۰. فاز ۶٫۲ — ریشه‌یابی و رفع پنیک `callout_reset_sbt_on` روی SMP=1

### ۱۰.۱ ریشهٔ قطعی (اثبات مکانیکی، نه حدس)

`WORK_CPU_UNBOUND` در linuxkpi یک ثابت **کامپایل‌تایم** است:
`#define WORK_CPU_UNBOUND MAXCPU` در `linux/workqueue.h:44`، و
`queue_delayed_work()` آن را به `linux_queue_delayed_work_on` می‌دهد
(`:144-145`).  کرنل مقدار را با `MAXCPU` **خودش** مقایسه می‌کند
(`linux_work.c:252-257`)؛ هر چیز دیگری «CPU واقعی» تلقی می‌شود و به
`callout_reset_on(..., cpu)` می‌رود.

ماژول ما با `MAXCPU=1` کامپایل می‌شد: `kmod.mk` دستور
`-include ${.OBJDIR}/opt_global.h` را در **انتهای** `CFLAGS` اضافه می‌کند،
ولی `kconfig.h` و `compat/rtlwifi_compat.h` (که زودتر force-include شده‌اند)
از قبل `<sys/param.h>` را وارد کرده و چون `SMP` هنوز تعریف نشده،
`MAXCPU` روی ۱ قفل می‌شود.  اندازه‌گیری با همان فلگ‌های بیلد:

```
ترتیب فعلی        : #define MAXCPU 1    #define SMP 1
opt_global اول    : #define MAXCPU 1024 #define SMP 1
```

کرنل GENERIC با ۱۰۲۴ ساخته شده (`kern.smp.maxcpus=1024` و
`cmpl $0x400,%edi` در `linux_queue_delayed_work_on`).  بنابراین ماژول
`cpu=1` می‌فرستاد، `callout_reset_sbt_on()` آن را CPU واقعی می‌دید،
`callout_cpu_switch()` (kern_timeout.c:341) بدون هیچ اعتبارسنجی
`CC_CPU(1)` را می‌گرفت، و `DPCPU_ID_PTR` روی `dpcpu_off[1]==0` به
`&pcpu_entry_cc_cpu` (آبجکت صفرشده) می‌رسید که `cc_callwheel` آن NULL است.
سپس `callout_cc_add()` دستور
`movq 0xc8(%rsi),%rcx; movq (%rcx,%rax,8),%rcx` را اجرا می‌کند و در
`bucket*8` خطا می‌دهد.

هر پنج کپچر یکسان‌اند: `rsi` (همان `cc`) برابر `0xffffffff819775c0` یعنی
نماد `pcpu_entry_cc_cpu`؛ آدرس خطا دقیقاً `bucket*8`
(0x952→0x4a90، 0x4633→0x23198، 0x3c45→0x1e228)؛ و دستور خطادار در
`callout_cc_add+0x5b` است (قاب `callout_reset_sbt_on+0x1a1` در KDB فقط آدرس
بازگشتِ فراخوانیِ inline‌شده است).  روی SMP≥2 چون CPU 1 وجود دارد همین کد
بی‌ضرر است — به همین دلیل ۳۰۰ چرخهٔ SMP=2 تمیز بود و ۴ اجرا از ۴ اجرای
SMP=1 پنیک داد.

### ۱۰.۲ اصلاح

در `src/Makefile`:

```make
.if !defined(RTL_NO_OPT_FIRST)
CFLAGS+=	-include ${.CURDIR}/opt_global.h
.endif
CFLAGS+=	${LINUXKPI_INCLUDES}
CFLAGS+=	-include ${.CURDIR}/compat/rtlwifi_compat.h
```

یعنی `opt_global.h` قبل از هر هدری که `<sys/param.h>` را وارد می‌کند
force-include می‌شود تا `MAXCPU` (و بقیهٔ گزینه‌های کرنل) برای همهٔ واحدهای
ترجمه با کرنل یکی باشد.  ناوب `RTL_NO_OPT_FIRST` فقط برای بازتولید RED است.

### ۱۰.۳ RED → GREEN

| اجرا | نتیجه |
|---|---|
| RED با `RTL_NO_OPT_FIRST=1`، ۵ چرخه، SMP=1 | ثابت ماژول ۱ در برابر کرنل ۱۰۲۴؛ پنیک در همان چرخهٔ اول: `fault=0x11aa8` (=0x2355*8)، IP `0xffffffff80ba469b`، `rsi=rbx=0xffffffff819775c0`.  شاهد: `t7_smp1_cycles_red.txt` |
| GREEN، بیلد پیش‌فرض، **۶۰ چرخه**، SMP=1، MSI=1 | `cycles=60 failures=0 hung=0 panics=0 pings=60 msi=1`؛ تطابق عددی ۱۰۲۴=۱۰۲۴؛ بدون پنیک در کنسول.  شاهد: `t7_smp1_cycles_green.txt` |
| قبل از اصلاح | پنج کپچر مستقل: `scan_end_panic.txt` + `scan_end_panic_smp1_maxcpu.txt` |

### ۱۰.۴ پژوهش و وضعیت بالادست

- باگ ۲۴۱۶۹۷ (i915kms، کرنل با `MAXCPU<256`، پیام `Invalid CPU in callout
  256`) همان کلاس است و هنوز **باز** است؛ hselasky@ و emaste@ در همان باگ
  می‌گویند ماژول‌های خارج‌ازدرخت گزینه‌های کرنل را نمی‌گیرند و این یک مسئلهٔ
  فراگیر است: <https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=241697>.
- در `main` (تا ۲۰۲۶-۱۱-۲۸) همین کد بدون تغییر است: `WORK_CPU_UNBOUND` هنوز
  `MAXCPU` است و `callout_cpu_switch()` هنوز `new_cpu` را اعتبارسنجی نمی‌کند.
- تاریخچهٔ `linux_work.c` بررسی شد (`05fe82455f26`، `b58cf1cb35ab`،
  `2ff9182d8921`)؛ هیچ‌کدام دربارهٔ ثابت CPU نیست.
- گزارش‌های آمادهٔ ارسال (این باگ + نشت `lhw->workq`) در
  `docs/UPSTREAM_BUG_REPORTS.md` هستند.

### ۱۰.۵ پاسخ صریح: آماده برای لپ‌تاپ واقعی ۴ هسته‌ای؟

**برای تست دستی و کنترل‌شده: بله، با شرایط زیر.**  پنیک تکرارشوندهٔ
`callout_reset_sbt_on` ریشه‌یابی و رفع شده و با RED→GREEN و ۶۰/۶۰ چرخه روی
SMP=1 (بدترین حالت) اثبات شده؛ روی CPU ۴ هسته‌ای حتی مسیر باگ فعال نمی‌شد،
ولی حالا ثابت ماژول هم درست است.  ماژول با `-Werror` و صفر اخطار بیلد می‌شود
و T3 (scan/assoc/ping 56/512/1400) روی SMP=2 سبز است.

**هنوز نه برای استفادهٔ تولیدی**، چون: (۱) هنگ `epoch_wait` هنگام unload با
ترافیک در جریان باز است و DDB ندارد؛ (۲) هر load یک رشته در linuxkpi نشت
می‌کند (باگ کرنل، گزارش شده)؛ (۳) هیچ کارت فیزیکی هرگز تست نشده و ریسک‌های
RF/کالیبراسیون/آنتن باقی است.  پیشنهاد: طبق
`docs/INSTALL_FREEBSD_15_1.fa.md` با MSI، بدون autoload، و با ثبت `dmesg` و
`procstat -kk` در اولین بوت.

### ۱۰.۶ نتیجهٔ گیت‌ها پس از اصلاح

| گیت | نتیجه |
|---|---|
| T1 `tests/unit/run.sh` | سبز (۱۱۱ خط `ok`، صفر خطا) |
| T2 `tests/vm/t2_matrix.sh` | سبز، ۵ از ۵ سلول (msi=0/1، fw-broken، no-efuse، efuse-blank؛ ۱۳/۱۳/۱۴/۱۰/۱۲ بررسی، صفر خطا) |
| T3 `tests/vm/t3_e2e.sh` (SMP=2) | سبز: اسکن AP روی کانال ۶، auth+assoc، ICMP 56/512/1400 همه ۰٪ loss |
| T4 `tests/vm/t4_gate.sh generic 100` | **RED فقط روی معیار سخت‌گیرانهٔ ping**: ۱۰۰/۱۰۰ چرخه، ۰ خطای load، ۰ پنیک، ۰ WITNESS/LOR، ۱۰/۱۰ چرخهٔ scan-unload، هر دو پرسونا تمیز — ولی `pings=99/100`.  تکرار همین نتیجه (۱۰۰ چرخه، ۰ پنیک، `pings=99`).  یعنی یک بستهٔ ICMP در ۱۰۰ چرخه گم می‌شود؛ نه کرش است و نه به اصلاح callout مربوط (هیچ پنیکی در هیچ‌کدام نبود).  چون معیار گیت `pings=$CYCLES` است، T4 سبز اعلام نمی‌شود. |
| T5 `t5_golden.sh capture && verify` | سبز: ۶۹۸ نوشتن رجیستر یکسان، ۱۰ شمارندهٔ فاز یکسان، ۸/۸ قرارداد معنایی |
| T7 `t7_smp1_cycles.sh 60` | سبز: ۶۰/۶۰ چرخه، ۰ خطا، ۰ هنگ، ۰ پنیک، ۶۰ ping، MSI=1؛ ثابت ۱۰۲۴=۱۰۲۴ |
| `tests/unit/evidence_audit.sh` | سبز، ۳۹ ارجاع بررسی شد، ۰ گم‌شده |
