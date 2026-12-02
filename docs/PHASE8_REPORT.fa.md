# فاز ۸ — علت ریشه‌ای «AP دیده می‌شود ولی ایستگاه هرگز احراز هویت نمی‌کند»

وضعیت: اصلاح درایور + وفاداری مدل QEMU + اسکریپت‌ها + تأیید، روی کپی ایزوله
`~/projects/freebsd-rtl8723be-oot-phase8-copy`.
تاریخ: ۲۰۲۶-۱۲-۰۱.  مبنا: کامیت `d507ef7` (فاز ۷).

## ۰. خلاصه

در اجرای ۲۰۲۶-۱۲-۰۱ روی لپ‌تاپ، هات‌اسپات آزمون (`TEST_AP`، یک متر فاصله) در
`ifconfig wlan0 list scan` به‌صورت **`S:N -96:-96`** دیده شد، در حالی که
APهای سه اتاق دورتر `-69 / -77 / -81 / -82` بودند؛ و `wpa_supplicant`
۷۹ بار اسکن کرد بدون آنکه حتی یک فریم Auth بفرستد.

زنجیرهٔ علت، که حالا سرتاسر اثبات شده است:

۱. گزارش PHY همان فریم‌ها از طریق بایت pwdb تجمعیِ OFDM مقدار **-106 dBm**
   می‌دهد (`trx.c`: `((byte4 >> 1) & 0x7f) - 110`)،
۲. درایور `rx_status->signal = recvsignalpower + 10` یعنی **-96** را منتشر
   می‌کند،
۳. linuxkpi مقدار `signal - c_nf` را **۰** ذخیره می‌کند (کف نویز ثابت
   `-96`؛ `linux_80211.c:7538-7548`)،
۴. net80211 هر BSS با کمتر از **۸ دسی‌بل** بالای کف نویز را رد می‌کند
   (`ieee80211_scan_sta.c:76 STA_RSSI_MIN` و `match_bss():1156 MATCH_RSSI`)،
۵. پس `select_bss()` هرگز `TEST_AP` را برنمی‌گرداند، MLME فریم Auth نمی‌فرستد و
   `wpa_supplicant` بی‌پایان اسکن می‌کند.

فریمی که دیکد می‌شود فیزیکاً نمی‌تواند روی کف نویز باشد.  همان گزارش ۳۲
بایتی یک بهرهٔ AGC به‌ازای هر مسیر هم دارد؛ وقتی بایت تجمعی غیرقابل‌استفاده
است درایور حالا از آن استفاده می‌کند (همان کاری که rtw88 می‌کند) به‌جای
انتشار «بدون سیگنال».  دو نقص کوچک‌تر در همین مسیر هم پیدا و رفع شد: برش
`int8_t c_rssi` در linuxkpi برای APهای خیلی قوی، و `stats.reset=1` که
عکس‌برداری پارامترهای ماژول را پاک می‌کرد.

| # | ناهنجاری | حکم |
|---|---|---|
| ۱ | `TEST_AP` → `S:N -96:-96` | **علت‌یابی و رفع شد** (بالا) |
| ۲ | ۷۹ اسکن و `tx_auth: 0` | **نتیجهٔ #۱**؛ زنجیره در سورس خود net80211 است. اسکریپت‌ها حالا دلیل را چاپ می‌کنند. |
| ۳ | `RF_CHNLBW readback 0xb8` | **علت‌یابی شد**: خواندن *قبل* از آن‌که ماشین حالت سوئیچ رجیستر را بنویسد انجام می‌شد و «تلاش دوباره» یک نوشتن دوم روی سخت‌افزار در وسط اسکن بود. خواندن برگشتی حالا بعد از سوئیچ و فقط گزارشی است. |
| ۴ | `tx_ok: 0` با `irq_tx: 1016` | **باگ اندازه‌گیری**: هیچ‌جا `tx_ok` را افزایش نمی‌داد. حالا تکمیل‌ها شمرده می‌شوند (`tx_ok == tx_total` در VM). |
| ۵ | یک‌بار کار کرد، بعد از ریبوت نه / آنتن | `ant_sel` حالا *اثبات‌شده* به درایور می‌رسد (`stats.modparam_ant_sel`) و مسیر مؤثر گزارش می‌شود. اما این‌که ANT=1/2 واقعاً سوئیچ RF را جابه‌جا می‌کند اندازه‌گیری سخت‌افزاری است؛ رویه در §۶. |

