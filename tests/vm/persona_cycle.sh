#!/bin/sh
# Persona recovery cycle: load, up, associate, ping, down, unload.
# Used with ,rx-burst=on (the model fills every free RX descriptor in one
# shot at the first beacon tick, i.e. the ring really has no free slot) and
# with ,late-frame=on.
dmesg -c >/dev/null 2>&1
kldstat -q -n rtlwifi_fwtest || kldload /root/fwtest/rtlwifi_fwtest/rtlwifi_fwtest.ko 2>/dev/null
kldload /root/rtlwifi-oot/src/if_rtlwifi.ko 2>/dev/null || echo "LOAD FAILED"
ifconfig wlan0 create wlandev rtlwifi0 >/dev/null 2>&1 || echo "CREATE FAILED"
ifconfig wlan0 ether 02:11:22:33:44:66 >/dev/null 2>&1
ifconfig wlan0 up >/dev/null 2>&1
ifconfig wlan0 ssid SIM_RTL8723BE >/dev/null 2>&1
w=0
while [ "$w" -lt 20 ]; do
	ifconfig wlan0 | grep -q "status: associated" && break
	sleep 0.5; w=$((w+1))
done
ifconfig wlan0 inet 10.0.0.2/24 up >/dev/null 2>&1
echo "ASSOC=$(ifconfig wlan0 | grep -c 'status: associated')"
ping -c 3 -t 3 10.0.0.1 >/tmp/ping.out 2>&1
echo "PING_RC=$?"
grep -E "packet loss" /tmp/ping.out
ifconfig wlan0 down >/dev/null 2>&1
timeout 25 kldunload if_rtlwifi >/dev/null 2>&1
echo "UNLOAD_RC=$?"
dmesg | grep -E "drain|still owned|panic|Fatal" | head -5
