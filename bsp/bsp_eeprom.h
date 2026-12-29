/*
 * bsp_eeprom.h - AT25640B EEPROM on SPI1, chip select PK5.
 * Uses HAL_SPI_Transmit() and HAL_SPI_Receive().
 * Pins and clock limit: config/eeprom_config.h.
 */
#ifndef BSP_EEPROM_H
#define BSP_EEPROM_H

#include "at25640b.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Set up the pins and SPI1, then check that the chip answers. Call HAL_Init()
 * first: the HAL tick must be running. Returns AT25640B_OK or AT25640B_ERR_*. */
int bsp_eeprom_init(at25640b_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* BSP_EEPROM_H */
