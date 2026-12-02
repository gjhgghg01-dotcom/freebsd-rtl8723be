/*-
 * FreeBSD-only runtime diagnostics for the rtlwifi/rtl8723be port.
 *
 * Split out of the driver sources on purpose: none of this exists in Linux,
 * and the imported files are kept as close to byte-identical as possible.
 * The counters are plain u64s incremented in the RX/TX/IRQ paths (one add on
 * amd64, no locks: each counter has a single writer context) and exported as
 * dev.rtlwifi.<unit>.stats.* sysctls by rtlwifi_diag_attach().
 *
 * Phase 7 exists because the real-hardware run produced no evidence beyond
 * dmesg lines: "the AP is not in the scan list" cannot be debugged without
 * knowing whether the driver was asked to switch channels, whether the RF
 * write took effect, whether probe requests were queued, and what the RX
 * descriptors actually contained.  These counters answer those questions.
 */
#ifndef _RTLWIFI_DIAG_H_
#define _RTLWIFI_DIAG_H_

#if defined(__FreeBSD__)

#include <sys/types.h>
#include <sys/bus.h>
#include <sys/sysctl.h>

/*
 * RF_CHNLBW is 0x18 for every chip this driver family supports (rtl8723be/
 * reg.h:102, rtl8192ce/reg.h, ...).  core.c is chip-agnostic and cannot
 * include a chip header, so name it here for the readback diagnostic.
 */
#define	RTLWIFI_RF_CHNLBW	0x18

/* dev.rtlwifi.<unit>.debug bits. */
#define	RTLWIFI_DBG_CHAN	0x0001	/* per-switch line + RF readback+retry */
#define	RTLWIFI_DBG_RX		0x0002	/* RX descriptor details on drops */
#define	RTLWIFI_DBG_TX		0x0004	/* TX descriptor/queue details */
#define	RTLWIFI_DBG_IRQ	0x0008	/* one line per interrupt */

struct rtlwifi_diag {
	struct sysctl_ctx_list ctx;
	bool		ctx_inited;
	u32		debug;		/* writable bitmask, see above */

	/* --- scan / channel ------------------------------------------------ */
	u64		scan_start;	/* sw_scan_start calls */
	u64		scan_complete;	/* sw_scan_complete calls */
	u64		chan_cfg;	/* config() with CHANGE_CHANNEL */
	u64		chan_sw;	/* switch_channel() programmings */
	u64		chan_retry;	/* readback mismatch -> rewritten */
	u64		chan_fail;	/* readback still wrong after retry */
	u32		chan_req;	/* last requested channel */
	u32		chan_hw;	/* last RF_CHNLBW readback (low byte) */
	u32		chan_list;	/* channels net80211 offered at scan time */

	/* --- TX, per 802.11 type ------------------------------------------- */
	u64		tx_total;
	u64		tx_probe_req;
	u64		tx_auth;
	u64		tx_assoc_req;
	u64		tx_eapol;
	u64		tx_data;
	u64		tx_null;
	u64		tx_mgmt_other;
	u64		tx_ring_full;
	u64		tx_dma_err;
	u64		tx_ok;

	/* --- RX, per 802.11 type ------------------------------------------- */
	u64		rx_total;
	u64		rx_beacon;
	u64		rx_probe_resp;
	u64		rx_auth;
	u64		rx_assoc_resp;
	u64		rx_eapol;
	u64		rx_data;
	u64		rx_mgmt_other;
	u64		rx_ctl;
	u64		rx_c2h;
	u64		rx_short;	/* bad/short descriptor, dropped */
	u64		rx_crc;
	u64		rx_icv;
	u64		rx_tailroom;	/* frame larger than the skb */

	/* --- RX PHY status / RSSI (Phase 8) -------------------------------- */
	u64		phystatus_zero;	/* delivered frame without a PHY report */
	u64		rssi_from_agc;	/* aggregate pwdb unusable -> AGC used */
	u64		rssi_bad;	/* unusable after the AGC fallback */
	int		rssi_last;	/* last rx_status->signal (dBm) */
	int		rssi_min;	/* min/max over the session; 127/-128 = unset */
	int		rssi_max;

