/*
 * Host unit test: 802.11 frame construction (sim/qemu/rtl8723be_frames.h).
 *
 * Every check below is a real assertion over a deterministically generated
 * input, not a fixture: the generator is a fixed xorshift PRNG so a failure is
 * reproducible by seed.  The point is the wire format -- net80211 parses these
 * frames with ieee80211_parse_beacon(), and a single wrong byte silently kills
 * the scan/assoc path (which is exactly what happened in Phase 5).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../sim/qemu/rtl8723be_frames.h"

static int failures, checks;

#define CHECK(cond, ...) do {						\
	checks++;							\
	if (!(cond)) {							\
		failures++;						\
		if (failures <= 25) {					\
			printf("FAIL %s:%d: ", __FILE__, __LINE__);	\
			printf(__VA_ARGS__);				\
			printf("\n");					\
		}							\
	}								\
} while (0)

static uint32_t rng_state = 0x12345678u;

static uint32_t
rnd(void)
{
	uint32_t x = rng_state;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng_state = x;
	return x;
}

static void
rnd_mac(uint8_t *mac)
{
	int i;

	for (i = 0; i < 6; i++)
		mac[i] = (uint8_t)(rnd() & 0xff);
	mac[0] = (uint8_t)((mac[0] & 0xfc) | 0x02);	/* locally administered */
}

/* ---- 1. header encoding / length -------------------------------------- */
static void
test_headers(void)
{
	unsigned type, subtype, t, f;
	int n = 0;

	for (type = 0; type < 4; type++) {
		for (subtype = 0; subtype < 16; subtype++) {
			for (t = 0; t < 2; t++) {
				for (f = 0; f < 2; f++) {
					uint8_t a1[6], a2[6], a3[6], buf[64];
					uint16_t fc = wlan_fc(type, subtype,
					    t != 0, f != 0);
					unsigned want = 24, got, hl;

					if (t && f)
						want += 6;
					if (type == 2 && (subtype & 0x8))
						want += 2;
					hl = wlan_hdr_len(fc);
					CHECK(hl == want,
					    "hdr_len type=%u sub=%u tods=%u fromds=%u: %u != %u",
					    type, subtype, t, f, hl, want);
					CHECK(((fc >> 2) & 3) == type,
					    "fc type bits");
					CHECK(((fc >> 4) & 0xf) == subtype,
					    "fc subtype bits");
					CHECK(((fc >> 8) & 1) == t, "fc ToDS bit");
					CHECK(((fc >> 9) & 1) == f, "fc FromDS bit");

					rnd_mac(a1); rnd_mac(a2); rnd_mac(a3);
					got = wlan_put_hdr(buf, fc, a1, a2, a3, 0x1a2);
					CHECK(got == 24, "put_hdr returns 24");
					CHECK(buf[0] == (fc & 0xff) &&
					    buf[1] == (fc >> 8), "on-wire fc");
					CHECK(memcmp(buf + 4, a1, 6) == 0, "addr1");
					CHECK(memcmp(buf + 10, a2, 6) == 0, "addr2");
					CHECK(memcmp(buf + 16, a3, 6) == 0, "addr3");
					/* sequence control: frag in bits 0-3,
					 * sequence number in bits 4-15, LE. */
					CHECK(buf[22] == ((0x1a2 & 0xf) << 4) &&
					    buf[23] == ((0x1a2 >> 4) & 0xff),
					    "seq control");
					n++;
				}
			}
		}
	}
	CHECK(n == 256, "256 header combinations covered");
}

/* ---- 2. beacon / probe response --------------------------------------- */
static int
walk_ies(const uint8_t *f, unsigned len, unsigned off, const uint8_t **ssid,
    const uint8_t **rates, int *ds, bool *tim, bool *erp)
{
	unsigned p = off;

	*ssid = *rates = NULL;
	*ds = -1;
	*tim = *erp = false;
	while (p + 2 <= len) {
		unsigned id = f[p], ilen = f[p + 1];

		if (p + 2 + ilen > len)
			return -1;		/* overruns the frame */
		switch (id) {
		case 0:  *ssid = f + p; break;
		case 1:  *rates = f + p; break;
		case 3:
			if (ilen == 1)
				*ds = f[p + 2];
			break;
		case 5:  *tim = true; break;
		case 42: *erp = true; break;
		default: break;
		}
		p += 2 + ilen;
	}
	return (p == len) ? 0 : -1;	/* must end exactly at the frame end */
}

