/*
 * Host unit test: RX descriptor length accounting (Phase 7).
 *
 * The real-hardware log said:
 *   rtlwifi0: rtlwifi: short RX frame: len=30 pull=32, dropped
 * That single line is only possible if PKT_LEN excludes the driver-info
 * header: a 30-byte value cannot contain a 32-byte header.  This test pins the
 * arithmetic to those exact numbers so a future change cannot silently go
 * back to the inclusive assumption (which truncated every delivered frame by
 * 32 bytes and dropped every frame shorter than 32).
 */
#include <stdio.h>
#include <stdint.h>

#include "../../src/compat/rtlwifi_rxlen.h"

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

/* The three descriptor fields, exactly as src/rtlwifi/rtl8723be/trx.h
 * decodes them (pkt_len GENMASK(13,0), drv_info_size GENMASK(19,16),
 * shift GENMASK(25,24)). */
static uint32_t
desc0(uint32_t pkt_len, uint32_t drvinfo_units, uint32_t shift)
{
	return ((pkt_len & 0x3fffu) |
	    ((drvinfo_units & 0x0fu) << 16) |
	    ((shift & 0x03u) << 24));
}

int
main(void)
{
	uint32_t d0;
	unsigned int pkt_len, drvinfo, shift, pull, need;

	/* 1. The laptop's own numbers: len=30, pull=32. */
	d0 = desc0(30, 4, 0);
	pkt_len = d0 & 0x3fff;
	drvinfo = ((d0 >> 16) & 0xf) * 8;
	shift = (d0 >> 24) & 0x3;
	pull = rtlwifi_rx_pull_len(drvinfo, shift, 0);
	need = rtlwifi_rx_need_len(pkt_len, pull);
	printf("laptop short frame: pkt_len=%u drvinfo=%u shift=%u pull=%u need=%u\n",
	    pkt_len, drvinfo, shift, pull, need);
	CHECK(pkt_len == 30, "pkt_len decode %u", pkt_len);
	CHECK(drvinfo == 32, "drvinfo decode %u", drvinfo);
	CHECK(pull == 32, "pull %u", pull);
	CHECK(need == 62, "need %u", need);
	/* The old inclusive-accounting guard would have dropped this frame... */
	CHECK(pkt_len < pull, "the 30 < 32 relation that caused the drop");
	/* ...while the new accounting always has room for the header. */
	CHECK(need >= pull, "new arithmetic always fits the header");
	CHECK(need - pull == pkt_len, "payload length preserved");

	/* 2. A full-size beacon: 200-byte frame + FCS, 32-byte drvinfo. */
	pkt_len = 204;
	pull = rtlwifi_rx_pull_len(32, 0, 0);
	need = rtlwifi_rx_need_len(pkt_len, pull);
	CHECK(pull == 32 && need == 236 && need - pull == 204,
	    "beacon: pull %u need %u", pull, need);

	/* 3. bufshift is part of the pull (alignment bytes before the frame). */
	pull = rtlwifi_rx_pull_len(32, 2, 0);
	CHECK(pull == 34, "shifted frame: pull %u", pull);

	/* 4. New TRX flow adds the 24-byte in-band descriptor. */
	pull = rtlwifi_rx_pull_len(32, 3, 1);
	CHECK(pull == 59, "new trx flow: pull %u", pull);

	/* 5. drv_info_size = 0 (hardware does report it) must not drop or
	 *    truncate anything: pull 0, need == pkt_len. */
	pull = rtlwifi_rx_pull_len(0, 0, 0);
	need = rtlwifi_rx_need_len(30, pull);
	CHECK(pull == 0 && need == 30, "no drvinfo: pull %u need %u", pull, need);

	/* 6. Overflow guard: a corrupt 14-bit length cannot wrap u32. */
	need = rtlwifi_rx_need_len(0x3fffu, 0xffffffffu);
	CHECK(need == 0xffffffffu, "overflow must saturate, got %#x", need);

	printf("--- failures=%d checks=%d ---\n", failures, checks);
	return (failures != 0);
}
