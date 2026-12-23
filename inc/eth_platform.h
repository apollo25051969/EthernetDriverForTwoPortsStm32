/*
 * eth_platform.h - Board/platform hooks the drivers depend on.
 *
 * A reference implementation for the NUCLEO-H743ZI(2) lives in
 * bsp/bsp_eth.c (STM32H743I-EVAL / NUCLEO-H743ZI). Port it for your own board.
 */
#ifndef ETH_PLATFORM_H
#define ETH_PLATFORM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Free-running millisecond counter (SysTick). Must be running before any
 * eth_port_init() call, all driver timeouts are based on it. */
uint32_t eth_platform_millis(void);

void eth_platform_delay_ms(uint32_t ms);

/* Configure the RMII + MDIO pins (alternate function 11) for the internal MAC. */
void eth_platform_rmii_pins_init(void);

#ifdef __cplusplus
}
#endif

#endif /* ETH_PLATFORM_H */
