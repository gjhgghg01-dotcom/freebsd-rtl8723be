/*-
 * Out-of-tree FreeBSD glue for the Linux rtlwifi/rtl8723be driver.
 *
 * Force-included (-include) into every translation unit of if_rtlwifi, so it
 * is deliberately self-contained.  Only the pieces that FreeBSD 15.1
 * linuxkpi/linuxkpi_wlan does NOT provide are defined here.  Every definition
 * is source-verified against the local clones (linux @ b6a9fa3,
 * freebsd-src @ releng/15.1); nothing here is guessed:
 *   - linux/include/net/mac80211.h      (RT constants, conf-change bits)
 *   - linux/include/net/cfg80211.h      (cfg80211_get_chandef_type)
 *   - linux/include/linux/ieee80211.h   (ieee80211_check_tim)
 *   - freebsd-src sys/compat/linuxkpi   (which symbols already exist)
 *   - freebsd-src sys/net80211/ieee80211.h (IEEE80211_BAPS_TID = 0x003c)
 */
#ifndef	_RTLWIFI_BSD_COMPAT_H_
#define	_RTLWIFI_BSD_COMPAT_H_

#if defined(__FreeBSD__)

#include <sys/param.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/bitops.h>
#include <linux/interrupt.h>	/* struct tasklet_struct (wifi.h:2402) */
#include <linux/delay.h>	/* udelay/mdelay/msleep/usleep_range */
#include <net/mac80211.h>
#include <net/cfg80211.h>

/* Single source of truth for the port's own numbers (host-testable). */
#include "rtlwifi_bsd_values.h"

/*
 * linux/moduleparam.h (releng/15.1) provides the LINUXKPI_PARAM_<type>
 * helpers for bool/byte/short/ushort/int/uint/bint/hexint/long/ulong/charp,
 * but NOT for `ullong` -- which rtl8723be/sw.c uses for debug_mask
 * (struct rtl_mod_params::debug_mask is u64).  Without it the
 * module_param_named(debug_mask, ...) line is a hard compile error.
 *
 * The shim keeps the same contract as the kernel-provided ones: a SYSCTL
 * under compat.linuxkpi.<name> that points straight at &(var), i.e. at the
 * LIVE rtl8723be_mod_params field -- not at a private copy.  SYSCTL_U64 is
 * used because the backing type is unsigned 64-bit (sys/sysctl.h:575).
 */
#ifndef	LINUXKPI_PARAM_ullong
#define	LINUXKPI_PARAM_ullong(name, var, perm)				\
	extern const char LINUXKPI_PARAM_DESC(name)[];			\
	LINUXKPI_PARAM_PASS(SYSCTL_U64(LINUXKPI_PARAM_PARENT, OID_AUTO,	\
	LINUXKPI_PARAM_NAME(name), LINUXKPI_PARAM_PERM(perm), &(var), 0,	\
	LINUXKPI_PARAM_DESC(name)))
#endif

/*
 * 802.11 constants that Linux drivers get from <linux/ieee80211.h> /
 * <net/cfg80211.h> but that linuxkpi_wlan 15.1 does not define.
 * Values are copied from the Linux sources (file:line in the banner above).
 */
#ifndef	IEEE80211_ADDBA_PARAM_TID_MASK
/* ADDBA capability field bits 2..5 carry the TID; the value and its
 * cross-check live in compat/rtlwifi_bsd_values.h. */
#define	IEEE80211_ADDBA_PARAM_TID_MASK	RTL_BSD_ADDBA_PARAM_TID_MASK
#endif

#ifndef	IEEE80211_TX_RC_USE_RTS_CTS
#define	IEEE80211_TX_RC_USE_RTS_CTS	RTL_BSD_TX_RC_USE_RTS_CTS
#endif
#ifndef	IEEE80211_TX_RC_USE_CTS_PROTECT
#define	IEEE80211_TX_RC_USE_CTS_PROTECT	RTL_BSD_TX_RC_USE_CTS_PROTECT
#endif

/*
 * Linux retired IEEE80211_CHAN_NO_IBSS / IEEE80211_CHAN_PASSIVE_SCAN in favour
 * of the single IEEE80211_CHAN_NO_IR flag (linux cfg80211.h), and
 * linuxkpi_wlan 15.1 only carries NO_IR (cfg80211.h:116, BIT(4)).
 * regd.c only sets/clears them together, so aliasing both onto NO_IR keeps
 * the regulatory masking semantics identical to Linux.
 */
