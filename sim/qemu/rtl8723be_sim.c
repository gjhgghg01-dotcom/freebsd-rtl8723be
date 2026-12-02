/*
 * RTL8723BE (PCI 10ec:b723) register-level simulator.
 *
 * Purpose: let the out-of-tree FreeBSD rtlwifi/rtl8723be driver attach, scan,
 * associate and pass traffic on a host that has no such card.
 *
 * Scope, deliberately split:
 *   - a register file (BAR2, 32 KiB) with the sequences the driver really
 *     polls: EFUSE window, APS_FSMCO power handshake, LLT, 8051 firmware
 *     download, HIMR/HISR interrupt mask/status;
 *   - DMA descriptor rings: 7 usable TX rings fed by REG_*Q_DESA and kicked
 *     through REG_PCIE_CTRL_REG, one RX ring (512 x 32-byte descriptors) at
 *     REG_RX_DESA;
 *   - a minimal AP: it answers Probe Request / Authentication / Association
 *     Request frames read out of the TX rings, injects Beacons/Probe
 *     Responses into the RX ring, and replies to ARP and ICMP.
 *
 * Every register/descriptor number below is taken from src/rtlwifi and
 * src/rtlwifi/rtl8723be (file:line in the comments), never guessed.  The
 * 802.11 side follows IEEE 802.11-2016 and the net80211 parser in
 * sys/net80211/ieee80211_input.c (called out where it matters).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "hw/pci/pci.h"
#include "hw/pci/pci_device.h"
#include "hw/pci/msi.h"
#include "hw/core/qdev-properties.h"
#include "qom/object.h"
#include "trace.h"
#include "rtl8723be_efuse_image.h"
#include "rtl8723be_frames.h"

#define TYPE_RTL8723BE_SIM "rtl8723be-sim"
OBJECT_DECLARE_SIMPLE_TYPE(RTL8723BESimState, RTL8723BE_SIM)

#define SIM_BAR0_SIZE	0x100
#define SIM_BAR2_SIZE	0x8000	/* 32 KiB register window */
#define SIM_EFUSE_LEN	256	/* EFUSE_REAL_CONTENT_SIZE (rtl8723be) */
#define SIM_FW_PAGE	4096
#define SIM_FW_PAGES	8

/* Register offsets used by the model (rtl8723be/reg.h). */
#define R_APS_FSMCO	0x0004	/* reg.h:13 */
#define R_9346CR	0x000A
#define R_EFUSE_CTRL	0x0030
#define R_MCUFWDL	0x0080
#define R_HIMR		0x00B0	/* reg.h:59 */
#define R_HISR		0x00B4	/* reg.h:60 */
#define R_HIMRE		0x00B8
#define R_HISRE		0x00BC
#define R_SYS_CFG1	0x00FC
#define R_LLT_INIT	0x01E0
#define R_PCIE_CTRL	0x0300	/* TX kick, reg.h:141 */
#define R_BCNQ_DESA	0x0308
/* RFPGA0_XA_LSSIPARAMETER: RF 3-wire write port (rtl8723com/phy_common.c:
 * rtl8723_phy_rf_serial_write -> rtl_set_bbreg(pphyreg->rf3wire_offset,...)). */
#define R_RF_LSSI_WRITE	0x0840
#define R_RF_LSSI_SETUP	0x0824	/* RFPGA0_XA_HSSIPARAMETER2: read address */
#define R_RF_LSSI_READBACK 0x08a0	/* RFPGA0_XA_LSSIREADBACK: read data */
#define R_HQ_DESA	0x0310
#define R_MGQ_DESA	0x0318
#define R_VOQ_DESA	0x0320
#define R_VIQ_DESA	0x0328
#define R_BEQ_DESA	0x0330
#define R_BKQ_DESA	0x0338
#define R_RX_DESA	0x0340	/* reg.h:150 */

#define TX_SLOT		64	/* sizeof(struct rtl_tx_desc) = 16 dwords */
#define RX_SLOT		32	/* sizeof(struct rtl_rx_desc) = 8 dwords */
#define RX_RING_MAX	512	/* RTL_PCI_MAX_RX_COUNT (pci.h:16) */
#define TX_TXBUFF_OFF	40	/* dword 10 of the TX desc, trx.h:207 */
#define RX_BUFF_OFF	24	/* dword 6 of the RX desc, trx.h:332 */
/*
 * Driver-info header that precedes every frame (trx.h:11 RX_DRV_INFO_SIZE_UNIT
 * = 8).  The driver hands the device's PHY report to
 * _rtl8723be_query_rxphystatus(); for a CCK rate it reads
 * cck_agc_rpt_ofdm_cfosho_a (byte 5 of struct phy_status_rpt, trx.h:404-408)
 * and derives rx_pwr_all = -34 - 2*vga_idx for lan_idx 6 (trx.c:60-67), which
 * becomes rx_status->signal.  Without it recvsignalpower stays 0, net80211
 * sees an unusable RSSI and refuses to join (MATCH_RSSI, scan_sta.c:1156).
 * byte 4 = cck_sig_qual_ofdm_pwdb_all (signal quality, 0..100).
 */
#define RX_DRVINFO_LEN	32
#define RX_DRVINFO_SIGQ	0x50
#define RX_DRVINFO_CCK_AGC	0x00	/* lan_idx 0, vga_idx 0 -> +16 dBm */
#define R_FW_START	0x1000	/* START_ADDRESS in efuse.c */

/* MCUFWDL bits. */
#define MCUFWDL_ENABLE		BIT(0)
#define MCUFWDL_RDY		BIT(1)
#define FWDL_CHKSUM_RPT		BIT(2)
#define WINTINI_RDY		BIT(6)

/* IMR/ISR bits (reg.h:543-575). */
#define IMR_ROK			BIT(0)
#define IMR_RDU			BIT(1)
#define IMR_VODOK		BIT(2)
#define IMR_VIDOK		BIT(3)
#define IMR_BEDOK		BIT(4)
#define IMR_BKDOK		BIT(5)
#define IMR_MGNTDOK		BIT(6)
#define IMR_HIGHDOK		BIT(7)
#define IMR_TBDOK		BIT(25)

/*
 * hw_queue indices are pci.h:27-34 (BK=0, BE=1, VI=2, VO=3, BCN=4, TXCMD=5,
 * MGNT=6, HIGH=7); rtl8723be has no TXCMD ring (reg.h:168 maps it to 0x0000).
 */
