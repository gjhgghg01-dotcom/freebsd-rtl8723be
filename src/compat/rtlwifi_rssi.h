/*-
 * RSSI decoding for the 8723BE PHY status report, shared by the driver and
 * the host unit tests.
 *
 * Why this exists (Phase 8, real hardware 2026-12-01):
 *
 *   ifconfig wlan0 list scan showed the test hotspot, one metre away,
 *   as "S:N -96:-96" while APs three rooms away showed -69 / -77 / -81 / -82.
 *   -96 is the linuxkpi noise floor, i.e. net80211 was told "0 dB above the
 *   noise floor" -- a value no decodable frame can have.
 *
 *   The number came from the OFDM aggregate pwdb byte of the PHY status:
 *       rx_pwr_all = ((byte4 >> 1) & 0x7f) - 110
 *   With byte4 = 8 that is -106 dBm, and the driver publishes
 *   rx_status->signal = recvsignalpower + 10 = -96.
 *
 *   FreeBSD's net80211 then refuses the BSS:
 *       ieee80211_scan_sta.c: STA_RSSI_MIN 8 -> MATCH_RSSI -> select_bss()
 *   never returns it, so the MLME never sends an Auth frame (which is exactly
 *   the observed tx_auth: 0 with 79 scans).
 *
 * The same report carries an independent, per-path AGC gain
 *       rx_pwr[i] = ((gain & 0x3f) * 2) - 110
 * which is what the driver already uses for `signalstrength` and what rtw88
 * uses as its primary RSSI.  When the aggregate byte decodes at or below the
 * noise floor (physically impossible for a frame that was decoded, possibly
 * aggregated or not) the AGC value is the better estimate; otherwise the
 * aggregate value wins, as upstream intends.
 *
 * Kept free of kernel types so tests/unit/test_rssi.c can assert the exact
 * numbers from the laptop's scan list.
 */
#ifndef _RTLWIFI_RSSI_H_
#define _RTLWIFI_RSSI_H_

/* linuxkpi's hardcoded noise floor (linux_80211.c: lkpi_convert_rx_status). */
#define	RTLWIFI_NOISE_FLOOR_DBM		(-96)

/*
 * The lowest dBm a decoded OFDM/HT frame can plausibly have.  Anything at or
 * below the noise floor means the PHY byte is unusable, not that the frame is
 * weak: 802.11 sensitivity at the lowest OFDM rate is about -91 dBm, and a
 * beacon at 1 Mbit/s tops out around -98 dBm only in a lab.
 */
#define	RTLWIFI_RSSI_VALID_MIN		(-95)

/* Aggregate OFDM/HT pwdb byte -> dBm (trx.c: `cck_sig_qual_ofdm_pwdb_all`). */
static inline int
rtlwifi_ofdm_pwdb_dbm(unsigned int pwdb_byte)
{
	return ((int)((pwdb_byte >> 1) & 0x7f)) - 110;
}

/* Per-path AGC gain (6 bits, 2 dB steps) -> dBm (trx.c: `path_agc[i].gain`). */
static inline int
rtlwifi_agc_gain_dbm(unsigned int gain)
{
	return ((int)(gain & 0x3f)) * 2 - 110;
}

/* Is a dBm value usable as an RSSI at all? */
static inline int
rtlwifi_rssi_valid(int dbm)
{
	return (dbm > RTLWIFI_RSSI_VALID_MIN);
}

/*
 * Highest RSSI that survives linuxkpi's conversion.
 *
 * lkpi_convert_rx_status() does `rssi = rx_status->signal; rssi -= c_nf;`
 * (uint8_t arithmetic, so -33 dBm becomes 63) and then doubles it into
 * rx_stats->c_rssi, which net80211 declares int8_t
 * (net80211/_ieee80211.h:627-628).  Any reported signal at or above -32 dBm
 * therefore doubles into 128..254 and wraps negative; the BSS then looks like
 * it has an impossible RSSI and MATCH_RSSI rejects it.  A 1 dB error at
 * -33 dBm changes no decision net80211 makes, a wrapped value is fatal, so
 * clamp the published value into the representable window.
 */
#define	RTLWIFI_RSSI_PUBLISH_MAX	(-33)

/* Clamp a signal for publication; also keeps it above the validity floor. */
static inline int
rtlwifi_rssi_publish(int dbm)
{
	if (dbm > RTLWIFI_RSSI_PUBLISH_MAX)
		return (RTLWIFI_RSSI_PUBLISH_MAX);
	if (dbm <= RTLWIFI_RSSI_VALID_MIN)
		return (RTLWIFI_RSSI_VALID_MIN);
	return (dbm);
}

/*
 * Choose the RSSI to publish: the aggregate value unless it is unusable, in
 * which case the best per-path AGC value.  Returns the aggregate value
 * unchanged when neither is usable so the caller can flag the frame.
 */
static inline int
rtlwifi_rssi_pick(int pwdb_dbm, int agc_dbm)
{
	if (rtlwifi_rssi_valid(pwdb_dbm))
		return (pwdb_dbm);
	if (rtlwifi_rssi_valid(agc_dbm))
		return (agc_dbm);
	return (pwdb_dbm);
}

#endif /* _RTLWIFI_RSSI_H_ */
