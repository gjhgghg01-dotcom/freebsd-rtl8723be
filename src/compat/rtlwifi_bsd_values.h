/*-
 * Numeric constants and wire-format helpers of the FreeBSD rtlwifi glue.
 *
 * This header is intentionally free of any #include: it is the single source
 * of truth for the values the port supplies because linuxkpi 15.1 lacks them,
 * so it can be compiled and asserted on the HOST by tests/unit/ (plain cc,
 * no FreeBSD kernel headers, no VM).
 *
 * Every value carries the evidence it was copied from.  Do not change a number
 * here without re-checking that evidence -- the module compiles fine with a
 * wrong constant and only misbehaves on the air.
 */
#ifndef	_RTLWIFI_BSD_VALUES_H_
#define	_RTLWIFI_BSD_VALUES_H_

/* --- Linux mac80211 TX rate flags (clones/linux/include/net/mac80211.h:1217) */
#define	RTL_BSD_TX_RC_USE_RTS_CTS	0x01	/* BIT(0) */
#define	RTL_BSD_TX_RC_USE_CTS_PROTECT	0x02	/* BIT(1) */

/* --- ADDBA capability: TID lives in bits 2..5 -------------------------------
 * Linux 0x003c; FreeBSD net80211 agrees (sys/net80211/ieee80211.h:595
 * IEEE80211_BAPS_TID 0x003c). */
#define	RTL_BSD_ADDBA_PARAM_TID_MASK	0x003c

/* --- 802.11 action frames ---------------------------------------------------
 * WLAN_CATEGORY_HT = 7 == IEEE80211_ACTION_CAT_HT   (net80211/ieee80211.h:510)
 * WLAN_ACTION_DELBA = 2 == IEEE80211_ACTION_BA_DELBA (net80211/ieee80211.h:590)
 * SMPS control: 0 disabled / 1 static / 3 dynamic, the same encoding net80211
 * uses for IEEE80211_A_HT_MIMOPWRSAVE_* (ieee80211.h:580-584). */
#define	RTL_BSD_WLAN_CATEGORY_HT		7
#define	RTL_BSD_WLAN_ACTION_DELBA		2
/* clones/linux/include/linux/ieee80211.h:1570 */
#define	RTL_BSD_WLAN_REASON_QSTA_TIMEOUT	39
#define	RTL_BSD_WLAN_HT_SMPS_CONTROL_DISABLED	0
#define	RTL_BSD_WLAN_HT_SMPS_CONTROL_STATIC	1
#define	RTL_BSD_WLAN_HT_SMPS_CONTROL_DYNAMIC	3

/* --- TIM element parsing ----------------------------------------------------
 * struct linuxkpi_ieee80211_tim_ie (net/mac80211.h:916-921) is
 *   { uint8_t dtim_count; uint8_t dtim_period; uint8_t bitmap_ctrl;
 *     uint8_t *virtual_map; }
 * i.e. virtual_map is a POINTER, not Linux's inline u8[1].  rtlwifi/ps.c
 * builds that struct over a RAW PACKET BUFFER, so:
 *   - sizeof(*tim) is 16, not 4 -> any check based on it is wrong,
 *   - tim->virtual_map[i] would dereference whatever 8 bytes follow
 *     bitmap_ctrl in the frame (latent kernel panic).
 * Therefore the partial-virtual-bitmap walk is done on the wire bytes, where
 * the body layout is: [0]=dtim_count [1]=dtim_period [2]=bitmap_ctrl
 * [3..3+tim_len-4]=virtual bitmap.  ps.c passes the body pointer
 * (`&tim[2]`, after the IE id/length octets) and the IE length field.
 * Return: true when traffic is buffered for `aid` (Linux
 * __ieee80211_check_tim, include/linux/ieee80211.h:2574-2596).
 * This helper is deliberately kernel-type-free so tests/unit can drive it.
 */
static inline int
rtl_bsd_check_tim_bytes(const unsigned char *tim, unsigned char tim_len,
    unsigned short aid)
{
	unsigned char mask, index, indexn1, indexn2;

	/* 3 header octets + at least one bitmap octet (Linux: tim_len >=
	 * sizeof(*tim) == 4). */
	if (tim == 0 || tim_len < 4)
		return (0);

	aid &= 0x3fff;
	index = (unsigned char)(aid / 8);
	mask = (unsigned char)(1u << (aid & 7));

	indexn1 = tim[2] & 0xfe;		/* bitmap_ctrl */
	indexn2 = (unsigned char)(tim_len + indexn1 - 4);

	if (index < indexn1 || index > indexn2)
		return (0);

	index = (unsigned char)(index - indexn1);

	/* bounds already implied by indexn2; kept explicit because this runs
	 * on attacker-controlled frames. */
	if ((unsigned)(3 + index) >= (unsigned)tim_len)
		return (0);

	return ((tim[3 + index] & mask) != 0);
}

/* --- PCI -------------------------------------------------------------------
 * Link Control "Common Clock Configuration" == PCIEM_LINK_CTL_COMMON_CLOCK
 * 0x0040 (sys/dev/pci/pcireg.h:855).
 * PCI vendor IDs are the PCI ones, NOT the x86 CPU ident strings. */
#define	RTL_BSD_PCI_EXP_LNKCTL_CCC	0x0040
#define	RTL_BSD_PCI_VENDOR_INTEL	0x8086
#define	RTL_BSD_PCI_VENDOR_SIS		0x1039
#define	RTL_BSD_PCI_VENDOR_AMD		0x1022

/* --- Action bodies that linuxkpi's ieee80211_mgmt union does not declare ----
 * Laid out exactly as on the wire (802.11-2024, 9.6.7.x); the port overlays
 * them on u.action.u.addba_req, which starts with the action-code octet. */
struct rtl_bsd_ht_smps {
	unsigned char	ht_action;
	unsigned char	smps_control;
} __attribute__((packed));

struct rtl_bsd_delba {
	unsigned char	action_code;
	unsigned short	params;
	unsigned short	reason_code;
} __attribute__((packed));

#endif	/* _RTLWIFI_BSD_VALUES_H_ */
