/*
 * ksz8851snl.c - Microchip KSZ8851SNL driver, polled, bare metal.
 *
 * SPI protocol (KSZ8851SNL datasheet, "Serial Peripheral Interface"):
 *   register access: 2 command bytes
 *       byte0 = opcode[7:6] | byte_enable[5:2] | addr[7:6]
 *       byte1 = addr[5:2] << 4
 *   then data, little endian.
 *   FIFO access: 1 opcode byte, then the data stream.
 */
#include "ksz8851snl.h"

#include <string.h>

#include "eth_platform.h"

/* SPI opcodes */
#define OP_REG_RD           0x00u
#define OP_REG_WR           0x40u
#define OP_RXQ_RD           0x80u
#define OP_TXQ_WR           0xC0u

/* Registers */
#define REG_MARL            0x10u
#define REG_MARM            0x12u
#define REG_MARH            0x14u
#define REG_GRR             0x26u
#define REG_TXCR            0x70u
#define REG_RXCR1           0x74u
#define REG_RXCR2           0x76u
#define REG_TXMIR           0x78u
#define REG_RXFHSR          0x7Cu   /* + RXFHBCR at 0x7E, read as 32 bit */
#define REG_TXQCR           0x80u
#define REG_RXQCR           0x82u
#define REG_TXFDPR          0x84u
#define REG_RXFDPR          0x86u
#define REG_IER             0x90u
#define REG_ISR             0x92u
#define REG_RXFCTR          0x9Cu
#define REG_MAHTR0          0xA0u
#define REG_CIDER           0xC0u
#define REG_P1SR            0xF8u

#define GRR_GSR             (1u << 0)

#define TXCR_TXE            (1u << 0)
#define TXCR_TXCRC          (1u << 1)
#define TXCR_TXPE           (1u << 2)
#define TXCR_TXFCE          (1u << 3)

#define RXCR1_RXE           (1u << 0)
#define RXCR1_RXME          (1u << 6)
#define RXCR1_RXUE          (1u << 5)
#define RXCR1_RXBE          (1u << 7)
#define RXCR1_RXMAFMA       (1u << 8)
#define RXCR1_RXPAFMA       (1u << 11)

#define RXCR2_SRDBL_FRAME   (4u << 5)

#define TXQCR_METFE         (1u << 0)

#define RXQCR_RRXEF         (1u << 0)
#define RXQCR_SDA           (1u << 3)
#define RXQCR_ADRFE         (1u << 4)
#define RXQCR_RXFCTE        (1u << 5)

#define FDPR_AUTO_INC       (1u << 14)

#define IRQ_RXOI            (1u << 11)
#define IRQ_RXI             (1u << 13)
#define IRQ_LCI             (1u << 15)

#define RXFSHR_RXFV         (1u << 15)
#define RXFSHR_ERRORS       0x0017u  /* CRC, MII, too long, runt */

#define P1SR_LINK_GOOD      (1u << 5)
#define P1SR_OP_FDX         (1u << 9)
#define P1SR_OP_100M        (1u << 10)

#define CIDER_ID            0x8870u
#define CIDER_ID_MASK       0xFFF0u

#define TXMIR_MASK          0x1FFFu
#define RXFHBCR_MASK        0x0FFFu
#define ETH_FCS_LEN         4u

#define ALIGN4(x)           (((x) + 3u) & ~3u)

/* ------------------------------------------------------------------ */
/* SPI register / FIFO access                                         */
/* ------------------------------------------------------------------ */

static void make_cmd(uint8_t cmd[2], uint8_t op, uint8_t reg, uint8_t byte_en)
{
    cmd[0] = (uint8_t)(op | (byte_en << 2) | (reg >> 6));
    cmd[1] = (uint8_t)((reg << 2) & 0xF0u);
}

static uint8_t byte_en16(uint8_t reg)
{
    return (reg & 2u) ? 0x0Cu : 0x03u;
}

uint16_t ksz8851_read_reg(ksz8851_t *dev, uint8_t reg)
{
    uint8_t cmd[2], rx[2];

    make_cmd(cmd, OP_REG_RD, reg, byte_en16(reg));
    dev->bus.cs(dev->bus.ctx, true);
    dev->bus.xfer(dev->bus.ctx, cmd, NULL, 2);
    dev->bus.xfer(dev->bus.ctx, NULL, rx, 2);
    dev->bus.cs(dev->bus.ctx, false);
    return (uint16_t)(rx[0] | (rx[1] << 8));
}

void ksz8851_write_reg(ksz8851_t *dev, uint8_t reg, uint16_t val)
{
    uint8_t buf[4];

    make_cmd(buf, OP_REG_WR, reg, byte_en16(reg));
    buf[2] = (uint8_t)(val & 0xFFu);
    buf[3] = (uint8_t)(val >> 8);
    dev->bus.cs(dev->bus.ctx, true);
    dev->bus.xfer(dev->bus.ctx, buf, NULL, 4);
    dev->bus.cs(dev->bus.ctx, false);
}

