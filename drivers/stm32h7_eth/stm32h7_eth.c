/*
 * stm32h7_eth.c - STM32H7 internal Ethernet MAC (RMII), bare metal.
 *
 * References: RM0433 chapter "Ethernet (ETH): media access control (MAC)
 * with DMA controller". Descriptor layout: normal descriptors, ring mode,
 * DSL = 0 (descriptors are contiguous, 16 bytes each).
 *
 * Memory: descriptors and buffers live in ETH_DMA_SECTION_NAME, which must
 * be DMA reachable (not DTCM) and non-cacheable (MPU). That removes the need
 * for any cache maintenance here.
 */
#include "stm32h7_eth.h"

#include <string.h>

#include "eth_config.h"
#include "eth_phy.h"
#include "eth_platform.h"
#include "stm32h7xx.h"

/* TX normal descriptor, read format */
#define TDES2_B1L_MSK       0x00003FFFu
#define TDES3_OWN           (1u << 31)
#define TDES3_FD            (1u << 29)
#define TDES3_LD            (1u << 28)
#define TDES3_FL_MSK        0x00007FFFu
/* TX write-back format */
#define TDES3_WB_ES         (1u << 15)

/* RX normal descriptor, read format */
#define RDES3_OWN           (1u << 31)
#define RDES3_IOC           (1u << 30)
#define RDES3_BUF1V         (1u << 24)
/* RX write-back format */
#define RDES3_WB_CTXT       (1u << 30)
#define RDES3_WB_FD         (1u << 29)
#define RDES3_WB_LD         (1u << 28)
#define RDES3_WB_ES         (1u << 15)
#define RDES3_WB_PL_MSK     0x00007FFFu

#define ETH_RESET_TIMEOUT_MS  100u
#define MDIO_TIMEOUT_MS       10u

#define DTCM_START          0x20000000u
#define DTCM_END            0x20020000u

typedef struct {
    volatile uint32_t des0;
    volatile uint32_t des1;
    volatile uint32_t des2;
    volatile uint32_t des3;
} dma_desc_t;

#define ETH_DMA_MEM __attribute__((section(ETH_DMA_SECTION_NAME), aligned(32)))

static dma_desc_t s_tx_desc[ETH_TX_DESC_CNT] ETH_DMA_MEM;
static dma_desc_t s_rx_desc[ETH_RX_DESC_CNT] ETH_DMA_MEM;
static uint8_t    s_tx_buf[ETH_TX_DESC_CNT][ETH_BUF_SIZE] ETH_DMA_MEM;
static uint8_t    s_rx_buf[ETH_RX_DESC_CNT][ETH_BUF_SIZE] ETH_DMA_MEM;

_Static_assert((ETH_BUF_SIZE % 32u) == 0u, "ETH_BUF_SIZE must be a multiple of 32");
_Static_assert(ETH_BUF_SIZE >= ETH_FRAME_MAX, "ETH_BUF_SIZE too small for a full frame");
_Static_assert(ETH_BUF_SIZE <= TDES2_B1L_MSK, "ETH_BUF_SIZE too large for a descriptor");
_Static_assert(ETH_RX_DESC_CNT >= 4u && ETH_TX_DESC_CNT >= 2u, "rings too small");

typedef struct {
    eth_phy_t phy;
    uint32_t  mdio_cr;   /* MDC clock range, already shifted */
    unsigned  tx_idx;    /* next TX descriptor to fill */
    unsigned  rx_idx;    /* next RX descriptor to check */
} h7eth_t;

static h7eth_t s_eth;

/* ------------------------------------------------------------------ */
/* MDIO                                                               */
/* ------------------------------------------------------------------ */

static uint32_t mdio_clock_range(uint32_t hclk)
{
    /* MDC must stay below 2.5 MHz. */
    if (hclk < 35000000u)
        return ETH_MACMDIOAR_CR_DIV16;
    if (hclk < 60000000u)
        return ETH_MACMDIOAR_CR_DIV26;
    if (hclk < 100000000u)
        return ETH_MACMDIOAR_CR_DIV42;
    if (hclk < 150000000u)
        return ETH_MACMDIOAR_CR_DIV62;
    if (hclk < 250000000u)
        return ETH_MACMDIOAR_CR_DIV102;
    return ETH_MACMDIOAR_CR_DIV124;
}

static int wait_bits_clear(volatile uint32_t *reg, uint32_t mask, uint32_t timeout_ms)
{
    uint32_t t0 = eth_platform_millis();
    while (*reg & mask) {
        if ((uint32_t)(eth_platform_millis() - t0) > timeout_ms)
            return ETH_ERR_TIMEOUT;
    }
    return ETH_OK;
}

