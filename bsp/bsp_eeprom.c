/*
 * bsp_eeprom.c - SPI1 master for the AT25640B (register level, polled).
 *
 * SPI mode 0, 8 bit, MSB first, software chip select. No DMA, so buffers may
 * be in any RAM (or flash for writes) and need no cache maintenance.
 */
#include "bsp_eeprom.h"

#include <stddef.h>

#include "eeprom_config.h"
#include "eth_platform.h"
#include "stm32h7xx.h"

#define SPI1_AF           5u
#define SPI1_FIFO_BYTES   16u
#define SPI_TIMEOUT_MS    10u           /* without a single byte of progress */
#define HSI_HZ            64000000u     /* upper limit, HSIDIV only lowers it */

#define SPI_IFCR_ALL      (SPI_IFCR_EOTC | SPI_IFCR_TXTFC | SPI_IFCR_UDRC | \
                           SPI_IFCR_OVRC | SPI_IFCR_CRCEC | SPI_IFCR_TIFREC | \
                           SPI_IFCR_MODFC | SPI_IFCR_TSERFC | SPI_IFCR_SUSPC)

/* ------------------------------------------------------------------ */
/* Pins                                                               */
/* ------------------------------------------------------------------ */

static void gpio_clock_on(GPIO_TypeDef *g)
{
    /* Ports are 0x400 apart, in the same order as the enable bits. */
    RCC->AHB4ENR |= 1u << (((uint32_t)g - GPIOA_BASE) / 0x400u);
    (void)RCC->AHB4ENR;
}

/* mode: 1 = output, 2 = alternate function; pupd: 0 = none, 2 = pull-down */
static void gpio_setup(GPIO_TypeDef *g, uint32_t pin, uint32_t mode, uint32_t pupd)
{
    uint32_t sh = (pin & 7u) * 4u;

    g->OTYPER &= ~(1u << pin);
    g->OSPEEDR = (g->OSPEEDR & ~(3u << (pin * 2u))) | (2u << (pin * 2u));
    g->PUPDR   = (g->PUPDR & ~(3u << (pin * 2u))) | (pupd << (pin * 2u));
    if (mode == 2u)
        g->AFR[pin >> 3] = (g->AFR[pin >> 3] & ~(0xFu << sh)) | (SPI1_AF << sh);
    g->MODER   = (g->MODER & ~(3u << (pin * 2u))) | (mode << (pin * 2u));
}

static void cs_high(void)
{
    EEPROM_CS_PORT->BSRR = 1u << EEPROM_CS_PIN;
}

static void cs_low(void)
{
    EEPROM_CS_PORT->BSRR = 1u << (EEPROM_CS_PIN + 16u);
}

/* CS setup/hold/high time: 100 ns at VCC = 1.8 V. At least 64 cycles, which
 * is 133 ns at 480 MHz. */
static void cs_delay(void)
{
    (void)EEPROM_CS_PORT->ODR;   /* let the posted GPIO write complete */
    for (uint32_t i = 0; i < 64u; i++)
        __NOP();
}

/* ------------------------------------------------------------------ */
/* SPI1                                                               */
/* ------------------------------------------------------------------ */

static int spi1_clock_init(void)
{
    uint32_t t0 = eth_platform_millis();

    /* Kernel clock = per_ck = HSI. The reset default (PLL1 Q) does not run
     * unless the application starts the PLL. The selection is shared by
     * SPI1, SPI2 and SPI3. */
    RCC->CR |= RCC_CR_HSION;
    while (!(RCC->CR & RCC_CR_HSIRDY)) {
        if ((uint32_t)(eth_platform_millis() - t0) > SPI_TIMEOUT_MS)
            return -1;
    }
    RCC->D1CCIPR &= ~RCC_D1CCIPR_CKPERSEL;   /* per_ck = hsi_ker_ck */
    RCC->D2CCIP1R = (RCC->D2CCIP1R & ~RCC_D2CCIP1R_SPI123SEL)
                  | RCC_D2CCIP1R_SPI123SEL_2;   /* 100: per_ck */

    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
    (void)RCC->APB2ENR;
    RCC->APB2RSTR |= RCC_APB2RSTR_SPI1RST;
    RCC->APB2RSTR &= ~RCC_APB2RSTR_SPI1RST;
    (void)RCC->APB2RSTR;
    return 0;
}

