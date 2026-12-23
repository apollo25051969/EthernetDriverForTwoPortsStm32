/*
 * ethernetif.c - lwIP (NO_SYS = 1) glue for eth_port_t.
 *
 * RX: eth_port_poll() -> rx_cb -> copy into a pool pbuf -> netif->input().
 * TX: pbuf chain passed as scatter/gather list to eth_port_send_segs().
 * All of it runs from the main loop, which is what NO_SYS requires.
 */
#include "ethernetif.h"

#include <string.h>

#include "eth_platform.h"
#include "lwip/etharp.h"
#include "lwip/pbuf.h"
#include "lwip/snmp.h"
#include "lwip/stats.h"
#include "netif/ethernet.h"

#define ETHERNETIF_MAX_SEGS  8u

#if ETH_PAD_SIZE != 0
#error "ethernetif.c assumes ETH_PAD_SIZE == 0"
#endif

static err_t low_level_output(struct netif *netif, struct pbuf *p)
{
    eth_port_t *port = netif->state;
    eth_seg_t segs[ETHERNETIF_MAX_SEGS];
    unsigned n = 0;
    int rc;

    for (struct pbuf *q = p; q != NULL && n <= ETHERNETIF_MAX_SEGS; q = q->next) {
        if (n < ETHERNETIF_MAX_SEGS) {
            segs[n].data = q->payload;
            segs[n].len = q->len;
        }
        n++;
    }

    if (n <= ETHERNETIF_MAX_SEGS) {
        rc = eth_port_send_segs(port, segs, n, p->tot_len);
    } else {
        /* Very fragmented chain: flatten it. */
        static uint8_t flat[ETH_FRAME_MAX];
        if (p->tot_len > sizeof(flat))
            return ERR_BUF;
        pbuf_copy_partial(p, flat, p->tot_len, 0);
        rc = eth_port_send(port, flat, p->tot_len);
    }

    if (rc == ETH_OK) {
        LINK_STATS_INC(link.xmit);
        return ERR_OK;
    }
    LINK_STATS_INC(link.drop);
    return (rc == ETH_ERR_BUSY) ? ERR_MEM : ERR_IF;
}

static void port_rx(eth_port_t *port, const uint8_t *frame, uint16_t len)
{
    struct netif *netif = port->user;
    struct pbuf *p = pbuf_alloc(PBUF_RAW, len, PBUF_POOL);

    if (p == NULL) {
        port->stats.rx_dropped++;
        LINK_STATS_INC(link.memerr);
        return;
    }
    pbuf_take(p, frame, len);
    LINK_STATS_INC(link.recv);

    if (netif->input(p, netif) != ERR_OK)
        pbuf_free(p);
}

static void port_link(eth_port_t *port, eth_link_t link)
{
    struct netif *netif = port->user;

    if (link != ETH_LINK_DOWN)
        netif_set_link_up(netif);
    else
        netif_set_link_down(netif);
}

static err_t netif_init_cb(struct netif *netif)
{
    eth_port_t *port = netif->state;

    netif->name[0] = 'e';
    netif->name[1] = 'n';
    netif->output = etharp_output;
    netif->linkoutput = low_level_output;
    netif->mtu = 1500;
    netif->hwaddr_len = ETH_HWADDR_LEN;
    memcpy(netif->hwaddr, port->mac, ETH_HWADDR_LEN);
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;

    port->user = netif;
    port->rx_cb = port_rx;
    port->link_cb = port_link;
    return ERR_OK;
}

int ethernetif_add(struct netif *netif, eth_port_t *port,
                   const ip4_addr_t *ip, const ip4_addr_t *mask, const ip4_addr_t *gw)
{
    int rc = eth_port_init(port);

    if (netif_add(netif, ip, mask, gw, port, netif_init_cb, ethernet_input) == NULL)
        return ETH_ERR_ARG;
    netif_set_up(netif);
    netif_set_link_down(netif);   /* eth_port_poll() raises it when the PHY links */
    return rc;
}

/* lwIP time base (NO_SYS). */
u32_t sys_now(void)
{
    return eth_platform_millis();
}
