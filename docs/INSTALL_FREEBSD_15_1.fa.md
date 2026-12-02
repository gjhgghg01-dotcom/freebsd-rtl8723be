# اولین بوت روی سخت‌افزار واقعی RTL8723BE — رویهٔ ایمن

این سند برای **اولین اجرای `if_rtlwifi.ko` روی کارت واقعی RTL8723BE**
(`10ec:b723`) است.  همهٔ چیزهایی که تا امروز تست شده‌اند، فقط روی مدل دستگاه
QEMU (`sim/qemu/rtl8723be_sim.c`) بوده‌اند.  اولین بوت را روی ماشینی انجام
بدهید که راه بازیابی دارید.

هشدار بلوغ: این یک **آلفای پیشرفته** است.  مسیر آنلود یک هنگ گاه‌به‌گاه در
انتظار epoch شبکه‌ای `if_detach` دارد؛ فرآیند هنگ‌کرده کشته نمی‌شود و ریبوت
لازم است.  این را روی ماشینی نصب نکنید که دسترسی فیزیکی به آن ندارید.

## تغییرات فاز ۸ (۲۰۲۶-۱۲-۰۱)

قبل از اولین اسکن این را بخوانید؛ سه اسکریپت از چهار اسکریپت چیزهایی متفاوت
از بستهٔ فاز ۷ چاپ می‌کنند.

- **`DEBUG` حالا پیش‌فرض ۰ است.**  بیت ۰ یک خواندن برگشتی `RF_CHNLBW`
  بعد از سوئیچ اضافه می‌کند.  روی لپ‌تاپ این خواندن برای کانال ۶ مقدار
  `0xb8` برمی‌گرداند در حالی که سوئیچ درست انجام شده بود، و کد قدیمی بر همان
  اساس سوئیچ را «دوباره» می‌نوشت — یعنی یک نوشتن دوم روی سخت‌افزار در وسط
  اسکن.  خواندن برگشتی حالا فقط گزارشی است (در
  `stats.chan_rb_ok/bad` شمرده می‌شود و هرگز نمی‌نویسد).  فقط برای عیب‌یابی
  کانال آن را با `DEBUG=1` روشن کنید.
- **`03_wifi.sh` در صورت شکست یک «حکم» پنج‌خطی چاپ می‌کند**: دلیل دقیق
  `wpa_supplicant`، مقدار `S:N` نقطهٔ دسترسی هدف، شمارنده‌های
  `tx_auth`/`tx_assoc_req`/`tx_eapol`/`tx_ok`/`rx_probe_resp`، بازهٔ RSSI
  درایور و پارامترهای ماژول که واقعاً اعمال شده‌اند.  دیگر لازم نیست دنبال
  فایل‌ها بگردید.
- **`03_wifi.sh` وقتی `wlan0` آدرس IPv4 ندارد FAIL می‌دهد.**  فاز ۷ می‌توانست
  PASS چاپ کند در حالی که ترافیک از کارت سیمی بیرون می‌رفت؛ پینگ حالا با
  `-S` به آدرس DHCP مقید است و مسیر پیش‌فرض باید متعلق به `wlan0` باشد.
- **شمارنده‌های جدید** زیر `dev.rtlwifi.0.stats`: `rssi_last`، `rssi_min`،
  `rssi_max`، `rssi_from_agc`، `rssi_bad`، `phystatus_zero`، `chan_rb_ok`،
  `chan_rb_bad`، `modparam_ant_sel/swenc/ips/fwlps/msi`؛ و `tx_ok` حالا
  واقعاً تکمیل‌های TX را می‌شمارد.
- **`01_test.sh` پل kenv را سرتاسر اثبات می‌کند**: هر مقدار
  `dev.rtlwifi.0.stats.modparam_*` را با آنچه در خط فرمان خواسته‌اید
  (`ANT=`، `SWENC=`، `MSI=`) مقایسه می‌کند، پس یک tunable که بی‌صدا نادیده
  گرفته شود `FAIL` می‌شود نه معما.

## ۰. پیش‌نیازها

