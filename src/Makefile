#
# Out-of-tree FreeBSD kmod: Linux rtlwifi + rtl8723be (PCI 10ec:b723) on
# linuxkpi / linuxkpi_wlan, built as ONE module: if_rtlwifi.
#
# Idiom source: sys/modules/rtw88/Makefile (releng/15.1, sys/contrib/dev/rtw88)
# with the Phase 3 gate-4 OOT corrections applied:
#   * never `.include <kmod.opts.mk>` explicitly -- bsd.kmod.mk pulls
#     ${SYSDIR}/conf/kmod.opts.mk itself and an explicit include fails for
#     out-of-tree builds,
#   * ${LINUXKPI_INCLUDES} already carries "-include kconfig.h" plus the
#     linuxkpi include dirs (sys/conf/kmod.mk:114), so no manual -I for them,
#   * there is no <sys/linuxkpi.h> on 15.1; drivers include <linux/*.h>.
#

KMOD=		if_rtlwifi
SYSDIR?=	/usr/src/sys

RTLSRC=		${.CURDIR}/rtlwifi

.PATH: ${RTLSRC} ${RTLSRC}/rtl8723com ${RTLSRC}/rtl8723be \
	${RTLSRC}/btcoexist ${.CURDIR}/compat

# --- rtlwifi core ----------------------------------------------------------
SRCS=	base.c cam.c core.c debug.c efuse.c pci.c ps.c regd.c stats.c
# rc.c is intentionally absent -- see compat/rtlwifi_compat.c.

# --- shared RTL8723 helpers (rtl8723_download_fw lives here) ----------------
SRCS+=	dm_common.c fw_common.c phy_common.c

# --- RTL8723BE chip --------------------------------------------------------
SRCS+=	dm.c fw.c hw.c led.c phy.c pwrseq.c rf.c sw.c table.c trx.c

# --- BT coexistence -------------------------------------------------------
# halbtcoutsrc.c is the dispatcher and hard-references every other halbtc*
# family, so all of them have to be linked into the same .ko even though only
# the 8723B 1ant/2ant code is reachable from rtl8723be (btcoex_type in sw.c).
SRCS+=	rtl_btc.c halbtcoutsrc.c halbtc8723b1ant.c halbtc8723b2ant.c
SRCS+=	halbtc8192e2ant.c halbtc8821a1ant.c halbtc8821a2ant.c halbtc8822bwifionly.c

# --- FreeBSD glue ----------------------------------------------------------
SRCS+=	rtlwifi_compat.c
# Phase-7 runtime diagnostics (dev.rtlwifi.<unit>.{debug,stats.*}).
SRCS+=	rtlwifi_diag.c

# Generated option headers + linuxkpi generated sources (rtw88 idiom).
SRCS+=	opt_wlan.h opt_inet6.h opt_inet.h
SRCS+=	${LINUXKPI_GENSRCS}

CFLAGS+=	-I${RTLSRC} -I${.CURDIR}/compat

# MAXCPU must match the value the RUNNING kernel was built with (GENERIC
# amd64: 1024).  kmod.mk force-includes opt_global.h LAST, but linuxkpi's
# kconfig.h and our compat glue are force-included earlier and pull in
# <sys/param.h> while SMP is still undefined, freezing MAXCPU at the !SMP
# default of 1.  WORK_CPU_UNBOUND (= MAXCPU) then becomes 1 instead of 1024,
# linuxkpi's linux_queue_delayed_work_on() treats the sentinel as a real CPU
# id, callout_reset_sbt_on() migrates the callout to CPU 1, and on a 1-vCPU
# guest CC_CPU(1) is the zeroed DPCPU linker-set entry whose cc_callwheel is
# NULL: page fault in callout_cc_add() at callwheel[bucket] (Phase 6.2).
# Include opt_global.h first so MAXCPU/SMP match the kernel for every
# translation unit.  RTL_NO_OPT_FIRST is the test-only RED knob.
.if !defined(RTL_NO_OPT_FIRST)
.if defined(KERNBUILDDIR) && !empty(KERNBUILDDIR)
CFLAGS+=	-include ${KERNBUILDDIR}/opt_global.h
.else
CFLAGS+=	-include ${.OBJDIR}/opt_global.h
.endif
.endif
CFLAGS+=	${LINUXKPI_INCLUDES}
# Force-include the glue so the imported Linux files stay byte-identical
# (rtw88 style: no per-file FreeBSD edits unless unavoidable).
CFLAGS+=	-include ${.CURDIR}/compat/rtlwifi_compat.h
CFLAGS+=	-DKBUILD_MODNAME='"rtlwifi"'
CFLAGS+=	-DLINUXKPI_VERSION=70000
CFLAGS+=	-DCONFIG_RTLWIFI_DEBUG

# PM = 0 (rtw88 RTW88_CONFIG_PM=0 idiom): CONFIG_PM_SLEEP is left undefined,
# so SIMPLE_DEV_PM_OPS() in rtl8723be/sw.c becomes an empty table and no
# suspend/resume handler is ever registered with linuxkpi.
#
# Warning policy (Phase 6): the tree builds with clang's -Werror and zero
# warnings.  kmod.mk uses `WERROR?=`, so *removing* the empty assignment that
# used to live here is what turns -Werror on; do not re-add `WERROR=`.
#
# The 13 warnings recorded in Phase 4 were fixed at the source, not silenced:
#   -Wcast-qual      core.c: __DECONST() where set_hw_reg() needs a mutable
#                    buffer, and no cast at all where the callee takes const
#                    (ieee80211_find_sta()).
#   -Wunused-func    core.c: rtl_op_reset_tsf() is unreachable on FreeBSD
#                    (ieee80211_ops has no reset_tsf), so it is compiled out
#                    with the same condition the ops table uses.
#   -Wgnu-ptr-arith  ps.c: void * arithmetic replaced by __DECONST(u8 *, ...).