static uint32_t read_reg32(ksz8851_t *dev, uint8_t reg)
{
    uint8_t cmd[2], rx[4];

    make_cmd(cmd, OP_REG_RD, reg, 0x0Fu);
    dev->bus.cs(dev->bus.ctx, true);
    dev->bus.xfer(dev->bus.ctx, cmd, NULL, 2);
    dev->bus.xfer(dev->bus.ctx, NULL, rx, 4);
    dev->bus.cs(dev->bus.ctx, false);
    return (uint32_t)rx[0] | ((uint32_t)rx[1] << 8) | ((uint32_t)rx[2] << 16) | ((uint32_t)rx[3] << 24);
}

static void read_rx_fifo(ksz8851_t *dev, uint8_t *buf, uint16_t len)
{
    uint8_t op = OP_RXQ_RD;

    dev->bus.cs(dev->bus.ctx, true);
    dev->bus.xfer(dev->bus.ctx, &op, NULL, 1);
    dev->bus.xfer(dev->bus.ctx, NULL, buf, len);
    dev->bus.cs(dev->bus.ctx, false);
}

/* ------------------------------------------------------------------ */
/* Port operations                                                    */
/* ------------------------------------------------------------------ */

static int ksz_init(eth_port_t *port)
{
    ksz8851_t *dev = port->drv;

    if (dev->bus.cs == NULL || dev->bus.xfer == NULL)
        return ETH_ERR_ARG;

    if (dev->bus.hw_reset != NULL)
        dev->bus.hw_reset(dev->bus.ctx);

    ksz8851_write_reg(dev, REG_GRR, GRR_GSR);
    eth_platform_delay_ms(10);
    ksz8851_write_reg(dev, REG_GRR, 0);
    eth_platform_delay_ms(10);

    dev->chip_id = ksz8851_read_reg(dev, REG_CIDER);
    if ((dev->chip_id & CIDER_ID_MASK) != CIDER_ID)
        return ETH_ERR_HW;

    ksz8851_write_reg(dev, REG_MARH, (uint16_t)((port->mac[0] << 8) | port->mac[1]));
    ksz8851_write_reg(dev, REG_MARM, (uint16_t)((port->mac[2] << 8) | port->mac[3]));
    ksz8851_write_reg(dev, REG_MARL, (uint16_t)((port->mac[4] << 8) | port->mac[5]));

    /* TX: enable, add FCS, pad short frames, flow control. */
    ksz8851_write_reg(dev, REG_TXCR, TXCR_TXE | TXCR_TXCRC | TXCR_TXPE | TXCR_TXFCE);
    ksz8851_write_reg(dev, REG_TXFDPR, FDPR_AUTO_INC);

    /* RX: interrupt per frame, auto-dequeue, auto-increment pointer. */
    ksz8851_write_reg(dev, REG_RXFDPR, FDPR_AUTO_INC);
    ksz8851_write_reg(dev, REG_RXFCTR, 1);
    dev->rxqcr = RXQCR_RXFCTE | RXQCR_ADRFE;
    ksz8851_write_reg(dev, REG_RXQCR, dev->rxqcr);

    /* Accept own unicast, broadcast and all multicast (hash = all ones). */
    for (uint8_t r = 0; r < 4u; r++)
        ksz8851_write_reg(dev, (uint8_t)(REG_MAHTR0 + 2u * r), 0xFFFFu);
    ksz8851_write_reg(dev, REG_RXCR1, RXCR1_RXE | RXCR1_RXUE | RXCR1_RXBE | RXCR1_RXME
                                     | RXCR1_RXMAFMA | RXCR1_RXPAFMA);
    ksz8851_write_reg(dev, REG_RXCR2, RXCR2_SRDBL_FRAME);

    ksz8851_write_reg(dev, REG_ISR, 0xFFFFu);
    ksz8851_write_reg(dev, REG_IER, IRQ_RXI | IRQ_RXOI | IRQ_LCI);
    return ETH_OK;
}