- FreeBSD 15.1-RELEASE (GENERIC)، `uname -r` برابر `15.1-RELEASE` **یا هر
  سطح پچ** (`15.1-RELEASE-p6` همان چیزی است که اجرای فاز ۷ استفاده کرد).
  ماژول به سطح پچ وابسته نیست؛ فقط نسخهٔ major/minor و
  `kern.ident=GENERIC` باید یکی باشد.
- برای *لود* ماژول به سورس کرنل نیاز نیست؛ فقط برای بیلد لازم است.  ماژول را
  روی همان userland 15.1 که لود می‌کنید بسازید.
- یک **USB زنده** از همان نسخه، و بکاپ از `/boot/loader.conf`، `/etc/rc.conf`
  و هر تنظیم شبکه‌ای که کار می‌کند.
- کارت باید دیده شود: `pciconf -lv | grep -A2 10ec` باید
  `device = 'RTL8723BE PCIe Wireless Network Adapter'` را نشان دهد.
- کارت شبکهٔ سیمی/آنبورد را به‌عنوان مسیر بازیابی سالم نگه دارید.  در اولین
  بوت، `wlan0` را تنها رابط شبکه نکنید.

## ۱. در اولین بوت هرگز Autoload نکنید

پیش از تست دستی کارت، **هرگز** `if_rtlwifi_load="YES"` (یا هر
`*_load="YES"` برای این ماژول) را در `/boot/loader.conf` نگذارید.  پنیک در
مرحلهٔ `probe`/`attach` هنگام بوت، ماشین را بدون کنسول و بدون شبکهٔ قبلی
می‌گذارد.

فقط توّنابل‌ها را اضافه کنید (خودشان چیزی لود نمی‌کنند):

```
# /boot/loader.conf — فقط توّنابل، بدون خط *_load
compat.linuxkpi.ips=0          # غیرفعال کردن inactive power save
compat.linuxkpi.fwlps=0        # غیرفعال کردن LPS فریمور
compat.linuxkpi.aspm=0         # ASPM خاموش
compat.linuxkpi.msi=1          # شروع با MSI؛ فقط در صورت خطا ۰ را امتحان کنید
debug.debugger_on_panic=0      # در پنیک وارد DDB نشو
```

`compat.linuxkpi.*` همان مقادیر `module_param_named()` درایور هستند؛ **هنگام
لود ماژول** خوانده می‌شوند، پس باید قبل از `kldload` در `loader.conf` (یا از شل
root با `kenv` پیش از `kldload`، یا `set` در پرامپت loader) باشند.  روی سیستم در حال اجرا به‌صورت sysctl
فقط‌خواندنی ظاهر می‌شوند، مثلاً `sysctl compat.linuxkpi.fwlps`.

## ۲. فریمور

درایور `rtlwifi/rtl8723befw_36.bin` را درخواست می‌کند (و به
`rtl8723befw.bin` برمی‌گردد).  بستهٔ فریمور را نصب کنید:

```sh
pkg install wifi-firmware-kmod
ls /boot/firmware/rtlwifi/rtl8723befw*.bin
```

اگر فایل‌ها جای دیگری هستند، آن‌ها را در `/boot/firmware/rtlwifi/` کپی کنید —
`firmware(9)`/`request_firmware()` لینوکس‌کی‌پی همان‌جا را می‌بیند.  نبودن
تصویر در `dmesg` گزارش می‌شود و درایور در حالت بدون فریمور می‌ماند؛ پنیک
نمی‌دهد.

## ۲ب. بستهٔ فاز ۷ (توصیه‌شده)

`packaging/freebsd-scripts/` چهار اسکریپت دارد که همراه `if_rtlwifi.ko` و
`rtl8723befw_36.bin` روی لپ‌تاپ کپی می‌شوند
(`packaging/make_transfer_bundle.sh` پوشهٔ `~/rtl8723be-transfer/` را می‌سازد):