int stm32h7_eth_mdio_read(uint8_t phy_addr, uint8_t reg, uint16_t *val)
{
    if (wait_bits_clear(&ETH->MACMDIOAR, ETH_MACMDIOAR_MB, MDIO_TIMEOUT_MS) != ETH_OK)
        return ETH_ERR_TIMEOUT;

    ETH->MACMDIOAR = s_eth.mdio_cr
                   | ((uint32_t)(phy_addr & 0x1Fu) << ETH_MACMDIOAR_PA_Pos)
                   | ((uint32_t)(reg & 0x1Fu) << ETH_MACMDIOAR_RDA_Pos)
                   | ETH_MACMDIOAR_MOC_RD
                   | ETH_MACMDIOAR_MB;

    if (wait_bits_clear(&ETH->MACMDIOAR, ETH_MACMDIOAR_MB, MDIO_TIMEOUT_MS) != ETH_OK)
        return ETH_ERR_TIMEOUT;
    *val = (uint16_t)(ETH->MACMDIODR & 0xFFFFu);
    return ETH_OK;
}

int stm32h7_eth_mdio_write(uint8_t phy_addr, uint8_t reg, uint16_t val)
{
    if (wait_bits_clear(&ETH->MACMDIOAR, ETH_MACMDIOAR_MB, MDIO_TIMEOUT_MS) != ETH_OK)
        return ETH_ERR_TIMEOUT;

    ETH->MACMDIODR = val;
    ETH->MACMDIOAR = s_eth.mdio_cr
                   | ((uint32_t)(phy_addr & 0x1Fu) << ETH_MACMDIOAR_PA_Pos)
                   | ((uint32_t)(reg & 0x1Fu) << ETH_MACMDIOAR_RDA_Pos)
                   | ETH_MACMDIOAR_MOC_WR
                   | ETH_MACMDIOAR_MB;

    return wait_bits_clear(&ETH->MACMDIOAR, ETH_MACMDIOAR_MB, MDIO_TIMEOUT_MS);
}

static int phy_bus_read(void *ctx, uint8_t addr, uint8_t reg, uint16_t *val)
{
    (void)ctx;
    return stm32h7_eth_mdio_read(addr, reg, val);
}

static int phy_bus_write(void *ctx, uint8_t addr, uint8_t reg, uint16_t val)
{
    (void)ctx;
    return stm32h7_eth_mdio_write(addr, reg, val);
}

/* ------------------------------------------------------------------ */
/* MAC / DMA setup                                                    */
/* ------------------------------------------------------------------ */

static void clocks_enable(void)
{
    /* RMII must be selected while the MAC is held in reset / unclocked. */
    RCC->APB4ENR |= RCC_APB4ENR_SYSCFGEN;
    (void)RCC->APB4ENR;
    SYSCFG->PMCR = (SYSCFG->PMCR & ~SYSCFG_PMCR_EPIS_SEL) | (4u << SYSCFG_PMCR_EPIS_SEL_Pos);
    (void)SYSCFG->PMCR;

    /* D2 SRAMs holding the DMA section. */
    RCC->AHB2ENR |= RCC_AHB2ENR_SRAM1EN | RCC_AHB2ENR_SRAM2EN | RCC_AHB2ENR_SRAM3EN;

    RCC->AHB1ENR |= RCC_AHB1ENR_ETH1MACEN | RCC_AHB1ENR_ETH1TXEN | RCC_AHB1ENR_ETH1RXEN;
    (void)RCC->AHB1ENR;

    RCC->AHB1RSTR |= RCC_AHB1RSTR_ETH1MACRST;
    RCC->AHB1RSTR &= ~RCC_AHB1RSTR_ETH1MACRST;
}

static void rx_desc_arm(unsigned i)
{
    dma_desc_t *d = &s_rx_desc[i];
    d->des0 = (uint32_t)s_rx_buf[i];
    d->des1 = 0;
    d->des2 = 0;
    __DMB();
    d->des3 = RDES3_OWN | RDES3_IOC | RDES3_BUF1V;
}

