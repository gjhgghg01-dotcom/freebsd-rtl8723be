# درایور Realtek RTL8723BE برای FreeBSD 15.1 (خارج از درخت / LinuxKPI)

[![FreeBSD](https://img.shields.io/badge/FreeBSD-15.1--RELEASE%20(amd64)-AB2B28?logo=freebsd)](#sec-1)
[![Hardware](https://img.shields.io/badge/PCI%20ID-10ec%3Ab723%20(RTL8723BE)-0071C5)](#sec-1)
[![Status](https://img.shields.io/badge/Hardware%20Verified-WPA2%20%2B%20DHCP%20%2B%200%25%20Packet%20Loss-2EA44F)](#sec-2)

پورت خارج از درخت درایور وای‌فای `rtlwifi` / `rtl8723be` لینوکس برای
**FreeBSD 15.1-RELEASE (amd64، کرنل GENERIC)** با استفاده از `linuxkpi`.

این درایور وای‌فای واقعی و پایدار ۲٫۴ گیگاهرتز (اسکن چندکاناله، احراز هویت
WPA2-Personal، DHCP و ترافیک اینترنت پیوسته) را روی لپ‌تاپ‌های مجهز به
کنترلر PCIe ریلتک RTL8723BE (`10ec:b723`) فراهم می‌کند.

---

## فهرست مطالب
۱. [پیش‌نیازها و سازگاری](#sec-1)
۲. [تأیید سخت‌افزاری و رفع‌های فنی](#sec-2)
۳. [معماری مخزن و راهنمای پوشه‌ها](#sec-3)
۴. [گام ۱: آماده‌سازی فلش USB (لینوکس و ویندوز)](#sec-4)
۵. [گام ۲: کپی بستهٔ درایور به FreeBSD](#sec-5)
۶. [گام ۳: لود درایور و اتصال به وای‌فای](#sec-6)
   - [روش الف: اسکریپت‌های خودکار (توصیه‌شده)](#sec-6)
   - [روش ب: راه‌اندازی دستی با CLI (بدون اسکریپت)](#sec-6)
۷. [گام ۴: نصب دائمی (اتصال خودکار در بوت)](#sec-7)
   - [روش الف: اتصال خودکار در بوت (‎`loader.conf` + `rc.conf`)](#sec-7)
   - [روش ب: اتصال موردی بدون تغییر فایل‌های بوت](#sec-7)
۸. [گام ۵: بیلد از سورس روی FreeBSD](#sec-8)
۹. [عیب‌یابی](#sec-9)
۱۰. [تلمتری زندهٔ درایور (‎`sysctl`)](#sec-10)
۱۱. [محدودیت‌های شناخته‌شده و باگ‌های کرنل بالادست](#sec-11)
۱۲. [مجوز و اعلان فریمور شخص ثالث](#sec-12)
---

<a name="sec-1"></a>
## ۱. پیش‌نیازها و سازگاری

| نیازمندی | مقدار پشتیبانی‌شده |
| :--- | :--- |
| **کنترلر وای‌فای** | ریلتک RTL8723BE PCIe (`vendor=0x10ec`، `device=0xb723`) |
| **سیستم‌عامل** | FreeBSD `15.1-RELEASE` (هر سطح وصله، مثلاً `-p0` تا `-p6+`) |
| **معماری و کرنل** | `amd64`، کرنل استاندارد `GENERIC` (`kern.smp.maxcpus = 1024`) |
| **باینری فریمور** | فایل غیرفشردهٔ `rtl8723befw_36.bin` در مسیر `/boot/firmware/rtlwifi/rtl8723befw_36.bin` |
| **دسترسی** | پوستهٔ `root` (نشانهٔ `#`) |

> **اعلان مجوز فریمور:** فایل `rtl8723befw_36.bin` فریمور اختصاصی ریلتک است.
> در مخزن گیت **نیست** و تحت GPL-2.0 هم **نیست**. فقط به‌عنوان asset در
> GitHub Release منتشر می‌شود، کنار فایل مجوز خودش
> `LICENCE.rtlwifi_firmware.txt`. از هر نصب لینوکسی هم می‌توانید بگیرید
> (`/lib/firmware/rtlwifi/rtl8723befw_36.bin`) یا روی FreeBSD با
> `pkg install wifi-firmware-kmod`. پیش از بازتوزیع، بخش ۱۲ را بخوانید.

> **اعلان پایداری:** این درایور را **آلفای پیشرفته** بدانید. همیشه ابتدا لود و
> اتصال را به‌صورت دستی (گام ۳) تست کنید و تنها پس از موفقیت،
> `if_rtlwifi_load="YES"` را به `/boot/loader.conf` اضافه کنید.

### چک‌سام تأییدشدهٔ باینری پیش‌ساختهٔ فاز ۸
```text
SHA256 (if_rtlwifi.ko) = 0be2a6e0cc58b663617c70099ad9d435c5bd03083cb1855f38a267491027aa26
```

---

<a name="sec-2"></a>
## ۲. تأیید سخت‌افزاری و رفع‌های فنی

روی سخت‌افزار فیزیکی تأیید شده است (لپ‌تاپ ایسوس، اینتل Celeron Bay Trail،
ریلتک RTL8723BE `10ec:b723`، FreeBSD `15.1-RELEASE-p6 GENERIC`):
- `kldload` / `kldunload` تمیز و بدون هیچ پنیک کرنل.
- لود فریمور (`rtlwifi/rtl8723befw_36.bin`)، خواندن MAC از EFUSE و تخصیص وقفهٔ
  اختصاصی MSI.
- اسکن چندکانالهٔ ۲٫۴ گیگاهرتز (کانال‌های ۱ تا ۱۳ در دامنهٔ نظارتی ETSI/DE).
- دست‌دادن کامل چهارمرحله‌ای WPA2-Personal، گرفتن lease از DHCP و
  `ping 8.8.8.8` پیوسته با **۰٫۰٪ افت بسته**.

### رفع‌های مهندسی اصلی این پورت
۱. **هم‌ترازی ABI روی `MAXCPU=1024` (‎`src/Makefile`):** فایل `opt_global.h` اول
   force-include می‌شود تا `WORK_CPU_UNBOUND` به‌صورت `1024`
   (`movl $0x400, %edi`) کامپایل شود نه `1`، و پنیک
   `callout_reset_sbt_on` در گذار تک‌CPU/SMP رخ ندهد.
۲. **محاسبهٔ طول descriptor در RX (‎`src/rtlwifi/pci.c`،
   `src/compat/rtlwifi_rxlen.h`):** در این تراشه `PKT_LEN` فقط فریم ۸۰۲٫۱۱ به‌همراه
   FCS را می‌شمارد و هدر ۳۲ بایتی driver-info را شامل نمی‌شود. چون
   `skb_pull()` در `linuxkpi` از `skb->len` کم می‌کند (برخلاف `skb_reserve()`
   لینوکس)، درایور اکنون `skb_put(skb, pkt_len + pull_len)` و سپس
   `skb_pull(skb, pull_len)` را اجرا می‌کند؛ برش ۳۲ بایتی و افت
   `short RX frame` از بین رفت.
۳. **ایمنی teardown در آنلود (‎`src/rtlwifi/base.c`، `src/rtlwifi/pci.c`):**
   ورودی‌های `tx_report->queue` با `rtl_drain_ack_queue()` پیش از
   `ieee80211_unregister_hw()` تخلیه می‌شوند تا
   `linuxkpi_ieee80211_tx_status()` هرگز به گره‌های آزادشدهٔ `net80211`
   دسترسی نزند.
۴. **رفع RSSI / `MATCH_RSSI` و سرریز `int8_t` در `linuxkpi`
   (‎`src/compat/rtlwifi_rssi.h`، `src/rtlwifi/rtl8723be/trx.c`):**
   - `net80211` هر AP زیر `STA_RSSI_MIN` (۸ دسی‌بل بالای `-96 dBm`) را رد
     می‌کند و نتیجه، حلقهٔ بی‌پایان اسکن با `tx_auth: 0` است.
   - `linuxkpi` مقدار `rssi` را در یک `int8_t c_rssi` دو برابر می‌کند، پس
     سیگنال قوی‌تر از `-32 dBm` (مثل هات‌اسپات نزدیک) منفی می‌شود.
   - درایور اکنون هرگاه بایت PWDB تجمعی زیر کف نویز رمزگشایی شود به بهرهٔ AGC
     هر مسیر برمی‌گردد و RSSI منتشرشده را در بازهٔ ایمن `[-95, -33] dBm`
     محدود می‌کند.
۵. **خواندن بی‌اثر کانال و حساب‌داری TX (‎`src/rtlwifi/core.c`، `phy.c`،
   `pci.c`):** نوشتن‌های تلاش مجدد میان‌اسکن روی خواندن‌های کاذب `RF_CHNLBW`
   حذف شد (`DEBUG=0` پیش‌فرض) و شمارنده‌های تکمیل `tx_ok` داخل
   `_rtl_pci_tx_isr` سیم‌کشی شد.

---

<a name="sec-3"></a>
## ۳. معماری مخزن و راهنمای پوشه‌ها

این پروژه دو محصول مستقل دارد. `source-repo/` درخت سورس GPL-2.0 است که به
گیت‌هاب می‌رود. `release-assets/` بستهٔ آمادهٔ GitHub Release است و **هرگز** در
مخزن commit نمی‌شود.

```text
source-repo/
├── src/                      ماژول کرنل (فقط روی FreeBSD کامپایل می‌شود)
│   ├── Makefile              پوشش bsd.kmod.mk؛ force-include اول opt_global.h (قاعدهٔ MAXCPU)
│   ├── compat/               لایهٔ چسب linuxkpi + منطق مشترک با تست‌های میزبان
│   │   ├── rtlwifi_compat.[ch]    شیم‌ها، پل module_param، alloc_workqueue
│   │   ├── rtlwifi_diag.[ch]      درخت sysctl ‎dev.rtlwifi.0‎ (stats.* و debug)
│   │   ├── rtlwifi_rssi.h         رمزگشایی RSSI + بازگشت به AGC   (قابل تست روی میزبان)
│   │   ├── rtlwifi_rxlen.h        حساب طول descriptor در RX        (قابل تست روی میزبان)
│   │   └── rtlwifi_bsd_values.h   ثابت‌های pin‌شده در T1.1
│   ├── rtlwifi/              هستهٔ پورت‌شده: base، core، pci، cam، efuse، ps، regd، stats، debug
│   │   ├── rtl8723be/        کد تراشه: hw، phy، rf، trx، fw، dm، led، table، pwrseq
│   │   ├── rtl8723com/       روتین‌های مشترک خانوادهٔ ۸۷۲۳
│   │   └── btcoexist/        همزیستی بلوتوث
├── sim/qemu/                 مدل دستگاه QEMU برای ‎10ec:b723‎ (فایل رجیستر، رینگ DMA، AP)
├── tests/
│   ├── unit/                 T1: تست میزبان — فقط cc و sh، بدون VM و بدون هدر FreeBSD
│   ├── vm/                   T2..T8: اسکریپت‌های گیت که مهمان را بوت و هدایت می‌کنند
│   ├── modules/hello_lkpi/   ماژول حداقلی برای اثبات زنجیرهٔ بیلد
│   └── kern/RTLDEBUG         کانفیگ کرنل مورد استفادهٔ گیت‌های T4
├── scripts/vm/               هلپرهای boot / ssh / snapshot / sync برای مهمان
├── packaging/
│   ├── freebsd-scripts/      01_test.sh تا 04_save_to_usb.sh (همچنین در release-assets)
│   ├── Makefile              اسکلت پورت FreeBSD (‎USES=kmod‎)
│   └── build_pkg.sh          ساخت .pkg بدون درخت ports
├── docs/                     راهنمای نصب (EN/FA)، معماری، دفتر وضعیت، گزارش فازها
├── research/                 شواهد پاک‌سازی‌شدهٔ هر گیت
├── LICENSE                   GPL-2.0
├── CONTRIBUTING.md           قواعد بیلد، تست و pull request
├── CHANGELOG.md              تاریخچهٔ انتشار
└── SECURITY.md               نحوهٔ گزارش باگ بدون لو دادن اطلاعات شبکهٔ شما
```

```text
release-assets/               فقط GitHub Releases — هرگز در درخت گیت
├── if_rtlwifi.ko               ماژول پیش‌ساخته، 15.1-RELEASE GENERIC، amd64
├── rtl8723befw_36.bin          فریمور اختصاصی ریلتک (بخش ۱۲)
├── LICENCE.rtlwifi_firmware.txt  متن مجوز بالادست، بدون تغییر
├── 01_test.sh تا 04_save_to_usb.sh
├── SHA256SUMS                  قالب FreeBSD، با `sha256 -c SHA256SUMS` بررسی می‌شود
└── README-RELEASE.md           یادداشت انتشار + بیانیهٔ انطباق مجوز
```

**چرا این تفکیک؟** `source-repo/` تحت GPL-2.0 است و فقط کدی را دارد که می‌توان
با همین مجوز منتشر کرد. باینری فریمور و مجوزش تنها در `release-assets/`
هستند، پس تاریخچهٔ گیت هرگز باینری اختصاصی ندارد.

**مسیر پورت:** درخت لینوکسی `rtlwifi/rtl8723be` با کمترین تغییر به
`src/rtlwifi/` کپی شده است — ۶۰ فایل از ۶۷ فایل با نسخهٔ بالادست در
`b6a9fa3` بایت‌به‌بایت یکسان است. هر چیزی که پورت نمی‌تواند شیم کند در
`src/compat/` است؛ هر چیزی که بدون کرنل قابل تست است به هدر منتقل شده تا
`tests/unit/` بتواند بومی کامپایلش کند.

---

<a name="sec-4"></a>
## ۴. گام ۱: آماده‌سازی فلش USB (لینوکس و ویندوز)

فلش را با **FAT32** (`vfat` / `msdosfs`) فرمت کنید تا FreeBSD بدون بستهٔ اضافه
آن را mount کند. مطمئن شوید پوشهٔ بسته (`release-assets/`) این‌ها را دارد:
- `if_rtlwifi.ko`
- `rtl8723befw_36.bin`
- `LICENCE.rtlwifi_firmware.txt` (مجوز خود فریمور — آن را کنار باینری نگه دارید)
- `01_test.sh`، `02_unload.sh`، `03_wifi.sh`، `04_save_to_usb.sh`
- `SHA256SUMS`
- `README-RELEASE.md`

### گزینهٔ ۱الف: کپی روی USB در لینوکس (با `sudo`)
۱. پارتیشن فلش را پیدا کنید (مثلاً `/dev/sdb1`):
   ```bash
   lsblk -o NAME,SIZE,FSTYPE,LABEL,MOUNTPOINT
   ```
۲. فلش را mount کنید، بسته را کپی کنید، چک‌سام را بررسی و ایمن unmount کنید
   (`/dev/sdb1` را با پارتیشن واقعی خود عوض کنید):
   ```bash
   sudo mkdir -p /mnt/usb
   sudo mount /dev/sdb1 /mnt/usb
   sudo rm -rf /mnt/usb/release-assets
   sudo cp -r ./release-assets /mnt/usb/release-assets
   sha256sum /mnt/usb/release-assets/if_rtlwifi.ko
   sync
   sudo umount /mnt/usb
   ```
   *بررسی:* خروجی `sha256sum` باید برابر
   `0be2a6e0cc58b663617c70099ad9d435c5bd03083cb1855f38a267491027aa26` باشد.

### گزینهٔ ۱ب: کپی روی USB در لینوکس (بدون `sudo` با `udisksctl`)
۱. پارتیشن را در فضای کاربر mount کنید:
   ```bash
   udisksctl mount -b /dev/sdb1
   ```
   مسیر mount چاپ‌شده را یادداشت کنید (معمولاً `/run/media/$USER/<LABEL>`).
۲. بسته را کپی کنید، چک‌سام را بررسی، نوشتن‌ها را flush و unmount کنید:
   ```bash
   cp -r ./release-assets /run/media/$USER/YOUR_USB_LABEL/
   sha256sum /run/media/$USER/YOUR_USB_LABEL/release-assets/if_rtlwifi.ko
   sync
   udisksctl unmount -b /dev/sdb1
   ```
   *بررسی:* `udisksctl` باید `Unmounted /dev/sdb1.` را بدون خطا چاپ کند.

### گزینهٔ ۱ج: کپی روی USB در ویندوز
۱. فلش را با **FAT32** فرمت و پوشهٔ `release-assets` را در ریشهٔ آن کپی کنید.
۲. PowerShell را باز کنید و هش باینری را بررسی کنید (`E:` را با حرف درایو خود
   عوض کنید):
   ```powershell
   Get-FileHash E:\release-assets\if_rtlwifi.ko -Algorithm SHA256
   ```
۳. پیش از جدا کردن فلش از **Safely Remove Hardware (Eject)** استفاده کنید.

---

<a name="sec-5"></a>
## ۵. گام ۲: کپی بستهٔ درایور به FreeBSD

FreeBSD 15.1 را بوت کنید و فلش را وصل کنید.

۱. **به کاربر `root` سوییچ کنید:**
   نشانهٔ پوسته را ببینید. اگر با `%` یا `$` تمام می‌شود، کاربر عادی هستید:
   ```sh
   su -
   ```
   *(اگر `su -` پیام `su: Sorry` داد، کاربر شما در گروه `wheel` نیست. با `exit`
   خارج شوید و مستقیم با `root` وارد شوید.)*
   *بررسی:* نشانهٔ پوسته باید با `#` تمام شود (مثلاً `root@host:~ #`).

۲. **پارتیشن فلش را پیدا کنید:**
   ```sh
   ls /dev/da*
   ```
   *بررسی:* به‌دنبال پارتیشن فلش بگردید، معمولاً `/dev/da0s1` (یا `/dev/da0` /
   `/dev/da1s1`).

۳. **فلش FAT32 را mount کنید و فایل‌ها را محلی کپی کنید:**
   *(به `/dev/da0s1` اسلش پایانی `/` اضافه نکنید.)*
   ```sh
   mount_msdosfs /dev/da0s1 /mnt
   mkdir -p /root/rtl8723be-release
   cp -rf /mnt/release-assets/* /root/rtl8723be-release/
   umount /mnt
   ```
   *بررسی:* `ls -lh /root/rtl8723be-release/` را اجرا کنید و مطمئن شوید
   `if_rtlwifi.ko`، `rtl8723befw_36.bin`، `LICENCE.rtlwifi_firmware.txt`،
   `SHA256SUMS` و `01_test.sh` تا `04_save_to_usb.sh` موجودند. حالا می‌توانید
   فلش را جدا کنید.

---

<a name="sec-6"></a>
## ۶. گام ۳: لود درایور و اتصال به وای‌فای

### روش الف: اسکریپت‌های خودکار (توصیه‌شده)

۱. **لود ماژول، بررسی یکپارچگی، تنظیم کانال‌های ۱ تا ۱۳ و اسکن:**
   ```sh
   sh /root/rtl8723be-release/01_test.sh
   ```
   این اسکریپت `SHA256SUMS` را بررسی می‌کند، `15.1-RELEASE*` / `GENERIC` /
   `MAXCPU=1024` را چک می‌کند، فریمور را در `/boot/firmware/rtlwifi/` نصب
   می‌کند، توّنابل‌های `kenv` را ست می‌کند، تأیید می‌کند که ماژول همهٔ توّنابل‌ها
   را دریافت کرده (`sysctl`)، `wlan0` می‌سازد،
   `regdomain etsi country DE` می‌گذارد و ۳ دور اسکن محدود اجرا می‌کند.
   *بررسی:* خروجی با `=== TEST DONE ===` تمام می‌شود و SSID هدف شما در جدول
   اسکن با مقدار `S:N` معتبر دیده می‌شود (مثلاً `-35:-96` تا `-80:-96`، نه
   `-96:-96`).

۲. **اتصال به شبکهٔ WPA2-Personal:**
   ```sh
   sh /root/rtl8723be-release/03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
   ```
   *(برای شبکهٔ باز بدون رمز، آرگومان دوم را حذف کنید:
   `sh /root/rtl8723be-release/03_wifi.sh "YOUR_OPEN_SSID"`.)*
   *بررسی:* `ifconfig wlan0` باید `status: associated` و یک آدرس IPv4 نشان دهد.
   اگر انجمن شکست خورد، اسکریپت یک حکم پنج‌خطی مستقیماً روی صفحه چاپ می‌کند.

۳. **بررسی اتصال اینترنت:**
   ```sh
   ping -c 4 8.8.8.8
   ```
   *بررسی:* هر ۴ بسته برگردند با `0.0% packet loss`.

۴. **آنلود تمیز درایور (پس از تست یا پیش از تلاش با گزینه‌های متفاوت):**
   ```sh
   sh /root/rtl8723be-release/02_unload.sh
   ```
   *بررسی:* خروجی `ok   rtlwifi0: detached` و `ok   sysctl tree removed` را
   چاپ می‌کند.

۵. **اختیاری — ذخیرهٔ همهٔ لاگ‌ها و تلمتری روی فلش FAT32:**
   ```sh
   sh /root/rtl8723be-release/04_save_to_usb.sh /dev/da0s1
   ```
   *بررسی:* خروجی تأیید می‌کند که `report.txt`، `wpa.log`، `dmesg.txt` و
   `SHA256SUMS` روی فلش نوشته و بررسی شدند.

---

### روش ب: راه‌اندازی دستی با CLI (بدون اسکریپت)

اگر کنترل کامل دستی هر فرمان را ترجیح می‌دهید:

۱. **نصب باینری فریمور:**
   ```sh
   mkdir -p /boot/firmware/rtlwifi
   cp /root/rtl8723be-release/rtl8723befw_36.bin /boot/firmware/rtlwifi/rtl8723befw_36.bin
   ```

۲. **تنظیم توّنابل‌های لازم `linuxkpi` پیش از لود ماژول:**
   ```sh
   kenv compat.linuxkpi.ips=0
   kenv compat.linuxkpi.fwlps=0
   kenv compat.linuxkpi.aspm=0
   kenv compat.linuxkpi.msi=1
   kenv compat.linuxkpi.ant_sel=0
   kenv compat.linuxkpi.swenc=0
   ```

۳. **لود درایور و بالا آوردن `wlan0`:**
   ```sh
   kldload /root/rtl8723be-release/if_rtlwifi.ko
   ifconfig wlan0 create wlandev rtlwifi0
   ifconfig wlan0 regdomain etsi country DE up
   ```
   *بررسی:* `dmesg | tail -15` را بزنید و ببینید
   `successfully loaded firmware image 'rtlwifi/rtl8723befw_36.bin'` و
   `wireless switch is on` آمده است.

۴. **اسکن شبکه‌ها:**
   ```sh
   timeout 20 ifconfig wlan0 scan
   ifconfig wlan0 list scan
   ```
   *بررسی:* SSIDهای ۲٫۴ گیگاهرتز اطراف در جدول اسکن ظاهر می‌شوند.

۵. **ساخت کانفیگ `wpa_supplicant` و احراز هویت:**
   ```sh
   cat <<'EOF' > /tmp/wpa_manual.conf
   ctrl_interface=/var/run/wpa_supplicant
   ctrl_interface_group=wheel
   ap_scan=1

   network={
       ssid="YOUR_WIFI_SSID"
       psk="YOUR_WIFI_PASSWORD"
       key_mgmt=WPA-PSK
       proto=RSN
       pairwise=CCMP
       group=CCMP
       ieee80211w=0
   }
   EOF
   chmod 600 /tmp/wpa_manual.conf
   wpa_supplicant -i wlan0 -c /tmp/wpa_manual.conf > /tmp/wpa.log 2>&1 &
   ```

۶. **گرفتن آدرس IP با DHCP و تست اتصال:**
   ```sh
   sleep 5
   dhclient wlan0
   ifconfig wlan0
   ping -c 4 8.8.8.8
   ```
   *بررسی:* `ifconfig wlan0` باید `status: associated` و یک `inet` نشان دهد و
   `ping` باید `0.0% packet loss` بدهد.

---

<a name="sec-7"></a>
## ۷. گام ۴: نصب دائمی (اتصال خودکار در بوت)

این بخش را **فقط پس از** اطمینان از درستی گام ۳ روی سخت‌افزار خود انجام دهید.

### روش الف: اتصال خودکار در بوت (راهنمای توصیه‌شده)

۱. **نصب ماژول کرنل و فریمور در مسیرهای استاندارد سیستم:**
   ```sh
   cp /root/rtl8723be-release/if_rtlwifi.ko /boot/modules/if_rtlwifi.ko
   chmod 555 /boot/modules/if_rtlwifi.ko
   mkdir -p /boot/firmware/rtlwifi
   cp /root/rtl8723be-release/rtl8723befw_36.bin /boot/firmware/rtlwifi/rtl8723befw_36.bin
   ```

۲. **پیکربندی `/boot/loader.conf`:**
   *(اگر لپ‌تاپ شما در تست به `ANT=1`، `ANT=2`، `SWENC=1` یا `MSI=0` نیاز داشت،
   مقادیر زیر را متناسب تغییر دهید.)*
   ```sh
   cat <<'EOF' >> /boot/loader.conf
   if_rtlwifi_load="YES"
   compat.linuxkpi.ips="0"
   compat.linuxkpi.fwlps="0"
   compat.linuxkpi.aspm="0"
   compat.linuxkpi.msi="1"
   compat.linuxkpi.ant_sel="0"
   compat.linuxkpi.swenc="0"
   EOF
   ```

۳. **ذخیرهٔ اعتبارنامهٔ وای‌فای در `/etc/wpa_supplicant.conf`:**
   ```sh
   cat <<'EOF' > /etc/wpa_supplicant.conf
   ctrl_interface=/var/run/wpa_supplicant
   ctrl_interface_group=wheel
   ap_scan=1

   network={
       ssid="YOUR_WIFI_SSID"
       psk="YOUR_WIFI_PASSWORD"
       key_mgmt=WPA-PSK
       proto=RSN
       pairwise=CCMP
       group=CCMP
       ieee80211w=0
   }
   EOF
   chmod 600 /etc/wpa_supplicant.conf
   ```

۴. **فعال‌سازی ساخت خودکار `wlan0` و DHCP در `/etc/rc.conf`:**
   ```sh
   sysrc wlans_rtlwifi0="wlan0"
   sysrc create_args_wlan0="regdomain etsi country DE"
   sysrc ifconfig_wlan0="WPA DHCP"
   ```
   > استفاده از `WPA DHCP` (به‌جای `SYNCDHCP`) تضمین می‌کند که FreeBSD حتی اگر
   > روتر یا هات‌اسپات خاموش باشد عادی بوت شود و به‌محض در دسترس قرار گرفتن
   > شبکه، خودکار وصل شود.

۵. **ری‌بوت و بررسی:**
   ```sh
   reboot
   ```
   پس از ورود مجدد، `ifconfig wlan0` و `ping -c 3 8.8.8.8` را اجرا کنید تا
   اتصال خودکار تأیید شود.

### روش ب: اتصال موردی بدون تغییر فایل‌های بوت

اگر ترجیح می‌دهید `/boot/loader.conf` دست‌نخورده بماند (مثلاً برای پرهیز از هر
ریسک لود ماژول در بوت)، فایل‌ها را در `/root/rtl8723be-release/` نگه دارید و
هر بار پس از بوت این دو فرمان را اجرا کنید:
```sh
sh /root/rtl8723be-release/01_test.sh
sh /root/rtl8723be-release/03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
```

---

<a name="sec-8"></a>
## ۸. گام ۵: بیلد از سورس روی FreeBSD

اگر کرنل سفارشی دارید یا نسخهٔ دیگری از FreeBSD 15.x، ماژول را مستقیم داخل
FreeBSD و با `/usr/src` نصب‌شده بیلد کنید:

۱. **اطمینان از تطابق سورس کرنل با کرنل در حال اجرا (`uname -r`):**
   ```sh
   ls /usr/src/sys/conf/Makefile.amd64
   ```
۲. **بیلد `if_rtlwifi.ko`:**
   ```sh
   cd source-repo/src
   make clean
   make -j2 KERNBUILDDIR=/usr/obj/usr/src/amd64.amd64/sys/GENERIC
   ```
   *(اگر `/usr/obj/.../GENERIC` وجود ندارد، پیش از بیلد مطمئن شوید
   `opt_global.h` با `sysctl -n kern.smp.maxcpus` می‌خواند.)*
۳. **بررسی صفر خطا و وجود `MAXCPU=1024` داخل باینری:**
   ```sh
   ls -lh if_rtlwifi.ko
   sha256 if_rtlwifi.ko
   objdump -d if_rtlwifi.ko | grep -c '\$0x400,'
   ```
   *بررسی:* `if_rtlwifi.ko` وجود دارد و `objdump` چند مقدار فوری `$0x400`
   (`1024`) نشان می‌دهد که با `kern.smp.maxcpus` می‌خواند.

---

<a name="sec-9"></a>
## ۹. عیب‌یابی

### سیگنال ضعیف روی لپ‌تاپ‌های تک‌آنتنی (ایسوس / اچ‌پی)
بسیاری از لپ‌تاپ‌های RTL8723BE فقط یک آنتن فیزیکی دارند که یا به پورت ۱ یا به
پورت ۲ وصل است. هر دو انتخاب را تست کنید:
```sh
sh /root/rtl8723be-release/02_unload.sh
ANT=1 sh /root/rtl8723be-release/01_test.sh
sh /root/rtl8723be-release/03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
```
اگر قدرت سیگنال (`S:N`) بهتر نشد، با `ANT=2` تکرار کنید. هر مقداری که RSSI
قوی‌تری داد (مثلاً `-40:-96` تا `-65:-96`) را نگه دارید و
`compat.linuxkpi.ant_sel` را مطابق آن در `/boot/loader.conf` ست کنید.

### هنگ انجمن در دست‌دادن چهارمرحله‌ای WPA2
رمزنگاری سخت‌افزاری را دور بزنید و رمزنگاری نرم‌افزاری را فعال کنید (`SWENC=1`):
```sh
sh /root/rtl8723be-release/02_unload.sh
SWENC=1 sh /root/rtl8723be-release/01_test.sh
sh /root/rtl8723be-release/03_wifi.sh "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
```

### شکست وقفهٔ MSI یا فریز سیستم
به وقفه‌های قدیمی INTx برگردید (`MSI=0`):
```sh
sh /root/rtl8723be-release/02_unload.sh
MSI=0 sh /root/rtl8723be-release/01_test.sh
```

### هات‌اسپات موبایل (اندروید ۱۴/۱۵) در اسکن دیده می‌شود اما انجمن نمی‌شود
- باند هات‌اسپات گوشی را صریحاً روی **۲٫۴ گیگاهرتز** بگذارید (RTL8723BE از
  ۵ گیگاهرتز پشتیبانی نمی‌کند).
- امنیت هات‌اسپات را **WPA2-Personal** بگذارید (نه WPA3-Only؛ چون
  `net80211` در FreeBSD 15.1 پشتیبانی کامل بومی از SAE/PMF ندارد).
- حکم پنج‌خطی چاپ‌شده توسط `03_wifi.sh` و لاگ کامل در
  `/root/rtl8723be-test/wpa.log` را بررسی کنید.

### `ping 8.8.8.8` کار می‌کند اما `03_wifi.sh` پیام `WIFI TEST FAIL` می‌دهد
`03_wifi.sh` هم تخصیص IPv4 از DHCP و هم پینگ گیت‌وی پیش‌فرض از
`netstat -rn -f inet` را بررسی می‌کند. بعضی هات‌اسپات‌های گوشی ICMP به آدرس
گیت‌وی را بلاک می‌کنند یا مسیر را متفاوت قالب‌بندی می‌کنند. اگر
`ifconfig wlan0` وضعیت `status: associated` با یک آدرس IPv4 نشان می‌دهد و
`ping -c 4 8.8.8.8` با `0.0% packet loss` موفق است، اتصال وای‌فای شما کاملاً
عملیاتی است.

### `mount_msdosfs: Operation not permitted`
شما با کاربر غیر `root` اجرا می‌کنید (نشانهٔ `%`). به `root` سوییچ کنید
(`su -` یا ورود مستقیم `root`) و مطمئن شوید اسلش پایانی `/` روی `/dev/da0s1`
نباشد.

### کانال‌های ۱۲ و ۱۳ دیده نمی‌شوند
مطمئن شوید دامنهٔ نظارتی روی ETSI/DE تنظیم شده است
(`ifconfig wlan0 regdomain etsi country DE up`) که `01_test.sh` خودکار اعمال
می‌کند.

---

<a name="sec-10"></a>
## ۱۰. تلمتری زندهٔ درایور (`sysctl`)

همهٔ تشخیص‌های درایور بدون قفل زیر `dev.rtlwifi.0` ارائه می‌شوند:
```sh
sysctl dev.rtlwifi.0.stats
```
شمارنده‌های تشخیصی کلیدی:
- **توّنابل‌های لودشده:** `modparam_ant_sel`، `modparam_swenc`، `modparam_msi`،
  `modparam_ips`، `modparam_fwlps` (اثبات می‌کند مقادیر `kenv` به درایور رسیده‌اند).
- **سلامت RSSI:** `rssi_last`، `rssi_min`، `rssi_max`، `rssi_from_agc`،
  `rssi_bad`، `phystatus_zero`.
- **مسیر TX / احراز هویت:** `tx_probe_req`، `tx_auth`، `tx_assoc_req`،
  `tx_eapol`، `tx_data`، `tx_ok`، `tx_dma_err`.
- **مسیر RX:** `rx_beacon`، `rx_probe_resp`، `rx_auth`، `rx_assoc_resp`،
  `rx_short`، `rx_crc`، `rx_icv`.
- **تغییر کانال:** `chan_cfg`، `chan_sw`، `chan_req`، `chan_hw`، `chan_rb_ok`،
  `chan_rb_bad`.
- **صفر کردن شمارنده‌ها پیش از تست جدید:**
  ```sh
  sysctl dev.rtlwifi.0.stats.reset=1
  ```
- **لاگ پرحرف خواندن کانال (پیش‌فرض خاموش):**
  ```sh
  sysctl dev.rtlwifi.0.debug=1
  ```

---

<a name="sec-11"></a>
## ۱۱. محدودیت‌های شناخته‌شده و باگ‌های کرنل بالادست

۱. **نشتی رشته‌ی `wiphy` در `linuxkpi` بالادست:** هر چرخهٔ
   `kldload`/`kldunload` یک رشتهٔ workqueue با نام `rtlwifi0` باقی می‌گذارد که
   `linux_80211.c` در FreeBSD 15.1 می‌سازد. این از داخل یک ماژول خارج از درخت
   قابل رفع نیست و در استفادهٔ عادی (یک بار لود در بوت) اثری ندارد.
۲. **هنگ نادر `epoch_wait` در آنلود:** حلقه‌های سریع و مکرر `kldunload` روی
   `net80211` در FreeBSD گاهی می‌توانند داخل انتظار epoch شبکه‌ای `if_detach`
   قفل کنند و نیاز به ری‌بوت داشته باشند.
۳. **سرریز `int8_t c_rssi` در `linuxkpi` بالادست:** سیگنال قوی‌تر از `-32 dBm`
   داخل `linuxkpi` (`net80211/_ieee80211.h`) منفی می‌شود. این درایور با
   محدود کردن RSSI منتشرشده به `-33 dBm` دور این باگ کرنل می‌چرخد.

---

<a name="sec-12"></a>
## ۱۲. مجوز و اعلان فریمور شخص ثالث

### ۱۲٫۱ این پروژه: GPL-2.0

سورس درایور در `src/`، شبیه‌ساز در `sim/` و تست‌ها در `tests/` تحت
**مجوز عمومی همگانی گنو نسخهٔ ۲** منتشر می‌شوند (فایل `LICENSE`)، هم‌راستا با
اعلان `LICENSE= GPLv2` در `src/Makefile`. این پورت از درایور `rtlwifi` کرنل
لینوکس مشتق شده که خودش GPL-2.0 است.

### ۱۲٫۲ فریمور اختصاصی است و در این مخزن نیست

`rtl8723befw_36.bin` فریمور اختصاصی متعلق به شرکت ریلتک است. **نه** بخشی از این
مخزن گیت است، **نه** تحت GPL است و **نه** با `src/Makefile` بیلد می‌شود. فقط
به‌عنوان asset در GitHub Release و همراه با متن مجوز خودش
`LICENCE.rtlwifi_firmware.txt` در همان پوشه منتشر می‌شود.

اگر از سورس بیلد می‌کنید، برای گرفتن آن نیازی به این مخزن ندارید: روی FreeBSD
با `pkg install wifi-firmware-kmod` نصب کنید، یا از هر نصب لینوکسی
`linux-firmware` کپی کنید (`/lib/firmware/rtlwifi/rtl8723befw_36.bin`).

```
SHA256 (rtl8723befw_36.bin) = adba42ade555a5e4383373b76706443f27bf0f006fbc296a640c7155192febf2
SHA256 (LICENCE.rtlwifi_firmware.txt) = a61351665b4f264f6c631364f85b907d8f8f41f8b369533ef4021765f9f3b62e
```

باینری **بدون تغییر** بازتوزیع می‌شود. هش بالا با فایل
`rtlwifi/rtl8723befw_36.bin` در `linux-firmware` بالادست بایت‌به‌بایت یکسان
است؛ ورودی `WHENCE` آن چنین است:

```text
Driver: rtl8723be - Realtek 802.11n WLAN driver for RTL8723BE

Info: From Vendor's realtek/rtlwifi_linux_mac80211_0019.0320.2014V628 driver
File: rtlwifi/rtl8723befw.bin
Info: Update to version 36 - Sent by Realtek
File: rtlwifi/rtl8723befw_36.bin

Licence: Redistributable. See LICENCE.rtlwifi_firmware.txt for details.
SPDX-License-Identifier: LicenseRef-LICENCE.rtlwifi_firmware.txt
```

### ۱۲٫۳ عدم وابستگی و عدم تأیید

این یک **پورت مستقل و غیررسمی از جامعهٔ کاربران** است. **هیچ وابستگی،
حمایت مالی یا تأییدی** از سوی شرکت ریلتک وجود ندارد. نام «Realtek»،
«RTL8723BE» و علائم ریلتک فقط برای توصیف سازگاری سخت‌افزاری به کار رفته‌اند،
همان‌قدر که لازم است درایور دستگاه پشتیبانی‌شده را بشناسد. نه نام شرکت ریلتک و
نه نام تأمین‌کنندگان آن را نمی‌توان برای تأیید یا تبلیغ محصولاتی که از این
نرم‌افزار مشتق شده‌اند، بدون اجازهٔ کتبی صریح قبلی به کار برد.

### ۱۲٫۴ ممنوعیت مهندسی معکوس

فریمور به‌صورت جعبه‌سیاه بازتوزیع می‌شود. **هیچ مهندسی معکوس،
دی‌کامپایل یا دی‌اسمبل کردن `rtl8723befw_36.bin`** طبق مجوزش مجاز نیست و
هیچ‌کدام انجام نشده است: درایور باینری را با `request_firmware()` لود می‌کند و
آن را مات می‌بیند. بخش‌هایی از سورس درایور از درایور منتشرشدهٔ لینوکسی خود
ریلتک مشتق شده‌اند که آرتیفکت دیگری است و تحت GPL منتشر شده است.

### ۱۲٫۵ مجوز محدود ثبت اختراع و سیستم‌عامل‌های با مجوز OSI

ریلتک یک مجوز ثبت اختراع جهانی، بدون حق امتیاز و غیرانحصاری اعطا می‌کند برای
ساخت، استفاده، واردات، پیشنهاد فروش و فروش فریمور، **فقط** به میزانی که برای
استفاده از خود نرم‌افزار یا در ترکیب با یک سیستم‌عامل دارای مجوز تأییدشدهٔ
بنیاد نرم‌افزار آزاد (OSI) لازم است. **FreeBSD واجد شرایط است**: تحت مجوز
BSD-2-Clause منتشر می‌شود که OSI آن را تأیید کرده است. مجوز ثبت اختراع برای
هیچ ترکیب دیگری اعمال نمی‌شود و **هیچ سخت‌افزاری** تحت این مجوز واگذار نمی‌شود.

### ۱۲٫۶ اعلان کپی‌رایت و سلب مسئولیت کامل (مطابق شرط بازتوزیع)

```text
Copyright (c) 2010, Realtek Semiconductor Corporation
All rights reserved.

Redistribution.  Redistribution and use in binary form, without
modification, are permitted provided that the following conditions are
met:

* Redistributions must reproduce the above copyright notice and the
  following disclaimer in the documentation and/or other materials
  provided with the distribution.
* Neither the name of Realtek Semiconductor Corporation nor the names of its
  suppliers may be used to endorse or promote products derived from this
  software without specific prior written permission.
* No reverse engineering, decompilation, or disassembly of this software
  is permitted.

Limited patent license. Realtek Semiconductor Corporation grants a world-wide,
royalty-free, non-exclusive license under patents it now or hereafter
owns or controls to make, have made, use, import, offer to sell and
sell ("Utilize") this software, but solely to the extent that any
such patent is necessary to Utilize the software alone, or in
combination with an operating system licensed under an approved Open
Source license as listed by the Open Source Initiative at
http://opensource.org/licenses.  The patent license shall not apply to
any other combinations which include this software.  No hardware per
se is licensed hereunder.

DISCLAIMER.  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND
CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING,
BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE
USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH
DAMAGE.
```

ارجاع به نویسندگان سورس پورت‌شده در هدر SPDX هر فایل حفظ شده است
(`Copyright(c) 2009-2012  Realtek Corporation`، `GPL-2.0`) و نویسندگان کرنل
بالادست دقیقاً همان‌طور که در لینوکس هستند در هدر فایل‌ها ذکر شده‌اند.