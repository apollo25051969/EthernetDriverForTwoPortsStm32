/*
 * bsp_eeprom.c - SPI1 master for the AT25640B, using the STM32H7 HAL
 * (HAL_SPI_Transmit / HAL_SPI_Receive, blocking).
 *
 * SPI mode 0, 8 bit, MSB first, software chip select. No DMA, so buffers may
 * be in any RAM (or flash for writes) and need no cache maintenance.
 */
#include "bsp_eeprom.h"

#include <stddef.h>

#include "eeprom_config.h"
#include "stm32h7xx_hal.h"

#define SPI_TIMEOUT_MS    1000u         /* per HAL call; 8 KB at 250 kHz = 262 ms */
#define HSI_TIMEOUT_MS    10u
#define HSI_HZ            64000000u     /* upper limit, HSIDIV only lowers it */

static SPI_HandleTypeDef s_spi1;

/* ------------------------------------------------------------------ */
/* Pins                                                               */
/* ------------------------------------------------------------------ */

static void gpio_setup(GPIO_TypeDef *port, uint32_t pin, uint32_t mode, uint32_t pull)
{
    GPIO_InitTypeDef gpio = {
        .Pin       = 1u << pin,
        .Mode      = mode,
        .Pull      = pull,
        .Speed     = GPIO_SPEED_FREQ_HIGH,
        .Alternate = GPIO_AF5_SPI1,   /* ignored for the CS output */
    };
    HAL_GPIO_Init(port, &gpio);
}

static void gpio_clock_on(GPIO_TypeDef *port)
{
    /* Any port can be configured, so there is no fixed __HAL_RCC_GPIOx macro:
     * ports are 0x400 apart, in the same order as the enable bits. */
    RCC->AHB4ENR |= 1u << (((uint32_t)port - GPIOA_BASE) / 0x400u);
    (void)RCC->AHB4ENR;
}

static void cs_write(GPIO_PinState state)
{
    HAL_GPIO_WritePin(EEPROM_CS_PORT, (uint16_t)(1u << EEPROM_CS_PIN), state);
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
    RCC_PeriphCLKInitTypeDef clk = { 0 };
    uint32_t t0 = HAL_GetTick();

    /* Kernel clock = per_ck = HSI. The reset default (PLL1 Q) does not run
     * unless the application starts the PLL. The selection is shared by
     * SPI1, SPI2 and SPI3. */
    __HAL_RCC_HSI_ENABLE();
    while (__HAL_RCC_GET_FLAG(RCC_FLAG_HSIRDY) == 0u) {
        if ((HAL_GetTick() - t0) > HSI_TIMEOUT_MS)
            return -1;
    }
    clk.PeriphClockSelection = RCC_PERIPHCLK_CKPER | RCC_PERIPHCLK_SPI123;
    clk.CkperClockSelection  = RCC_CLKPSOURCE_HSI;
    clk.Spi123ClockSelection = RCC_SPI123CLKSOURCE_CLKP;
    if (HAL_RCCEx_PeriphCLKConfig(&clk) != HAL_OK)
        return -1;

    __HAL_RCC_SPI1_CLK_ENABLE();
    __HAL_RCC_SPI1_FORCE_RESET();
    __HAL_RCC_SPI1_RELEASE_RESET();
    return 0;
}