static void
test_beacons(void)
{
	static const uint8_t bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
	static const uint8_t rates[] = { 0x82, 0x84, 0x8b, 0x96,
					 0x0c, 0x12, 0x18, 0x24 };
	char ssid[33];
	int iter;
	int n = 0;

	for (iter = 0; iter < 64; iter++) {
		struct ap_desc ap;
		uint8_t frame[512];
		const uint8_t *ssid_ie, *rates_ie;
		int ds;
		bool tim, erp;
		unsigned len, ssid_len = (unsigned)(iter % 33);
		unsigned chan = 1 + (unsigned)(iter % 14);
		unsigned capab = (iter & 1) ? (AP_CAPAB_ESS | AP_CAPAB_SHORTSLOT)
		    : AP_CAPAB_ESS;
		uint64_t tsf = 0x1122334455667788ULL + (uint64_t)iter * 102400;
		int i;

		for (i = 0; i < (int)ssid_len; i++)
			ssid[i] = (char)('A' + (iter + i) % 26);
		ssid[ssid_len] = '\0';
		ap.bssid = bssid;
		ap.ssid = ssid;
		ap.channel = chan;
		ap.bintval = 100;
		ap.capab = capab;
		ap.rates = rates;
		ap.nrates = sizeof(rates);

		len = ap_build_beacon(frame, sizeof(frame), &ap,
		    (iter & 2) != 0, tsf);
		if (ssid_len == 0) {
			/* strlen()==0 still builds a (zero length) SSID IE */
			CHECK(len > 0, "empty ssid still builds");
		} else {
			CHECK(len > 0, "beacon built (iter %d)", iter);
		}
		if (len == 0)
			continue;

		CHECK(frame[0] == (((iter & 2) ? 0x50 : 0x80)),
		    "subtype beacon/probe_resp");
		CHECK(memcmp(frame + 4, "\xff\xff\xff\xff\xff\xff", 6) == 0,
		    "DA broadcast");
		CHECK(memcmp(frame + 10, bssid, 6) == 0, "SA = BSSID");
		CHECK(memcmp(frame + 16, bssid, 6) == 0, "BSSID");
		CHECK((uint64_t)frame[24] | ((uint64_t)frame[25] << 8) |
		    ((uint64_t)frame[26] << 16) | ((uint64_t)frame[27] << 24) ||
		    tsf == 0, "timestamp low bytes");
		CHECK(frame[32] == 100 && frame[33] == 0, "bintval LE 100");
		CHECK(frame[34] == (capab & 0xff) && frame[35] == (capab >> 8),
		    "capability LE");

		CHECK(walk_ies(frame, len, 36, &ssid_ie, &rates_ie, &ds, &tim,
		    &erp) == 0, "IE walk ends exactly at the frame end");
		CHECK(ssid_ie != NULL && ssid_ie[1] == ssid_len,
		    "SSID IE length");
		if (ssid_len != 0)
			CHECK(memcmp(ssid_ie + 2, ssid, ssid_len) == 0,
			    "SSID IE payload");
		CHECK(rates_ie != NULL && rates_ie[1] == sizeof(rates) &&
		    memcmp(rates_ie + 2, rates, sizeof(rates)) == 0,
		    "supported rates IE");
		CHECK(ds == (int)chan, "DS parameter == channel %u", chan);
		CHECK(tim, "TIM IE present");
		CHECK(erp, "ERP IE present");
		n++;
	}
	CHECK(n == 64, "64 beacon parameter sets covered");
}

