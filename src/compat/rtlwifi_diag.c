/*-
 * FreeBSD-only runtime diagnostics: sysctl plumbing.
 *
 * See rtlwifi_diag.h for the rationale.  Everything here is best-effort and
 * non-fatal: if the device's sysctl tree is missing (or any node cannot be
 * created) the counters still work and the driver keeps going.  A probe must
 * never fail because a diagnostic node could not be registered.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/sysctl.h>

#include <linux/types.h>
#include <linux/slab.h>

#include "rtlwifi_diag.h"

static void
rtlwifi_diag_zero(struct rtlwifi_diag *d)
{
	struct sysctl_ctx_list ctx;
	u32 debug;
	bool inited;
	int ant_sel, swenc, ips, fwlps, msi;

	ctx = d->ctx;
	inited = d->ctx_inited;
	debug = d->debug;
	/*
	 * The module-parameter snapshot describes the LOAD, not the run: a
	 * driver-unload/reload is the only thing that can change it, and
	 * `stats.reset=1` exists to zero the counters of a run.  Keep it, or
	 * every reset makes the driver look as if it ignored the kenv.
	 */
	ant_sel = d->modparam_ant_sel;
	swenc = d->modparam_swenc;
	ips = d->modparam_ips;
	fwlps = d->modparam_fwlps;
	msi = d->modparam_msi;
	memset(d, 0, sizeof(*d));
	d->rssi_min = RTLWIFI_RSSI_MIN_UNSET;
	d->rssi_max = RTLWIFI_RSSI_MAX_UNSET;
	d->ctx = ctx;
	d->ctx_inited = inited;
	d->debug = debug;
	d->modparam_ant_sel = ant_sel;
	d->modparam_swenc = swenc;
	d->modparam_ips = ips;
	d->modparam_fwlps = fwlps;
	d->modparam_msi = msi;
}

static int
rtlwifi_diag_reset(SYSCTL_HANDLER_ARGS)
{
	struct rtlwifi_diag *d = arg1;
	int err, one;

	one = 0;
	err = sysctl_handle_int(oidp, &one, 0, req);
	if (err == 0 && req->newptr != NULL && one != 0)
		rtlwifi_diag_zero(d);

	return (err);
}

#define	DIAG_U64(_n, _f, _d)						\
	SYSCTL_ADD_U64(ctx, SYSCTL_CHILDREN(st), OID_AUTO, _n,		\
	    CTLFLAG_RD, &d->_f, 0, _d)
#define	DIAG_U32(_n, _f, _d)						\
	SYSCTL_ADD_U32(ctx, SYSCTL_CHILDREN(st), OID_AUTO, _n,		\
	    CTLFLAG_RD, &d->_f, 0, _d)
#define	DIAG_I32(_n, _f, _d)						\
	SYSCTL_ADD_INT(ctx, SYSCTL_CHILDREN(st), OID_AUTO, _n,		\
	    CTLFLAG_RD, &d->_f, 0, _d)

/*
 * The module parameters are the ones linuxkpi's module_param bridge wrote
 * into THIS module's struct (compat.linuxkpi.<name>), not the kenv values the
 * user typed: a tunable that never reached the driver shows up here as the
 * compiled-in default.  That is the only end-to-end proof of the bridge.
 */
void
rtlwifi_diag_set_modparams(struct rtlwifi_diag *d, int ant_sel, int swenc,
    int ips, int fwlps, int msi)
{

	if (d == NULL)
		return;
	d->modparam_ant_sel = ant_sel;
	d->modparam_swenc = swenc;
	d->modparam_ips = ips;
	d->modparam_fwlps = fwlps;
	d->modparam_msi = msi;
}