static int spi1_init(void)
{
    uint32_t mbr = 0;   /* divider = 2^(mbr + 1) */

    /* CS high before it becomes an output, so the chip sees no glitch. */
    gpio_clock_on(EEPROM_CS_PORT);
    cs_write(GPIO_PIN_SET);
    gpio_setup(EEPROM_CS_PORT, EEPROM_CS_PIN, GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);

    if (spi1_clock_init() != 0)
        return -1;

    while (mbr < 7u && (HSI_HZ >> (mbr + 1u)) > EEPROM_SPI_MAX_HZ)
        mbr++;

    s_spi1 = (SPI_HandleTypeDef){ 0 };
    s_spi1.Instance               = SPI1;
    s_spi1.Init.Mode              = SPI_MODE_MASTER;
    s_spi1.Init.Direction         = SPI_DIRECTION_2LINES;
    s_spi1.Init.DataSize          = SPI_DATASIZE_8BIT;
    s_spi1.Init.CLKPolarity       = SPI_POLARITY_LOW;    /* mode 0 */
    s_spi1.Init.CLKPhase          = SPI_PHASE_1EDGE;
    s_spi1.Init.NSS               = SPI_NSS_SOFT;
    s_spi1.Init.NSSPolarity       = SPI_NSS_POLARITY_LOW;
    s_spi1.Init.NSSPMode          = SPI_NSS_PULSE_DISABLE;
    s_spi1.Init.BaudRatePrescaler = mbr << SPI_CFG1_MBR_Pos;
    s_spi1.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    s_spi1.Init.TIMode            = SPI_TIMODE_DISABLE;
    s_spi1.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    s_spi1.Init.FifoThreshold     = SPI_FIFO_THRESHOLD_01DATA;
    s_spi1.Init.MasterSSIdleness        = SPI_MASTER_SS_IDLENESS_00CYCLE;
    s_spi1.Init.MasterInterDataIdleness = SPI_MASTER_INTERDATA_IDLENESS_00CYCLE;
    /* HAL_SPI_Receive() clocks in receive-only mode, without waiting for the
     * CPU. Stop SCK when the RX FIFO is full, or an interrupt longer than
     * 16 bytes (16 us at 8 MHz) would lose data. */
    s_spi1.Init.MasterReceiverAutoSusp  = SPI_MASTER_RX_AUTOSUSP_ENABLE;
    /* Keep SCK low while the HAL disables SPI1 between two calls. */
    s_spi1.Init.MasterKeepIOState       = SPI_MASTER_KEEP_IO_STATE_ENABLE;
    s_spi1.Init.IOSwap                  = SPI_IO_SWAP_DISABLE;
    if (HAL_SPI_Init(&s_spi1) != HAL_OK)
        return -1;

    gpio_clock_on(EEPROM_SCK_PORT);
    gpio_clock_on(EEPROM_MISO_PORT);
    gpio_clock_on(EEPROM_MOSI_PORT);
    gpio_setup(EEPROM_SCK_PORT, EEPROM_SCK_PIN, GPIO_MODE_AF_PP, GPIO_NOPULL);
    /* Pull-down: a missing chip reads 0x00, reported as ERR_NODEV. */
    gpio_setup(EEPROM_MISO_PORT, EEPROM_MISO_PIN, GPIO_MODE_AF_PP, GPIO_PULLDOWN);
    gpio_setup(EEPROM_MOSI_PORT, EEPROM_MOSI_PIN, GPIO_MODE_AF_PP, GPIO_NOPULL);
    return 0;
}

static int spi1_transfer(void *ctx, const uint8_t *cmd, uint32_t cmd_len,
                         const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    HAL_StatusTypeDef st;

    (void)ctx;
    if (cmd_len > 0xFFFFu || len > 0xFFFFu)   /* HAL sizes are 16 bit */
        return -1;

    cs_write(GPIO_PIN_RESET);
    cs_delay();

    /* The casts drop const for older HAL versions; the data is only read. */
    st = HAL_SPI_Transmit(&s_spi1, (uint8_t *)cmd, (uint16_t)cmd_len, SPI_TIMEOUT_MS);
    if (st == HAL_OK && len != 0u) {
        if (rx != NULL)
            st = HAL_SPI_Receive(&s_spi1, rx, (uint16_t)len, SPI_TIMEOUT_MS);
        else
            st = HAL_SPI_Transmit(&s_spi1, (uint8_t *)tx, (uint16_t)len, SPI_TIMEOUT_MS);
    }

    cs_delay();
    cs_write(GPIO_PIN_SET);
    cs_delay();
    return (st == HAL_OK) ? 0 : -1;
}

int bsp_eeprom_init(at25640b_t *dev)
{
    static const at25640b_bus_t bus = {
        .transfer = spi1_transfer,
        .millis   = HAL_GetTick,
        .ctx      = NULL,
    };

    if (spi1_init() != 0)
        return AT25640B_ERR_BUS;
    return at25640b_init(dev, &bus);
}