static const uint32_t sim_desa_of[8] = {
	R_BKQ_DESA,	/* 0 BK_QUEUE   */
	R_BEQ_DESA,	/* 1 BE_QUEUE   */
	R_VIQ_DESA,	/* 2 VI_QUEUE   */
	R_VOQ_DESA,	/* 3 VO_QUEUE   */
	R_BCNQ_DESA,	/* 4 BEACON     */
	0x0000,		/* 5 TXCMD (not implemented on 8723be) */
	R_MGQ_DESA,	/* 6 MGNT_QUEUE */
	R_HQ_DESA,	/* 7 HIGH_QUEUE */
};

/* per-queue "DMA OK" interrupt bit (reg.h:543-575). */
static const uint32_t sim_tx_ok_bit[8] = {
	IMR_BKDOK,	/* 0 BK   -> BIT(5) */
	IMR_BEDOK,	/* 1 BE   -> BIT(4) */
	IMR_VIDOK,	/* 2 VI   -> BIT(3) */
	IMR_VODOK,	/* 3 VO   -> BIT(2) */
	IMR_TBDOK,	/* 4 BCN  -> BIT(25) */
	0,		/* 5 TXCMD */
	IMR_MGNTDOK,	/* 6 MGNT -> BIT(6) */
	IMR_HIGHDOK,	/* 7 HIGH -> BIT(7) */
};

/* Ring depths from pci.c _rtl_pci_init_trx_var(): RT_TXDESC_NUM (128),
 * RT_TXDESC_NUM_BE_QUEUE (256) and 2 for the beacon queue. */
static const uint32_t sim_txq_entries[8] = {
	128, 256, 128, 128, 2, 128, 128, 128,
};

/* ---- the synthetic AP -------------------------------------------------- */
#define AP_SSID		"SIM_RTL8723BE"
#define AP_CHANNEL	6
#define AP_BEACON_INT	100		/* TU */
#define AP_CAPAB	0x0421		/* ESS | ShortPreamble | ShortSlot */
#define AP_BEACON_MS	10		/* injection period, see timer */
#define AP_FRAME_MAX	2200

static const uint8_t ap_bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };

struct RTL8723BESimState {
	PCIDevice parent_obj;

	MemoryRegion mmio;
	MemoryRegion io;
	uint8_t regs[SIM_BAR2_SIZE];

	uint8_t efuse[SIM_EFUSE_LEN];
	uint8_t llt[256];
	uint8_t fw_page[SIM_FW_PAGES][SIM_FW_PAGE];
	bool fw_touched[SIM_FW_PAGES];
	uint32_t fw_bytes;

	/* --- DMA rings ---------------------------------------------------- */
	uint32_t txq_base[8];
	uint32_t txq_idx[8];
	uint32_t rx_base;
	uint32_t rx_idx;
	uint32_t rf_chnl;	/* channel taken from the RF_CHNLBW write */
	uint32_t rf_reg[256];	/* per-offset RF register image (3-wire) */
	uint32_t lssi_addr;	/* address latched by the LSSI read setup */
	uint64_t tx_kicks;
	uint64_t tx_frames;
	uint64_t tx_completed;
	uint64_t rx_injected;
	uint64_t rx_rearmed;	/* descriptors the driver handed back */
	uint64_t hisr_reads;
	uint64_t irqs;
	uint64_t acks;		/* HISR write-1-to-clear events */
	QEMUTimer *beacon_timer;
	uint64_t tsf;		/* synthetic TSF in microseconds */
	uint32_t seq;		/* sequence counter for frames we emit */

	/* --- AP state ----------------------------------------------------- */
	bool sta_associated;
	uint8_t sta_mac[6];

	/* personas */
	bool fw_broken;
	bool no_efuse;
	bool efuse_blank;
	bool late_irq;
	bool ring_overflow;
	bool rx_burst;			/* hard "no free descriptor" persona */
	bool rx_burst_done;
	bool late_frame;		/* frame left in the ring, no IRQ */
	bool late_frame_done;
	bool deaf_rssi;			/* aggregate pwdb unusable, AGC valid */
	int64_t himr_since_ms;		/* when HIMR last became non-zero */
	QEMUTimer *late_irq_timer;

	uint64_t efuse_reads;
	uint64_t reg_writes;
};

static void sim_tx_kick(RTL8723BESimState *s, uint16_t bits);
static void sim_set_hisr(RTL8723BESimState *s, uint32_t bits);
static bool sim_rx_inject(RTL8723BESimState *s, const uint8_t *frame,
    unsigned len);

/* --- AP description (shared frame builders live in rtl8723be_frames.h) -- */
static const uint8_t ap_rates[] = { 0x82, 0x84, 0x8b, 0x96,
				    0x0c, 0x12, 0x18, 0x24 };
static const struct ap_desc ap = {
	.bssid = ap_bssid,
	.ssid = AP_SSID,
	.channel = AP_CHANNEL,
	.bintval = AP_BEACON_INT,
	.capab = AP_CAPAB,
	.rates = ap_rates,
	.nrates = sizeof(ap_rates),
};

/* --- little-endian helpers over the flat register file ------------------- */
static uint64_t
sim_reg_read(RTL8723BESimState *s, hwaddr addr, unsigned size)
{
	uint64_t v = 0;
	unsigned i;

	if (addr + size > SIM_BAR2_SIZE)
		return (~0ULL);

	/*
	 * RF 3-wire readback: rtl8723_phy_rf_serial_read() latches an address
	 * through HSSIPARAMETER2 and reads LSSIREADBACK.  Return the value the
	 * driver last wrote to that RF register (rf_reg[]), masked exactly as
	 * BLSSIREADBACKDATA (0xfffff) does.
	 */
	if (addr == R_RF_LSSI_READBACK && size == 4)
		return (s->rf_reg[s->lssi_addr] & 0xfffffu);

	for (i = 0; i < size; i++)
		v |= (uint64_t)s->regs[addr + i] << (8 * i);
	return v;
}

static void
sim_reg_write(RTL8723BESimState *s, hwaddr addr, uint64_t val, unsigned size)
{
	unsigned i;

	if (addr + size > SIM_BAR2_SIZE)
		return;

	for (i = 0; i < size; i++)
		s->regs[addr + i] = (uint8_t)(val >> (8 * i));
}