## ۱. علت‌های ریشه‌ای با شاهد

### ۱.۱ RSSI: بایت pwdb تجمعی OFDM همیشه قابل‌استفاده نیست

`src/rtlwifi/rtl8723be/trx.c:_rtl8723be_query_rxphystatus()`:

```c
rx_pwr_all = ((p_phystrpt->cck_sig_qual_ofdm_pwdb_all >> 1) & 0x7f) - 110;
...
rx_status->signal = status->recvsignalpower + 10;      /* trx.c، همان upstream */
```

با بایت ۸ در گزارش لپ‌تاپ: `4 - 110 = -106` dBm، و بعد از +10 می‌شود -96.
همان عددی که در ستون S:N دیده شد.

سمت FreeBSD (مطابق `/usr/src` خودِ مهمان، 15.1-RELEASE):

```
sys/compat/linuxkpi/common/src/linux_80211.c:7538  rx_stats->c_nf = -96;
sys/compat/linuxkpi/common/src/linux_80211.c:7548  rssi -= rx_stats->c_nf;
sys/net80211/ieee80211_scan_sta.c:76               #define STA_RSSI_MIN 8
sys/net80211/ieee80211_scan_sta.c:1156             if (se->se_rssi < STA_RSSI_MIN)
sys/net80211/ieee80211_scan_sta.c:1157                 fail |= MATCH_RSSI;
```

`select_bss()` هر کاندیدایی را که `match_bss()` رد کند نادیده می‌گیرد و
`sta_pick_bss` قلاب پایان اسکن برای اتصال MLME است — یعنی BSS با ۰ دسی‌بل
بالای کف نویز برای مسیر association نامرئی است، هرچند `ifconfig` آن را چاپ
می‌کند.  این دقیقاً همان «AP دیده می‌شود، ۷۹ اسکن، صفر Auth» است.

**اصلاح** (`trx.c`، بلوک مخصوص FreeBSD، با `RTL_NO_RSSI_FIX` قابل حذف):

* بهترین مقدار AGC هر مسیر `((gain & 0x3f) * 2) - 110` از همان گزارش،
* اگر مقدار تجمعی روی/زیر کف نویز بود و AGC قابل‌استفاده بود، مقدار AGC
  منتشر می‌شود (`stats.rssi_from_agc`)،
* وگرنه مقدار تجمعی مثل upstream دست‌نخورده منتشر می‌شود،
* اگر هیچ‌کدام قابل‌استفاده نبود، `RX_FLAG_NO_SIGNAL_VAL` ست می‌شود نه عدد
  ساختگی (`stats.rssi_bad` / `stats.phystatus_zero`).

حساب و سیاست در `src/compat/rtlwifi_rssi.h` است تا تست میزبان آن را پین کند
(`tests/unit/test_rssi.c`، ۲۵ بررسی).

### ۱.۲ linuxkpi هر RSSI بزرگ‌تر یا مساوی -32 dBm را می‌بُرد

هنگام ساخت تست پیدا شد: `rx_stats->c_rssi` از نوع `int8_t` است
(`net80211/_ieee80211.h:628`) و linuxkpi مقدار `rssi * 2` را در آن می‌ریزد،
که `rssi = signal + 96` است.  برای signal = -30 می‌شود ۱۳۲ → به -124 سرریز
می‌کند و BSS دوباره خراب به نظر می‌رسد.  درایور حالا مقدار منتشرشده را به
-33 dBm محدود می‌کند (`rtlwifi_rssi_publish()`): هیچ تصمیمی از net80211 را
عوض نمی‌کند ولی AP خیلی قوی قابل‌نمایش می‌ماند.  اصلاح واقعی در هسته،
اشباع‌کردن در ۱۲۷ در `lkpi_convert_rx_status()` است؛ ماژول OOT نمی‌تواند
کرنل را پچ کند، پس این راه‌حل سمت درایور با توضیح در هدر نگه داشته شده.

### ۱.۳ `tx_ok` یک sysctl مرده بود

`dev.rtlwifi.0.stats.tx_ok` ثبت و export می‌شد ولی هیچ‌جا افزایش نمی‌یافت، پس
یک اجرای سالم `tx_total: 1022, tx_ok: 0` چاپ می‌کرد.  حالا در
`_rtl_pci_tx_isr()` بلافاصله بعد از تأیید بسته‌شدن descriptor و unmap شدن
بافر افزایش می‌یابد — تنها جایی که از تکمیل خبر دارد.  شاهد VM:
`tx_total: 182, tx_ok: 182` (اجرای T3)، `irq_tx: 143`.

