/*
 * Host unit test: the simulator's EFUSE image must survive the driver's own
 * PG-packet walk.
 *
 * The parser below is a line-by-line transcription of
 *   src/rtlwifi/efuse.c: read_efuse_byte() (160-200) and read_efuse()
 *   (203-345), followed by the map lookups that rtl_get_hwinfo() performs
 *   (efuse.c:1249-1284) for rtl8723be (rtl8723be/reg.h:659-681).
 *
 * It is deliberately fed the REAL image bytes, produced by the same header the
 * QEMU device model compiles in (sim/qemu/rtl8723be_efuse_image.h), so the
 * test cannot drift away from the model.
 *
 * RED proof: efuse_img_build_legacy_bug() is the image the model used to
 * produce (a 0x00 "terminator" after every packet).  The same parser turns it
 * into an all-0xFF map, i.e. EEPROM_ID != 0x8129 and the driver falls back to
 * 00:e0:4c:xx:xx:xx (base.c:437).
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../sim/qemu/rtl8723be_efuse_image.h"

#define EFUSE_MAX_SECTION	64
#define EFUSE_MAX_WORD_UNIT	4
#define EFUSE_HWSET_MAX_SIZE	512

/* read_efuse(): returns the logical map for [off, off+size). */
static void
read_efuse(const uint8_t *ef, size_t ef_len, unsigned off, unsigned size,
    uint8_t *out)
{
	uint16_t word[EFUSE_MAX_WORD_UNIT][EFUSE_MAX_SECTION];
	static uint8_t tbl[EFUSE_MAX_SECTION * 8];
	unsigned a = 0, i, j;
	uint8_t r;

	memset(tbl, 0, sizeof(tbl));
	for (i = 0; i < EFUSE_MAX_SECTION; i++)
		for (j = 0; j < EFUSE_MAX_WORD_UNIT; j++)
			word[j][i] = 0xffff;

	r = ef[a];
	if (r != 0xff)
		a++;

	while (r != 0xff && a < ef_len) {
		unsigned offset, wren;

		if ((r & 0x1f) == 0x0f) {		/* extended header */
			unsigned u1temp = (r & 0xe0) >> 5;

			r = ef[a];
			if ((r & 0x0f) == 0x0f) {	/* null packet */
				a++;
				r = ef[a];
				if (r != 0xff && a < ef_len)
					a++;
				continue;
			}
			offset = ((r & 0xf0) >> 1) | u1temp;
			wren = r & 0x0f;
			a++;
		} else {
			offset = (r >> 4) & 0x0f;
			wren = r & 0x0f;
		}

		if (offset < EFUSE_MAX_SECTION) {
			for (i = 0; i < EFUSE_MAX_WORD_UNIT; i++) {
				if (!(wren & 0x01)) {
					r = ef[a];
					a++;
					word[i][offset] = r;
					if (a >= ef_len)
						break;
					r = ef[a];
					a++;
					word[i][offset] |= (uint16_t)(r << 8);
					if (a >= ef_len)
						break;
				}
				wren >>= 1;
			}
		}
		r = ef[a];
		if (r != 0xff && a < ef_len)
			a++;
	}

	for (i = 0; i < EFUSE_MAX_SECTION; i++) {
		for (j = 0; j < EFUSE_MAX_WORD_UNIT; j++) {
			tbl[i * 8 + j * 2] = (uint8_t)(word[j][i] & 0xff);
			tbl[i * 8 + j * 2 + 1] = (uint8_t)(word[j][i] >> 8);
		}
	}
	memcpy(out, tbl + off, size);
}

static int failures;

#define CHECK(cond, ...) do {						\
	if (!(cond)) {							\
		printf("FAIL %s:%d: ", __FILE__, __LINE__);		\
		printf(__VA_ARGS__);					\
		printf("\n");						\
		failures++;						\
	} else {							\
		printf("ok   ");					\
		printf(__VA_ARGS__);					\
		printf("\n");						\
	}								\
} while (0)

#define GET16(map, o) ((unsigned)((map)[o] | ((map)[o + 1] << 8)))