#ifndef	IEEE80211_CHAN_NO_IBSS
#define	IEEE80211_CHAN_NO_IBSS		IEEE80211_CHAN_NO_IR
#endif
#ifndef	IEEE80211_CHAN_PASSIVE_SCAN
#define	IEEE80211_CHAN_PASSIVE_SCAN	IEEE80211_CHAN_NO_IR
#endif

/*
 * Same story for the NL80211_RRF_* regulatory flags: linux/nl80211.h in
 * linuxkpi 15.1 carries the modern set (enum, nl80211.h:71-89, NO_IR=BIT(3),
 * NO_OFDM=BIT(10)) but not the retired NO_IBSS / PASSIVE_SCAN names that
 * regd.c still tests.  Linux defines both as aliases of NO_IR, so we do the
 * same.  NOTE: NL80211_RRF_* are enum constants there, so they are invisible
 * to #ifndef -- do NOT re-define any name that already exists (NO_OFDM etc.).
 */
#ifndef	NL80211_RRF_NO_IBSS
#define	NL80211_RRF_NO_IBSS		NL80211_RRF_NO_IR
#endif
#ifndef	NL80211_RRF_PASSIVE_SCAN
#define	NL80211_RRF_PASSIVE_SCAN	NL80211_RRF_NO_IR
#endif

/*
 * cfg80211_bss_type / ieee80211_privacy: linuxkpi_wlan 15.1 declares these
 * enums with the *_ANY member only, so the ESS / PRIVACY_OFF enumerators that
 * core.c passes to cfg80211_get_bss() have to come from us.  *_ANY is 0 in
 * both enums, so these alias to 0: the lookup arguments are advisory on
 * FreeBSD anyway (cfg80211_get_bss there ignores type/privacy); they exist so
 * the Linux call sites compile unchanged.
 */
#ifndef	IEEE80211_BSS_TYPE_ESS
#define	IEEE80211_BSS_TYPE_ESS		0
#endif
#ifndef	IEEE80211_PRIVACY_OFF
#define	IEEE80211_PRIVACY_OFF		0
#endif

/*
 * IEEE80211_CONF_CHANGE_LISTEN_INTERVAL: linuxkpi_wlan 15.1 defines
 * CHANNEL=BIT(0) IDLE=BIT(1) PS=BIT(2) MONITOR=BIT(3) POWER=BIT(4)
 * (net/mac80211.h:66-73) and nothing else; BIT(5) is free.  linux_80211.c
 * never raises this bit (verified: it only raises IDLE/PS/CHANNEL), so the
 * value only has to be unique -- core.c:581 then takes the no-op branch.
 */
#ifndef	IEEE80211_CONF_CHANGE_LISTEN_INTERVAL
#define	IEEE80211_CONF_CHANGE_LISTEN_INTERVAL	0x20	/* BIT(5), free slot */
#endif

/*
 * cfg80211_get_chandef_type(): verbatim copy of the Linux helper
 * (clones/linux/include/net/cfg80211.h:985-1001).  linuxkpi_wlan 15.1 ships
 * the NL80211_CHAN_{NO_HT,HT20,HT40PLUS,HT40MINUS} enum but not the helper.
 * Used by core.c:635 and ps.c:35 only for a debug print.
 */
static inline enum nl80211_channel_type
cfg80211_get_chandef_type(const struct cfg80211_chan_def *chandef)
{
	switch (chandef->width) {
	case NL80211_CHAN_WIDTH_20_NOHT:
		return (NL80211_CHAN_NO_HT);
	case NL80211_CHAN_WIDTH_20:
		return (NL80211_CHAN_HT20);
	case NL80211_CHAN_WIDTH_40:
		if (chandef->center_freq1 > chandef->chan->center_freq)
			return (NL80211_CHAN_HT40PLUS);
		return (NL80211_CHAN_HT40MINUS);
	default:
		return (NL80211_CHAN_NO_HT);
	}
}

/*
 * ieee80211_check_tim(): the Linux inline (clones/linux/include/linux/
 * ieee80211.h:2574-2596 plus the 2905-2910 wrapper).  linuxkpi 15.1 ships
 * struct linuxkpi_ieee80211_tim_ie whose `virtual_map` is a POINTER
 * (net/mac80211.h:916-921), unlike Linux's inline u8[1]; ps.c overlays that
 * struct on a raw received frame, so the element is parsed from the wire bytes
 * by rtl_bsd_check_tim_bytes() (compat/rtlwifi_bsd_values.h) instead of
 * through the struct members.  ps.c passes s1g=false.
 */
