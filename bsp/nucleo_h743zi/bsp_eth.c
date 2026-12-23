/*
 * bsp_eth.c - NUCLEO-H743ZI / NUCLEO-H743ZI2 board support (register level).
 */
#include "bsp_eth.h"

#include "eth_config.h"
#include "eth_platform.h"
#include "stm32h7xx.h"

#if defined(USE_HAL_DRIVER)
#include "stm32h7xx_hal.h"
#endif

#define KSZ_SPI          SPI1
#define KSZ_CS_PORT      GPIOD
#define KSZ_CS_PIN       14u
#define KSZ_RST_PORT     GPIOD
#define KSZ_RST_PIN      15u
#define SPI_TIMEOUT_MS   10u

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
/* GPIO helpers                                                       */
/* ------------------------------------------------------------------ */

static void gpio_af(GPIO_TypeDef *g, uint32_t pin, uint32_t af)
{
    g->MODER   = (g->MODER & ~(3u << (pin * 2u))) | (2u << (pin * 2u));
    g->OTYPER &= ~(1u << pin);
    g->OSPEEDR |= 3u << (pin * 2u);   /* very high speed */
    g->PUPDR  &= ~(3u << (pin * 2u));
    g->AFR[pin >> 3] = (g->AFR[pin >> 3] & ~(0xFu << ((pin & 7u) * 4u))) | (af << ((pin & 7u) * 4u));
}

static void gpio_out(GPIO_TypeDef *g, uint32_t pin, int level)
{
    g->BSRR = level ? (1u << pin) : (1u << (pin + 16u));
    g->MODER   = (g->MODER & ~(3u << (pin * 2u))) | (1u << (pin * 2u));
    g->OTYPER &= ~(1u << pin);
    g->OSPEEDR |= 2u << (pin * 2u);
    g->PUPDR  &= ~(3u << (pin * 2u));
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
    gpio_af(GPIOB, 13, 11);  /* TXD1 */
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
/* SPI1 for the KSZ8851SNL                                            */
/* ------------------------------------------------------------------ */

static void ksz_cs(void *ctx, bool asserted)
{
    (void)ctx;
    KSZ_CS_PORT->BSRR = asserted ? (1u << (KSZ_CS_PIN + 16u)) : (1u << KSZ_CS_PIN);
}

static void ksz_hw_reset(void *ctx)
{
    (void)ctx;
    KSZ_RST_PORT->BSRR = 1u << (KSZ_RST_PIN + 16u);
    eth_platform_delay_ms(10);
    KSZ_RST_PORT->BSRR = 1u << KSZ_RST_PIN;
    eth_platform_delay_ms(10);
}

static int spi_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    (void)ctx;
    if (len == 0)
        return ETH_OK;

    SPI_TypeDef *spi = KSZ_SPI;
    volatile uint8_t *txdr = (volatile uint8_t *)&spi->TXDR;
    volatile uint8_t *rxdr = (volatile uint8_t *)&spi->RXDR;
    uint16_t tx_left = len, rx_left = len;
    int rc = ETH_OK;

    spi->CR2 = len;                 /* TSIZE */
    spi->CR1 |= SPI_CR1_SPE;
    spi->CR1 |= SPI_CR1_CSTART;

    uint32_t t0 = eth_platform_millis();
    while (rx_left) {
        /* Keep at most 8 bytes in flight so the 16 byte RX FIFO never overruns. */
        if (tx_left && (uint16_t)(rx_left - tx_left) < 8u && (spi->SR & SPI_SR_TXP)) {
            *txdr = tx ? tx[len - tx_left] : 0xFFu;
            tx_left--;
        }
        if (spi->SR & SPI_SR_RXP) {
            uint8_t b = *rxdr;
            if (rx)
                rx[len - rx_left] = b;
            rx_left--;
        }
        if ((uint32_t)(eth_platform_millis() - t0) > SPI_TIMEOUT_MS) {
            rc = ETH_ERR_TIMEOUT;
            break;
        }
    }

    while (rc == ETH_OK && !(spi->SR & SPI_SR_EOT)) {
        if ((uint32_t)(eth_platform_millis() - t0) > SPI_TIMEOUT_MS)
            rc = ETH_ERR_TIMEOUT;
    }
    spi->IFCR = SPI_IFCR_EOTC | SPI_IFCR_TXTFC;
    spi->CR1 &= ~SPI_CR1_SPE;
    return rc;
}

void bsp_ksz8851_bus_init(ksz8851_bus_t *bus)
{
    RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOBEN | RCC_AHB4ENR_GPIODEN;
    (void)RCC->AHB4ENR;

    /* SPI1/2/3 kernel clock = per_ck (HSI 64 MHz after reset). */
    RCC->D2CCIP1R = (RCC->D2CCIP1R & ~RCC_D2CCIP1R_SPI123SEL) | (4u << RCC_D2CCIP1R_SPI123SEL_Pos);
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
    (void)RCC->APB2ENR;

    gpio_out(KSZ_CS_PORT, KSZ_CS_PIN, 1);
    gpio_out(KSZ_RST_PORT, KSZ_RST_PIN, 1);
    gpio_af(GPIOA, 5, 5);   /* SCK */
    gpio_af(GPIOA, 6, 5);   /* MISO */
    gpio_af(GPIOB, 5, 5);   /* MOSI */

    /* Master, mode 0, 8 bit, software NSS. */
    KSZ_SPI->CR1 = SPI_CR1_SSI;
    KSZ_SPI->CFG1 = (KSZ8851_SPI_PRESCALER_BITS << SPI_CFG1_MBR_Pos) | (7u << SPI_CFG1_DSIZE_Pos);
    KSZ_SPI->CFG2 = SPI_CFG2_SSM | SPI_CFG2_MASTER | SPI_CFG2_AFCNTR;

    bus->cs = ksz_cs;
    bus->xfer = spi_xfer;
    bus->hw_reset = ksz_hw_reset;
    bus->ctx = NULL;
}

/* ------------------------------------------------------------------ */
/* MAC address                                                        */
/* ------------------------------------------------------------------ */

void bsp_eth_make_mac(uint8_t mac[6], uint8_t port_index)
{
    const volatile uint32_t *uid = (const volatile uint32_t *)UID_BASE;
    uint32_t h = uid[0] ^ (uid[1] * 0x9E3779B1u) ^ (uid[2] * 0x85EBCA77u);

    mac[0] = 0x02;   /* locally administered, unicast */
    mac[1] = 0x80;
    mac[2] = (uint8_t)(h >> 24);
    mac[3] = (uint8_t)(h >> 16);
    mac[4] = (uint8_t)(h >> 8);
    mac[5] = (uint8_t)((h & 0xFEu) | (port_index & 1u));
}