/* ---- 3. auth / assoc responses ---------------------------------------- */
static void
test_mgmt_responses(void)
{
	uint8_t bssid[6], sta[6];
	int iter, n = 0;

	for (iter = 0; iter < 32; iter++) {
		uint8_t buf[128];
		unsigned len;
		uint16_t alg = (uint16_t)(iter % 3);

		rnd_mac(bssid);
		rnd_mac(sta);
		len = ap_build_auth_rsp(buf, sizeof(buf), bssid, sta,
		    (uint16_t)iter, alg);
		CHECK(len == 30, "auth response is 30 bytes");
		CHECK(buf[0] == 0xb0 && buf[1] == 0x00, "auth fc");
		CHECK(memcmp(buf + 4, sta, 6) == 0, "auth DA = station");
		CHECK(memcmp(buf + 10, bssid, 6) == 0, "auth SA = BSSID");
		CHECK(memcmp(buf + 16, bssid, 6) == 0, "auth BSSID");
		CHECK(buf[24] == (alg & 0xff) && buf[25] == (alg >> 8),
		    "auth algorithm LE");
		CHECK(buf[26] == 2 && buf[27] == 0,
		    "auth transaction 2 (LE) -- net80211 ignores anything else");
		CHECK(buf[28] == 0 && buf[29] == 0, "auth status success");
		n++;
	}

	for (iter = 0; iter < 32; iter++) {
		uint8_t buf[128];
		static const uint8_t rates[] = { 0x82, 0x84, 0x8b, 0x96 };
		unsigned len;
		uint16_t capab = (uint16_t)(0x0421 + (iter & 3));

		rnd_mac(bssid);
		rnd_mac(sta);
		len = ap_build_assoc_rsp(buf, sizeof(buf), bssid, sta,
		    (uint16_t)iter, capab, 1, rates, sizeof(rates));
		CHECK(len == 24 + 6 + 2 + sizeof(rates),
		    "assoc response length");
		CHECK(buf[0] == 0x10 && buf[1] == 0x00, "assoc response fc");
		CHECK(buf[24] == (capab & 0xff) && buf[25] == (capab >> 8),
		    "assoc capability LE");
		CHECK(buf[26] == 0 && buf[27] == 0, "assoc status success");
		CHECK(buf[28] == 0x01 && (buf[29] & 0xc0) == 0xc0,
		    "AID 1 with the two mandatory high bits");
		CHECK(buf[30] == 1 && buf[31] == sizeof(rates),
		    "assoc rates IE");
		n++;
	}
	CHECK(n == 64, "64 management responses covered");
}

/* ---- 4. ARP ----------------------------------------------------------- */
static void
test_arp(void)
{
	int iter, n = 0;

	for (iter = 0; iter < 200; iter++) {
		uint8_t req[28], rep[28], apmac[6], stamac[6];
		uint32_t s_ip = rnd(), t_ip = rnd();

		rnd_mac(apmac);
		rnd_mac(stamac);
		req[0] = 0x00; req[1] = 0x01;		/* Ethernet */
		req[2] = 0x08; req[3] = 0x00;		/* IPv4 */
		req[4] = 6; req[5] = 4;
		req[6] = 0; req[7] = 1;			/* request */
		memcpy(req + 8, stamac, 6);		/* sha */
		memcpy(req + 14, &s_ip, 4);		/* spa */
		memset(req + 18, 0, 6);			/* tha */
		memcpy(req + 24, &t_ip, 4);		/* tpa */

		CHECK(ap_build_arp_reply(rep, req, sizeof(req), apmac) == 28,
		    "arp reply length");
		CHECK(rep[0] == 0x00 && rep[1] == 0x01, "arp htype");
		CHECK(rep[2] == 0x08 && rep[3] == 0x00, "arp ptype");
		CHECK(rep[4] == 6 && rep[5] == 4, "arp hlen/plen");
		CHECK(rep[6] == 0 && rep[7] == 2, "arp op = reply");
		CHECK(memcmp(rep + 8, apmac, 6) == 0, "arp sha = AP");
		CHECK(memcmp(rep + 14, &t_ip, 4) == 0, "arp spa = requested ip");
		CHECK(memcmp(rep + 18, stamac, 6) == 0, "arp tha = requester");
		CHECK(memcmp(rep + 24, &s_ip, 4) == 0, "arp tpa = requester ip");
		n++;
	}
	CHECK(n == 200, "200 ARP exchanges covered");
}