_Static_assert(offsetof(struct ieee80211_tim_ie, bitmap_ctrl) == 2,
    "TIM body layout drifted: byte view of the TIM IE is no longer valid");
_Static_assert(offsetof(struct ieee80211_tim_ie, virtual_map) >= 3,
    "TIM virtual_map must not overlap the first three body octets");

static inline bool
ieee80211_check_tim(const struct ieee80211_tim_ie *tim, uint8_t tim_len,
    uint16_t aid, bool s1g)
{
	/* S1G TIMs are not modelled on 15.1; rtlwifi passes false. */
	if (s1g)
		return (false);
	return (rtl_bsd_check_tim_bytes((const uint8_t *)tim, tim_len, aid) != 0);
}

/*
 * cfg80211_unlink_bss(): linuxkpi 15.1 exposes cfg80211_put_bss() and
 * cfg80211_bss_flush() but no per-BSS unlink (linuxkpi_cfg80211_* in
 * net/cfg80211.h:1322-1326).  core.c:1157 calls unlink immediately followed
 * by cfg80211_put_bss() on the disconnect path, so dropping the reference is
 * what actually frees the entry; the scan-cache "unlink" is a no-op here.
 * Behavioural difference to carry into Phase 5 (scan cache may keep the entry
 * until the next flush) -- not reachable in Phase 4 (no hardware).
 */
#ifndef	cfg80211_unlink_bss
#define	cfg80211_unlink_bss(_wiphy, _bss)	do { } while (0)
#endif

/*
 * struct ieee80211_conf in linuxkpi_wlan 15.1 has no ps_dtim_period field
 * (net/mac80211.h: only dynamic_ps_timeout, power_level, listen_interval,
 * radar_enabled, flags, chandef), while ps.c reads it at 4 sites.  The driver
 * itself sees the value every beacon, so compat/rtlwifi_compat.c owns it and
 * ps.c updates it in rtl_ps_set_swlps_...(); 3 is Linux's default DTIM period
 * when nothing has been advertised yet.
 */
extern int rtl_bsd_ps_dtim_period;
#define	RTL_PS_DTIM_PERIOD(hw)	(rtl_bsd_ps_dtim_period)

/*
 * Prototypes for compat/rtlwifi_compat.c (it is a separate TU, and the kernel
 * builds with -Wmissing-prototypes).
 */
int	rtl_rate_control_register(void);
void	rtl_rate_control_unregister(void);

/*
 * PCI_DEVICE_SUB(): linuxkpi's struct pci_device_id has vendor/device/
 * subvendor/subdevice/class/class_mask/driver_data (linux/pci.h), but the
 * PCI_DEVICE_SUB() macro itself is absent.  Copied from Linux
 * include/linux/pci.h; rtlwifi/pci.c:36 uses it for the 3 8723BE subsystem
 * IDs (11ad:1723, 17aa:b736, ...).
 */
#ifndef	PCI_DEVICE_SUB
/* Braceless, like linuxkpi's PCI_DEVICE() (linux/pci.h:101) -- rtlwifi
 * writes "{ PCI_DEVICE_SUB(...) }" with the outer braces of its own. */
#define	PCI_DEVICE_SUB(_vend, _dev, _subvend, _subdev)		\
	.vendor = (_vend), .device = (_dev),			\
	.subvendor = (_subvend), .subdevice = (_subdev)
#endif

/*
 * PCI_EXP_LNKCTL_CCC: Link Control "Common Clock Configuration" bit.
 * Linux names it PCI_EXP_LNKCTL_CCC; FreeBSD's own PCIe register header has
 * the same bit as PCIEM_LINK_CTL_COMMON_CLOCK 0x0040
 * (sys/dev/pci/pcireg.h:855).  Used at pci.c:164 and pci.c:179.
 */
#ifndef	PCI_EXP_LNKCTL_CCC
#define	PCI_EXP_LNKCTL_CCC	RTL_BSD_PCI_EXP_LNKCTL_CCC
#endif

/*
 * WLAN_HT_ACTION_SMPS: HT action code 1.  Linux's enum ieee80211_ht_action
 * starts NOTIFY_CHANWIDTH=0, SMPS=1; FreeBSD's net80211 agrees
 * (sys/net80211/ieee80211.h:563 IEEE80211_ACTION_HT_MIMOPWRSAVE 1).  Used at
 * base.c:2411 (build SMPS action frame) and pci.c:529 (parse one).
 */
