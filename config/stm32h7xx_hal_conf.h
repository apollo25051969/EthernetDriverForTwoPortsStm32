/*
 * stm32h7xx_hal_conf.h - STM32H7 HAL configuration: only the modules needed
 * for the EEPROM on SPI1. The Ethernet driver does not use the HAL.
 */
#ifndef STM32H7xx_HAL_CONF_H
#define STM32H7xx_HAL_CONF_H

#ifdef __cplusplus
extern "C" {
#endif

#define HAL_MODULE_ENABLED
#define HAL_CORTEX_MODULE_ENABLED
#define HAL_DMA_MODULE_ENABLED      /* types used by the SPI handle */
#define HAL_FLASH_MODULE_ENABLED    /* used by the RCC module */
#define HAL_GPIO_MODULE_ENABLED
#define HAL_PWR_MODULE_ENABLED
#define HAL_RCC_MODULE_ENABLED
#define HAL_SPI_MODULE_ENABLED

/* Oscillators: 25 MHz HSE crystal on the EVAL2 board */
#ifndef HSE_VALUE
#define HSE_VALUE               25000000UL
#endif
#define HSE_STARTUP_TIMEOUT     100UL
#ifndef CSI_VALUE
#define CSI_VALUE               4000000UL
#endif
#ifndef HSI_VALUE
#define HSI_VALUE               64000000UL
#endif
#define LSE_VALUE               32768UL
#define LSE_STARTUP_TIMEOUT     5000UL
#define LSI_VALUE               32000UL
#define EXTERNAL_CLOCK_VALUE    12288000UL

#define VDD_VALUE               3300UL
#define TICK_INT_PRIORITY       0x0FUL
#define USE_RTOS                0
#define USE_SPI_CRC             0U
#define USE_HAL_SPI_REGISTER_CALLBACKS  0U

#include "stm32h7xx_hal_rcc.h"
#include "stm32h7xx_hal_gpio.h"
#include "stm32h7xx_hal_dma.h"
#include "stm32h7xx_hal_cortex.h"
#include "stm32h7xx_hal_flash.h"
#include "stm32h7xx_hal_pwr.h"
#include "stm32h7xx_hal_spi.h"

#define assert_param(expr) ((void)0U)

#ifdef __cplusplus
}
#endif

#endif /* STM32H7xx_HAL_CONF_H */