int
main(void)
{
	static uint8_t img[EFUSE_IMG_LEN];
	static uint8_t map[EFUSE_HWSET_MAX_SIZE];
	unsigned id;

	/* ---- GREEN: the image the model builds today ---- */
	efuse_img_build(img, sizeof(img));
	CHECK(img[0] == 0x0e, "image starts with a section-0 simple header (0x%02x)",
	    img[0]);
	/* The next packet's header follows immediately: it must never be 0x00,
	 * which the walker would read as "section 0, all words present". */
	CHECK(img[3] != 0x00, "section 0 packet is followed by another packet "
	    "header (0x%02x), not a 0x00 terminator", img[3]);

	read_efuse(img, sizeof(img), 0, sizeof(map), map);

	id = GET16(map, 0x000);
	CHECK(id == EFUSE_IMG_EEPROM_ID, "EEPROM_ID at 0x000 is 0x%04x (want 0x%04x)",
	    id, EFUSE_IMG_EEPROM_ID);

	CHECK(map[0x0d0] == EFUSE_IMG_MAC0 && map[0x0d1] == EFUSE_IMG_MAC1 &&
	      map[0x0d2] == EFUSE_IMG_MAC2 && map[0x0d3] == EFUSE_IMG_MAC3 &&
	      map[0x0d4] == EFUSE_IMG_MAC4 && map[0x0d5] == EFUSE_IMG_MAC5,
	    "MAC at 0x0D0 is %02x:%02x:%02x:%02x:%02x:%02x (want %02x:%02x:%02x:%02x:%02x:%02x)",
	    map[0xd0], map[0xd1], map[0xd2], map[0xd3], map[0xd4], map[0xd5],
	    EFUSE_IMG_MAC0, EFUSE_IMG_MAC1, EFUSE_IMG_MAC2, EFUSE_IMG_MAC3,
	    EFUSE_IMG_MAC4, EFUSE_IMG_MAC5);
	CHECK(GET16(map, 0x0d6) == EFUSE_IMG_VID, "VID is 0x%04x", GET16(map, 0x0d6));
	CHECK(GET16(map, 0x0d8) == EFUSE_IMG_DID, "DID is 0x%04x", GET16(map, 0x0d8));
	CHECK(GET16(map, 0x0da) == EFUSE_IMG_SVID, "SVID is 0x%04x",
	    GET16(map, 0x0da));
	CHECK(GET16(map, 0x0dc) == EFUSE_IMG_SMID, "SMID is 0x%04x",
	    GET16(map, 0x0dc));
	CHECK(map[0x0b8] == EFUSE_IMG_CHANPLAN, "CHANNELPLAN is 0x%02x (world 13)",
	    map[0xb8]);
	CHECK(map[0x0b9] == EFUSE_IMG_XTAL, "XTAL cap is 0x%02x", map[0xb9]);
	CHECK(GET16(map, 0x0c4) == EFUSE_IMG_VERSION, "VERSION is 0x%04x",
	    GET16(map, 0x0c4));
	CHECK(map[0x0c5] == EFUSE_IMG_CUSTOMER, "CUSTOMER_ID is 0x%02x",
	    map[0xc5]);

	/* The driver's own validation (efuse.c:1250). */
	CHECK(id == 0x8129, "rtl_get_hwinfo() would see a VALID EEPROM_ID");

	/* ---- RED: the old image with 0x00 "terminators" ---- */
	efuse_img_build_legacy_bug(img, sizeof(img));
	read_efuse(img, sizeof(img), 0, sizeof(map), map);
	id = GET16(map, 0x000);
	CHECK(id != EFUSE_IMG_EEPROM_ID,
	    "legacy image BREAKS EEPROM_ID (got 0x%04x) -> Autoload ERR", id);
	CHECK(!(map[0x0d0] == EFUSE_IMG_MAC0 && map[0x0d1] == EFUSE_IMG_MAC1),
	    "legacy image loses the MAC (0x%02x:0x%02x) -> 00:e0:4c fallback",
	    map[0xd0], map[0xd1]);

	/* ---- blank persona ---- */
	memset(img, 0xff, sizeof(img));
	read_efuse(img, sizeof(img), 0, sizeof(map), map);
	CHECK(GET16(map, 0x000) == 0xffff, "blank image stays 0xffff (walk stops)");

	printf("\n%s (%d failures)\n", failures ? "EFUSE TEST RED" : "EFUSE TEST GREEN",
	    failures);
	return failures ? 1 : 0;
}
