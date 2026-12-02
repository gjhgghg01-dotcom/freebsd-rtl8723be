/*-
 * Pure RX length arithmetic, shared by the driver and the host unit test.
 *
 * The chip's RX descriptor PKT_LEN is the 802.11 frame length (FCS included)
 * and does NOT include the driver-info header; the driver must therefore claim
 * PKT_LEN + pull_len bytes from the skb before pulling the header off.  See
 * the long comment in src/rtlwifi/pci.c (_rtl_pci_rx_interrupt) for the
 * evidence and for why linuxkpi needs skb_put(len + pull) + skb_pull(pull)
 * rather than Linux's skb_put(len) + skb_reserve(pull).
 *
 * Kept free of kernel types so tests/unit/test_rxlen.c can compile and assert
 * the exact numbers the laptop reported (pkt_len=30, drv_info_size=32).
 */
#ifndef _RTLWIFI_RXLEN_H_
#define _RTLWIFI_RXLEN_H_

static inline unsigned int
rtlwifi_rx_pull_len(unsigned int drvinfo_size, unsigned int bufshift,
    int new_trx_flow)
{
	unsigned int pull;

	pull = drvinfo_size + bufshift;
	if (new_trx_flow)
		pull += 24;		/* in-band TX/RX buffer descriptor */
	return (pull);
}

static inline unsigned int
rtlwifi_rx_need_len(unsigned int pkt_len, unsigned int pull_len)
{
	unsigned int need;

	need = pkt_len + pull_len;
	if (need < pkt_len)		/* unsigned wrap: corrupt descriptor */
		return (0xffffffffu);
	return (need);
}

#endif /* _RTLWIFI_RXLEN_H_ */