| اسکریپت | کار |
|---|---|
| `01_test.sh` | `SHA256SUMS` را بررسی می‌کند، `15.1-RELEASE*` را می‌پذیرد، `GENERIC` و `maxcpus=1024` را الزام می‌کند، توّنابل‌ها را ست می‌کند، لود می‌کند، `wlan0` می‌سازد، `regdomain etsi country DE` می‌گذارد، `SCANS` پاس اسکنِ زمان‌محدود اجرا می‌کند و `dev.rtlwifi.0.stats` را در `report.txt` می‌ریزد |
| `03_wifi.sh SSID PASS` | خروجی کامل `wpa_supplicant -dd` (اسکن/احراز/انجمن/۴Way)، `dhclient -v`، `ifconfig`، پینگ gateway و 1.1.1.1، fetch TCP و شمارنده‌های پس از اجرا را ثبت می‌کند |
| `02_unload.sh` | شمارنده‌های نهایی، آنلود، بررسی `rtlwifi0: detached`، حذف درخت sysctl و شمارش رشته‌های wiphy |
| `04_save_to_usb.sh /dev/da0s1` | report/stats/wpa/dmesg و ماژول را روی استیک FAT32 کپی می‌کند و `SHA256SUMS` را می‌نویسد و دوباره بررسی می‌کند |

کلیدها: `ANT=0/1/2` (مسیر آنتن)، `SWENC=0/1` (رمز نرم‌افزاری)، `MSI=0/1`،
`DEBUG=<bitmask>` (`1` = خواندن و در صورت نیاز تکرار نوشتن RF_CHNLBW؛ تنها
حلقه‌ای که مدل QEMU نمی‌تواند اثبات کند)، `SCANS=<n>`.
اسکن تایم‌اوت‌شده به‌صورت `WARN` گزارش می‌شود، نه پنهان.

## ۳. بیلد و لود دستی

```sh
cd src
make -j2                                   # باید هیچ اخطاری ندهد؛ if_rtlwifi.ko
sudo kldload ./if_rtlwifi.ko
kldstat -n if_rtlwifi                      # باید ماژول را نشان دهد
dmesg | tail -40                           # probe، MAC از EFUSE، دانلود فریمور
```

انتظار در `dmesg`: شناسهٔ PCI `10ec:b723`، آدرس MAC که **نه** `00:e0:4c:…`
باشد (آن مقدار یعنی تصویر EFUSE پارس نشده) و اتمام دانلود فریمور.  هر خطا
اینجا یعنی توقف: `dmesg`، `pciconf -lv`، `sysctl compat.linuxkpi` را جمع کنید
و آنلود کنید.

**ماژول را برای همان کرنلی بسازید که قرار است لودش کنید.**  در linuxkpi
مقدار `WORK_CPU_UNBOUND` برابر `MAXCPU` است که یک ثابت **کامپایل‌تایم** است
(در GENERIC amd64 برابر ۱۰۲۴).  از فاز ۶٫۲ به بعد `src/Makefile` فایل
`opt_global.h` را قبل از هر هدری که `<sys/param.h>` را وارد می‌کند
force-include می‌کند، پس ماژول هم ۱۰۲۴ می‌گیرد.  اگر کرنلی با
`options MAXCPU` غیرپیش‌فرض بوت می‌کنید، ماژول را در همان بستر بیلد کرنل
بسازید (`KERNBUILDDIR=/usr/obj/.../sys/<CONF>` یا `opt_global.h` آن کرنل را
در `src/` کپی کنید).  ناسازگاری باعث می‌شود `queue_delayed_work()` آن ثابت را
یک CPU واقعی ببیند و کال‌اوت را به CPUی منتقل کند که ممکن است وجود نداشته
باشد — همان پنیک ۱-vCPU فاز ۶٫۲.  اسکریپت `tests/vm/t7_smp1_cycles.sh` قبل از
هر چرخه، ثابت ماژول را با `kern.smp.maxcpus` مقایسه می‌کند.

## ۴. بالا آوردن رابط، قدم‌به‌قدم

