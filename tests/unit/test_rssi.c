/*
 * Host unit test: 8723BE RX RSSI decoding and the Phase-8 fallback.
 *
 * The laptop's 2026-12-01 scan list is the specification:
 *
 *   Neighbor_AP_1  ch11  S:N -77:-96
 *   TEST_AP        ch 1  S:N -96:-96   <- hotspot under test, one metre away
 *   Neighbor_AP_2  ch 9  S:N -81:-96
 *   Neighbor_AP_3  ch 1  S:N -69:-96
 *   Neighbor_AP_4  ch11  S:N -82:-96
 *
 * -96 in that column is net80211's "0 dB above the noise floor" (linuxkpi
 * hardcodes c_nf = -96 and net80211 stores .5 dB units relative to it), i.e.
 * the driver published exactly -96 dBm.  FreeBSD then refuses the BSS:
 * ieee80211_scan_sta.c has STA_RSSI_MIN 8 and match_bss() sets MATCH_RSSI for
 * anything below it, so select_bss() never returns TEST_AP and the MLME never
 * sends an Auth frame.
 *
 * These tests pin (a) the arithmetic of both RSSI sources in the PHY status
 * report, (b) the choice between them, and (c) the net80211 threshold that
 * made the difference between "visible" and "invisible".
 */
#include <stdio.h>
#include <stdint.h>

#include "../../src/compat/rtlwifi_rssi.h"

static int failures, checks;

#define CHECK(cond, ...) do {						\
	checks++;							\
	if (!(cond)) {							\
		failures++;						\
		printf("FAIL %s:%d: ", __FILE__, __LINE__);		\
		printf(__VA_ARGS__);					\
		printf("\n");						\
	}								\
} while (0)

/* net80211: 0.5 dBm units above the noise floor (see lkpi_convert_rx_status
 * and the comment in ieee80211_node.h).  It is a uint8_t there, so -96 dBm
 * becomes 0 and MATCH_RSSI (STA_RSSI_MIN = 8) rejects the BSS. */
static unsigned
net80211_rssi(int dbm)
{
	int v = dbm - RTLWIFI_NOISE_FLOOR_DBM;

	if (v < 0)
		v = 0;		/* uint8_t wrap/clamp in linuxkpi */
	if (v > 255)
		v = 255;
	return ((unsigned)v);
}

#define STA_RSSI_MIN	8	/* sys/net80211/ieee80211_scan_sta.c */

