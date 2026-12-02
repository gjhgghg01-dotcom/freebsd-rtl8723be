# فاز ۷ — ریشه‌یابی روی سخت‌افزار واقعی: محاسبهٔ طول RX

وضعیت: رفع باگ درایور + هم‌ترازی مدل + تلمتری + اسکریپت‌های سمت FreeBSD.
تاریخ: ۲۰۲۶-۱۱-۲۹.  مبنا: کامیت `919a54d` (فاز ۶٫۲٫۱).

## ۰. خلاصه

فیلد `PKT_LEN` در RX descriptor تراشهٔ RTL8723BE فقط طول فریم ۸۰۲٫۱۱ (به‌همراه
FCS) است و هدر ۳۲ بایتی driver-info را که دستگاه ابتدای همان بافر DMA
می‌نویسد **شامل نمی‌شود**.  پورت خلاف این را فرض کرده بود.  روی لپ‌تاپ این
یعنی:

* هر فریم تحویلی **۳۲ بایت بریده** می‌شد (بیکن‌ها و probe responseها
  IEهای انتهایی را از دست می‌دادند؛ فریم‌های داده انتهای payload را)،
* هر فریم کوتاه‌تر از ۳۲ بایت با پیام مشاهده‌شدهٔ
  `short RX frame: len=30 pull=32` **دور ریخته** می‌شد،
* در نتیجه net80211 نمی‌توانست لیست اسکن را پر کند، احراز هویت/انجمن انجام
  نمی‌شد و DHCP/ARP/ICMP هیچ‌گاه کار نمی‌کرد.

اکنون `src/rtlwifi/pci.c` پیش از جداکردن هدر،
`PKT_LEN + drvinfo + shift` بایت را از skb مطالبه می‌کند؛ این دقیقاً معادل
کاری است که Linux با `skb_put(len); skb_reserve(drvinfo)` می‌کند — چون
`skb_pull()` در linuxkpi از `len` کم می‌کند، ترکیب دو فراخوانی باید
متفاوت باشد.

## ۱. اجرای سخت‌افزار واقعی چه نشان داد

روی ایسوس E402MA (FreeBSD 15.1-RELEASE-p6، GENERIC، MAXCPU=1024) این موارد
تأیید شد:

| مورد | شاهد |
|---|---|
| لود/آنلود ماژول | `rtlwifi0: ...`، `rtlwifi0: detached`، بدون پنیک |
| فریمور | `successfully loaded firmware image 'rtlwifi/rtl8723befw_36.bin'` |
| rfkill | `rtlwifi: wireless switch is on` |
| MAC از EFUSE | `02:00:00:00:00:01` (نه fallback `02:00:00:...`) |
| MSI | `irq93: rtlwifi0` اختصاصی، شمارندهٔ وقفه صعودی |
| wlan0 | ساخته شد، `linuxkpi: Using chanctx emulation.` |
| اسکن | تنها یک AP: `Neighbor_AP_3` (`02:00:00:00:00:02`)، کانال ۱ |

ناموفق: تکرار `short RX frame: len=38 pull=32` و `len=30 pull=32`، دیده‌نشدن
هات‌اسپات `TEST_AP` در هیچ اسکنی، و نرسیدن `wpa_supplicant` به `associated`.

## ۲. ریشهٔ باگ

### ۲٫۱ حساب سرانگشتی خودِ سخت‌افزار

دو خط لاگ همهٔ اثبات را در خود دارند:

```
short RX frame: len=30 pull=32, dropped
```

`pull` همان `drvinfo_size + bufshift` است و سخت‌افزار `drv_info_size = 4`
واحد ۸ بایتی = ۳۲ گزارش کرده بود.  مقدار **۳۰ بایتی** نمی‌تواند هدر ۳۲ بایتی
را در خود داشته باشد.  پس `PKT_LEN` طول فریم است، نه طول بافر.
(۳۸ هم سازگار است: فریم ۳۴ بایتی + FCS چهار بایتی.)

### ۲٫۲ منبع اصلی: مسیر rtl8192cu خودِ Linux

در `drivers/net/wireless/realtek/rtlwifi/rtl8192cu/trx.c`، تابع
`_rtl_rx_process()`:

```c
skb_len   = skb->len;
drvinfo_len = get_rx_desc_drvinfo_size(rxdesc) * RTL_RX_DRV_INFO_UNIT;
pkt_len   = get_rx_desc_pkt_len(rxdesc);
WARN_ON(skb_len < (pkt_len + RTL_RX_DESC_SIZE + drvinfo_len));
...
skb_pull(skb, (drvinfo_len + RTL_RX_DESC_SIZE));
```

همین assert تعریف را می‌دهد: `pkt_len` نه descriptor را شامل می‌شود و نه هدر
driver-info را.  (مسیر PCIe توصیف‌گر درون‌بافری ندارد، پس pull فقط
`drvinfo` است — ولی رابطهٔ طول یکی است.)

### ۲٫۳ چرا پورت این را اشتباه پیاده کرد

مسیر PCIe لینوکس چنین است:

```c
skb_put(skb, len);                    /* len = PKT_LEN              */
skb_reserve(skb, drvinfo + shift);    /* data و tail را جابه‌جا می‌کند */
```

در Linux، `skb_reserve()` مقدار `len` را تغییر نمی‌دهد؛ پس skb دقیقاً
`PKT_LEN` بایت را از ابتدای فریم توصیف می‌کند.  در linuxkpi،
`skb_reserve()` روی skb خالی KASSERT می‌کند، بنابراین پورت از `skb_pull()`
استفاده کرد.  اما `skb_pull()` **از `len` کم می‌کند**؛ پس
`skb_put(PKT_LEN) + skb_pull(32)` فریمی ۳۲ بایت کوتاه‌تر می‌سازد.  در فاز ۶
یک گارد (`if (skb->len < pull_len) drop`) اضافه شد تا `skb_pull` مقدار NULL
برنگرداند — که برش را برای فریم‌های کوتاه به «دراپ» تبدیل کرد، ولی فریم‌های
بلند همچنان بریده می‌ماندند.

### ۲٫۴ دقیقاً چه چیزی شکست

* **اسکن**: بیکن‌ها/probe responseها ۱۰۰ تا ۳۰۰ بایت‌اند؛ ۳۲ بایت از انتها
  آخرین IE را حذف یا ناقص می‌کند و net80211 بیشترشان را رد می‌کند، پس لیست
  اسکن خالی می‌ماند (تنها APی که دیده شد، بیکنی بود که اتفاقاً سالم مانده بود).
* **انجمن**: auth/assoc responseها ۳۰ تا ۶۰ بایت‌اند؛ منهای ۳۲ یا از هدر
  ثابت کوتاه‌ترند (دراپ) یا غیرقابل‌تجزیه.
* **DHCP/ARP/ICMP**: انتهای payload فریم‌های داده از دست می‌رود و بررسی طول
  IP شکست می‌خورد.
* **هشدارهای short frame** همان باگ‌اند: ACK/QoS-null/C2H کوتاه‌تر از هدر
  driver-infoاند و گارد آن‌ها را دراپ می‌کرد.

## ۳. فرضیه‌هایی که آزموده و رد شدند

* **«linuxkpi/chanctx هرگز کانال را عوض نمی‌کند.»**  با شاهد مدل رد شد.  مدل
  اکنون `RF_CHNLBW` را از نوشتن‌های BB `0x840` رمزگشایی می‌کند و تزریق RX را
  به کانال مشروط می‌کند، و اسکن فاز ۷ باز هم موفق است.  ردِ (trace) نشان
  می‌دهد درایور کانال‌های `10, 6, 11, 7, 2, 3, 4, 5, 8, 9, 10, 6` را
  برنامه‌ریزی می‌کند (ترتیب net80211، پایان روی کانال ۶ که AP آنجاست).
  `dev.rtlwifi.0.stats.chan_cfg/chan_sw` همین را می‌شمارند.
* **انتخاب آنتن (`ANT=0/1/2`).**  `ant_sel` فقط
  `btcoexist.btc_info.{ant_num,single_ant_path}` را بازنویسی می‌کند
  (`rtl8723be/hw.c:2708`)؛ نمی‌تواند باگ طول را رفع کند و اثرش اکنون در
  `dev.rtlwifi.0.stats.antenna` دیده می‌شود.  هیچ‌جای مسیر RX به آن وابسته
  نیست.