static int spi1_init(void)
{
    uint32_t mbr = 0;   /* divider = 2^(mbr + 1) */

    /* CS high before it becomes an output, so the chip sees no glitch. */
    gpio_clock_on(EEPROM_CS_PORT);
    cs_high();
    gpio_setup(EEPROM_CS_PORT, EEPROM_CS_PIN, 1u, 0u);

    if (spi1_clock_init() != 0)
        return -1;

    while (mbr < 7u && (HSI_HZ >> (mbr + 1u)) > EEPROM_SPI_MAX_HZ)
        mbr++;

    SPI1->CR1  = SPI_CR1_SSI;   /* before MASTER, or it raises a mode fault */
    SPI1->CFG1 = (mbr << SPI_CFG1_MBR_Pos) | (7u << SPI_CFG1_DSIZE_Pos);
    /* Mode 0, MSB first, full duplex; keep driving the pins between transfers. */
    SPI1->CFG2 = SPI_CFG2_MASTER | SPI_CFG2_SSM | SPI_CFG2_AFCNTR;

    gpio_clock_on(EEPROM_SCK_PORT);
    gpio_clock_on(EEPROM_MISO_PORT);
    gpio_clock_on(EEPROM_MOSI_PORT);
    gpio_setup(EEPROM_SCK_PORT, EEPROM_SCK_PIN, 2u, 0u);
    /* Pull-down: a missing chip reads 0x00, reported as ERR_NODEV. */
    gpio_setup(EEPROM_MISO_PORT, EEPROM_MISO_PIN, 2u, 2u);
    gpio_setup(EEPROM_MOSI_PORT, EEPROM_MOSI_PIN, 2u, 0u);
    return 0;
}

static int spi1_transfer(void *ctx, const uint8_t *cmd, uint32_t cmd_len,
                         const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    uint32_t total = cmd_len + len;
    uint32_t sent = 0, rcvd = 0;
    uint32_t t0;
    int rc = 0;

    (void)ctx;
    if (total == 0u || total > 0xFFFFu)   /* TSIZE is 16 bit */
        return -1;

    SPI1->IFCR = SPI_IFCR_ALL;
    SPI1->CR2  = total;
    SPI1->CR1 |= SPI_CR1_SPE;

    cs_low();
    cs_delay();
    SPI1->CR1 |= SPI_CR1_CSTART;

    t0 = eth_platform_millis();
    while (rcvd < total || !(SPI1->SR & SPI_SR_EOT)) {
        int progress = 0;

        /* Never more bytes in flight than the RX FIFO holds: an interrupt
         * of any length then stalls SCK instead of losing data. */
        if (sent < total && (sent - rcvd) < SPI1_FIFO_BYTES && (SPI1->SR & SPI_SR_TXP)) {
            uint8_t b = 0;
            if (sent < cmd_len)
                b = cmd[sent];
            else if (tx != NULL)
                b = tx[sent - cmd_len];
            *(volatile uint8_t *)&SPI1->TXDR = b;   /* 8-bit access = 1 byte */
            sent++;
            progress = 1;
        }
        if (rcvd < total && (SPI1->SR & SPI_SR_RXP)) {
            uint8_t b = *(volatile uint8_t *)&SPI1->RXDR;
            if (rcvd >= cmd_len && rx != NULL)
                rx[rcvd - cmd_len] = b;
            rcvd++;
            progress = 1;
        }

        if (progress) {
            t0 = eth_platform_millis();
        } else if ((uint32_t)(eth_platform_millis() - t0) > SPI_TIMEOUT_MS) {
            rc = -1;
            break;
        }
    }

    cs_delay();
    cs_high();
    cs_delay();
    SPI1->CR1 &= ~SPI_CR1_SPE;   /* also flushes the FIFOs */
    SPI1->IFCR = SPI_IFCR_ALL;
    return rc;
}

int bsp_eeprom_init(at25640b_t *dev)
{
    static const at25640b_bus_t bus = {
        .transfer = spi1_transfer,
        .millis   = eth_platform_millis,
        .ctx      = NULL,
    };

    if (spi1_init() != 0)
        return AT25640B_ERR_BUS;
    return at25640b_init(dev, &bus);
}