/* --- EFUSE window: CTRL+1/CTRL+2 carry the address, CTRL+3 bit7 = done --- */
static void
sim_efuse_write(RTL8723BESimState *s, hwaddr addr, uint8_t val)
{
	uint8_t off = (uint8_t)(addr - R_EFUSE_CTRL);

	if (off == 3 && !(val & 0x80)) {
		uint16_t a;

		a = (uint16_t)(s->regs[R_EFUSE_CTRL + 1] |
		    ((s->regs[R_EFUSE_CTRL + 2] & 0x03) << 8));
		s->regs[R_EFUSE_CTRL] = (a < SIM_EFUSE_LEN) ? s->efuse[a] : 0xff;
		s->efuse_reads++;
		trace_rtl8723be_sim_efuse_read(a, s->regs[R_EFUSE_CTRL]);
		s->regs[R_EFUSE_CTRL + 3] = val | 0x80;
		return;
	}
	s->regs[addr] = val;
}

/* --- 8051 firmware download state machine -------------------------------- */
static void
sim_mcufwdl_byte_write(RTL8723BESimState *s, uint8_t val)
{
	uint8_t old = s->regs[R_MCUFWDL];

	/* 0->1 on MCUFWDL_ENABLE starts a new download: reset the counters. */
	if (!(old & MCUFWDL_ENABLE) && (val & MCUFWDL_ENABLE)) {
		s->fw_bytes = 0;
		memset(s->fw_touched, 0, sizeof(s->fw_touched));
	}
	/* enable -> disable: the "8051" acknowledges the image */
	if ((old & MCUFWDL_ENABLE) && !(val & MCUFWDL_ENABLE)) {
		if (!s->fw_broken && s->fw_bytes > 0)
			val |= FWDL_CHKSUM_RPT;
		else
			val &= ~FWDL_CHKSUM_RPT;
		trace_rtl8723be_sim_fw_done(s->fw_bytes,
		    !!(val & FWDL_CHKSUM_RPT));
	}
	s->regs[R_MCUFWDL] = val;
}

static uint64_t
sim_mmio_read(void *opaque, hwaddr addr, unsigned size)
{
	RTL8723BESimState *s = opaque;
	uint64_t v;

	v = sim_reg_read(s, addr, size);

	/*
	 * Reading HISR is the decisive evidence that the driver's ISR body
	 * runs (as opposed to the PCI line merely being asserted).
	 */
	if (addr == R_HISR && size == 4) {
		s->hisr_reads++;
		trace_rtl8723be_sim_hisr_read((uint32_t)v,
		    (uint32_t)sim_reg_read(s, R_HIMR, 4));
	}
	return v;
}