# Bring-up diagnostics (Phase 5): make RTL_DEBUG_PWRSEQ=1 prints which
# power-on poll the hardware model failed to satisfy.
.if defined(RTL_DEBUG_PWRSEQ)
CFLAGS+=	-DRTL_DEBUG_PWRSEQ
.endif

# Bring-up diagnostics (Phase 5): make RTL_DEBUG_RXSTATUS=1 prints, for every
# frame the driver hands up, what it derived from the RX descriptor: pkt_len,
# drvinfo_size, bufshift, phystatus, rx_status->signal, the channel the driver
# currently reports and whether IEEE80211_HW_SIGNAL_DBM is set.  Used to
# understand why net80211 rejects a candidate (MATCH_RSSI).
.if defined(RTL_DEBUG_RXSTATUS)
CFLAGS+=	-DRTL_DEBUG_RXSTATUS
.endif

# Test-only knob: build with the Phase-5 teardown fix compiled OUT, to prove
# the reload-cycle test actually catches the unload double-free (RED run).
.if defined(RTL_NO_TEARDOWN_FIX)
CFLAGS+=	-DRTL_NO_TEARDOWN_FIX
.endif

# Test-only knob: build without the pre-unregister scan abort, to prove the
# scan-during-unload test catches the callout panic (RED run).
# The abort itself IS in the disconnect path (it is part of the Phase-5
# teardown sequence); this knob exists only to reproduce the old failure.
.if defined(RTL_NO_SCAN_ABORT)
CFLAGS+=	-DRTL_NO_SCAN_ABORT
.endif

# Test-only knob: build without the PS-path taskqueue guard (RED run for the
# `ifconfig wlan0 down` during teardown crash).
.if defined(RTL_NO_PS_GUARD)
CFLAGS+=	-DRTL_NO_PS_GUARD
.endif

# Test-only knob: build WITHOUT the pre-unregister settle sleep, to reproduce
# the epoch_wait hang (60 data-path cycles: sleep hung at ~cycle 27, no-sleep
# at ~cycle 44 -- i.e. the sleep never prevented the race).  Never ship a
# module built with this.
.if defined(RTL_NO_SETTLE)
CFLAGS+=	-DRTL_NO_SETTLE
.endif

# Print the pre-unregister RX drain result (pending descriptors before/after).
.if defined(RTL_DEBUG_DRAIN)
CFLAGS+=	-DRTL_DEBUG_DRAIN
.endif

# Test-only knob: compile the pre-unregister RX drain OUT, to prove the
# late-frame persona/gate observes a descriptor the driver would otherwise
# abandon (RED run).
.if defined(RTL_NO_RX_DRAIN)
CFLAGS+=	-DRTL_NO_RX_DRAIN
.endif

# Test-only knob: compile the Phase-7 RX length accounting OUT, restoring the
# pre-fix behaviour (skb_put(pkt_len) + skb_pull(drvinfo) + drop of frames
# shorter than drvinfo).  RED run for the real-hardware short-RX/truncation
# bug; the device model now writes the real 8723BE layout (32-byte drvinfo,
# PKT_LEN = frame length), so the RED build reproduces the laptop's
# "short RX frame: len=30 pull=32" and fails T3's data-path checks.
.if defined(RTL_NO_PULL_FIX)
CFLAGS+=	-DRTL_NO_PULL_FIX
.endif

# Test-only knob: skip the pre-unregister tx_report ack-queue drain (RED for
# the nullfunc-after-unregister panic in linuxkpi_ieee80211_tx_status).
.if defined(RTL_NO_ACKQ_DRAIN)
CFLAGS+=	-DRTL_NO_ACKQ_DRAIN
.endif

# Test-only knob: compile the Phase-8 RX RSSI fix OUT -- no per-path AGC
# fallback, and rx_status->signal is published unconditionally as Phase 7 did.
# RED run for the real-hardware failure where the station's own AP decoded to
# -106 dBm, net80211 applied MATCH_RSSI (scan_sta.c STA_RSSI_MIN = 8) and the
# station scanned 79 times without ever sending an Auth frame.  With the
# model's deaf-rssi persona the RED build never associates.
.if defined(RTL_NO_RSSI_FIX)
CFLAGS+=	-DRTL_NO_RSSI_FIX
.endif

# Test-only knob for the fw_clockoff_timer fix:
#   RTL_NO_FWTIMER_FIX      compile out timer_setup()/timer_delete_sync()
#                           (the pre-fix state),
#   RTL_ARM_FWCLKOFF_ON_INIT arm the timer right after init so the callback
#                           runs without a firmware PS transition.  Used
#                           together for the RED/GREEN pair.
.if defined(RTL_NO_FWTIMER_FIX)
CFLAGS+=	-DRTL_NO_FWTIMER_FIX
.endif
.if defined(RTL_ARM_FWCLKOFF_ON_INIT)
CFLAGS+=	-DRTL_ARM_FWCLKOFF_ON_INIT
.endif

# Print a line when the fw_clockoff timer callback actually runs, so the
# RED/GREEN pair above is observable on a GENERIC kernel (an uninitialised
# timer_list is silently not armed; it does not panic without INVARIANTS).
.if defined(RTL_DEBUG_FWTIMER)
CFLAGS+=	-DRTL_DEBUG_FWTIMER
.endif

# Defaults are set inside rtl8723be_mod_params (sw.c:236); the tunables are
# the Linux module_param_named()s bridged to compat.linuxkpi.* by linuxkpi's
# moduleparam.h -- no driver-side sysctl code needed.

.include <bsd.kmod.mk>
