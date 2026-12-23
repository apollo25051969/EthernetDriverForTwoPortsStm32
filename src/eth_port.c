/*
 * eth_port.c - Driver independent part of the port interface.
 */
#include "eth_port.h"

#include <string.h>

#include "eth_config.h"
#include "eth_platform.h"

int eth_port_init(eth_port_t *port)
{
    if (port == NULL || port->ops == NULL)
        return ETH_ERR_ARG;

    port->link = ETH_LINK_DOWN;
    port->initialized = false;
    memset(&port->stats, 0, sizeof(port->stats));

    int rc = port->ops->init(port);
    if (rc == ETH_OK) {
        port->initialized = true;
        /* Force a link check on the first eth_port_poll(). */
        port->last_link_poll_ms = eth_platform_millis() - ETH_LINK_POLL_MS;
    }
    return rc;
}

int eth_port_send_segs(eth_port_t *port, const eth_seg_t *segs, unsigned nsegs, uint16_t total_len)
{
    if (port == NULL || segs == NULL || nsegs == 0)
        return ETH_ERR_ARG;
    if (!port->initialized)
        return ETH_ERR_HW;
    if (total_len < ETH_HDR_LEN || total_len > ETH_FRAME_MAX)
        return ETH_ERR_ARG;
    if (port->link == ETH_LINK_DOWN)
        return ETH_ERR_LINK;

    int rc = port->ops->send(port, segs, nsegs, total_len);
    if (rc == ETH_OK)
        port->stats.tx_frames++;
    else if (rc == ETH_ERR_BUSY)
        port->stats.tx_busy++;
    else
        port->stats.tx_errors++;
    return rc;
}

int eth_port_send(eth_port_t *port, const void *frame, uint16_t len)
{
    eth_seg_t seg = { frame, len };
    return eth_port_send_segs(port, &seg, 1, len);
}

void eth_port_poll(eth_port_t *port)
{
    if (port == NULL || !port->initialized)
        return;

    port->ops->poll_rx(port, ETH_RX_BUDGET);

    uint32_t now = eth_platform_millis();
    if ((uint32_t)(now - port->last_link_poll_ms) >= ETH_LINK_POLL_MS) {
        port->last_link_poll_ms = now;
        eth_link_t link = port->ops->link_poll(port);
        if (link != port->link) {
            port->link = link;
            if (port->link_cb != NULL)
                port->link_cb(port, link);
        }
    }
}

void eth_port_deliver(eth_port_t *port, const uint8_t *frame, uint16_t len)
{
    port->stats.rx_frames++;
    if (port->rx_cb != NULL)
        port->rx_cb(port, frame, len);
}

const char *eth_link_str(eth_link_t link)
{
    switch (link) {
    case ETH_LINK_10_HALF:  return "10M half";
    case ETH_LINK_10_FULL:  return "10M full";
    case ETH_LINK_100_HALF: return "100M half";
    case ETH_LINK_100_FULL: return "100M full";
    default:                return "down";
    }
}