static void
sim_mmio_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
	RTL8723BESimState *s = opaque;
	unsigned i;
	uint8_t page;

	s->reg_writes++;
	/*
	 * Golden-trace hook (T5): every register access in order.  Enabled by
	 * its own trace prefix (rtl8723be_simreg_*) so normal runs stay small.
	 */
	trace_rtl8723be_simreg_write((uint32_t)addr, (uint32_t)val,
	    (uint32_t)size);

	/*
	 * RF 3-wire write port (RFPGA0_XA_LSSIPARAMETER, reg.h).  A write
	 * carries addr<<20 | data, so the RF register 0x18 (RF_CHNLBW) is
	 * the channel the radio is actually tuned to.  Track it: RX
	 * injection is gated on it, which is what makes a scan test real.
	 */
	if (addr == R_RF_LSSI_WRITE && size == 4) {
		uint32_t v = (uint32_t)val;
		uint32_t rfaddr = (v >> 20) & 0xff;
		uint32_t ch = v & 0xff;

		/*
		 * Keep an RF register image so a 3-wire READ can return what
		 * the driver wrote.  Without it rtl_get_rfreg() always read 0
		 * and the channel readback diagnostic could never be tested
		 * (Phase 7 could only observe it on the laptop).
		 */
		s->rf_reg[rfaddr] = v & 0xfffffu;
		if (rfaddr == 0x18 && ch != 0 && ch != s->rf_chnl) {
			s->rf_chnl = ch;
			trace_rtl8723be_sim_rf_chnl(ch, v);
		}
		sim_reg_write(s, addr, val, size);
		return;
	}

	/*
	 * RF 3-wire read setup: rtl8723_phy_rf_serial_read() writes the target
	 * address into HSSIPARAMETER2 as (offset << 23) | BLSSIREADEDGE, then
	 * reads LSSIREADBACK.  Latch the address; the data comes from
	 * rf_reg[].
	 */
	if (addr == R_RF_LSSI_SETUP && size == 4 && ((uint32_t)val & 0x80000000u)) {
		s->lssi_addr = ((uint32_t)val >> 23) & 0xff;
		sim_reg_write(s, addr, val, size);
		return;
	}

	/* Firmware payload window: byte writes land in the selected page. */
	if (addr >= R_FW_START && addr < R_FW_START + SIM_FW_PAGES * SIM_FW_PAGE) {
		page = s->regs[R_MCUFWDL + 2] & 0x07;
		for (i = 0; i < size; i++) {
			hwaddr off = addr + i - R_FW_START;

			if (off < SIM_FW_PAGE) {
				s->fw_page[page][off] = (uint8_t)(val >> (8 * i));
				s->fw_touched[page] = true;
				s->fw_bytes++;
			}
		}
		sim_reg_write(s, addr, val, size);
		return;
	}

	/* EFUSE control window (byte access only in the driver). */
	if (addr >= R_EFUSE_CTRL && addr < R_EFUSE_CTRL + 4 && size == 1) {
		sim_efuse_write(s, addr, (uint8_t)val);
		return;
	}

	/*
	 * APS_FSMCO (0x0004..0x0007) power handshake.
	 * pwrseq.h:65-67: "wait till 0x04[17] = 1  power ready" (poll byte
	 * 0x06, mask BIT(1)).  Real silicon raises it once LDO/PLL are up;
	 * here it is raised on any APS_FSMCO write and dropped on HWPDN.
	 */
	if (addr >= R_APS_FSMCO && addr < R_APS_FSMCO + 4) {
		sim_reg_write(s, addr, val, size);
		s->regs[R_APS_FSMCO + 1] &= ~0x03;	/* self-clearing bits */
		if (s->regs[R_APS_FSMCO] != 0 || s->regs[R_APS_FSMCO + 1] != 0)
			s->regs[R_APS_FSMCO + 2] |= 0x02;	/* power ready */
		if (s->regs[R_APS_FSMCO + 1] & 0x80)
			s->regs[R_APS_FSMCO + 2] &= ~0x02;	/* HWPDN */
		return;
	}

	/* LLT table: op in bits 31:30, address in 15:8, data in 7:0
	 * (hw.c:711-735, reg.h:1013-1020); the model completes instantly. */
	if (addr == R_LLT_INIT && size == 4) {
		uint32_t v = (uint32_t)val;
		uint32_t op = (v >> 30) & 0x3;
		uint32_t laddr = (v >> 8) & 0xff;

		if (op == 1) {
			s->llt[laddr] = (uint8_t)(v & 0xff);
			v &= ~(0x3u << 30);
		} else if (op == 2) {
			v = (v & ~0xffu) | s->llt[laddr];
			v &= ~(0x3u << 30);
		}
		sim_reg_write(s, addr, v, size);
		return;
	}

	/* HIMR / HIMRE: the driver's interrupt mask. */
	if (addr >= R_HIMR && addr < R_HISR) {
		sim_reg_write(s, addr, val, size);
		/*
		 * Masking a source drops the line, exactly like silicon: HIMR
		 * gates the PCIe interrupt.  Without this a status bit that was
		 * raised just before the driver masked everything keeps the
		 * level-triggered INTx asserted forever -- the ISR then returns
		 * at `irq_enabled == 0` without acking it (pci.c:867), and the
		 * driver's synchronize_irq() never drains (reproduced on the
		 * RTLDEBUG kernel: kldunload stuck in _intr_drain forever).
		 */
		if (!msi_enabled(PCI_DEVICE(s)) &&
		    (sim_reg_read(s, R_HISR, 4) & sim_reg_read(s, R_HIMR, 4)) == 0)
			pci_irq_deassert(PCI_DEVICE(s));
		trace_rtl8723be_sim_himr((uint32_t)sim_reg_read(s, R_HIMR, 4));
		if (sim_reg_read(s, R_HIMR, 4) != 0 &&
		    s->himr_since_ms == 0)
			s->himr_since_ms = qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL);
		/*
		 * late-irq persona: one more interrupt is posted shortly after
		 * the driver masks everything (a PCIe device can have one in
		 * flight).  The ISR has to notice irq_enabled == 0.
		 */
		if (s->late_irq && sim_reg_read(s, R_HIMR, 4) == 0)
			timer_mod(s->late_irq_timer,
			    qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + 50);
		/*
		 * late-frame persona: the device finishes a DMA into the RX
		 * ring in the window between the driver's last ROK interrupt
		 * and its HIMR=0 write.  The descriptor is filled (OWN=0) but
		 * no interrupt is ever raised for it, so only a driver that
		 * actively drains the ring before teardown will ever see it.
		 */
		if (s->late_frame && !s->late_frame_done &&
		    sim_reg_read(s, R_HIMR, 4) == 0 && s->rx_base != 0 &&
		    s->himr_since_ms != 0 &&
		    qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) - s->himr_since_ms > 2000) {
			uint8_t frame[AP_FRAME_MAX];
			unsigned len;

			s->late_frame_done = true;
			s->tsf += (uint64_t)AP_BEACON_MS * 1000;
			len = ap_build_beacon(frame, sizeof(frame), &ap, false,
			    s->tsf);
			if (len != 0) {
				bool ok = sim_rx_inject(s, frame, len);

				trace_rtl8723be_sim_late_frame(ok ? 1 : 0);
			}
		}
		return;
	}
	if (addr >= R_HIMRE && addr < R_HIMRE + 4) {
		sim_reg_write(s, addr, val, size);
		return;
	}

	/* HISR / HISRE are write-1-to-clear. */
	if (addr >= R_HISR && addr < R_HISR + 4) {
		uint32_t before = (uint32_t)sim_reg_read(s, R_HISR, 4);

		s->acks++;
		trace_rtl8723be_sim_hisr_ack((uint32_t)val, before);
		for (i = 0; i < size; i++)
			s->regs[addr + i] &= ~(uint8_t)(val >> (8 * i));
		if (sim_reg_read(s, R_HISR, 4) == 0 && !msi_enabled(PCI_DEVICE(s)))
			pci_irq_deassert(PCI_DEVICE(s));
		return;
	}
	if (addr >= R_HISRE && addr < R_HISRE + 4) {
		for (i = 0; i < size; i++)
			s->regs[addr + i] &= ~(uint8_t)(val >> (8 * i));
		return;
	}

	/* Ring base registers (dword writes). */
	if (size == 4 && (addr & 7) == 0 && addr >= R_BCNQ_DESA &&
	    addr <= R_RX_DESA) {
		unsigned q;

		sim_reg_write(s, addr, val, size);
		if (addr == R_RX_DESA) {
			s->rx_base = (uint32_t)val;
			s->rx_idx = 0;
			trace_rtl8723be_sim_ring("rx", s->rx_base);
		} else {
			for (q = 0; q < 8; q++) {
				if (sim_desa_of[q] != addr)
					continue;
				s->txq_base[q] = (uint32_t)val;
				s->txq_idx[q] = 0;
				trace_rtl8723be_sim_ring("tx", s->txq_base[q]);
				break;
			}
		}
		return;
	}

	/* TX kick: bit N starts queue N (trx.c:734-743). */
	if (addr == R_PCIE_CTRL && (size == 2 || size == 4)) {
		sim_tx_kick(s, (uint16_t)val);
		memset(&s->regs[R_PCIE_CTRL], 0, 4);	/* write-1-to-start */
		return;
	}

	/* MCUFWDL: per-byte so the enable->disable edge is visible. */
	if (addr >= R_MCUFWDL && addr < R_MCUFWDL + 4) {
		for (i = 0; i < size; i++) {
			hwaddr a = addr + i;
			uint8_t b = (uint8_t)(val >> (8 * i));

			if (a == R_MCUFWDL)
				sim_mcufwdl_byte_write(s, b);
			else
				s->regs[a] = b;
		}
		if (!s->fw_broken && (s->regs[R_MCUFWDL] & MCUFWDL_RDY) &&
		    !(s->regs[R_MCUFWDL] & WINTINI_RDY))
			s->regs[R_MCUFWDL] |= WINTINI_RDY;
		return;
	}

	sim_reg_write(s, addr, val, size);
}

static const MemoryRegionOps sim_mmio_ops = {
	.read = sim_mmio_read,
	.write = sim_mmio_write,
	.impl.min_access_size = 1,
	.impl.max_access_size = 4,
	.valid.min_access_size = 1,
	.valid.max_access_size = 4,
	.endianness = DEVICE_LITTLE_ENDIAN,
};

