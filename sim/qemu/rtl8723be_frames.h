/*
 * RTL8723BE simulator -- 802.11 frame construction, shared by the QEMU device
 * model (sim/qemu/rtl8723be_sim.c) and the host test suite
 * (tests/unit/test_frames.c).  No QEMU dependencies: plain C, no allocation.
 *
 * Everything here is IEEE 802.11-2016 wire format:
 *   - management/control bodies are LITTLE endian (auth_alg, auth_transaction,
 *     status_code, capability, AID, beacon interval, timestamp);
 *   - IEs are id, length, payload, and the walk ends exactly at the frame end;
 *   - the FCS is CRC-32 (poly 0xEDB88320, pre/post inverted), appended LE.
 *
 * net80211 validates three things that are easy to get wrong and impossible to
 * see without reading ieee80211_input.c:
 *   - `IEEE80211_BINTVAL_MIN <= bintval <= IEEE80211_BINTVAL_MAX` (:718);
 *   - the DS Parameter channel must equal the channel the frame arrived on,
 *     else the frame is discarded as off-channel (:699);
 *   - linuxkpi strips 4 bytes (FCS) from every frame because rtlwifi sets
 *     RX_INCLUDES_FCS (base.c:375), so the driver's pkt_len must include it.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef RTL8723BE_FRAMES_H
#define RTL8723BE_FRAMES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WLAN_HDR_LEN_MIN	24
#define WLAN_FCS_LEN		4
#define WLAN_ETHERTYPE_IP	0x0800
#define WLAN_ETHERTYPE_ARP	0x0806

/* --- header ------------------------------------------------------------- */
static inline uint16_t
wlan_fc(unsigned type, unsigned subtype, bool tods, bool fromds)
{
	return (uint16_t)((subtype << 4) | (type << 2) |
	    (tods ? 0x0100 : 0) | (fromds ? 0x0200 : 0));
}

static inline unsigned
wlan_hdr_len(uint16_t fc)
{
	unsigned n = WLAN_HDR_LEN_MIN;
	bool tods = (fc & 0x0100) != 0;
	bool fromds = (fc & 0x0200) != 0;
	unsigned type = (fc >> 2) & 0x3;
	unsigned subtype = (fc >> 4) & 0xf;

	if (tods && fromds)
		n += 6;			/* addr4 */
	if (type == 2 && (subtype & 0x8))
		n += 2;			/* QoS control */
	if (fc & 0x8000)
		n += 4;			/* HT control */
	return n;
}

static inline unsigned
wlan_put_hdr(uint8_t *p, uint16_t fc, const uint8_t *a1, const uint8_t *a2,
    const uint8_t *a3, uint16_t seq)
{
	unsigned n = 0;

	p[n++] = (uint8_t)(fc & 0xff);
	p[n++] = (uint8_t)(fc >> 8);
	p[n++] = 0;			/* duration */
	p[n++] = 0;
	memcpy(p + n, a1, 6); n += 6;
	memcpy(p + n, a2, 6); n += 6;
	memcpy(p + n, a3, 6); n += 6;
	p[n++] = (uint8_t)((seq << 4) & 0xf0);
	p[n++] = (uint8_t)((seq >> 4) & 0xff);
	return n;
}

static inline unsigned
wlan_put_ie(uint8_t *p, uint8_t id, const void *data, uint8_t len)
{
	p[0] = id;
	p[1] = len;
	if (len != 0)
		memcpy(p + 2, data, len);
	return 2u + len;
}

/* --- checksums ---------------------------------------------------------- */
static inline uint16_t
inet_csum(const uint8_t *p, unsigned len)
{
	uint32_t sum = 0;

	while (len > 1) {
		sum += ((uint32_t)p[0] << 8) | p[1];
		p += 2;
		len -= 2;
	}
	if (len != 0)
		sum += (uint32_t)p[0] << 8;
	while (sum >> 16)
		sum = (sum & 0xffff) + (sum >> 16);
	return (uint16_t)~sum;
}