* **باگ کرنل FreeBSD در مسیر اسکن.**  باگ MAXCPU/`WORK_CPU_UNBOUND` فاز ۶٫۲
  واقعی بود و رفع شده است (ترتیب include در `src/Makefile` و بررسی sentinel
  توسط T7).  ولی این باگ نیست: شکست این‌جا قطعی است و تنها با رفع طول از بین
  می‌رود.

## ۴. رفع

`src/rtlwifi/pci.c`، `_rtl_pci_rx_interrupt()`: محاسبهٔ
`pull_len = drvinfo + bufshift (+24 برای new TRX flow)`، مطالبهٔ
`need = PKT_LEN + pull_len` بایت با `skb_put`، سپس `skb_pull(pull_len)`.
بررسی tailroom روی `need` انجام می‌شود تا descriptor خراب باعث over-read
نشود.  حساب در `src/compat/rtlwifi_rxlen.h` زندگی می‌کند تا تست میزبان همان
کدی را بیازماید که درایور اجرا می‌کند.  `RTL_NO_PULL_FIX=1` حساب قدیمی را
برمی‌گرداند (کلید RED).

### ۴٫۲ ریشهٔ دوم: گزارش TX نول‌فانکشن پس از unregister

راستی‌آزمایی فاز ۷ (چرخه‌های reload مسیر داده در T4) پنیک تردیف دوم و
مستقلی را بازتولید کرد:

```
Fatal trap 12: page fault at 0x0, current process = kldunload
#5 linuxkpi_ieee80211_tx_status+0x45
#6 rtl_free_entries_from_ack_queue+0x5b
#7 rtl_deinit_core+0x6c
#8 rtl_pci_disconnect+0x38c
```

`_rtl_pci_tx_isr()` فریم **nullfunc** تکمیل‌شده را فوراً گزارش نمی‌کند: skb را
در `tx_report->queue` پارک می‌کند (`pci.c:557`) و فقط تایم‌اوت ۱ ثانیه‌ای
watchdog یا `rtl_deinit_core()` آزادش می‌کند.  `rtl_deinit_core()` **پس از**
`ieee80211_unregister_hw()` اجرا می‌شود، یعنی وقتی VAP و nodeهای net80211
آزاد شده‌اند؛ پس `ieee80211_tx_status()` روی node مرده کار می‌کند.  آنلود در
فاصلهٔ کمتر از یک ثانیه پس از انجمن/پینگ کافی است.

رفع: `rtl_drain_ack_queue()` (جدید، `base.c`) صف را در بلوک teardown
پیش از unregister در `rtl_pci_disconnect()` آزاد می‌کند، وقتی nodeها زنده‌اند؛
فراخوانی بعدی در `rtl_deinit_core()` صف را خالی می‌یابد.  کلید RED:
`RTL_NO_ACKQ_DRAIN=1`.  شاهد:
`research/phase7_evidence/panic_ackq_after_unregister.txt`؛ پس از رفع،
۳۷ چرخهٔ پیوستهٔ reload مسیر داده (۱۲ + ۲۵) با ۰ پنیک، ۰ شکست
لود/آنلود و ۳۷/۳۷ پینگ اجرا شد.

## ۵. تلمتری (جدید)

`dev.rtlwifi.<unit>.debug` (بیت‌ماسک، نوشتنی):
`1` تعویض کانال + readback/retry روی RF_CHNLBW، `2` افت‌های RX، `4` TX،
`8` IRQ.

`dev.rtlwifi.<unit>.stats.*` (شمارنده‌های u64، `reset` نوشتنی):
scan_start/complete، chan_cfg/chan_sw/chan_retry/chan_fail/chan_req/chan_hw/
chan_list، tx_* بر حسب نوع ۸۰۲٫۱۱ (probe/auth/assoc/EAPOL/data/null) به‌همراه
ring_full/dma_err/ok، rx_* بر حسب نوع (beacon/probe_resp/auth/assoc_resp/
EAPOL/data/mgmt/ctl) به‌همراه c2h/short/crc/icv/tailroom، irq_*
(rx/tx/rdu/beacon/err) و عکس‌های وضعیت (rcr، antenna، swenc، frame control
آخرین فریم).