/* --- EFUSE content --------------------------------------------------------
 * The image (and the format rules, including why there is no per-packet
 * terminator) lives in rtl8723be_efuse_image.h so that tests/unit/test_efuse.c
 * parses exactly the bytes the model hands to the driver.
 */
static void
sim_efuse_build(RTL8723BESimState *s)
{
	if (s->efuse_blank) {
		memset(s->efuse, 0xff, SIM_EFUSE_LEN);	/* walk stops at 0xFF */
		return;
	}
	efuse_img_build(s->efuse, SIM_EFUSE_LEN);
}

/* --- RX injection --------------------------------------------------------- */
/*
 * rtlwifi's own-bit semantics (pci.c:1661, _rtl_pci_init_one_rxdesc): the
 * DRIVER sets OWN=1 to hand a buffer to the device, and the device clears it
 * when the frame is in place.  So a free slot is OWN==1, a filled one OWN==0.
 *
 * Layout is the real 8723BE one (Phase 7): a 32-byte driver-info header,
 * then the 802.11 frame, then the 4-byte FCS, and PKT_LEN counts only the
 * frame + FCS (drvinfo_size = 4 units).  The laptop proved the exclusive
 * definition by reporting pkt_len=30 with drv_info_size=32; Linux's
 * rtl8192cu _rtl_rx_process() asserts the same relation.
 */
static bool
sim_rx_inject(RTL8723BESimState *s, const uint8_t *frame, unsigned len)
{
	PCIDevice *dev = PCI_DEVICE(s);
	unsigned tries;

	if (s->rx_base == 0 || len == 0 ||
	    len + RX_DRVINFO_LEN + 4 > 0x3fff)
		return false;

	/*
	 * A real radio only hears an AP while it is tuned to that AP's
	 * channel.  Until Phase 7 the model injected beacons regardless of
	 * RF_CHNLBW, so a driver that never left channel 1 still "scanned"
	 * successfully here while the laptop saw exactly one AP (the one on
	 * channel 1).  Gate every injection on the channel the driver
	 * programmed into RF_CHNLBW (decoded in sim_mmio_write); a scan now
	 * has to reach AP_CHANNEL to find the AP at all.
	 */
	if (s->rf_chnl != AP_CHANNEL)
		return false;

	/*
	 * ring-overflow persona: a SPURIOUS descriptor-unavailable report.
	 *
	 * This is deliberately the *weak* variant: it raises IMR_RDU while
	 * still delivering the frame, so it exercises the driver's error path
	 * but never leaves the ring genuinely full.  The honest "no free
	 * descriptor" case is the separate rx-burst persona (see
	 * sim_rx_beacon_timer), which fills every free descriptor first.
	 */
	if (s->ring_overflow && (s->rx_injected % 17) == 16) {
		/*
		 * Spurious "descriptor unavailable": raise IMR_RDU so the driver
		 * takes its error path (pci.c:973 re-enters the RX handler), but
		 * still deliver the frame -- the point of the persona is that the
		 * stack recovers, not that it loses data.
		 */
		sim_set_hisr(s, IMR_RDU);
	}

	for (tries = 0; tries < RX_RING_MAX; tries++) {
		unsigned idx = (s->rx_idx + tries) % RX_RING_MAX;
		hwaddr slot = s->rx_base + (hwaddr)idx * RX_SLOT;
		uint32_t d0, addr, d0le;

		pci_dma_read(dev, slot, &d0, 4);
		d0 = le32_to_cpu(d0);
		if (!(d0 & (1u << 31))) {
			if (tries == 0)
				s->rx_rearmed++;
			continue;	/* already filled, not free */
		}
		pci_dma_read(dev, slot + RX_BUFF_OFF, &addr, 4);
		addr = le32_to_cpu(addr);
		if (addr == 0)
			continue;

		{
			uint8_t buf[RX_DRVINFO_LEN + AP_FRAME_MAX + 4];
			uint32_t fcs;

			memset(buf, 0, RX_DRVINFO_LEN);
			if (s->deaf_rssi) {
				/*
				 * "deaf-rssi" persona: the TEST_AP failure of
				 * 2026-12-01.  The aggregate pwdb byte
				 * decoded to ((8 >> 1) & 0x7f) - 110 =
				 * -106 dBm -- the driver then published
				 * -96 dBm, net80211 stored 0 dB above the
				 * noise floor and MATCH_RSSI rejected the
				 * BSS, so the station scanned forever and
				 * never sent an Auth frame.  The per-path
				 * AGC in the SAME report says gain 35 ->
				 * -40 dBm, which is what a one-metre AP
				 * looks like.
				 */
				buf[0] = 32;	/* path A AGC gain -> -46 dBm */
				buf[1] = 0;	/* path B: not populated */
				buf[4] = 8;	/* bogus aggregate pwdb */
				buf[5] = 0;
			} else {
				buf[4] = RX_DRVINFO_SIGQ;
				buf[5] = RX_DRVINFO_CCK_AGC;
			}
			memcpy(buf + RX_DRVINFO_LEN, frame, len);
			fcs = wlan_fcs(frame, len);
			buf[RX_DRVINFO_LEN + len + 0] = (uint8_t)(fcs & 0xff);
			buf[RX_DRVINFO_LEN + len + 1] = (uint8_t)((fcs >> 8) & 0xff);
			buf[RX_DRVINFO_LEN + len + 2] = (uint8_t)((fcs >> 16) & 0xff);
			buf[RX_DRVINFO_LEN + len + 3] = (uint8_t)((fcs >> 24) & 0xff);
			pci_dma_write(dev, addr, buf, RX_DRVINFO_LEN + len + 4);
		}
		/*
		 * Real 8723BE layout: PKT_LEN is the 802.11 frame plus its
		 * 4-byte FCS and does NOT include the driver-info header
		 * (proven by Linux's rtl8192cu _rtl_rx_process() assertion
		 * skb_len >= pkt_len + RX_DESC_SIZE + drvinfo_len and by the
		 * laptop's own pkt_len=30 with drv_info_size=32).
		 */
		d0 = (d0 & ~0x3fffu) | ((len + 4) & 0x3fffu);
		d0 &= ~(0xffu << 16);
		d0 |= (4u << 16);	/* drvinfo_size = 4 units (32 bytes) */
		d0 |= (1u << 26);	/* phystatus valid */
		d0 &= ~(1u << 31);	/* hand it back (OWN=0) */

		if (s->deaf_rssi) {
			/*
			 * dword 3 bits 6:0 are rxmcs.  With 0 the driver
			 * classifies the frame as CCK and reads the CCK AGC
			 * byte instead of the aggregate OFDM pwdb -- the
			 * TEST_AP symptom is an *OFDM* report, so mark the frame
			 * as legacy OFDM 6 Mbit/s (rate index 4).
			 *
			 * This MUST land before OWN is cleared below: the
			 * driver polls OWN and processes the descriptor as
			 * soon as it sees 0, so a later write races with it
			 * (observed: every frame still classified as CCK).
			 */
			uint32_t d3le = cpu_to_le32(4u);

			pci_dma_write(dev, slot + 12, &d3le, 4);
		}

		d0le = cpu_to_le32(d0);
		pci_dma_write(dev, slot, &d0le, 4);

		s->rx_idx = (idx + 1) % RX_RING_MAX;
		s->rx_injected++;
		trace_rtl8723be_sim_rx_desc(idx, d0, addr,
		    RX_DRVINFO_LEN + len + 4);
		sim_set_hisr(s, IMR_ROK);
		return true;
	}
	return false;
}

