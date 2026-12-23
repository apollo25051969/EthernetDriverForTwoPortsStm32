/*
 * ethernetif.h - lwIP (NO_SYS = 1) glue for eth_port_t.
 */
#ifndef ETHERNETIF_H
#define ETHERNETIF_H

#include "eth_port.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Init the port hardware and register it with lwIP. The netif is added even
 * when the hardware init fails (it then stays link-down); the return value
 * is the eth_port_init() result. */
int ethernetif_add(struct netif *netif, eth_port_t *port,
                   const ip4_addr_t *ip, const ip4_addr_t *mask, const ip4_addr_t *gw);

#ifdef __cplusplus
}
#endif

#endif /* ETHERNETIF_H */