static int ksz_send(eth_port_t *port, const eth_seg_t *segs, unsigned nsegs, uint16_t total_len)
{
    ksz8851_t *dev = port->drv;
    static const uint8_t pad[3] = { 0, 0, 0 };

    /* Previous manual enqueue still in progress. */
    if (ksz8851_read_reg(dev, REG_TXQCR) & TXQCR_METFE)
        return ETH_ERR_BUSY;

    uint16_t needed = (uint16_t)(ALIGN4(total_len) + 4u);
    if ((ksz8851_read_reg(dev, REG_TXMIR) & TXMIR_MASK) < needed)
        return ETH_ERR_BUSY;

    uint8_t hdr[5];
    hdr[0] = OP_TXQ_WR;
    hdr[1] = (uint8_t)(dev->frame_id++ & 0x3Fu);   /* control word: frame id */
    hdr[2] = 0;
    hdr[3] = (uint8_t)(total_len & 0xFFu);         /* byte count */
    hdr[4] = (uint8_t)(total_len >> 8);

    ksz8851_write_reg(dev, REG_RXQCR, dev->rxqcr | RXQCR_SDA);
    dev->bus.cs(dev->bus.ctx, true);
    dev->bus.xfer(dev->bus.ctx, hdr, NULL, sizeof(hdr));
    for (unsigned s = 0; s < nsegs; s++)
        dev->bus.xfer(dev->bus.ctx, segs[s].data, NULL, segs[s].len);
    if (ALIGN4(total_len) != total_len)
        dev->bus.xfer(dev->bus.ctx, pad, NULL, (uint16_t)(ALIGN4(total_len) - total_len));
    dev->bus.cs(dev->bus.ctx, false);
    ksz8851_write_reg(dev, REG_RXQCR, dev->rxqcr);

    ksz8851_write_reg(dev, REG_TXQCR, TXQCR_METFE);
    return ETH_OK;
}

static void release_rx_frame(ksz8851_t *dev)
{
    ksz8851_write_reg(dev, REG_RXQCR, dev->rxqcr | RXQCR_RRXEF);
    for (unsigned i = 0; i < 100u; i++) {
        if (!(ksz8851_read_reg(dev, REG_RXQCR) & RXQCR_RRXEF))
            break;
    }
}

static unsigned ksz_poll_rx(eth_port_t *port, unsigned budget)
{
    ksz8851_t *dev = port->drv;
    (void)budget;   /* RXFCTR is only latched on RXI, so the queue is always drained */

    uint16_t isr = ksz8851_read_reg(dev, REG_ISR);
    if (isr & IRQ_LCI)
        ksz8851_write_reg(dev, REG_ISR, IRQ_LCI);   /* link handled by link_poll */
    if (isr & IRQ_RXOI)
        port->stats.rx_errors++;
    if (!(isr & IRQ_RXI))
        return 0;
    ksz8851_write_reg(dev, REG_ISR, (uint16_t)(isr & (IRQ_RXI | IRQ_RXOI)));

    unsigned frames = (ksz8851_read_reg(dev, REG_RXFCTR) >> 8) & 0xFFu;
    unsigned n = 0;

    while (frames--) {
        uint32_t h = read_reg32(dev, REG_RXFHSR);
        uint16_t status = (uint16_t)(h & 0xFFFFu);
        uint16_t len = (uint16_t)((h >> 16) & RXFHBCR_MASK);   /* includes FCS */

        if (!(status & RXFSHR_RXFV) || (status & RXFSHR_ERRORS) ||
            len <= ETH_HDR_LEN + ETH_FCS_LEN || ALIGN4(len) + 8u > sizeof(dev->rx_buf)) {
            port->stats.rx_errors++;
            release_rx_frame(dev);
            continue;
        }

        ksz8851_write_reg(dev, REG_RXFDPR, FDPR_AUTO_INC);
        ksz8851_write_reg(dev, REG_RXQCR, dev->rxqcr | RXQCR_SDA);
        /* 4 dummy bytes + 2 status + 2 byte count precede the frame. */
        read_rx_fifo(dev, dev->rx_buf, (uint16_t)(ALIGN4(len) + 8u));
        ksz8851_write_reg(dev, REG_RXQCR, dev->rxqcr);

        eth_port_deliver(port, &dev->rx_buf[8], (uint16_t)(len - ETH_FCS_LEN));
        n++;
    }
    return n;
}

static eth_link_t ksz_link_poll(eth_port_t *port)
{
    ksz8851_t *dev = port->drv;
    uint16_t sr = ksz8851_read_reg(dev, REG_P1SR);

    if (!(sr & P1SR_LINK_GOOD))
        return ETH_LINK_DOWN;
    if (sr & P1SR_OP_100M)
        return (sr & P1SR_OP_FDX) ? ETH_LINK_100_FULL : ETH_LINK_100_HALF;
    return (sr & P1SR_OP_FDX) ? ETH_LINK_10_FULL : ETH_LINK_10_HALF;
}

static const eth_port_ops_t s_ops = {
    .init      = ksz_init,
    .send      = ksz_send,
    .poll_rx   = ksz_poll_rx,
    .link_poll = ksz_link_poll,
};

void ksz8851_port_create(eth_port_t *port, ksz8851_t *dev, const char *name,
                         const uint8_t mac[ETH_MAC_LEN])
{
    memset(port, 0, sizeof(*port));
    port->name = name;
    port->ops = &s_ops;
    port->drv = dev;
    memcpy(port->mac, mac, ETH_MAC_LEN);
}