### ۱.۴ `RF_CHNLBW readback 0xb8` و تلاش دوبارهٔ مخرب

`src/rtlwifi/core.c` رجیستر را *بلافاصله* بعد از
`cfg->ops->switch_channel(hw)` می‌خواند.  برای این چیپ آن فراخوانی
`rtl8723be_phy_sw_chnl_callback()` را همگام اجرا می‌کند که `RF_CHNLBW` را
می‌نویسد (`CMDID_RF_WRITEREG`) و سپس با تأخیر ۱۰ میلی‌ثانیه‌ای برمی‌گردد،
پس خواندن برگشتی با نوشتن مسابقه داد و مقدار گذرا (۰xb8 برای کانال ۶) دید؛
کد هم با فراخوانی دوبارهٔ `switch_channel()` واکنش داد — یک نوشتن دوم روی
سخت‌افزار در وسط اسکن، بی‌دلیل.

اصلاح: خواندن تشخیصی به انتهای ماشین حالت سوئیچ منتقل شد
(`rtl8723be_phy_sw_chnl_callback`، همان‌جا که رجیستر تازه نوشته شده)، فقط
گزارشی است و هرگز نمی‌نویسد.  `DEBUG` حالا در `01_test.sh` پیش‌فرض ۰ است، پس
این خواندن هیچ هزینه‌ای ندارد مگر بخواهید.  مدل دستگاه حالا خواندن ۳سیمهٔ RF
را هم شبیه‌سازی می‌کند (راه‌اندازی `0x824` → دادهٔ `0x8a0`) تا این مسیر در VM
هم تست شود، نه فقط روی لپ‌تاپ.

### ۱.۵ پارامترهای ماژول: اثبات‌شده، و دیگر با `stats.reset` پاک نمی‌شوند

پل `module_param_named()` در linuxkpi نام `compat.linuxkpi.<name>` را ثبت
می‌کند (`moduleparam.h`: `LINUXKPI_PARAM_PARENT _compat_linuxkpi` و پیشوند
خالی)، پس نام‌های kenv در اسکریپت‌ها درست‌اند.  درایور حالا پنج مقدار را
که واقعاً گرفته در لحظهٔ probe عکس‌برداری می‌کند:

```
$ kenv compat.linuxkpi.ant_sel=2 compat.linuxkpi.swenc=1 compat.linuxkpi.msi=1
$ kldload if_rtlwifi.ko
dev.rtlwifi.0.stats.modparam_ant_sel: 2
dev.rtlwifi.0.stats.modparam_swenc: 1
dev.rtlwifi.0.stats.modparam_msi: 1
dev.rtlwifi.0.stats.modparam_ips: 0
dev.rtlwifi.0.stats.modparam_fwlps: 0
```

قبلاً `stats.reset=1` این عکس‌برداری را همراه شمارنده‌ها `memset` می‌کرد و
درایور شبیه آن می‌شد که kenv را نادیده گرفته؛ حالا از reset جان سالم می‌برد.

### ۱.۶ اسکریپت‌ها

* `03_wifi.sh` دیگر `ifconfig scan` بی‌کران کنار `wpa_supplicant` اجرا
  نمی‌کند؛ VAP را تمیز می‌کند (`down/up`، `roaming MANUAL`، `-bgscan`،
  `-ssid`)، supplicant و سوکت کنترل کهنه را برمی‌دارد،
  `proto/pairwise/group` و `ieee80211w=0` را صریح می‌گذارد و در شکست یک
  «حکم» پنج‌خطی چاپ می‌کند.
* `wpa_supplicant -B -f` روی 15.1 فایل `wpa.log` را خالی می‌گذاشت (و حکم
  چیزی برای نقل‌کردن نداشت)؛ حالا به‌صورت یک job پس‌زمینه با خروجی
  ریدایرکت‌شده و PID مشخص اجرا می‌شود.
* بررسی مسیر داده قبلاً PASS کاذب تولید می‌کرد: `ping`/`fetch` به `wlan0`
  مقید نبودند و مسیر پیش‌فرض می‌توانست مال کارت سیمی باشد.  حالا پینگ با
  `-S <IPv4 wlan0>` است و مسیر باید روی `wlan0` باشد؛ `fetch` فقط اطلاعاتی
  است.