	/* --- channel readback (post-switch, Phase 8) ----------------------- */
	u32		chan_rb_ok;	/* post-switch readback matched */
	u32		chan_rb_bad;	/* post-switch readback did not match */

	/* --- interrupts ---------------------------------------------------- */
	u64		irq_total;
	u64		irq_rx;
	u64		irq_tx;
	u64		irq_rdu;
	u64		irq_beacon;
	u64		irq_err;

	/* --- state snapshots ----------------------------------------------- */
	u32		rcr;		/* last REG_RCR written */
	u32		antenna;	/* effective antenna path (btc_info) */
	u32		swenc;		/* 1 = software encryption */
	u32		short_desc0;	/* last dropped descriptor, dword 0 */
	u32		last_tx_fc;
	u32		last_rx_fc;

	/* --- module parameters as THIS module received them (Phase 8) ------ */
	int		modparam_ant_sel;
	int		modparam_swenc;
	int		modparam_ips;
	int		modparam_fwlps;
	int		modparam_msi;
};

/* min/max sentinels: "nothing recorded yet" (a real signal is -95..+10 dBm). */
#define	RTLWIFI_RSSI_MIN_UNSET		(127)
#define	RTLWIFI_RSSI_MAX_UNSET		(-128)

struct ieee80211_hw;
struct rtlwifi_diag *rtlwifi_diag_attach(device_t dev);
void rtlwifi_diag_detach(struct rtlwifi_diag *d);
void rtlwifi_diag_set_modparams(struct rtlwifi_diag *d, int ant_sel, int swenc,
    int ips, int fwlps, int msi);

/* Record one published RSSI (dBm) and keep the running min/max. */
static inline void
rtlwifi_diag_rssi(struct rtlwifi_diag *d, int dbm)
{
	d->rssi_last = dbm;
	if (d->rssi_min == RTLWIFI_RSSI_MIN_UNSET || dbm < d->rssi_min)
		d->rssi_min = dbm;
	if (d->rssi_max == RTLWIFI_RSSI_MAX_UNSET || dbm > d->rssi_max)
		d->rssi_max = dbm;
}

/*
 * Classify an RX frame after the driver-info header has been removed.
 * `fc` is the little-endian frame control field; the caller has already
 * pulled the header, so this only counts.
 */
static inline void
rtlwifi_diag_rx_frame(struct rtlwifi_diag *d, __le16 fc)
{
	u16 f = le16_to_cpu(fc);

	d->rx_total++;
	d->last_rx_fc = f;
	if ((f & 0x0c) == 0x08) {		/* data */
		d->rx_data++;
		return;
	}
	if ((f & 0x0c) == 0x04) {		/* control */
		d->rx_ctl++;
		return;
	}
	switch (f & 0xf0) {
	case 0x80: d->rx_beacon++; break;
	case 0x50: d->rx_probe_resp++; break;
	case 0xb0: d->rx_auth++; break;
	case 0x10: d->rx_assoc_resp++; break;
	default:   d->rx_mgmt_other++; break;
	}
}

static inline void
rtlwifi_diag_tx_frame(struct rtlwifi_diag *d, __le16 fc, const uint8_t *llc,
    unsigned llc_len)
{
	u16 f = le16_to_cpu(fc);

	d->tx_total++;
	d->last_tx_fc = f;
	if ((f & 0x0c) == 0x08) {		/* data */
		if (llc_len >= 8 && llc[6] == 0x88 && llc[7] == 0x8e)
			d->tx_eapol++;
		else if (f & 0x40)		/* null / QoS-null */
			d->tx_null++;
		else
			d->tx_data++;
		return;
	}
	switch (f & 0xf0) {
	case 0x40: d->tx_probe_req++; break;
	case 0xb0: d->tx_auth++; break;
	case 0x00: d->tx_assoc_req++; break;
	default:   d->tx_mgmt_other++; break;
	}
}

#else /* !__FreeBSD__ */

struct rtlwifi_diag;

#endif /* __FreeBSD__ */
#endif /* _RTLWIFI_DIAG_H_ */