پیاده‌سازی در `src/compat/rtlwifi_diag.{c,h}`؛ شمارنده‌ها جمع‌های ساده در
مسیرهای RX/TX/IRQ هستند (بدون قفل: هر شمارنده یک نویسنده) و درخت sysctl در
detach آزاد می‌شود.  `chan_hw`/`chan_fail` فقط روی سخت‌افزار واقعی معنا دارند:
مدل QEMU نوشتن RF را رمزگشایی می‌کند ولی خواندن ۳سیمه را شبیه‌سازی نمی‌کند،
پس با `DEBUG=1` مدل به‌طور طبیعی `chan_fail` نشان می‌دهد.

## ۶. هم‌ترازی مدل (تا VM بتواند این کلاس باگ را بگیرد)

`sim/qemu/rtl8723be_sim.c`:

1. چیدمان RX واقعی است: driver-info ۳۲ بایتی، `drvinfo_size = 4`،
   `pkt_len` فقط فریم + FCS.
2. تزریق RX به کانالی مشروط است که در `RF_CHNLBW` نوشته شده (رخداد trace
   جدید `rtl8723be_sim_rf_chnl`)؛ پس اسکن برای یافتن AP باید واقعاً از
   کانال ۱ خارج شود.
3. هر فریم unicast به AP با یک ACK ده‌بایتی تأیید می‌شود؛ یعنی مسیر
   فریم‌های کنترلِ کوتاه در هر انجمن/داده آزموده می‌شود.
4. پاسخ‌های داده فقط با `sta_associated` ارسال می‌شوند؛ پیش از این، درایوری
   که هرگز انجمن نمی‌شد هم پاسخ پینگ می‌گرفت.
5. ARP فقط برای آدرس خود AP (10.0.0.1) پاسخ می‌دهد و ICMP فقط برای
   datagramهای همان آدرس.  پاسخ به هر target باعث می‌شد ARP probe برای
   10.0.0.2 «تعارض آدرس» به‌نظر برسد و dhclient را بشکند.

## ۷. راستی‌آزمایی

| بررسی | نتیجه | شاهد |
|---|---|---|
| بیلد (مهمان، `-Werror`) | ۰ خطا، ۰ اخطار | `research/phase7_evidence/build.txt` |
| T1 تست‌های میزبان (۶ مجموعه، شامل تست جدید طول RX) | GREEN | `sh tests/unit/run.sh` |
| T2 ماتریس (۵ سلول) | GREEN ۵/۵ | `vm/run/t2_phase7.log` |
| T3 RED (`RTL_NO_PULL_FIX=1`) | RED، ۷ شکست: بدون AP، بدون انجمن، ۳× پینگ ۱۰۰٪ افت | `research/phase7_evidence/t3_red_no_pull_fix.txt` |
| T3 GREEN | GREEN: AP روی ch6، انجمن، پینگ ۵۶/۵۱۲/۱۴۰۰ = ۰٫۰٪ افت، کنترل منفی سالم | `research/phase7_evidence/t3_green_phase7.txt` |
| شمارنده‌ها پس از GREEN | ۹۴۸ RX (۹۱۳ بیکن، ۱۷ کنترل/ACK، ۰ short)، ۶۷ TX (۵۱ probe req)، ۲۸ کانفیگ کانال | `research/phase7_evidence/stats_after_t3_green.txt` |
| T4 چرخه‌های reload مسیر داده (GENERIC) | GREEN ۲۵/۲۵ + ۱۲/۱۲: ۰ شکست، ۰ پنیک، ۰ هنگ، ۳۷/۳۷ پینگ | `research/phase7_evidence/t4_data_25.txt` |
| T5 رجیستر طلایی | GREEN: ۶۹۸ نوشتن یکسان، ۱۰ شمارندهٔ فاز یکسان، ۸/۸ قرارداد معنایی | `research/phase7_evidence/t5_verify.txt` |
| T7 تک‌vCPU (sentinel + چرخه) | GREEN: sentinel ۱۰۲۴ == ۱۰۲۴، ۶۰/۶۰ چرخه، ۰ شکست، ۰ هنگ، ۰ پنیک، ۵۹/۶۰ پینگ، MSI=1 | `research/phase7_evidence/t7.txt` |
| آنلود | `rtlwifi0: detached`، درخت sysctl حذف شد، بدون پنیک | `research/phase7_evidence/unload.txt` |

## ۸. باگ‌های هارنس که پیدا و رفع شدند