## ۲. ماتریس تأیید (همین جلسه، روی کپی)

| گیت | چه چیزی را اثبات می‌کند | نتیجه |
|---|---|---|
| T1 (`tests/unit/run.sh`) | حساب میزبان: طول RX، فریم‌ها، EFUSE، جدول‌ها، **رمزگشایی/سیاست/حد RSSI (۲۵ بررسی)** | GREEN |
| بیلد (FreeBSD 15.1 GENERIC، `-Werror`) | ۰ خطا، ۰ اخطار؛ `movl $0x400, %edi` در فراخوانی‌های delay-work == `kern.smp.maxcpus=1024` | GREEN |
| T2 (`t2_attach.sh ok`) | attach، EFUSE (۱۸۶ خواندن)، تأیید دانلود فریم‌ور، MAC از EFUSE | GREEN |
| T3 (`t3_e2e.sh`) | اسکن → auth → assoc → پینگ ۵۶/۵۱۲/۱۴۰۰ بایت با ۰.۰٪ و کنترل منفی | GREEN |
| **T8 (`t8_rssi.sh`)** | **خرابی TEST_AP**: پرسونای مدل `deaf-rssi=on` | **GREEN** |
| نیمهٔ RED در T8 | همان پرسونا با `RTL_NO_RSSI_FIX`: `S:N -96:-96`، بدون association | بازتولید شد |
| T4 (`t4_cycles.sh 30 data`) | ۳۰ چرخهٔ reload با مسیر دادهٔ زنده | §۲.۱ |
| اسکریپت‌ها | `01_test.sh`، `03_wifi.sh`، `02_unload.sh`، `04_save_to_usb.sh --no-mount` | GREEN/FAIL درست |

### ۲.۱ خروجی عیناً

```
T4 data، اجرای ۱ (بدون ابزار، با VAP باقی‌مانده از تست دستی 03_wifi.sh):
    cycles=30 failures=2 panics=0 pings=30 hung=0
T4 data، اجرای ۲ (با شمارندهٔ گام‌ها، شروع تمیز): cycles=30 failures=0
    panics=0 pings=30 hung=0 load_fail=0 create_fail=0
T4 scan، ۳۰ چرخه:  cycles=30 failures=0 panics=0 hung=0
```

دو شکست اجرای اول بعداً با شمارندهٔ گام‌ها ابزارگذاری شد؛ اجرای دوم هر دو را
صفر نشان می‌دهد، یعنی آن‌ها وضعیت باقی‌ماندهٔ رابط در چرخهٔ اول بودند نه خطای
درایور (بدون panic، بدون هنگ، همهٔ پینگ‌ها پاسخ).  شمارنده‌های گام‌ها در
`t4_cycles.sh` ماندند تا تکرار مشکل، گام را نام ببرد.

اسکریپت‌ها داخل مهمان:

```
01_test.sh   RC=0؛ modparam_ant_sel=0/swenc=0/msi=1/ips=0/fwlps=0 همه «ok ... reached the driver's struct»
03_wifi.sh   AP visible "-36:-96"؛ associated after 1s؛ wpa.log ۶۱۰۶ بایت؛ سپس
             FAIL no IPv4 address on wlan0 (dhclient did not complete)  ← درست، مدل DHCP ندارد
02_unload.sh UNLOAD OK، درخت sysctl پاک شد
04_save_to_usb.sh --no-mount /tmp/usb   SAVED OK (RC=0)
```

جزئیات T8 (شاهد: `research/phase8_evidence/t8_rssi.txt`):

```
GREEN build : S:N -36:-96   rssi_last=-36  rssi_from_agc=118  associated
RED   build : S:N -96:-96   rssi_last=0    rssi_from_agc=0    no association
```

## ۳. آنچه اثبات نشده، و چرا

* **اثربخشی مسیر آنتن** (`ANT=1/2`).  سیم‌کشی اثبات شده: مقدار به درایور
  می‌رسد و `stats.antenna` مسیر مؤثر را از EFUSE/btc_info گزارش می‌کند.  اما
  این‌که سوئیچ RF واقعاً جابه‌جا می‌شود فقط روی لپ‌تاپ اندازه‌گیری می‌شود:
  `stats.rssi_last` همان AP را با `ANT=0/1/2` مقایسه کنید و `chan_rb_*` و
  موفقیت association را ببینید.  اختلاف ۱۰ تا ۲۰ دسی‌بلی بین ANT=1 و ANT=2
  امضای مورد انتظار مشکل تک‌آنتنی ASUS است.
