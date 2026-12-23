/*
 * bsp_eth.h - Board support for eth0 (internal MAC, RMII, LAN8742A).
 *
 * Board: STM32H7x3I-EVAL2 (STM32H743I-EVAL2 / STM32H753I-EVAL2),
 *        main board MB1246 RevE, PHY U5 (LAN8742A), RJ45 CN1.
 *
 * RMII pins (AF11):
 *   REF_CLK PA1, MDIO PA2, CRS_DV PA7, MDC PC1, RXD0 PC4, RXD1 PC5,
 *   TX_EN PG11, TXD0 PG13, TXD1 PG12
 *
 * The 50 MHz RMII reference clock comes from the PHY's 25 MHz crystal X3
 * with jumper JP5 in its default position (UM2198, Ethernet section).
 */
#ifndef BSP_ETH_H
#define BSP_ETH_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Make ETH_DMA_REGION_BASE/SIZE non-cacheable. Call before enabling D-cache. */
void bsp_eth_mpu_config(void);

/* Locally administered MAC address derived from the 96-bit device UID. */
void bsp_eth_make_mac(uint8_t mac[6]);

/* When not using the HAL: call from SysTick_Handler every 1 ms. */
void bsp_eth_tick_1ms(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_ETH_H */