#ifndef	WLAN_HT_ACTION_SMPS
#define	WLAN_HT_ACTION_SMPS	1
#endif

/*
 * Action-frame layout: linuxkpi nests the per-category bodies one level
 * deeper than Linux -- mgmt->u.action.u.<body> vs Linux mgmt->u.action.<body>
 * (linux/ieee80211.h:587-597) -- and it only declares tpc_report/ftmr/ftm/
 * addba_req/wnm_timing_msr there.  rtlwifi also builds the HT SMPS and DELBA
 * bodies, so they are declared in compat/rtlwifi_bsd_values.h with the spec's
 * wire format and overlaid on the union through a packed struct.  All three
 * bodies start with the action-code octet, which is why one base pointer
 * serves all of them.
 */
#define	RTL_ACTION_CODE(_mgmt)	((_mgmt)->u.action.u.addba_req.action_code)
#define	RTL_ADDBA_REQ(_mgmt)	((_mgmt)->u.action.u.addba_req)
#define	RTL_HT_SMPS(_mgmt)					\
	((struct rtl_bsd_ht_smps *)&(_mgmt)->u.action.u.addba_req)
#define	RTL_DELBA(_mgmt)					\
	((struct rtl_bsd_delba *)&(_mgmt)->u.action.u.addba_req)

/* offsetof(u.action.u) is the byte right after the category octet. */
#define	RTL_SMPS_ACTION_LEN					\
	(offsetof(struct ieee80211_mgmt, u.action.u) +		\
	 sizeof(struct rtl_bsd_ht_smps))
#define	RTL_DELBA_ACTION_LEN					\
	(offsetof(struct ieee80211_mgmt, u.action.u) +		\
	 sizeof(struct rtl_bsd_delba))

/*
 * Compile-time proof for the overlays above (Phase-4 review item C6): the port
 * assumes the action body starts at byte 25 (24-byte header + category octet)
 * and that the packed bodies match the 802.11 wire layout, which net80211's
 * own struct ieee80211_action_ba_delba confirms (ieee80211.h:635-641).
 * If a future linuxkpi rearranges the union, the BUILD breaks instead of
 * silently mis-encoding management frames at runtime.
 */
_Static_assert(offsetof(struct ieee80211_mgmt, u.action.u) == 25,
    "action body must start at byte 25 (24B header + category)");
_Static_assert(sizeof(struct rtl_bsd_ht_smps) == 2,
    "HT SMPS body is action code + smps control");
_Static_assert(offsetof(struct rtl_bsd_ht_smps, smps_control) == 1,
    "SMPS control must directly follow the action code");
_Static_assert(sizeof(struct rtl_bsd_delba) == 5,
    "DELBA body is action code + params + reason code");
_Static_assert(offsetof(struct rtl_bsd_delba, params) == 1,
    "DELBA params must directly follow the action code");
_Static_assert(offsetof(struct rtl_bsd_delba, reason_code) == 3,
    "DELBA reason code follows the 16-bit params field");

/*
 * Linux: offsetofend(struct ieee80211_mgmt, u.action.<body>).  linuxkpi ships
 * this name as an OBJECT macro (linux/ieee80211.h:623,
 * `#define IEEE80211_MIN_ACTION_SIZE offsetof(..., u.action.u)`) which cannot
 * take rtlwifi's argument, so it is replaced.  The body lives inside
 * linuxkpi's extra union level, so the size comes from the same-named
 * addba_req member (action_code: 1 byte -> len 26; addba_req: 8 bytes -> 33).
 */
#undef	IEEE80211_MIN_ACTION_SIZE
#define	IEEE80211_MIN_ACTION_SIZE(_body)				\
	(offsetof(struct ieee80211_mgmt, u.action.u) +			\
	 sizeof(((struct ieee80211_mgmt *)0)->u.action.u.addba_req._body))

/*
 * skb_queue_is_last(): absent from linuxkpi's <linux/skbuff.h>, which models
 * struct sk_buff_head as an explicit circular next/prev pair (skbuff.h:101).
 * Linux semantics: "skb is the last (tail) element of the queue".
 */
#ifndef	skb_queue_is_last
static inline bool
skb_queue_is_last(const struct sk_buff_head *list, const struct sk_buff *skb)
{
	return (skb->next == (const struct sk_buff *)list);
}
#endif

