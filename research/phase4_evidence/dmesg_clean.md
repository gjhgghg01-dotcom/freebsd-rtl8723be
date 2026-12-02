== DMESG BUFFER CLEARED, then kldload ==
LOAD_RC=0
== kldstat ==
 4    1 0xffffffff82c1f000    5a318 if_rtlwifi.ko
== dmesg since clear (expect: no rtlwifi lines, no device) ==

== kldunload ==
UNLOAD_RC=0
0
== dmesg after unload ==

