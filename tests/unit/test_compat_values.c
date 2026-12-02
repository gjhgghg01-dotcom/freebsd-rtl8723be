/*
 * T1 unit test — host side, zero FreeBSD headers.
 *
 * Asserts the numbers the FreeBSD port injects into the Linux driver (they
 * come from compat/rtlwifi_bsd_values.h, the single source of truth) and the
 * on-the-wire size of the action bodies that linuxkpi's ieee80211_mgmt union
 * does not declare.  A wrong constant here still compiles and links -- it only
 * breaks behaviour on the air -- so it is worth pinning on the host.
 *
 * Build/run: sh tests/unit/run.sh        (plain cc, no VM)
 */
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <stdint.h>

#include "../../src/compat/rtlwifi_bsd_values.h"

static int failures;

static void
check(const char *what, long got, long want)
{
	if (got != want) {
		printf("FAIL %-46s got %ld want %ld\n", what, got, want);
		failures++;
	} else {
		printf("ok   %-46s %ld\n", what, got);
	}
}

int
main(void)
{
	/* mac80211 TX rate flags: bits 0 and 1, distinct. */
	check("IEEE80211_TX_RC_USE_RTS_CTS", RTL_BSD_TX_RC_USE_RTS_CTS, 0x01);
	check("IEEE80211_TX_RC_USE_CTS_PROTECT", RTL_BSD_TX_RC_USE_CTS_PROTECT, 0x02);

	/* ADDBA TID mask (== net80211 IEEE80211_BAPS_TID). */
	check("IEEE80211_ADDBA_PARAM_TID_MASK", RTL_BSD_ADDBA_PARAM_TID_MASK, 0x003c);
	check("ADDBA tid extracted from 0x123c",
	    (0x123c & RTL_BSD_ADDBA_PARAM_TID_MASK) >> 2, 0xf);

	/* Action frame category / action codes. */
	check("WLAN_CATEGORY_HT", RTL_BSD_WLAN_CATEGORY_HT, 7);
	check("WLAN_ACTION_DELBA", RTL_BSD_WLAN_ACTION_DELBA, 2);
	check("WLAN_REASON_QSTA_TIMEOUT", RTL_BSD_WLAN_REASON_QSTA_TIMEOUT, 39);

	/* HT SMPS control values (0 / 1 / 3, deliberately not 0/1/2). */
	check("SMPS control DISABLED", RTL_BSD_WLAN_HT_SMPS_CONTROL_DISABLED, 0);
	check("SMPS control STATIC", RTL_BSD_WLAN_HT_SMPS_CONTROL_STATIC, 1);
	check("SMPS control DYNAMIC", RTL_BSD_WLAN_HT_SMPS_CONTROL_DYNAMIC, 3);

	/* PCI. */
	check("PCI_EXP_LNKCTL_CCC", RTL_BSD_PCI_EXP_LNKCTL_CCC, 0x0040);
	check("PCI vendor Intel", RTL_BSD_PCI_VENDOR_INTEL, 0x8086);
	check("PCI vendor SiS", RTL_BSD_PCI_VENDOR_SIS, 0x1039);
	check("PCI vendor AMD", RTL_BSD_PCI_VENDOR_AMD, 0x1022);

	/* Wire layout of the bodies we overlay on u.action.u.addba_req. */
	check("sizeof(struct rtl_bsd_ht_smps)", sizeof(struct rtl_bsd_ht_smps), 2);
	check("offsetof(ht_smps, smps_control)",
	    offsetof(struct rtl_bsd_ht_smps, smps_control), 1);
	check("sizeof(struct rtl_bsd_delba)", sizeof(struct rtl_bsd_delba), 5);
	check("offsetof(delba, params)", offsetof(struct rtl_bsd_delba, params), 1);
	check("offsetof(delba, reason_code)",
	    offsetof(struct rtl_bsd_delba, reason_code), 3);

	/* Full action-frame lengths used by base.c: 24-byte MAC header + 1
	 * category octet + body. */
	check("SMPS action frame length", 24 + 1 + (long)sizeof(struct rtl_bsd_ht_smps), 27);
	check("DELBA action frame length", 24 + 1 + (long)sizeof(struct rtl_bsd_delba), 30);

	/* --- TIM IE parsing (regression for the virtual_map pointer bug) ----
	 * ps.c hands us the TIM element BODY (after id/length) and the IE
	 * length.  Body: [0]=dtim_count [1]=dtim_period [2]=bitmap_ctrl
	 * [3..]=partial virtual bitmap.  AID 16 -> index 2, mask 0x01. */
	{
		/* 3-byte bitmap, AID 16 buffered. */
		static const unsigned char timA[] = { 1, 2, 0x00, 0x00, 0x00, 0x01 };
		/* Same but the bit belongs to AID 8 (index 1, mask 0x01). */
		static const unsigned char timB[] = { 1, 2, 0x00, 0x00, 0x01, 0x00 };
		/* AID 17 = index 2 mask 0x02 -> not set in timA. */
		/* Partial virtual bitmap with offset 2 (bitmap_ctrl 0x02):
		 * AID 16 -> index 2 == offset -> byte 0 of the bitmap. */
		static const unsigned char timC[] = { 0, 1, 0x02, 0x01 };

		check("TIM: AID 16 set (3-byte bitmap)",
		    rtl_bsd_check_tim_bytes(timA, sizeof(timA), 16), 1);
		check("TIM: AID 16 clear when only AID 8 set",
		    rtl_bsd_check_tim_bytes(timB, sizeof(timB), 16), 0);
		check("TIM: AID 8 set",
		    rtl_bsd_check_tim_bytes(timB, sizeof(timB), 8), 1);
		check("TIM: AID 17 not set", rtl_bsd_check_tim_bytes(timA, sizeof(timA), 17), 0);
		check("TIM: out-of-range AID 300 -> false",
		    rtl_bsd_check_tim_bytes(timA, sizeof(timA), 300), 0);
		check("TIM: partial bitmap, offset 2, AID 16",
		    rtl_bsd_check_tim_bytes(timC, sizeof(timC), 16), 1);
		check("TIM: partial bitmap, offset 2, AID 8 -> below offset",
		    rtl_bsd_check_tim_bytes(timC, sizeof(timC), 8), 0);
		/* Guards: short element, NULL, and a body whose declared length
		 * promises a bitmap byte it does not have. */
		check("TIM: tim_len 3 -> false (no bitmap octet)",
		    rtl_bsd_check_tim_bytes(timA, 3, 16), 0);
		check("TIM: NULL -> false", rtl_bsd_check_tim_bytes(NULL, 6, 16), 0);
		check("TIM: tim_len 0 -> false", rtl_bsd_check_tim_bytes(timA, 0, 16), 0);
	}

	if (failures == 0)
		printf("PASS: all compat values as documented\n");
	else
		printf("FAILED: %d check(s)\n", failures);
	return (failures == 0 ? 0 : 1);
}