static void rings_init(void)
{
    for (unsigned i = 0; i < ETH_TX_DESC_CNT; i++) {
        s_tx_desc[i].des0 = (uint32_t)s_tx_buf[i];
        s_tx_desc[i].des1 = 0;
        s_tx_desc[i].des2 = 0;
        s_tx_desc[i].des3 = 0;
    }
    for (unsigned i = 0; i < ETH_RX_DESC_CNT; i++)
        rx_desc_arm(i);
    __DSB();

    s_eth.tx_idx = 0;
    s_eth.rx_idx = 0;

    ETH->DMACTDLAR = (uint32_t)&s_tx_desc[0];
    ETH->DMACTDRLR = ETH_TX_DESC_CNT - 1u;
    ETH->DMACTDTPR = (uint32_t)&s_tx_desc[0];

    ETH->DMACRDLAR = (uint32_t)&s_rx_desc[0];
    ETH->DMACRDRLR = ETH_RX_DESC_CNT - 1u;
    ETH->DMACRDTPR = (uint32_t)&s_rx_desc[ETH_RX_DESC_CNT - 1u];
}

static void mac_apply_link(eth_link_t link)
{
    uint32_t cr = ETH->MACCR;
    uint32_t enabled = cr & (ETH_MACCR_TE | ETH_MACCR_RE);

    /* Speed/duplex must only change while TX/RX are disabled. */
    cr &= ~(ETH_MACCR_TE | ETH_MACCR_RE | ETH_MACCR_FES | ETH_MACCR_DM);
    ETH->MACCR = cr;

    if (eth_link_is_100(link))
        cr |= ETH_MACCR_FES;
    if (eth_link_is_full(link))
        cr |= ETH_MACCR_DM;
    ETH->MACCR = cr | enabled;
}

static int h7eth_init(eth_port_t *port)
{
    uint32_t dma_addr = (uint32_t)&s_rx_desc[0];
    if (dma_addr >= DTCM_START && dma_addr < DTCM_END)
        return ETH_ERR_HW;   /* DTCM is not reachable by the ETH DMA: fix the linker script */

    eth_platform_rmii_pins_init();
    clocks_enable();

    /* Software reset. Needs the 50 MHz REF_CLK from the PHY to complete. */
    ETH->DMAMR |= ETH_DMAMR_SWR;
    if (wait_bits_clear(&ETH->DMAMR, ETH_DMAMR_SWR, ETH_RESET_TIMEOUT_MS) != ETH_OK)
        return ETH_ERR_HW;

    SystemCoreClockUpdate();
    uint32_t hclk = SystemD2Clock;   /* ETH sits on AHB1/2 of domain D2 */
    s_eth.mdio_cr = mdio_clock_range(hclk);
    ETH->MAC1USTCR = hclk / 1000000u - 1u;

    /* MAC: strip FCS on all frames, 100M full until the PHY says otherwise. */
    ETH->MACCR = ETH_MACCR_ACS | ETH_MACCR_CST | ETH_MACCR_FES | ETH_MACCR_DM;
    ETH->MACECR = 0;
    ETH->MACTFCR = 0;
    ETH->MACRFCR = 0;

    /* Filter: perfect unicast on MACA0 + broadcast + all multicast. */
    ETH->MACPFR = ETH_MACPFR_PM;
    ETH->MACA0HR = ((uint32_t)port->mac[5] << 8) | port->mac[4];
    ETH->MACA0LR = ((uint32_t)port->mac[3] << 24) | ((uint32_t)port->mac[2] << 16)
                 | ((uint32_t)port->mac[1] << 8) | port->mac[0];

    /* MTL: store and forward in both directions. */
    ETH->MTLTQOMR |= ETH_MTLTQOMR_TSF;
    ETH->MTLRQOMR |= ETH_MTLRQOMR_RSF;

    /* DMA */
    ETH->DMASBMR |= ETH_DMASBMR_AAL | ETH_DMASBMR_FB;
    ETH->DMACCR = 0;   /* DSL = 0: contiguous descriptors */
    ETH->DMACTCR = 32u << ETH_DMACTCR_TPBL_Pos;
    ETH->DMACRCR = (32u << ETH_DMACRCR_RPBL_Pos) | (ETH_BUF_SIZE << ETH_DMACRCR_RBSZ_Pos);
    ETH->DMACIER = 0;  /* polled */

    rings_init();

    /* PHY */
    s_eth.phy.read = phy_bus_read;
    s_eth.phy.write = phy_bus_write;
    s_eth.phy.ctx = NULL;
    int rc = eth_phy_init(&s_eth.phy);
    if (rc != ETH_OK)
        return rc;

    /* Start (same order as RM0433 / HAL_ETH_Start) */
    ETH->MACCR |= ETH_MACCR_TE;
    ETH->MACCR |= ETH_MACCR_RE;
    ETH->MTLTQOMR |= ETH_MTLTQOMR_FTQ;
    ETH->DMACTCR |= ETH_DMACTCR_ST;
    ETH->DMACRCR |= ETH_DMACRCR_SR;
    ETH->DMACSR = ETH_DMACSR_TPS | ETH_DMACSR_RPS;

    return ETH_OK;
}

