/*
 * RTL8723BE synthetic EFUSE image builder -- shared by the QEMU device model
 * (sim/qemu/rtl8723be_sim.c) and the host unit test (tests/unit/test_efuse.c)
 * so the test provably parses the same bytes the model hands to the driver.
 *
 * Physical format, transcribed from src/rtlwifi/efuse.c read_efuse()
 * (lines 203-345):
 *   simple header  : (section << 4) | word_en           (section < 16)
 *   extended header: b0 = 0x0F | ((section & 7) << 5),
 *                    b1 = ((section >> 3) << 4) | word_en
 *   word_en bit N SET means word N is ABSENT (the parser reads a word when
 *   `!(wren & 1)`), then 2 bytes per present word, little endian.
 *
 * There is NO terminator/checksum byte: the walk stops only at a 0xFF header,
 * so the unused tail must stay 0xFF.  Emitting 0x00 after a packet makes the
 * driver parse it as a section-0 simple header with all four words present,
 * which consumes the NEXT packet's header and payload into section 0 and
 * destroys EEPROM_ID.  build_legacy_bug() below reproduces exactly that.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef RTL8723BE_EFUSE_IMAGE_H
#define RTL8723BE_EFUSE_IMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define EFUSE_IMG_LEN		256
#define EFUSE_IMG_MAC0		0x02
#define EFUSE_IMG_MAC1		0x11
#define EFUSE_IMG_MAC2		0x22
#define EFUSE_IMG_MAC3		0x33
#define EFUSE_IMG_MAC4		0x44
#define EFUSE_IMG_MAC5		0x66
#define EFUSE_IMG_EEPROM_ID	0x8129
#define EFUSE_IMG_VID		0x10ec
#define EFUSE_IMG_DID		0xb723
#define EFUSE_IMG_SVID		0x10ec
#define EFUSE_IMG_SMID		0xb723
#define EFUSE_IMG_CHANPLAN	0x20	/* world wide 13 (regd.c:367) */
#define EFUSE_IMG_XTAL		0x20
#define EFUSE_IMG_VERSION	0x0001
#define EFUSE_IMG_CUSTOMER	0x00

/* Append one PG packet.  words[] holds 4 word values; only the words whose
 * word_en bit is CLEAR are emitted (in order 0..3). */
static inline uint8_t *
efuse_img_pkt(uint8_t *p, unsigned section, unsigned word_en,
    const uint16_t words[4])
{
	unsigned i;

	if (section < 16) {
		*p++ = (uint8_t)((section << 4) | (word_en & 0x0f));
	} else {
		*p++ = (uint8_t)(0x0f | ((section & 0x07) << 5));
		*p++ = (uint8_t)(((section >> 3) << 4) | (word_en & 0x0f));
	}
	for (i = 0; i < 4; i++) {
		if (word_en & (1u << i))
			continue;
		*p++ = (uint8_t)(words[i] & 0xff);
		*p++ = (uint8_t)(words[i] >> 8);
	}
	return p;
}

/*
 * Valid image.  Logical offsets it produces (rtl8723be/reg.h:659-681):
 *   0x000 EEPROM_ID   0x8129
 *   0x0B8 CHANNELPLAN 0x20      0x0B9 XTAL 0x20
 *   0x0C4 VERSION     0x0001    0x0C5 CUSTOMER_ID 0x00
 *   0x0D0 MAC         02:11:22:33:44:66   0x0D6 VID 0x10EC
 *   0x0D8 DID 0xB723  0x0DA SVID 0x10EC   0x0DC SMID 0xB723
 */
static inline void
efuse_img_build(uint8_t *buf, size_t len)
{
	uint16_t w[4] = { 0, 0, 0, 0 };
	uint8_t *p = buf;

	memset(buf, 0xff, len);

	w[0] = EFUSE_IMG_EEPROM_ID;			/* section 0,  word 0 */
	p = efuse_img_pkt(p, 0, 0x0e, w);

	w[0] = (uint16_t)(EFUSE_IMG_CHANPLAN | (EFUSE_IMG_XTAL << 8));
	p = efuse_img_pkt(p, 23, 0x0e, w);		/* 0x0B8/0x0B9 */

	w[0] = 0; w[1] = 0;
	w[2] = (uint16_t)(EFUSE_IMG_VERSION |
	    (EFUSE_IMG_CUSTOMER << 8));
	p = efuse_img_pkt(p, 24, 0x0b, w);		/* word 2 = 0x0C4 */

	w[0] = (uint16_t)(EFUSE_IMG_MAC0 | (EFUSE_IMG_MAC1 << 8));
	w[1] = (uint16_t)(EFUSE_IMG_MAC2 | (EFUSE_IMG_MAC3 << 8));
	w[2] = (uint16_t)(EFUSE_IMG_MAC4 | (EFUSE_IMG_MAC5 << 8));
	w[3] = EFUSE_IMG_VID;
	p = efuse_img_pkt(p, 26, 0x00, w);		/* 0x0D0..0x0D7 */

	w[0] = EFUSE_IMG_DID;
	w[1] = EFUSE_IMG_SVID;
	w[2] = EFUSE_IMG_SMID;
	p = efuse_img_pkt(p, 27, 0x08, w);		/* 0x0D8..0x0DD */

	(void)p;
}

/* The image the model shipped before the fix: a 0x00 "terminator" after every
 * packet.  Kept so the unit test can prove the failure mode (RED). */
static inline void
efuse_img_build_legacy_bug(uint8_t *buf, size_t len)
{
	static const uint8_t mac[6] = { EFUSE_IMG_MAC0, EFUSE_IMG_MAC1,
	    EFUSE_IMG_MAC2, EFUSE_IMG_MAC3, EFUSE_IMG_MAC4, EFUSE_IMG_MAC5 };
	uint8_t *p = buf;
	int i;

	memset(buf, 0xff, len);
	*p++ = 0x00; *p++ = 0x29; *p++ = 0x81;
	for (i = 0; i < 6; i++)
		*p++ = 0xff;
	*p++ = 0x00;				/* bogus terminator */
	*p++ = 0x4f; *p++ = 0x30;
	memcpy(p, mac, sizeof(mac));
	p += sizeof(mac);
	*p++ = 0xec; *p++ = 0x10;
	*p++ = 0x00;				/* bogus terminator */
	*p++ = 0x6f; *p++ = 0x30;
	*p++ = 0x23; *p++ = 0xb7;
	*p++ = 0xec; *p++ = 0x10;
	*p++ = 0x23; *p++ = 0xb7;
	*p++ = 0xff; *p++ = 0xff;
	*p++ = 0x00;				/* bogus terminator */
}

#endif /* RTL8723BE_EFUSE_IMAGE_H */