/* ---- 5. ICMP ---------------------------------------------------------- */
static void
test_icmp(void)
{
	int iter, n = 0;

	for (iter = 0; iter < 200; iter++) {
		uint8_t in[1600], out[1600];
		unsigned plen = 8 + (unsigned)(rnd() % 1400);	/* icmp length */
		unsigned tot = 20 + plen, i, len;
		uint32_t s_ip = rnd(), t_ip = rnd();
		uint16_t csum;

		memset(in, 0, sizeof(in));
		in[0] = 0x45;				/* v4, ihl 5 */
		in[2] = (uint8_t)(tot >> 8);
		in[3] = (uint8_t)(tot & 0xff);
		in[8] = 64;				/* ttl */
		in[9] = 1;				/* icmp */
		memcpy(in + 12, &s_ip, 4);
		memcpy(in + 16, &t_ip, 4);
		csum = inet_csum(in, 20);
		in[10] = (uint8_t)(csum >> 8);
		in[11] = (uint8_t)(csum & 0xff);

		in[20] = 8;				/* echo request */
		in[21] = 0;
		for (i = 8; i < plen; i++)
			in[20 + i] = (uint8_t)(rnd() & 0xff);
		csum = inet_csum(in + 20, plen);
		in[22] = (uint8_t)(csum >> 8);
		in[23] = (uint8_t)(csum & 0xff);

		len = ap_build_icmp_reply(out, sizeof(out), in, tot);
		CHECK(len == tot, "icmp reply keeps the datagram length");
		if (len != tot)
			continue;
		CHECK(out[20] == 0, "type = echo reply");
		CHECK(out[21] == 0, "code 0");
		CHECK(memcmp(out + 12, &t_ip, 4) == 0, "src = old dst");
		CHECK(memcmp(out + 16, &s_ip, 4) == 0, "dst = old src");
		CHECK(memcmp(out + 24, in + 24, plen - 8) == 0,
		    "payload preserved");
		CHECK(inet_csum(out, 20) == 0, "IP header checksum verifies");
		CHECK(inet_csum(out + 20, plen) == 0, "ICMP checksum verifies");
		/* Non-echo and non-ICMP inputs must be rejected. */
		in[20] = 3;
		CHECK(ap_build_icmp_reply(out, sizeof(out), in, tot) == 0,
		    "non-echo ICMP rejected");
		in[20] = 8;
		in[9] = 6;				/* TCP */
		CHECK(ap_build_icmp_reply(out, sizeof(out), in, tot) == 0,
		    "non-ICMP rejected");
		n++;
	}
	CHECK(n == 200, "200 ICMP exchanges covered");
}

/* ---- 6. FCS ----------------------------------------------------------- */
static void
test_fcs(void)
{
	static const char *vec = "123456789";
	uint8_t a[64], b[64];
	int i;

	/* The standard CRC-32 check value. */
	CHECK(wlan_fcs((const uint8_t *)vec, 9) == 0xcbf43926u,
	    "CRC-32 check value for \"123456789\"");

	for (i = 0; i < 64; i++) {
		a[i] = (uint8_t)(i * 7 + 1);
		b[i] = a[i];
	}
	CHECK(wlan_fcs(a, 64) == wlan_fcs(b, 64), "CRC-32 is deterministic");
	b[17] ^= 0x40;
	CHECK(wlan_fcs(a, 64) != wlan_fcs(b, 64), "CRC-32 detects a bit flip");
	CHECK(wlan_fcs(a, 0) == 0u, "CRC-32 of an empty input is 0");
}

int
main(void)
{
	test_fcs();
	test_headers();
	test_beacons();
	test_mgmt_responses();
	test_arp();
	test_icmp();

	printf("\n%d checks, %d failures\n", checks, failures);
	printf("%s\n", failures ? "FRAME TEST RED" : "FRAME TEST GREEN");
	return failures ? 1 : 0;
}