static void
ap_send_data(RTL8723BESimState *s, const uint8_t *sta, bool qos, uint8_t tid,
    uint16_t ethertype, const uint8_t *payload, unsigned plen)
{
	uint8_t buf[AP_FRAME_MAX];
	unsigned n;

	n = ap_build_data(buf, sizeof(buf), ap_bssid, sta, s->seq++, qos, tid,
	    ethertype, payload, plen);
	if (n == 0)
		return;
	trace_rtl8723be_sim_ap_tx(ethertype, n);
	sim_rx_inject(s, buf, n);
}

/* ARP: answer every request with our own MAC. */
/*
 * The AP owns exactly one address.  Answering every target (which is what
 * this used to do) makes an ARP probe for 10.0.0.2 look like a conflict
 * ("02:11:22:33:44:55 is using my IP address 10.0.0.2 on wlan0!") and
 * breaks dhclient.
 */
static const uint8_t ap_ip[4] = { 10, 0, 0, 1 };

static void
ap_handle_arp(RTL8723BESimState *s, const uint8_t *sta, bool qos, uint8_t tid,
    const uint8_t *p, unsigned len)
{
	uint8_t reply[28];
	uint16_t oper;

	if (len < 28)
		return;
	oper = (uint16_t)((p[6] << 8) | p[7]);
	if (oper != 1)				/* only requests */
		return;
	if (memcmp(p + 24, ap_ip, 4) != 0)	/* not for us */
		return;
	ap_build_arp_reply(reply, p, len, ap_bssid);
	trace_rtl8723be_sim_arp(*(const uint32_t *)(p + 24));
	ap_send_data(s, sta, qos, tid, WLAN_ETHERTYPE_ARP, reply,
	    sizeof(reply));
}

/* IPv4 + ICMP echo: turn a request into a reply. */
static void
ap_handle_ip(RTL8723BESimState *s, const uint8_t *sta, bool qos, uint8_t tid,
    const uint8_t *p, unsigned len)
{
	uint8_t buf[AP_FRAME_MAX];
	unsigned n;

	if (len < 20 || memcmp(p + 16, ap_ip, 4) != 0)	/* not for us */
		return;
	n = ap_build_icmp_reply(buf, sizeof(buf), p, len);
	if (n == 0)
		return;
	trace_rtl8723be_sim_icmp(n);
	ap_send_data(s, sta, qos, tid, WLAN_ETHERTYPE_IP, buf, n);
}

static void
ap_handle_mgmt(RTL8723BESimState *s, unsigned subtype, const uint8_t *sa,
    const uint8_t *body, unsigned blen)
{
	uint8_t rsp[128];
	unsigned n = 0;
	uint16_t alg;

	switch (subtype) {
	case 0x04: {			/* probe request -> probe response */
		uint8_t frame[AP_FRAME_MAX];
		unsigned flen = ap_build_beacon(frame, sizeof(frame), &ap, true,
		    s->tsf);

		if (flen != 0)
			sim_rx_inject(s, frame, flen);
		break;
	}
	case 0x0b:			/* authentication */
		if (blen < 6)
			break;
		alg = (uint16_t)(body[0] | (body[1] << 8));
		n = ap_build_auth_rsp(rsp, sizeof(rsp), ap_bssid, sa, s->seq++,
		    alg);
		if (n != 0) {
			trace_rtl8723be_sim_ap_mgmt(subtype, n);
			sim_rx_inject(s, rsp, n);
		}
		break;
	case 0x00: {			/* association request */
		n = ap_build_assoc_rsp(rsp, sizeof(rsp), ap_bssid, sa, s->seq++,
		    AP_CAPAB, 1, ap_rates, 4);
		if (n != 0) {
			trace_rtl8723be_sim_ap_mgmt(subtype, n);
			sim_rx_inject(s, rsp, n);
		}
		memcpy(s->sta_mac, sa, 6);
		s->sta_associated = true;
		break;
	}
	case 0x0a:			/* disassociation */
	case 0x0c:			/* deauthentication */
		s->sta_associated = false;
		break;
	default:
		break;
	}
}

/*
 * Hardware acknowledges every unicast frame at the PHY level, associated or
 * not.  Those ACKs are 10 bytes on the wire and land in the RX ring as
 * pkt_len=14 (with FCS) + a 32-byte driver-info header -- the shortest real
 * frame this driver ever sees, and exactly the class the laptop dropped with
 * "short RX frame: len=30 pull=32".  Without them the model never exercises
 * the short-frame path at all.
 */
static void
ap_send_ack(RTL8723BESimState *s, const uint8_t *dst)
{
	uint8_t ack[10];

	memset(ack, 0, sizeof(ack));
	ack[0] = 0xd4;		/* control, ACK */
	ack[1] = 0x00;
	memcpy(ack + 4, dst, 6);	/* addr1 = receiver */
	(void)sim_rx_inject(s, ack, sizeof(ack));
}