/* CRC-32 as used by 802.11 (same polynomial as Ethernet FCS). */
static inline uint32_t
wlan_fcs(const uint8_t *p, unsigned len)
{
	uint32_t crc = 0xffffffffu;
	unsigned i, b;

	for (i = 0; i < len; i++) {
		crc ^= p[i];
		for (b = 0; b < 8; b++)
			crc = (crc >> 1) ^ (0xedb88320u & (~(crc & 1) + 1));
	}
	return ~crc;
}

/* --- AP description ----------------------------------------------------- */
struct ap_desc {
	const uint8_t *bssid;
	const char *ssid;
	unsigned channel;
	unsigned bintval;		/* TU */
	unsigned capab;
	const uint8_t *rates;
	unsigned nrates;
};

#define AP_CAPAB_ESS		0x0001
#define AP_CAPAB_IBSS		0x0002
#define AP_CAPAB_PRIVACY	0x0010
#define AP_CAPAB_SHORTPREAMBLE	0x0020
#define AP_CAPAB_SHORTSLOT	0x0400

/* Beacon (or probe response) with a valid fixed part and IEs. */
static inline unsigned
ap_build_beacon(uint8_t *buf, unsigned cap, const struct ap_desc *ap,
    bool probe_resp, uint64_t tsf)
{
	static const uint8_t bc[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
	static const uint8_t tim[] = { 0x00, 0x01, 0x00, 0x00 };
	static const uint8_t erp[] = { 0x00 };
	uint8_t dsparm[1];
	unsigned n, i, ssid_len;

	ssid_len = (unsigned)strlen(ap->ssid);
	if (cap < 24 + 12 + 2 + ssid_len + 2 + ap->nrates + 3 + 6 + 3)
		return 0;

	n = wlan_put_hdr(buf, wlan_fc(0, probe_resp ? 0x05 : 0x08, false,
	    false), bc, ap->bssid, ap->bssid, 0);
	for (i = 0; i < 8; i++)			/* timestamp, LE */
		buf[n++] = (uint8_t)(tsf >> (8 * i));
	buf[n++] = (uint8_t)(ap->bintval & 0xff);
	buf[n++] = (uint8_t)(ap->bintval >> 8);
	buf[n++] = (uint8_t)(ap->capab & 0xff);
	buf[n++] = (uint8_t)(ap->capab >> 8);

	n += wlan_put_ie(buf + n, 0, ap->ssid, (uint8_t)ssid_len);
	n += wlan_put_ie(buf + n, 1, ap->rates, (uint8_t)ap->nrates);
	dsparm[0] = (uint8_t)ap->channel;
	n += wlan_put_ie(buf + n, 3, dsparm, 1);
	n += wlan_put_ie(buf + n, 5, tim, sizeof(tim));
	n += wlan_put_ie(buf + n, 42, erp, sizeof(erp));
	return n;
}

/* Open-system authentication response (transaction 2, status 0). */
static inline unsigned
ap_build_auth_rsp(uint8_t *buf, unsigned cap, const uint8_t *bssid,
    const uint8_t *sta, uint16_t seq, uint16_t alg)
{
	unsigned n = 0;

	if (cap < 24 + 6)
		return 0;
	n = wlan_put_hdr(buf, wlan_fc(0, 0x0b, false, false), sta, bssid, bssid,
	    seq);
	buf[n++] = (uint8_t)(alg & 0xff);
	buf[n++] = (uint8_t)(alg >> 8);
	buf[n++] = 2;			/* auth_transaction = 2 */
	buf[n++] = 0;
	buf[n++] = 0;			/* status = success */
	buf[n++] = 0;
	return n;
}

/* Association response (status 0, AID 1, one rate set IE). */
static inline unsigned
ap_build_assoc_rsp(uint8_t *buf, unsigned cap, const uint8_t *bssid,
    const uint8_t *sta, uint16_t seq, uint16_t capab, uint16_t aid,
    const uint8_t *rates, unsigned nrates)
{
	unsigned n = 0;

	if (cap < 24 + 6 + 2 + nrates)
		return 0;
	n = wlan_put_hdr(buf, wlan_fc(0, 0x01, false, false), sta, bssid, bssid,
	    seq);
	buf[n++] = (uint8_t)(capab & 0xff);
	buf[n++] = (uint8_t)(capab >> 8);
	buf[n++] = 0;			/* status */
	buf[n++] = 0;
	/* AID: bits 15:14 are always set (802.11-2016 9.4.1.7), values 1..2007 */
	{
		uint16_t field = (uint16_t)((aid & 0x3fff) | 0xc000);

		buf[n++] = (uint8_t)(field & 0xff);
		buf[n++] = (uint8_t)(field >> 8);
	}
	n += wlan_put_ie(buf + n, 1, rates, (uint8_t)nrates);
	return n;
}

/* Data frame from the AP to a station: FromDS, LLC/SNAP + payload. */
static inline unsigned
ap_build_data(uint8_t *buf, unsigned cap, const uint8_t *bssid,
    const uint8_t *sta, uint16_t seq, bool qos, uint8_t tid,
    uint16_t ethertype, const uint8_t *payload, unsigned plen)
{
	unsigned n;

	if (cap < 24 + 2 + 8 + plen)
		return 0;
	n = wlan_put_hdr(buf, wlan_fc(2, qos ? 0x08 : 0x00, false, true), sta,
	    bssid, bssid, seq);
	if (qos) {
		buf[n++] = (uint8_t)(tid & 0x0f);
		buf[n++] = 0;
	}
	buf[n++] = 0xaa;		/* LLC/SNAP */
	buf[n++] = 0xaa;
	buf[n++] = 0x03;
	buf[n++] = 0x00;
	buf[n++] = 0x00;
	buf[n++] = 0x00;
	buf[n++] = (uint8_t)(ethertype >> 8);
	buf[n++] = (uint8_t)(ethertype & 0xff);
	if (plen != 0)
		memcpy(buf + n, payload, plen);
	return n + plen;
}

/* ARP reply payload (28 bytes) for an ARP request payload. */
static inline unsigned
ap_build_arp_reply(uint8_t *out, const uint8_t *req, unsigned reqlen,
    const uint8_t *ap_mac)
{
	if (reqlen < 28)
		return 0;
	memcpy(out, req, 8);			/* htype/ptype/hlen/plen */
	out[6] = 0;
	out[7] = 2;				/* op = reply */
	memcpy(out + 8, ap_mac, 6);		/* sender hardware = AP */
	memcpy(out + 14, req + 24, 4);		/* sender ip = who we are */
	memcpy(out + 18, req + 8, 6);		/* target hw = requester */
	memcpy(out + 24, req + 14, 4);		/* target ip = requester */
	return 28;
}

/*
 * ICMP echo reply: swap IP addresses, flip the type, rebuild both checksums.
 * Returns the new IP datagram length, or 0 when the input is not a valid
 * IPv4 echo request.
 */
static inline unsigned
ap_build_icmp_reply(uint8_t *out, unsigned cap, const uint8_t *in,
    unsigned inlen)
{
	unsigned ihl, tot;
	uint16_t csum;

	if (inlen < 20 || (in[0] >> 4) != 4)
		return 0;
	ihl = (unsigned)(in[0] & 0x0f) * 4;
	if (ihl < 20 || inlen < ihl + 8)
		return 0;
	tot = (unsigned)((in[2] << 8) | in[3]);
	if (tot > inlen)
		tot = inlen;
	if (tot < ihl + 8 || in[9] != 1)		/* ICMP */
		return 0;
	if (in[ihl] != 8)				/* echo request */
		return 0;
	if (tot > cap)
		return 0;

	memcpy(out, in, tot);
	memcpy(out + 12, in + 16, 4);			/* src = old dst */
	memcpy(out + 16, in + 12, 4);			/* dst = old src */
	out[ihl] = 0;					/* echo reply */
	out[ihl + 1] = 0;
	out[ihl + 2] = 0;
	out[ihl + 3] = 0;
	csum = inet_csum(out + ihl, tot - ihl);
	out[ihl + 2] = (uint8_t)(csum >> 8);
	out[ihl + 3] = (uint8_t)(csum & 0xff);
	out[10] = 0;
	out[11] = 0;
	csum = inet_csum(out, ihl);
	out[10] = (uint8_t)(csum >> 8);
	out[11] = (uint8_t)(csum & 0xff);
	return tot;
}

#endif /* RTL8723BE_FRAMES_H */
