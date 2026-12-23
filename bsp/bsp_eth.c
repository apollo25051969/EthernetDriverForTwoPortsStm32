/*
 * bsp_eth.c - Board support for eth0 on STM32H743I-EVAL / NUCLEO-H743ZI
 * (register level, no HAL needed).
 */
#include "bsp_eth.h"

#include "eth_config.h"
#include "eth_platform.h"
#include "stm32h7xx.h"

#if defined(USE_HAL_DRIVER)
#include "stm32h7xx_hal.h"
#endif

/* ------------------------------------------------------------------ */
/* Time base                                                          */
/* ------------------------------------------------------------------ */

#if defined(USE_HAL_DRIVER)
uint32_t eth_platform_millis(void)
{
    return HAL_GetTick();
}

void bsp_eth_tick_1ms(void)
{
}
#else
static volatile uint32_t s_ms;

uint32_t eth_platform_millis(void)
{
    return s_ms;
}

void bsp_eth_tick_1ms(void)
{
    s_ms++;
}
#endif

void eth_platform_delay_ms(uint32_t ms)
{
    uint32_t t0 = eth_platform_millis();
    while ((uint32_t)(eth_platform_millis() - t0) < ms) {
    }
}

/* ------------------------------------------------------------------ */
/* RMII pins                                                          */
/* ------------------------------------------------------------------ */

static void gpio_af(GPIO_TypeDef *g, uint32_t pin, uint32_t af)
{
    g->MODER   = (g->MODER & ~(3u << (pin * 2u))) | (2u << (pin * 2u));
    g->OTYPER &= ~(1u << pin);
    g->OSPEEDR |= 3u << (pin * 2u);   /* very high speed */
    g->PUPDR  &= ~(3u << (pin * 2u));
    g->AFR[pin >> 3] = (g->AFR[pin >> 3] & ~(0xFu << ((pin & 7u) * 4u))) | (af << ((pin & 7u) * 4u));
}

void eth_platform_rmii_pins_init(void)
{
    RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOBEN | RCC_AHB4ENR_GPIOCEN | RCC_AHB4ENR_GPIOGEN;
    (void)RCC->AHB4ENR;

    gpio_af(GPIOA, 1, 11);   /* REF_CLK */
    gpio_af(GPIOA, 2, 11);   /* MDIO */
    gpio_af(GPIOA, 7, 11);   /* CRS_DV */
    gpio_af(GPIOC, 1, 11);   /* MDC */
    gpio_af(GPIOC, 4, 11);   /* RXD0 */
    gpio_af(GPIOC, 5, 11);   /* RXD1 */
    gpio_af(GPIOG, 11, 11);  /* TX_EN */
    gpio_af(GPIOG, 13, 11);  /* TXD0 */
#if defined(BOARD_NUCLEO_H743ZI)
    gpio_af(GPIOB, 13, 11);  /* TXD1 */
#else
    gpio_af(GPIOG, 12, 11);  /* TXD1 (STM32H743I-EVAL) */
#endif
}

/* ------------------------------------------------------------------ */
/* MPU                                                                */
/* ------------------------------------------------------------------ */

static uint32_t mpu_size_field(uint32_t bytes)
{
    uint32_t n = 0;
    while ((1u << (n + 1u)) < bytes)
        n++;
    return n;   /* region size = 2^(n+1) */
}

void bsp_eth_mpu_config(void)
{
    ARM_MPU_Disable();
    /* Normal memory, non-cacheable (TEX=1 C=0 B=0), not shareable, XN. */
    ARM_MPU_SetRegion(ARM_MPU_RBAR(ETH_MPU_REGION_NUMBER, ETH_DMA_REGION_BASE),
                      ARM_MPU_RASR(1u, ARM_MPU_AP_FULL, 1u, 0u, 0u, 0u, 0x00u,
                                   mpu_size_field(ETH_DMA_REGION_SIZE)));
    ARM_MPU_Enable(MPU_CTRL_PRIVDEFENA_Msk);
}

/* ------------------------------------------------------------------ */
/* MAC address                                                        */
/* ------------------------------------------------------------------ */

void bsp_eth_make_mac(uint8_t mac[6])
{
    const volatile uint32_t *uid = (const volatile uint32_t *)UID_BASE;
    uint32_t h = uid[0] ^ (uid[1] * 0x9E3779B1u) ^ (uid[2] * 0x85EBCA77u);

    mac[0] = 0x02;   /* locally administered, unicast */
    mac[1] = 0x80;
    mac[2] = (uint8_t)(h >> 24);
    mac[3] = (uint8_t)(h >> 16);
    mac[4] = (uint8_t)(h >> 8);
    mac[5] = (uint8_t)h;
}
