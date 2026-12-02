#!/bin/sh
# One late-frame cycle: load, bring the interface up (so the ring is armed and
# the driver has written HIMR), then unload.  The model injects exactly one
# frame at the moment the driver writes HIMR=0, so nothing will ever raise an
# interrupt for it -- only the pre-unregister drain can see it.
dmesg -c >/dev/null 2>&1
kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null
ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1
ifconfig wlan0 ether 02:11:22:33:44:66 >/dev/null 2>&1
ifconfig wlan0 up >/dev/null 2>&1
sleep 4
timeout 25 kldunload if_rtlwifi >/dev/null 2>&1
echo "UNLOAD_RC=$?"
echo "=== dmesg ==="
dmesg