```sh
sudo ifconfig wlan0 create wlandev rtlwifi0
sudo ifconfig wlan0 up
ifconfig wlan0 list scan          # رادیو باید AP شما را ببیند
```

بعد، و فقط بعد، انجمن کنید.  اول شبکهٔ باز:

```sh
sudo ifconfig wlan0 ssid <SSID>
```

WPA2 (حالت معمول):

```sh
sudo sysctl net.wlan.devices
# /etc/wpa_supplicant.conf با شبکهٔ خودتان، سپس:
sudo wpa_supplicant -B -i wlan0 -c /etc/wpa_supplicant.conf
sudo dhclient wlan0
```

اگر انجمن انجام شد ولی داده عبور نکرد، پیش از هر تغییر دیگری رمزنگاری نرم‌افزاری
را امتحان کنید:

```sh
sudo ifconfig wlan0 swenc 1
```

انتخاب آنتن: ۸۷۲۳BE دو مسیر آنتن دارد و مشکل شناخته‌شدهٔ آنتن‌بندی غلط دارد.
اگر لینک بالا آمد ولی سیگنال افتضاح است، **قبل از لود** انتخاب دیگر را امتحان
کنید (پارامتر ماژول است):

```
compat.linuxkpi.ant_sel=1     # 0 = پیش‌فرض/خودکار، 1 = اصلی، 2 = کمکی
```

بعد از تغییر، ریبوت یا unload/reload کنید.

## ۵. Teardown (قدم پرخطر)

همیشه VAP را **قبل از** آنلود نابود کنید؛ ماژول مالک clone نیست:

```sh
sudo ifconfig wlan0 destroy
sudo kldunload if_rtlwifi
```

نقص شناخته‌شده: با ترافیک در جریان، آنلود می‌تواند در
`_if_delgroup_locked() -> NET_EPOCH_WAIT()` داخل `ieee80211_vap_destroy()` هنگ
کند.  فرآیند در وضعیت D است، `timeout`/`kill -9` متوقفش نمی‌کند و ماشین باید
ریبوت شود.  اگر این اتفاق افتاد، قبل از ریبوت شاهد جمع کنید:

```sh
procstat -kk -a > /tmp/hang.txt
procstat -kk $(pgrep -x kldunload) >> /tmp/hang.txt
vmstat -i >> /tmp/hang.txt
```

## ۶. اگر ماشین پنیک کرد

`debug.debugger_on_panic=0` مانع ورود به DDB می‌شود.  در بوت بعدی
`/var/crash/*` (یا لاگ کنسول سریال) و `dmesg -a` را جمع کنید.  قبل از تلاش
بعدی خطوط `compat.linuxkpi.*` را از `/boot/loader.conf` بردارید تا بوت بعدی با
کرنل استوک باشد.

## ۷. بازگشت (Rollback)

1. با USB زنده بوت کنید.
2. روت را mount کنید و خطوط `compat.linuxkpi.*` را از `/boot/loader.conf`
   حذف کنید.
3. `/boot/modules/if_rtlwifi.ko` را حذف کنید (یا `pkg delete rtl8723be-kmod`).
4. ریبوت کنید.  کرنل استوک به ماژول ارجاعی ندارد، پس کار دیگری لازم نیست.

## ۸. چک‌لیست (چاپ کنید)

```
[ ] USB زنده + بکاپ loader.conf/rc.conf
[ ] هیچ *_load="YES" برای if_rtlwifi
[ ] compat.linuxkpi.ips=0 fwlps=0 aspm=0 msi=0، debug.debugger_on_panic=0
[ ] فریمور در /boot/firmware/rtlwifi/
[ ] kldload دستی، kldstat آن را نشان می‌دهد، dmesg تمیز
[ ] ifconfig wlan0 create -> up -> scan
[ ] انجمن (باز، سپس WPA2)، در صورت نیاز swenc=1
[ ] اگر RSSI بد بود ant_sel=0/1/2 امتحان شد
[ ] ifconfig wlan0 destroy قبل از kldunload
[ ] در هنگام هنگ: procstat -kk -a ذخیره، سپس ریبوت
```