struct rtlwifi_diag *
rtlwifi_diag_attach(device_t dev)
{
	struct rtlwifi_diag *d;
	struct sysctl_ctx_list *ctx;
	struct sysctl_oid *tree, *st;

	if (dev == NULL)
		return (NULL);

	d = kzalloc(sizeof(*d), GFP_KERNEL);
	if (d == NULL)
		return (NULL);
	d->rssi_min = RTLWIFI_RSSI_MIN_UNSET;
	d->rssi_max = RTLWIFI_RSSI_MAX_UNSET;

	sysctl_ctx_init(&d->ctx);
	d->ctx_inited = true;
	ctx = &d->ctx;

	tree = device_get_sysctl_tree(dev);
	if (tree == NULL) {
		device_printf(dev, "no sysctl tree; diagnostics are counters-only\n");
		return (d);
	}

	d->debug = 0;
	SYSCTL_ADD_U32(ctx, SYSCTL_CHILDREN(tree), OID_AUTO, "debug",
	    CTLFLAG_RW, &d->debug, 0,
	    "diagnostic bitmask: 1=channel, 2=RX drops, 4=TX, 8=IRQ");

	st = SYSCTL_ADD_NODE(ctx, SYSCTL_CHILDREN(tree), OID_AUTO, "stats",
	    CTLFLAG_RD, NULL, "Phase-7 runtime counters");
	if (st == NULL)
		return (d);

	/* scan / channel */
	DIAG_U64("scan_start", scan_start, "sw_scan_start calls");
	DIAG_U64("scan_complete", scan_complete, "sw_scan_complete calls");
	DIAG_U64("chan_cfg", chan_cfg, "config() calls carrying CHANGE_CHANNEL");
	DIAG_U64("chan_sw", chan_sw, "switch_channel() programmings");
	DIAG_U64("chan_retry", chan_retry, "RF readback mismatches rewritten");
	DIAG_U64("chan_fail", chan_fail, "RF readback still wrong after retry");
	DIAG_U32("chan_req", chan_req, "last channel requested by net80211");
	DIAG_U32("chan_hw", chan_hw, "last RF_CHNLBW readback (low byte)");
	DIAG_U32("chan_list", chan_list, "channels net80211 offered at scan time");

	/* TX by type */
	DIAG_U64("tx_total", tx_total, "frames handed to the TX path");
	DIAG_U64("tx_probe_req", tx_probe_req, "probe requests");
	DIAG_U64("tx_auth", tx_auth, "authentication frames");
	DIAG_U64("tx_assoc_req", tx_assoc_req, "association requests");
	DIAG_U64("tx_eapol", tx_eapol, "EAPOL frames");
	DIAG_U64("tx_data", tx_data, "data frames");
	DIAG_U64("tx_null", tx_null, "null / QoS-null frames");
	DIAG_U64("tx_mgmt_other", tx_mgmt_other, "other management frames");
	DIAG_U64("tx_ring_full", tx_ring_full, "TX ring full / queue stop");
	DIAG_U64("tx_dma_err", tx_dma_err, "DMA mapping errors");
	DIAG_U64("tx_ok", tx_ok, "TX completions");

	/* RX by type */
	DIAG_U64("rx_total", rx_total, "RX descriptors consumed");
	DIAG_U64("rx_beacon", rx_beacon, "beacons");
	DIAG_U64("rx_probe_resp", rx_probe_resp, "probe responses");
	DIAG_U64("rx_auth", rx_auth, "authentication frames");
	DIAG_U64("rx_assoc_resp", rx_assoc_resp, "association responses");
	DIAG_U64("rx_eapol", rx_eapol, "EAPOL frames");
	DIAG_U64("rx_data", rx_data, "data frames");
	DIAG_U64("rx_mgmt_other", rx_mgmt_other, "other management frames");
	DIAG_U64("rx_ctl", rx_ctl, "control frames");
	DIAG_U64("rx_c2h", rx_c2h, "firmware C2H reports");
	DIAG_U64("rx_short", rx_short, "short/bad descriptors dropped");
	DIAG_U64("rx_crc", rx_crc, "frames dropped on FCS error");
	DIAG_U64("rx_icv", rx_icv, "frames dropped on ICV error");
	DIAG_U64("rx_tailroom", rx_tailroom, "frames larger than the skb");

	/* RX PHY status / RSSI (Phase 8) */
	DIAG_U64("phystatus_zero", phystatus_zero,
	    "delivered frames with the PHY-status bit clear");
	DIAG_U64("rssi_from_agc", rssi_from_agc,
	    "aggregate pwdb unusable, per-path AGC used instead");
	DIAG_U64("rssi_bad", rssi_bad, "no usable RSSI after the AGC fallback");
	DIAG_I32("rssi_last", rssi_last, "last published rx_status->signal (dBm)");
	DIAG_I32("rssi_min", rssi_min, "minimum published signal (dBm), 127=unset");
	DIAG_I32("rssi_max", rssi_max, "maximum published signal (dBm), -128=unset");
	DIAG_U32("chan_rb_ok", chan_rb_ok, "post-switch RF readback matched");
	DIAG_U32("chan_rb_bad", chan_rb_bad,
	    "post-switch RF readback did not match (logged, never retried)");

	/* interrupts */
	DIAG_U64("irq_total", irq_total, "interrupts handled");
	DIAG_U64("irq_rx", irq_rx, "RX interrupts");
	DIAG_U64("irq_tx", irq_tx, "TX completion interrupts");
	DIAG_U64("irq_rdu", irq_rdu, "RX descriptor unavailable");
	DIAG_U64("irq_beacon", irq_beacon, "beacon interrupts");
	DIAG_U64("irq_err", irq_err, "error interrupts");

	/* state */
	DIAG_U32("rcr", rcr, "last REG_RCR value");
	DIAG_U32("antenna", antenna, "antenna selection actually applied");
	DIAG_U32("swenc", swenc, "1 = software encryption");
	DIAG_U32("short_desc0", short_desc0, "last dropped RX descriptor dword0");
	DIAG_U32("last_tx_fc", last_tx_fc, "frame control of the last TX frame");
	DIAG_U32("last_rx_fc", last_rx_fc, "frame control of the last RX frame");

	/* module parameters as the driver's struct received them */
	DIAG_I32("modparam_ant_sel", modparam_ant_sel,
	    "ant_sel the module received (0 = auto/efuse)");
	DIAG_I32("modparam_swenc", modparam_swenc, "swenc as received");
	DIAG_I32("modparam_ips", modparam_ips, "ips as received");
	DIAG_I32("modparam_fwlps", modparam_fwlps, "fwlps as received");
	DIAG_I32("modparam_msi", modparam_msi, "msi as received");

	SYSCTL_ADD_PROC(ctx, SYSCTL_CHILDREN(st), OID_AUTO, "reset",
	    CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_MPSAFE, d, 0,
	    rtlwifi_diag_reset, "I", "write 1 to zero every counter");

	return (d);
}

void
rtlwifi_diag_detach(struct rtlwifi_diag *d)
{

	if (d == NULL)
		return;
	if (d->ctx_inited) {
		sysctl_ctx_free(&d->ctx);
		d->ctx_inited = false;
	}
	kfree(d);
}
