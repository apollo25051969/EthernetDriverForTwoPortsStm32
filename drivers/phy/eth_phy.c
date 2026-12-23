/*
 * eth_phy.c - Generic IEEE 802.3 clause 22 PHY driver.
 */
#include "eth_phy.h"

#include "eth_platform.h"

#define PHY_BMCR            0x00u
#define PHY_BMSR            0x01u
#define PHY_ID1             0x02u
#define PHY_ID2             0x03u
#define PHY_ANAR            0x04u
#define PHY_ANLPAR          0x05u

#define BMCR_RESET          0x8000u
#define BMCR_ANEN           0x1000u
#define BMCR_ANRESTART      0x0200u

#define BMSR_ANCOMPLETE     0x0020u
#define BMSR_LINK           0x0004u

#define ADV_100FULL         0x0100u
#define ADV_100HALF         0x0080u
#define ADV_10FULL          0x0040u
#define ADV_10HALF          0x0020u
#define ADV_ALL             (ADV_100FULL | ADV_100HALF | ADV_10FULL | ADV_10HALF)
#define ADV_CSMA            0x0001u

#define PHY_RESET_TIMEOUT_MS 500u

static int phy_read(eth_phy_t *phy, uint8_t reg, uint16_t *val)
{
    return phy->read(phy->ctx, phy->addr, reg, val);
}

static int phy_write(eth_phy_t *phy, uint8_t reg, uint16_t val)
{
    return phy->write(phy->ctx, phy->addr, reg, val);
}

static int phy_probe(eth_phy_t *phy, uint8_t addr)
{
    uint16_t id1, id2;

    if (phy->read(phy->ctx, addr, PHY_ID1, &id1) != ETH_OK ||
        phy->read(phy->ctx, addr, PHY_ID2, &id2) != ETH_OK)
        return ETH_ERR_HW;
    /* An empty MDIO address reads back all ones (pull-up) or zero. */
    if (id1 == 0xFFFFu || (id1 == 0u && id2 == 0u))
        return ETH_ERR_HW;

    phy->addr = addr;
    phy->id = ((uint32_t)id1 << 16) | id2;
    return ETH_OK;
}

int eth_phy_init(eth_phy_t *phy)
{
    int rc = ETH_ERR_HW;

    if (phy->addr == ETH_PHY_ADDR_AUTO) {
        for (uint8_t a = 0; a < 32u && rc != ETH_OK; a++)
            rc = phy_probe(phy, a);
    } else {
        rc = phy_probe(phy, phy->addr);
    }
    if (rc != ETH_OK)
        return rc;

    rc = phy_write(phy, PHY_BMCR, BMCR_RESET);
    if (rc != ETH_OK)
        return rc;

    uint32_t t0 = eth_platform_millis();
    uint16_t bmcr;
    do {
        if ((uint32_t)(eth_platform_millis() - t0) > PHY_RESET_TIMEOUT_MS)
            return ETH_ERR_TIMEOUT;
        rc = phy_read(phy, PHY_BMCR, &bmcr);
        if (rc != ETH_OK)
            return rc;
    } while (bmcr & BMCR_RESET);

    rc = phy_write(phy, PHY_ANAR, ADV_ALL | ADV_CSMA);
    if (rc != ETH_OK)
        return rc;
    return phy_write(phy, PHY_BMCR, BMCR_ANEN | BMCR_ANRESTART);
}

eth_link_t eth_phy_get_link(eth_phy_t *phy)
{
    uint16_t bmsr, anar, anlpar;

    /* BMSR link bit is latched-low: the first read returns the latched
     * value, the second one the current state. */
    if (phy_read(phy, PHY_BMSR, &bmsr) != ETH_OK ||
        phy_read(phy, PHY_BMSR, &bmsr) != ETH_OK)
        return ETH_LINK_DOWN;
    if (!(bmsr & BMSR_LINK) || !(bmsr & BMSR_ANCOMPLETE))
        return ETH_LINK_DOWN;

    if (phy_read(phy, PHY_ANAR, &anar) != ETH_OK ||
        phy_read(phy, PHY_ANLPAR, &anlpar) != ETH_OK)
        return ETH_LINK_DOWN;

    uint16_t common = anar & anlpar;
    if (common & ADV_100FULL)
        return ETH_LINK_100_FULL;
    if (common & ADV_100HALF)
        return ETH_LINK_100_HALF;
    if (common & ADV_10FULL)
        return ETH_LINK_10_FULL;
    if (common & ADV_10HALF)
        return ETH_LINK_10_HALF;

    /* Link partner does not auto-negotiate: the PHY used parallel detection,
     * which by the standard always yields half duplex. The speed is only
     * available in vendor registers; 100M is by far the common case. */
    return ETH_LINK_100_HALF;
}