* `tests/vm/t3_e2e.sh` الگوی `*"0.0% packet loss"*` را می‌پذیرفت که با
  `"100.0% packet loss"` هم مطابقت دارد: یک اجرای کاملاً شکست‌خورده
  «۰٪ افت» گزارش می‌کرد.  الگو اکنون فاصلهٔ ابتدایی را الزامی می‌کند
  (`*" 0.0% packet loss"*`).  همان رشته در `t6_personas.sh` هم غلط بود.
* پینگ می‌توانست از `em0` (NAT) خارج شود و «ثابت» کند wlan0 مرده سالم است.
  T3 اکنون با `-S <آدرس wlan0>` پینگ می‌کند و کنترل منفی دارد
  (wlan0 پایین → همان پینگ باید شکست بخورد).
* مدل بدون توجه به کانال بیکن تزریق می‌کرد و پیش از انجمن به داده پاسخ
  می‌داد (بند ۶).

## ۹. موارد باز

* **نشتی رشتهٔ linuxkpi (کرنل).**  `linuxkpi_ieee80211_ifattach()` یک
  workqueue مرتب به نام wiphy می‌سازد و هیچ‌جا آن را نابود نمی‌کند: هر لود
  یک رشتهٔ `rtlwifi0` نشت می‌کند.  از یک ماژول OOT قابل رفع نیست؛ در
  `docs/UPSTREAM_BUG_REPORTS.md` ثبت شده است.
* **هنگ آنلود `epoch_wait` (کرنل/net80211).**  در ۲۰۰ چرخهٔ مسیر دادهٔ
  فاز ۶٫۱ بازتولید نشد، ولی رد هم نشده؛ quiesce+drain سمت درایور باقی است.
* **ممکن است `ifconfig wlan0 scan` روی VAP انجمن‌شده منتظر بماند
  (net80211).**  در یک اجرای فاز ۷، سومین `ifconfig wlan0 scan` در
  `soreceive()` ماند، در حالی که درایور
  `scan_start == scan_complete == 3` را ثبت کرده بود؛ اسکن بعدی از همان
  وضعیت طبیعی تمام شد.  یعنی یک رقابت است، نه نقص قطعی، و ریشه‌یابی نشده.
  `01_test.sh` هر اسکن را با `timeout 20` محدود می‌کند و گذرِ تایم‌اوت‌شده
  را گزارش می‌کند، نه پنهان.
* **تأیید سخت‌افزاری: انجام شد (۲۰۲۶-۱۱-۳۰، اجرای کاربر).**  بستهٔ فاز ۷
  (sha256 `208a1a8b...`) روی کارت فیزیکی لود شد، با WPA2-Personal انجمن کرد،
  DHCP گرفت و به اینترنت رسید (بسته‌ها از همان مسیر نصب شدند).  مسیر
  اسکن/تلمتری هر وقت بخواهید با `01_test.sh` قابل تکرار است؛ با `DEBUG=1`،
  `stats.chan_hw` همان readback آدرس RF_CHNLBW است و `chan_fail` تعداد
  تعویض‌هایی را می‌شمارد که اثر نکرده‌اند — تنها حلقه‌ای که مدل نمی‌تواند
  اثبات کند.  `report.txt`/`wpa.log` لپ‌تاپ را وقتی موجود شد در
  `research/phase7_evidence/` بگذارید.

## ۱۰. بازتولید

Kali (میزبان):

```
sh packaging/make_transfer_bundle.sh        # scp ماژول از VM + fw + اسکریپت‌ها
cp -r ~/rtl8723be-transfer /media/usb/      # یا mount و 04_save_to_usb.sh
```

FreeBSD (لپ‌تاپ، root):

```
sh 01_test.sh                 # کلیدهای ANT/SWENC/MSI/DEBUG/SCANS، regdomain etsi/DE
sh 03_wifi.sh "YOUR_WIFI_SSID" "..."     # wpa_supplicant -dd، dhclient -v، ping
sh 02_unload.sh               # شمارنده‌های نهایی، آنلود، بررسی sysctl/رشته
sh 04_save_to_usb.sh /dev/da0s1
```

در VM (SMP=2، شبیه‌ساز):

```
sh scripts/vm/boot.sh                      # SIM_DEV=1 TRACE=1 HEADLESS=1
sh tests/vm/t3_e2e.sh
sh tests/vm/t4_cycles.sh 20 scan && sh tests/vm/t4_cycles.sh 20 data
```
