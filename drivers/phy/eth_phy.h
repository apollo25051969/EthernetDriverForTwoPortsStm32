/*
 * eth_phy.h - Generic IEEE 802.3 clause 22 PHY driver.
 *
 * Uses only the standard registers (BMCR, BMSR, PHYID, ANAR, ANLPAR), so it
 * works with LAN8742A, DP83848, KSZ8081, RTL8201, ... without vendor code.
 */
#ifndef ETH_PHY_H
#define ETH_PHY_H

#include <stdint.h>

#include "eth_port.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ETH_PHY_ADDR_AUTO  0xFFu

typedef struct {
    int    (*read)(void *ctx, uint8_t addr, uint8_t reg, uint16_t *val);
    int    (*write)(void *ctx, uint8_t addr, uint8_t reg, uint16_t val);
    void    *ctx;
    uint8_t  addr;   /* 0..31 or ETH_PHY_ADDR_AUTO */
    uint32_t id;     /* PHYID1 << 16 | PHYID2, filled by eth_phy_init() */
} eth_phy_t;

/* Find/reset the PHY and start auto-negotiation (10/100, half/full). */
int        eth_phy_init(eth_phy_t *phy);
eth_link_t eth_phy_get_link(eth_phy_t *phy);

#ifdef __cplusplus
}
#endif

#endif /* ETH_PHY_H */
