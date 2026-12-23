/*
 * stm32h7_eth.h - STM32H7 internal Ethernet MAC (RMII), bare metal.
 *
 * Register level driver, no HAL needed. Polled (no interrupts), single
 * buffer per descriptor, frames are copied in and out of the DMA buffers.
 */
#ifndef STM32H7_ETH_H
#define STM32H7_ETH_H

#include <stdint.h>

#include "eth_port.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fill 'port' so it drives the internal MAC. There is only one MAC on the
 * H743, so only one port may be created with this function.
 * phy_addr: MDIO address of the PHY, or ETH_PHY_ADDR_AUTO. */
void stm32h7_eth_port_create(eth_port_t *port, const char *name,
                             const uint8_t mac[ETH_MAC_LEN], uint8_t phy_addr);

/* Direct MDIO access (e.g. for vendor specific PHY registers). */
int stm32h7_eth_mdio_read(uint8_t phy_addr, uint8_t reg, uint16_t *val);
int stm32h7_eth_mdio_write(uint8_t phy_addr, uint8_t reg, uint16_t val);

#ifdef __cplusplus
}
#endif

#endif /* STM32H7_ETH_H */