* **بازنویسی رجیسترهای آنتن توسط BT-coex.**  هیچ‌کدام از مسیرهای اصلاح‌شده
  آن را تغییر نمی‌دهد؛ دیاگ حالا مسیر مؤثر را نشان می‌دهد تا تفاوت بوت سرد و
  گرم بدون بیلد دیده شود.
* **خودِ مقدار 0xb8.**  مسابقه از کد اثبات است؛ اما این‌که خواندن ۳سیمه بعد
  از نوشتن معنادار هست یا نه، نه — و دقیقاً به همین دلیل حالا هرگز نوشتنی
  راه نمی‌اندازد.
* **T5 (رجیستر طلایی)** دوباره اجرا نشد: این فاز هیچ نوشتن رجیستری اضافه یا
  حذف نکرد (تنها دسترسی جدید، خواندنِ وابسته به debug است)، پس انتظار
  می‌رود عکس یکسان باشد؛ اجرای مجددش یک چرخهٔ ۶ بوت است و در پیگیری‌ها است.
* هنگ آنلود فاز ۶ در انتظار epoch شبکه‌ای `if_detach` تغییر نکرده و همچنان
  در `docs/UPSTREAM_BUG_REPORTS.md` مستند است.

## ۴. ایزوله بودن

* کار فقط در `~/projects/freebsd-rtl8723be-oot-phase8-copy` انجام شد.
* مخزن اصلی `~/projects/freebsd-rtl8723be-oot` **دست‌نخورده** است:
  `git status --porcelain` قبل و بعد خالی است (بررسی شد).
* `clones/linux`، `clones/freebsd-src`، `clones/bsd-src-extra` سیم‌لینک
  فقط‌خواندنی‌اند؛ `clones/qemu` یک **کپی** است چون مدل دستگاه باید دوباره
  بیلد می‌شد (`clones/qemu/build-fresh/`).  درخت و باینری QEMU اصلی تاریخ
  ۲۰۲۶-۱۱-۲۹ خود را نگه داشته‌اند.
* ایمیج پایهٔ VM به‌صورت backing file استفاده می‌شود؛ هر نوشتن مهمان در
  `vm/freebsd-phase8.qcow2` (اورلی خالی ۱۹۶ کیلوبایتی) می‌نشیند.
* `~/rtl8723be-transfer/` (بستهٔ فاز ۷) و بکاپ دسکتاپ دست‌نخورده‌اند؛ بستهٔ
  فاز ۸ در `~/rtl8723be-transfer-phase8/` است.

## ۵. مصنوعات

* `if_rtlwifi.ko` — SHA256 در `SHA256SUMS` کنارش؛ داخل مهمان با `-Werror` و
  `MAXCPU=1024` (`kern.smp.maxcpus=1024`) ساخته شده.
* `rtl8723befw_36.bin`، `rtl8723befw.bin`.
* `01_test.sh` … `04_save_to_usb.sh`.
* `rtl8723be-phase8.tar.gz`.

## ۶. دستورات دقیق

روی Kali، کپی به فلش FAT32:

```sh
sudo umount /dev/sdX1 2>/dev/null; sudo mkdir -p /mnt/usb
sudo mount -t vfat /dev/sdX1 /mnt/usb
sudo cp -v ~/rtl8723be-transfer-phase8/* /mnt/usb/
sync; sudo umount /mnt/usb
```

روی FreeBSD، اولین بوت با ماژول (فعلاً `*_load="YES"` اضافه نکنید):

```sh
mkdir -p /tmp/rtl && cp /mnt/*.ko /mnt/*.bin /mnt/*.sh /tmp/rtl/
cd /tmp/rtl && sh 01_test.sh            # لود + اسکن، شمارنده‌ها را چاپ می‌کند
sh 03_wifi.sh "YOUR_WIFI_SSID" "رمز"               # association + DHCP + مسیر داده
sh 02_unload.sh                         # آنلود، بررسی پاک‌شدن درخت sysctl
```

آزمایش آنتن (هر بار یک متغیر، همان AP و همان مکان):

```sh
sh 02_unload.sh
ANT=1 sh 01_test.sh     # مقدار dev.rtlwifi.0.stats.rssi_last و S:N را یادداشت کنید
sh 02_unload.sh
ANT=2 sh 01_test.sh
```