static void
ap_handle_tx(RTL8723BESimState *s, unsigned q, const uint8_t *f, unsigned len)
{
	uint16_t fc;
	unsigned type, subtype, hl;
	const uint8_t *a1, *a2;
	bool qos;
	uint8_t tid = 0;

	if (len < 24)
		return;
	fc = (uint16_t)(f[0] | (f[1] << 8));
	type = (fc >> 2) & 0x3;
	subtype = (fc >> 4) & 0xf;
	hl = wlan_hdr_len(fc);
	if (len < hl)
		return;
	a1 = f + 4;
	a2 = f + 10;
	qos = (type == 2 && (subtype & 0x8) != 0);
	if (qos)
		tid = f[hl - 2] & 0x0f;

	trace_rtl8723be_sim_tx_frame(q, fc, len);

	if (type == 0) {
		ap_handle_mgmt(s, subtype, a2, f + hl, len - hl);
	} else if (type == 2 && len >= hl + 8) {
		const uint8_t *llc = f + hl;
		uint16_t ethertype;

		/*
		 * A real AP does not exchange data with a station it has not
		 * associated.  Without this an unassociated (or wrongly
		 * associated) driver still saw its pings answered, which hid
		 * exactly the failure the hardware run showed.
		 */
		if (!s->sta_associated)
			return;
		if (llc[0] != 0xaa || llc[1] != 0xaa || llc[2] != 0x03)
			return;
		ethertype = (uint16_t)((llc[6] << 8) | llc[7]);
		if (ethertype == 0x0806)
			ap_handle_arp(s, a2, qos, tid, llc + 8, len - hl - 8);
		else if (ethertype == 0x0800)
			ap_handle_ip(s, a2, qos, tid, llc + 8, len - hl - 8);
	}
	/* Unicast to us?  The radio acknowledges it; inject that ACK. */
	if (memcmp(a1, ap_bssid, 6) == 0)
		ap_send_ack(s, a2);
}

/* --- TX ring walk --------------------------------------------------------- */
/*
 * On a kick (trx.c:734-743 writes BIT(hw_queue) to REG_PCIE_CTRL_REG) walk the
 * queue from our read pointer and consume every descriptor the driver owns
 * (OWN=1).  Completion = clear OWN and raise the queue's DMA-OK bit, which is
 * exactly what _rtl_pci_tx_isr() waits for (is_tx_desc_closed(), trx.c:717).
 */
static void
sim_tx_kick(RTL8723BESimState *s, uint16_t bits)
{
	PCIDevice *dev = PCI_DEVICE(s);
	unsigned q;

	s->tx_kicks++;
	for (q = 0; q < 8; q++) {
		uint32_t base, entries;
		unsigned n;

		if (!(bits & (1u << q)))
			continue;
		base = s->txq_base[q];
		if (base == 0)
			continue;
		entries = sim_txq_entries[q];

		for (n = 0; n < 64 && n < entries; n++) {
			hwaddr slot = base + (hwaddr)s->txq_idx[q] * TX_SLOT;
			uint8_t frame[AP_FRAME_MAX];
			uint32_t d0, addr, d0le, flen;

			pci_dma_read(dev, slot, &d0, 4);
			d0 = le32_to_cpu(d0);
			if (!(d0 & (1u << 31)))
				break;		/* nothing (more) queued */
			pci_dma_read(dev, slot + TX_TXBUFF_OFF, &addr, 4);
			addr = le32_to_cpu(addr);
			flen = d0 & 0xffff;

			if (addr != 0 && flen >= 24 && flen <= sizeof(frame)) {
				pci_dma_read(dev, addr, frame, flen);
				s->tx_frames++;
				ap_handle_tx(s, q, frame, flen);
			}

			d0 &= ~(1u << 31);	/* device consumed it */
			d0le = cpu_to_le32(d0);
			pci_dma_write(dev, slot, &d0le, 4);
			s->txq_idx[q] = (s->txq_idx[q] + 1) % entries;
			s->tx_completed++;
			if (sim_tx_ok_bit[q] != 0)
				sim_set_hisr(s, sim_tx_ok_bit[q]);
		}
	}
}

/* --- interrupt plumbing --------------------------------------------------- */
static void
sim_raise_irq(RTL8723BESimState *s)
{
	PCIDevice *dev = PCI_DEVICE(s);

	s->irqs++;
	if (msi_enabled(dev))
		msi_notify(dev, 0);
	else
		pci_irq_assert(dev);
}

/*
 * Record interrupt status and, only if the driver left the corresponding bit
 * unmasked in REG_HIMR, raise the line.
 *
 * HIMR is a real mask: on silicon a masked condition sets HISR but never
 * asserts the PCIe interrupt.  The model used to assert unconditionally, so a
 * level-triggered INTx stayed asserted for as long as beacons kept arriving
 * after rtl8723be_disable_interrupt() wrote HIMR=0 -- and _rtl_pci_interrupt()
 * returns immediately when irq_enabled == 0 (pci.c:867) without acking HISR.
 * That is an interrupt storm: it starved the guest badly enough that
 * kldunload took minutes inside if_detach()->epoch_wait_preempt().
 */
static void
sim_set_hisr(RTL8723BESimState *s, uint32_t bits)
{
	uint32_t v, mask;

	v = (uint32_t)sim_reg_read(s, R_HISR, 4) | bits;
	sim_reg_write(s, R_HISR, v, 4);
	mask = (uint32_t)sim_reg_read(s, R_HIMR, 4);
	if ((v & mask) != 0)
		sim_raise_irq(s);
}

static void
sim_late_irq_timer(void *opaque)
{
	RTL8723BESimState *s = opaque;

	/* A posted interrupt that arrives after the driver masked everything. */
	sim_set_hisr(s, IMR_ROK);
}

/* --- periodic beacon ------------------------------------------------------ */
/*
 * A real device only writes into the RX ring while it is running: the driver
 * masks the interrupt (REG_HIMR = 0) and disables bus mastering before it
 * frees the rings.  The model has to do the same, otherwise it keeps DMAing
 * into memory the driver already returned to the allocator -- an INVARIANTS
 * kernel catches that as "Memory modified after free" in the *next*
 * lkpi_ic_vap_create(), far away from the actual writer (reproduced by T4 on
 * the RTLDEBUG kernel).
 */
static bool
sim_rx_allowed(RTL8723BESimState *s)
{
	PCIDevice *dev = PCI_DEVICE(s);

	if (sim_reg_read(s, R_HIMR, 4) == 0)
		return false;
	if ((pci_get_word(dev->config + PCI_COMMAND) & PCI_COMMAND_MEMORY) == 0)
		return false;
	return true;
}