/* ------------------------------------------------------------------ */
/* Data path                                                          */
/* ------------------------------------------------------------------ */

static int h7eth_send(eth_port_t *port, const eth_seg_t *segs, unsigned nsegs, uint16_t total_len)
{
    if (total_len > ETH_BUF_SIZE)
        return ETH_ERR_ARG;

    unsigned i = s_eth.tx_idx;
    dma_desc_t *d = &s_tx_desc[i];
    uint32_t des3 = d->des3;

    if (des3 & TDES3_OWN)
        return ETH_ERR_BUSY;

    /* Error status of the frame that previously used this descriptor. */
    if ((des3 & TDES3_LD) && (des3 & TDES3_WB_ES))
        port->stats.tx_errors++;

    uint8_t *dst = s_tx_buf[i];
    uint16_t copied = 0;
    for (unsigned s = 0; s < nsegs; s++) {
        if ((uint32_t)copied + segs[s].len > total_len)
            return ETH_ERR_ARG;
        memcpy(dst + copied, segs[s].data, segs[s].len);
        copied += segs[s].len;
    }
    if (copied != total_len)
        return ETH_ERR_ARG;

    /* CPC = 00: MAC appends padding and FCS. CIC = 00: no checksum offload. */
    d->des0 = (uint32_t)dst;
    d->des1 = 0;
    d->des2 = total_len & TDES2_B1L_MSK;
    __DMB();
    d->des3 = TDES3_OWN | TDES3_FD | TDES3_LD | (total_len & TDES3_FL_MSK);
    __DSB();

    i = (i + 1u) % ETH_TX_DESC_CNT;
    s_eth.tx_idx = i;
    ETH->DMACTDTPR = (uint32_t)&s_tx_desc[i];   /* kick / resume TX DMA */
    return ETH_OK;
}

static unsigned h7eth_poll_rx(eth_port_t *port, unsigned budget)
{
    unsigned n = 0;

    while (n < budget) {
        unsigned i = s_eth.rx_idx;
        dma_desc_t *d = &s_rx_desc[i];
        uint32_t des3 = d->des3;

        if (des3 & RDES3_OWN)
            break;
        __DMB();

        if (des3 & RDES3_WB_CTXT) {
            /* Timestamp context descriptor, not used. */
        } else if ((des3 & (RDES3_WB_FD | RDES3_WB_LD)) != (RDES3_WB_FD | RDES3_WB_LD)) {
            /* Frame spread over several descriptors: larger than ETH_BUF_SIZE. */
            port->stats.rx_errors++;
        } else if (des3 & RDES3_WB_ES) {
            port->stats.rx_errors++;
        } else {
            uint16_t len = (uint16_t)(des3 & RDES3_WB_PL_MSK);   /* FCS already stripped */
            eth_port_deliver(port, s_rx_buf[i], len);
            n++;
        }

        rx_desc_arm(i);
        __DSB();
        ETH->DMACRDTPR = (uint32_t)d;
        s_eth.rx_idx = (i + 1u) % ETH_RX_DESC_CNT;
    }

    uint32_t sr = ETH->DMACSR;
    if (sr & ETH_DMACSR_RBU) {
        /* RX DMA ran out of descriptors and suspended; the tail pointer
         * writes above resume it, just acknowledge the flag. */
        port->stats.rx_errors++;
        ETH->DMACSR = ETH_DMACSR_RBU | ETH_DMACSR_AIS;
    }
    if (sr & ETH_DMACSR_FBE) {
        port->stats.hw_errors++;
        ETH->DMACSR = ETH_DMACSR_FBE | ETH_DMACSR_AIS;
    }
    return n;
}

static eth_link_t h7eth_link_poll(eth_port_t *port)
{
    eth_link_t link = eth_phy_get_link(&s_eth.phy);
    if (link != port->link && link != ETH_LINK_DOWN)
        mac_apply_link(link);
    return link;
}

static const eth_port_ops_t s_ops = {
    .init      = h7eth_init,
    .send      = h7eth_send,
    .poll_rx   = h7eth_poll_rx,
    .link_poll = h7eth_link_poll,
};

void stm32h7_eth_port_create(eth_port_t *port, const char *name,
                             const uint8_t mac[ETH_MAC_LEN], uint8_t phy_addr)
{
    memset(port, 0, sizeof(*port));
    memset(&s_eth, 0, sizeof(s_eth));
    port->name = name;
    port->ops = &s_ops;
    port->drv = &s_eth;
    memcpy(port->mac, mac, ETH_MAC_LEN);
    s_eth.phy.addr = phy_addr;
}
