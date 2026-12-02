/*-
 * FreeBSD-side glue that has to live in a translation unit, not a header.
 *
 * rc.c (Linux rate-control registration) is deliberately NOT built:
 *   - FreeBSD net80211 owns rate control (minstrel) and linuxkpi_wlan 15.1
 *     exports no ieee80211_rate_control_register() / ieee80211_tx_rate_control
 *     surface at all (verified by symbol probe over
 *     sys/compat/linuxkpi/common/include: 197 rtlwifi mac80211/cfg80211
 *     identifiers, those three are the only absent ones),
 *   - base.c:2716 and base.c:2728 still call the two wrappers from the
 *     module_init/module_exit path, so the symbols must exist.
 *
 * Returning 0 means "no rtl_rc registered" -- the same outcome Linux reports
 * when its registration path is unavailable (base.c:2717 logs and continues
 * with the default rate control).
 */
#include "rtlwifi_compat.h"

/*
 * Module metadata.  Mirrors what the in-tree ports declare
 * (sys/contrib/dev/rtw88/main.c:2615-2617 and iwlwifi/iwl-drv.c:45-48):
 * linuxkpi and linuxkpi_wlan must be initialised before our SYSINITs run.
 * Both are compiled into 15.1 GENERIC, and a dependency on a built-in module
 * is satisfied by the kernel's own module registry, so this is safe and makes
 * the ordering explicit instead of relying on link order alone.
 * No firmware(9) dependency: firmware_get() is kernel-resident and neither
 * rtw88 nor iwlwifi declares one either (checked in their sources).
 */
MODULE_VERSION(if_rtlwifi, 1);
MODULE_DEPEND(if_rtlwifi, linuxkpi, 1, 1, 1);
MODULE_DEPEND(if_rtlwifi, linuxkpi_wlan, 1, 1, 1);

#if defined(__FreeBSD__)
/* ps.c's stand-in for the Linux hw->conf.ps_dtim_period (see the header). */
int rtl_bsd_ps_dtim_period = 3;
#endif

int
rtl_rate_control_register(void)
{
	return (0);
}

void
rtl_rate_control_unregister(void)
{
}
