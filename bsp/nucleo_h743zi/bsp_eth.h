/*
 * bsp_eth.h - NUCLEO-H743ZI / NUCLEO-H743ZI2 board support for the two ports.
 *
 * Port 0 (internal MAC, RMII, on-board LAN8742A):
 *   REF_CLK PA1, MDIO PA2, CRS_DV PA7, MDC PC1, RXD0 PC4, RXD1 PC5,
 *   TX_EN PG11, TXD0 PG13, TXD1 PB13                         (AF11)
 *
 * Port 1 (KSZ8851SNL on the Arduino header, SPI1):
 *   SCK PA5 (D13), MISO PA6 (D12), MOSI PB5 (D11)            (AF5)
 *   CS  PD14 (D10), RSTN PD15 (D9)                           (GPIO)
 */
#ifndef BSP_ETH_H
#define BSP_ETH_H

#include "ksz8851snl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Make ETH_DMA_REGION_BASE/SIZE non-cacheable. Call before enabling D-cache. */
void bsp_eth_mpu_config(void);

/* SPI1 + GPIO setup and the bus functions for the KSZ8851SNL. */
void bsp_ksz8851_bus_init(ksz8851_bus_t *bus);

/* Locally administered MAC derived from the 96-bit device UID.
 * port_index makes the two ports' addresses differ. */
void bsp_eth_make_mac(uint8_t mac[6], uint8_t port_index);

/* When not using the HAL: call from SysTick_Handler every 1 ms. */
void bsp_eth_tick_1ms(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_ETH_H */