/*
 * 802.11 action-frame constants that linuxkpi 15.1 does not carry.  The
 * values and their net80211 cross-checks live in compat/rtlwifi_bsd_values.h.
 */
#ifndef	WLAN_CATEGORY_HT
#define	WLAN_CATEGORY_HT			RTL_BSD_WLAN_CATEGORY_HT
#endif
#ifndef	WLAN_ACTION_DELBA
#define	WLAN_ACTION_DELBA			RTL_BSD_WLAN_ACTION_DELBA
#endif
#ifndef	WLAN_REASON_QSTA_TIMEOUT
#define	WLAN_REASON_QSTA_TIMEOUT		RTL_BSD_WLAN_REASON_QSTA_TIMEOUT
#endif
#ifndef	WLAN_HT_SMPS_CONTROL_DISABLED
#define	WLAN_HT_SMPS_CONTROL_DISABLED		RTL_BSD_WLAN_HT_SMPS_CONTROL_DISABLED
#define	WLAN_HT_SMPS_CONTROL_STATIC		RTL_BSD_WLAN_HT_SMPS_CONTROL_STATIC
#define	WLAN_HT_SMPS_CONTROL_DYNAMIC		RTL_BSD_WLAN_HT_SMPS_CONTROL_DYNAMIC
#endif

/*
 * PCI vendor IDs: FreeBSD's sys/x86/include/specialreg.h:584 defines
 * INTEL_VENDOR_ID as the CPU ident string "GenuineIntel" (and AMD likewise),
 * which leaks into every kernel module and collides with the PCI values
 * rtlwifi/pci.c uses (also defined by rtlwifi/pci.h itself).  rtlwifi never
 * uses the CPU strings, so they are dropped before pci.h's definitions win.
 */
#undef	INTEL_VENDOR_ID
#undef	AMD_VENDOR_ID
#undef	SIS_VENDOR_ID
#define	INTEL_VENDOR_ID		RTL_BSD_PCI_VENDOR_INTEL
#define	AMD_VENDOR_ID		RTL_BSD_PCI_VENDOR_AMD
#define	SIS_VENDOR_ID		RTL_BSD_PCI_VENDOR_SIS

/*
 * _ieee80211_is_robust_mgmt_frame(): Linux's header-based helper
 * (net/mac80211/util.c) is not exported by linuxkpi; linuxkpi only ships the
 * skb-based ieee80211_is_robust_mgmt_frame() (linux/ieee80211.h:1274), which
 * cannot be used from rtl8723be/trx.c:370 because the header there is
 * skb->data + rx_drvinfo_size + rx_bufshift, not skb->data.
 * This mirrors linuxkpi's own decision table byte for byte (same category
 * list, same protected-frame shortcut), only reading the header directly.
 */
static inline bool
_ieee80211_is_robust_mgmt_frame(struct ieee80211_hdr *hdr)
{
	__le16 fc = hdr->frame_control;

	if (ieee80211_is_disassoc(fc) || ieee80211_is_deauth(fc))
		return (true);
	if (!ieee80211_is_action(fc))
		return (false);
	/* A protected action frame is robust by definition (see linuxkpi). */
	if (ieee80211_has_protected(fc))
		return (true);
	/* 24 = 802.11 management header length (linuxkpi has no
	 * IEEE80211_HEADER_LEN macro to borrow). */
	switch (((const uint8_t *)hdr)[24]) {
	case 4:		/* Public */
	case 7:		/* HT */
	case 11:	/* Unprotected WNM */
	/* 12 */	/* TDLS */
	case 15:	/* Self-protected */
	case 20:	/* Unprotected DMG */
	case 21:	/* VHT */
	case 22:	/* Unprotected S1G */
	case 30:	/* HE */
	case 127:	/* Vendor-specific */
		return (false);
	default:
		return (true);
	}
}

/*
 * Force-include hygiene: linuxkpi's linux/kernel.h:195 defines
 * pr_fmt(fmt) fmt unconditionally (Linux guards it with #ifndef), so any
 * driver header that defines its own pr_fmt -- rtlwifi/wifi.h:7 does -- would
 * trip -Wmacro-redefined.  Dropping it here lets wifi.h install the Linux
 * "KBUILD_MODNAME: " prefix exactly as upstream intends.
 */
#undef	pr_fmt

#endif	/* __FreeBSD__ */
#endif	/* _RTLWIFI_BSD_COMPAT_H_ */
