/*
 * eth_port.h - Common interface for the Ethernet ports (bare metal, no OS).
 *
 * Every physical port (internal STM32H7 MAC, KSZ8851SNL on SPI, ...) is
 * exposed as an eth_port_t. The application (or the lwIP glue) only talks
 * to this interface:
 *
 *   eth_port_init()   - bring up the hardware
 *   eth_port_send()   - transmit one Ethernet frame (no FCS, HW adds it)
 *   eth_port_poll()   - call from the main loop: delivers received frames
 *                       through rx_cb and reports link changes via link_cb
 *
 * Everything runs in the caller's context (main loop). Nothing here is
 * called from an interrupt, so no locking is required.
 */
#ifndef ETH_PORT_H
#define ETH_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ETH_MAC_LEN        6u
#define ETH_HDR_LEN        14u
#define ETH_FRAME_MAX      1518u /* dst+src+VLAN tag+type+1500 payload, no FCS */

/* Return codes */
#define ETH_OK             0
#define ETH_ERR_BUSY       (-1)  /* no TX resources right now, retry later */
#define ETH_ERR_LINK       (-2)  /* link is down */
#define ETH_ERR_ARG        (-3)
#define ETH_ERR_HW         (-4)  /* hardware not found / not initialised */
#define ETH_ERR_TIMEOUT    (-5)

typedef enum {
    ETH_LINK_DOWN = 0,
    ETH_LINK_10_HALF,
    ETH_LINK_10_FULL,
    ETH_LINK_100_HALF,
    ETH_LINK_100_FULL
} eth_link_t;

/* One piece of a frame to transmit (scatter/gather, e.g. a pbuf chain). */
typedef struct {
    const void *data;
    uint16_t    len;
} eth_seg_t;

typedef struct {
    uint32_t rx_frames;
    uint32_t rx_errors;     /* CRC / length / overrun errors reported by HW */
    uint32_t rx_dropped;    /* dropped by software (e.g. no pbuf) */
    uint32_t tx_frames;
    uint32_t tx_errors;
    uint32_t tx_busy;       /* send refused because TX resources were full */
    uint32_t hw_errors;     /* fatal DMA / bus errors */
} eth_stats_t;

typedef struct eth_port eth_port_t;

/* frame points into a driver buffer that is only valid during the call. */
typedef void (*eth_rx_cb_t)(eth_port_t *port, const uint8_t *frame, uint16_t len);
typedef void (*eth_link_cb_t)(eth_port_t *port, eth_link_t link);

/* Driver operations, implemented by each port driver. */
typedef struct {
    int        (*init)(eth_port_t *port);
    int        (*send)(eth_port_t *port, const eth_seg_t *segs, unsigned nsegs, uint16_t total_len);
    /* Pull up to 'budget' frames from HW, calling eth_port_deliver() for each. */
    unsigned   (*poll_rx)(eth_port_t *port, unsigned budget);
    /* Read the PHY and return the current link state. If the state changed the
     * driver must reconfigure its MAC (speed/duplex) before returning. */
    eth_link_t (*link_poll)(eth_port_t *port);
} eth_port_ops_t;

struct eth_port {
    const char           *name;
    const eth_port_ops_t *ops;
    void                 *drv;          /* driver private data */
    uint8_t               mac[ETH_MAC_LEN];

    eth_link_t            link;
    bool                  initialized;
    uint32_t              last_link_poll_ms;
    eth_stats_t           stats;

    /* Set by the user / lwIP glue. */
    eth_rx_cb_t           rx_cb;
    eth_link_cb_t         link_cb;
    void                 *user;
};

int  eth_port_init(eth_port_t *port);
int  eth_port_send(eth_port_t *port, const void *frame, uint16_t len);
int  eth_port_send_segs(eth_port_t *port, const eth_seg_t *segs, unsigned nsegs, uint16_t total_len);
void eth_port_poll(eth_port_t *port);

/* For drivers: hand one received frame (without FCS) to the user. */
void eth_port_deliver(eth_port_t *port, const uint8_t *frame, uint16_t len);

static inline bool eth_port_link_up(const eth_port_t *port)
{
    return port->link != ETH_LINK_DOWN;
}

static inline bool eth_link_is_100(eth_link_t l)
{
    return l == ETH_LINK_100_HALF || l == ETH_LINK_100_FULL;
}

static inline bool eth_link_is_full(eth_link_t l)
{
    return l == ETH_LINK_10_FULL || l == ETH_LINK_100_FULL;
}

const char *eth_link_str(eth_link_t link);

#ifdef __cplusplus
}
#endif

#endif /* ETH_PORT_H */