static void
sim_rx_beacon_timer(void *opaque)
{
	RTL8723BESimState *s = opaque;
	uint8_t frame[AP_FRAME_MAX];
	unsigned len;

	s->tsf += (uint64_t)AP_BEACON_MS * 1000;

	if (s->rx_base != 0 && sim_rx_allowed(s)) {
		len = ap_build_beacon(frame, sizeof(frame), &ap, false, s->tsf);
		if (len != 0) {
			if (s->rx_burst && !s->rx_burst_done) {
				/*
				 * rx-burst persona: fill EVERY free RX
				 * descriptor in one shot, so the ring really
				 * has no free slot left -- this is the
				 * honest "descriptor unavailable" case, not
				 * a spurious RDU.  The driver has to walk
				 * the whole ring and re-arm it; once it
				 * does, injection resumes on the next tick.
				 */
				unsigned n = 0;

				while (n < RX_RING_MAX &&
				    sim_rx_inject(s, frame, len))
					n++;
				s->rx_burst_done = true;
				trace_rtl8723be_sim_rx_burst(n);
				if (n > 0)
					sim_set_hisr(s, IMR_RDU);
			} else {
				sim_rx_inject(s, frame, len);
			}
		}
	}
	timer_mod(s->beacon_timer,
	    qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + AP_BEACON_MS);
}

/* BAR0 (I/O) is not decoded by the driver's register path; absorb writes. */
static uint64_t
sim_io_read(void *opaque, hwaddr addr, unsigned size)
{
	return 0;
}

static void
sim_io_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
}

static const MemoryRegionOps sim_io_ops = {
	.read = sim_io_read,
	.write = sim_io_write,
	.impl.min_access_size = 1,
	.impl.max_access_size = 4,
	.valid.min_access_size = 1,
	.valid.max_access_size = 4,
	.endianness = DEVICE_LITTLE_ENDIAN,
};

static void
rtl8723be_sim_realize(PCIDevice *pdev, Error **errp)
{
	RTL8723BESimState *s = RTL8723BE_SIM(pdev);
	uint8_t *c = pdev->config;
	static const uint8_t zero_mac[6] = { 0 };

	pci_config_set_vendor_id(c, 0x10ec);	/* PCI_VENDOR_ID_REALTEK */
	pci_config_set_device_id(c, 0xb723);	/* RTL8723BE */
	pci_config_set_class(c, PCI_CLASS_NETWORK_OTHER);
	pci_config_set_revision(c, 0x00);
	c[PCI_HEADER_TYPE] = PCI_HEADER_TYPE_NORMAL;
	c[PCI_INTERRUPT_PIN] = 1;

	/*
	 * Program the MAC into the standard PCI config bytes too: the driver
	 * prefers EFUSE but the config space copy is what pciconf shows.
	 */
	memcpy(s->sta_mac, zero_mac, sizeof(s->sta_mac));

	memory_region_init_io(&s->mmio, OBJECT(s), &sim_mmio_ops, s,
	    "rtl8723be-sim-mmio", SIM_BAR2_SIZE);
	pci_register_bar(pdev, 2, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->mmio);

	memory_region_init_io(&s->io, OBJECT(s), &sim_io_ops, s,
	    "rtl8723be-sim-io", SIM_BAR0_SIZE);
	pci_register_bar(pdev, 0, PCI_BASE_ADDRESS_SPACE_IO, &s->io);

	/*
	 * Power-on register state the driver depends on:
	 *   0x00FC REG_SYS_CFG1 must report CHIP_8723B = BIT(1)|BIT(2),
	 *   0x000A REG_9346CR bit5 = "autoload OK", bit4 = 0 -> boot from EFUSE.
	 */
	memset(s->regs, 0, sizeof(s->regs));
	s->rf_chnl = 1;		/* power-on RF channel, before any write */
	sim_efuse_build(s);
	s->regs[R_SYS_CFG1] = 0x06;
	s->regs[R_9346CR] = s->no_efuse ? 0x00 : 0x20;

	/*
	 * APS_FSMCO[17] ("power ready", pwrseq.h:65-67) is asserted from
	 * power-on on real silicon: the card is powered by the slot before the
	 * driver runs.  The model starts "ready" and drops the bit only on an
	 * explicit HWPDN request.
	 */
	s->regs[R_APS_FSMCO + 2] |= 0x02;

	s->beacon_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, sim_rx_beacon_timer, s);
	timer_mod(s->beacon_timer,
	    qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + AP_BEACON_MS);
	s->late_irq_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, sim_late_irq_timer,
	    s);

	/* One MSI vector, matching the driver's msi=1 path. */
	if (msi_init(pdev, 0, 1, true, false, errp))
		return;
}

static const Property rtl8723be_sim_props[] = {
	DEFINE_PROP_BOOL("fw-broken", RTL8723BESimState, fw_broken, false),
	DEFINE_PROP_BOOL("no-efuse", RTL8723BESimState, no_efuse, false),
	DEFINE_PROP_BOOL("efuse-blank", RTL8723BESimState, efuse_blank, false),
	DEFINE_PROP_BOOL("late-irq", RTL8723BESimState, late_irq, false),
	DEFINE_PROP_BOOL("ring-overflow", RTL8723BESimState, ring_overflow,
	    false),
	DEFINE_PROP_BOOL("rx-burst", RTL8723BESimState, rx_burst, false),
	DEFINE_PROP_BOOL("late-frame", RTL8723BESimState, late_frame, false),
	DEFINE_PROP_BOOL("deaf-rssi", RTL8723BESimState, deaf_rssi, false),
};

static void
rtl8723be_sim_class_init(ObjectClass *klass, const void *data)
{
	PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);
	DeviceClass *dc = DEVICE_CLASS(klass);

	k->realize = rtl8723be_sim_realize;
	k->vendor_id = 0x10ec;
	k->device_id = 0xb723;
	k->class_id = PCI_CLASS_NETWORK_OTHER;
	dc->desc = "RTL8723BE 802.11n PCIe simulator";
	device_class_set_props(dc, rtl8723be_sim_props);
	set_bit(DEVICE_CATEGORY_NETWORK, dc->categories);
}

static const TypeInfo rtl8723be_sim_info = {
	.name = TYPE_RTL8723BE_SIM,
	.parent = TYPE_PCI_DEVICE,
	.instance_size = sizeof(RTL8723BESimState),
	.class_init = rtl8723be_sim_class_init,
	.interfaces = (InterfaceInfo[]) {
		{ INTERFACE_CONVENTIONAL_PCI_DEVICE },
		{ },
	},
};

static void
rtl8723be_sim_register_types(void)
{
	type_register_static(&rtl8723be_sim_info);
}

type_init(rtl8723be_sim_register_types)