int
main(void)
{
	int pwdb, agc, picked;

	/* --- 1. aggregate OFDM/HT pwdb byte -> dBm ---------------------- */
	/* The laptop's own values: -69 is byte 62, -77 is byte 66/-78? decode
	 * exactly what the driver does, ((byte >> 1) & 0x7f) - 110. */
	CHECK(rtlwifi_ofdm_pwdb_dbm(0x50) == -70, "0x50 -> %d, want -70",
	    rtlwifi_ofdm_pwdb_dbm(0x50));
	CHECK(rtlwifi_ofdm_pwdb_dbm(62) == -79, "62 -> %d, want -79",
	    rtlwifi_ofdm_pwdb_dbm(62));
	CHECK(rtlwifi_ofdm_pwdb_dbm(8) == -106, "8 -> %d, want -106",
	    rtlwifi_ofdm_pwdb_dbm(8));
	CHECK(rtlwifi_ofdm_pwdb_dbm(0) == -110, "0 -> %d, want -110",
	    rtlwifi_ofdm_pwdb_dbm(0));

	/* --- 2. per-path AGC gain -> dBm ------------------------------- */
	CHECK(rtlwifi_agc_gain_dbm(35) == -40, "35 -> %d, want -40",
	    rtlwifi_agc_gain_dbm(35));
	CHECK(rtlwifi_agc_gain_dbm(0) == -110, "0 -> %d, want -110",
	    rtlwifi_agc_gain_dbm(0));
	CHECK(rtlwifi_agc_gain_dbm(0x3f) == 16, "63 -> %d, want 16",
	    rtlwifi_agc_gain_dbm(0x3f));

	/* --- 3. the choice --------------------------------------------- */
	/* TEST_AP: aggregate unusable (-106), AGC says -40 -> publish -40. */
	pwdb = rtlwifi_ofdm_pwdb_dbm(8);
	agc = rtlwifi_agc_gain_dbm(35);
	picked = rtlwifi_rssi_pick(pwdb, agc);
	CHECK(picked == -40, "TEST_AP pick(%d,%d) = %d, want -40", pwdb, agc,
	    picked);
	/* ... and that value survives net80211's threshold. */
	CHECK(net80211_rssi(picked) >= STA_RSSI_MIN,
	    "TEST_AP net80211 rssi %u, need >= %u", net80211_rssi(picked),
	    STA_RSSI_MIN);

	/* Neighbor_AP_3: aggregate -79 is usable, AGC -80 must NOT win. */
	CHECK(rtlwifi_rssi_pick(-79, -80) == -79,
	    "pick(-79,-80) = %d, want -79", rtlwifi_rssi_pick(-79, -80));

	/* Nothing usable: return the aggregate so the caller flags it. */
	CHECK(rtlwifi_rssi_pick(-106, -110) == -106,
	    "pick(-106,-110) = %d, want -106", rtlwifi_rssi_pick(-106, -110));

	/* Boundary: -95 is not usable, -94 is. */
	CHECK(!rtlwifi_rssi_valid(RTLWIFI_RSSI_VALID_MIN),
	    "-95 must not be valid");
	CHECK(rtlwifi_rssi_valid(RTLWIFI_RSSI_VALID_MIN + 1),
	    "-94 must be valid");

	/* --- 4. the FreeBSD failure, end to end (arithmetic) ----------- */
	/* Phase 7 published recvsignalpower + 10; -106 became -96. */
	CHECK(-106 + 10 == RTLWIFI_NOISE_FLOOR_DBM,
	    "the published value must be the noise floor");
	CHECK(net80211_rssi(-96) == 0, "-96 dBm -> %u, want 0",
	    net80211_rssi(-96));
	CHECK(net80211_rssi(-96) < STA_RSSI_MIN,
	    "the published value must fail MATCH_RSSI");

	/* A usable AP is not filtered. */
	CHECK(net80211_rssi(-69) == 27, "-69 dBm -> %u, want 27",
	    net80211_rssi(-69));
	CHECK(net80211_rssi(-69) >= STA_RSSI_MIN,
	    "Neighbor_AP_3 must pass MATCH_RSSI");

	/* --- 5. no clamping lies --------------------------------------- */
	/* The fallback must never invent a value above the per-path AGC. */
	CHECK(rtlwifi_rssi_pick(-110, 16) == 16,
	    "best case AGC must be used as-is");
	/* ... and must never lower a usable aggregate. */
	CHECK(rtlwifi_rssi_pick(-40, 16) == -40,
	    "usable aggregate must win even when AGC is stronger");

	/* --- 6. publication clamp (linuxkpi int8_t c_rssi) -------------- */
	/* -33 dBm survives: 63 half-dB units, doubled = 126, fits int8_t. */
	CHECK(rtlwifi_rssi_publish(-33) == -33, "-33 must be published as-is");
	/* -20 dBm would double to 152 and wrap; clamp it. */
	CHECK(rtlwifi_rssi_publish(-20) == -33, "-20 clamped to -33, got %d",
	    rtlwifi_rssi_publish(-20));
	CHECK(rtlwifi_rssi_publish(5) == -33, "+5 clamped to -33");
	/* Values at/below the validity floor are lifted to it, never lower. */
	CHECK(rtlwifi_rssi_publish(-106) == RTLWIFI_RSSI_VALID_MIN,
	    "-106 clamped to -95, got %d", rtlwifi_rssi_publish(-106));
	/* And the clamped value still passes MATCH_RSSI. */
	CHECK(net80211_rssi(rtlwifi_rssi_publish(-20)) == 63,
	    "clamped -33 -> 63 half-dB, got %u",
	    net80211_rssi(rtlwifi_rssi_publish(-20)));

	if (failures == 0) {
		printf("T1.7 rssi: %d checks GREEN\n", checks);
		return 0;
	}
	printf("T1.7 rssi: %d/%d checks FAILED\n", failures, checks);
	return 1;
}
