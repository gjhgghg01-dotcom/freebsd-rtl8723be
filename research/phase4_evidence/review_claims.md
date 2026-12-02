Review these 8 claims about an out-of-tree FreeBSD 15.1 port of Linux rtlwifi/rtl8723be (single kmod if_rtlwifi, built with linuxkpi).
Reply with ONE line per claim, exactly: C<n>: SUPPORT|SUSPECT|REFUTE - reason (max 15 words).
Facts you may rely on (all verified this session): linuxkpi is built into GENERIC; module_param_named() expands to SYSCTL_*(compat.linuxkpi, &var) via LINUXKPI_PARAM_<type>; linuxkpi's struct ieee80211_mgmt nests action bodies as u.action.u.<body>; the kernel has zero debugfs_* symbols; rtw88's in-tree Makefile is the idiom followed.

C1: In one .ko, module_init() becomes SYSINIT(fn,...) per function and every MODULE_*/EXPORT_SYMBOL* is a no-op, so linking rtlwifi core + rtl8723com + btcoexist + rtl8723be together cannot collide on module_init/module_exit/MODULE_LICENSE.
C2: Because linuxkpi's module_param_named() takes &(var), the 9 rtl8723be/sw.c parameters are sysctls that write the LIVE rtl_mod_params struct fields (not a copy); a loader tunable compat.linuxkpi.ant_sel=2 showing up as ant_sel=2 proves the binding.
C3: reset_tsf is the only rtl_ops field absent from FreeBSD's 116-field ieee80211_ops, so fencing just that one initializer with #if !defined(__FreeBSD__) is sufficient and leaves the other 29 hooks assigned.
C4: Excluding rc.c and stubbing rtl_rate_control_register()/unregister() is behaviourally safe on FreeBSD because net80211/minstrel owns rate control and linuxkpi_wlan exports no rate-control API.
C5: Compiling the debugfs half of rtlwifi/debug.c out (keeping _rtl_dbg_print*) is the correct adaptation when the kernel image contains no debugfs symbols; the four no-op entry points keep call sites intact.
C6: Overlaying packed structs on u.action.u.addba_req to build/parse HT SMPS and DELBA frames is correct given both bodies start with a 1-byte action code at that offset (frame lengths 27 and 30 bytes).
C7: Leaving CONFIG_PM_SLEEP undefined makes SIMPLE_DEV_PM_OPS() an empty dev_pm_ops and .driver.pm point at it, so suspend/resume are never dispatched - equivalent to rtw88's PM=0.
C8: Building with kernel WERROR disabled and triaging 13 warnings (all -Wcast-qual/-Wformat/-Wunused in upstream code paths) is acceptable for a Phase-4 bring-up gate.
