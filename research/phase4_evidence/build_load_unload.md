
--- if_rtlwifi.ko ---
ld -m elf_x86_64_fbsd -warn-common --build-id=sha1 -T /usr/src/sys/conf/ldscript.kmod.amd64 -r  -o if_rtlwifi.ko base.o cam.o core.o debug.o efuse.o pci.o ps.o regd.o stats.o dm_common.o fw_common.o phy_common.o dm.o fw.o hw.o led.o phy.o pwrseq.o rf.o sw.o table.o trx.o rtl_btc.o halbtcoutsrc.o halbtc8723b1ant.o halbtc8723b2ant.o halbtc8192e2ant.o halbtc8821a1ant.o halbtc8821a2ant.o halbtc8822bwifionly.o rtlwifi_compat.o lkpi_iic_if.o 
:> export_syms
awk -f /usr/src/sys/conf/kmod_syms.awk if_rtlwifi.ko  export_syms | xargs -J % objcopy % if_rtlwifi.ko
objcopy --strip-debug if_rtlwifi.ko
== WARNINGS ==
   1 rtlwifi/base.c: warning: cast from 'const struct iphdr *' to 'unsigned char *' drops const qualifier [-Wcast-qual]
   1 rtlwifi/base.c: warning: cast from 'const unsigned char *' to 'unsigned char *' drops const qualifier [-Wcast-qual]
   2 rtlwifi/base.c: warning: cast from 'const unsigned char *' to 'unsigned short *' drops const qualifier [-Wcast-qual]
   1 rtlwifi/base.c: warning: unused variable 'txrate' [-Wunused-variable]
   4 rtlwifi/core.c: warning: cast from 'const unsigned char *' to 'unsigned char *' drops const qualifier [-Wcast-qual]
   1 rtlwifi/core.c: warning: unused function 'rtl_op_reset_tsf' [-Wunused-function]
   1 rtlwifi/pci.c: warning: format specifies type 'int' but the argument has type 'long' [-Wformat]
   2 rtlwifi/ps.c: warning: arithmetic on a pointer to void is a GNU extension [-Wgnu-pointer-arith]
== LOAD ==
LOAD_RC=0
 4    1 0xffffffff82c1f000    5a318 if_rtlwifi.ko
== SYSCTL ==
compat.linuxkpi.ant_sel: 2
compat.linuxkpi.msi: 1
compat.linuxkpi.swenc: 0
compat.linuxkpi.ips: 1
compat.linuxkpi.swlps: 0
compat.linuxkpi.fwlps: 1
compat.linuxkpi.aspm: 1
compat.linuxkpi.debug_level: 0
compat.linuxkpi.debug_mask: 0
compat.linuxkpi.disable_watchdog: 0
== DMESG ==
linker_load_file: ./if_rtlwifi.ko - unsupported file type
linker_load_file: ./if_rtlwifi.ko - unsupported file type
== UNLOAD ==
UNLOAD_RC=0
0
