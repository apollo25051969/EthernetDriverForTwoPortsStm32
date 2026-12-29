/*
 * at25640b.c - AT25640B SPI EEPROM, device protocol only (no MCU registers).
 */
#include "at25640b.h"

#include <stddef.h>

#define CMD_WRITE   0x02u
#define CMD_READ    0x03u
#define CMD_WRDI    0x04u
#define CMD_RDSR    0x05u
#define CMD_WREN    0x06u

#define SR_BUSY     0x01u
#define SR_WEL      0x02u
#define SR_BP_POS   2u
#define SR_BP_MSK   0x03u

/* Write cycle is 5 ms max. */
#define READY_TIMEOUT_MS  10u

static int xfer(at25640b_t *dev, const uint8_t *cmd, uint32_t cmd_len,
                const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    if (dev->bus.transfer(dev->bus.ctx, cmd, cmd_len, tx, rx, len) != 0)
        return AT25640B_ERR_BUS;
    return AT25640B_OK;
}

static int command(at25640b_t *dev, uint8_t cmd)
{
    return xfer(dev, &cmd, 1, NULL, NULL, 0);
}

static int read_status(at25640b_t *dev, uint8_t *sr)
{
    const uint8_t cmd = CMD_RDSR;
    return xfer(dev, &cmd, 1, NULL, sr, 1);
}

/* Wait for the end of a write cycle; *sr gets the final status. During the
 * cycle the chip ignores everything except RDSR. */
static int wait_ready(at25640b_t *dev, uint8_t *sr)
{
    uint32_t t0 = dev->bus.millis();

    for (;;) {
        /* Sample the time first, so that a long interrupt between the two
         * cannot cause a timeout without a fresh look at the status. */
        uint32_t elapsed = dev->bus.millis() - t0;
        int rc = read_status(dev, sr);
        if (rc != AT25640B_OK)
            return rc;
        if (!(*sr & SR_BUSY))
            return AT25640B_OK;
        if (elapsed > READY_TIMEOUT_MS)
            return AT25640B_ERR_TIMEOUT;
    }
}

/* Set the write enable latch and verify it. */
static int write_enable(at25640b_t *dev)
{
    uint8_t sr;
    int rc = command(dev, CMD_WREN);
    if (rc == AT25640B_OK)
        rc = read_status(dev, &sr);
    if (rc != AT25640B_OK)
        return rc;
    return ((sr & (SR_BUSY | SR_WEL)) == SR_WEL) ? AT25640B_OK : AT25640B_ERR_NODEV;
}

/* First block-protected address for BP1:BP0 = none, 1/4, 1/2, all. */
static uint32_t protect_start(uint8_t sr)
{
    static const uint16_t start[4] = { AT25640B_SIZE, 0x1800u, 0x1000u, 0x0000u };
    return start[(sr >> SR_BP_POS) & SR_BP_MSK];
}

static int range_ok(uint16_t addr, uint32_t len)
{
    return addr < AT25640B_SIZE && len <= AT25640B_SIZE - addr;
}

int at25640b_init(at25640b_t *dev, const at25640b_bus_t *bus)
{
    uint8_t sr;
    int rc;

    if (dev == NULL || bus == NULL || bus->transfer == NULL || bus->millis == NULL)
        return AT25640B_ERR_PARAM;
    dev->bus = *bus;

    /* An MCU reset may have hit a write cycle that is still running. */
    rc = wait_ready(dev, &sr);
    if (rc != AT25640B_OK)
        return rc;

    /* The chip has no ID register: toggling the write enable latch is the
     * only presence check that leaves the memory alone. */
    rc = write_enable(dev);
    if (rc != AT25640B_OK)
        return rc;
    rc = command(dev, CMD_WRDI);
    if (rc != AT25640B_OK)
        return rc;
    rc = read_status(dev, &sr);
    if (rc != AT25640B_OK)
        return rc;
    return (sr & (SR_BUSY | SR_WEL)) ? AT25640B_ERR_NODEV : AT25640B_OK;
}

int at25640b_read(at25640b_t *dev, uint16_t addr, void *buf, uint32_t len)
{
    const uint8_t cmd[3] = { CMD_READ, (uint8_t)(addr >> 8), (uint8_t)addr };
    uint8_t sr;
    int rc;

    if (dev == NULL || !range_ok(addr, len) || (buf == NULL && len != 0u))
        return AT25640B_ERR_PARAM;
    if (len == 0u)
        return AT25640B_OK;

    /* Only busy here if an earlier write returned an error. */
    rc = wait_ready(dev, &sr);
    if (rc != AT25640B_OK)
        return rc;
    return xfer(dev, cmd, sizeof cmd, NULL, buf, len);
}

int at25640b_write(at25640b_t *dev, uint16_t addr, const void *buf, uint32_t len)
{
    const uint8_t *src = buf;
    uint8_t sr;
    int rc;

    if (dev == NULL || !range_ok(addr, len) || (buf == NULL && len != 0u))
        return AT25640B_ERR_PARAM;
    if (len == 0u)
        return AT25640B_OK;

    rc = wait_ready(dev, &sr);
    if (rc != AT25640B_OK)
        return rc;
    /* The chip silently ignores writes to protected blocks. */
    if (addr + len > protect_start(sr))
        return AT25640B_ERR_PROTECT;

    while (len != 0u) {
        const uint8_t cmd[3] = { CMD_WRITE, (uint8_t)(addr >> 8), (uint8_t)addr };
        /* The address wraps inside a page, so never cross a boundary. */
        uint32_t n = AT25640B_PAGE_SIZE - (addr % AT25640B_PAGE_SIZE);
        if (n > len)
            n = len;

        rc = write_enable(dev);   /* the latch clears after every write */
        if (rc == AT25640B_OK)
            rc = xfer(dev, cmd, sizeof cmd, src, NULL, n);
        if (rc == AT25640B_OK)
            rc = wait_ready(dev, &sr);
        if (rc != AT25640B_OK)
            return rc;

        addr = (uint16_t)(addr + n);
        src += n;
        len -= n;
    }
    return AT25640B_OK;
}

int at25640b_read_byte(at25640b_t *dev, uint16_t addr, uint8_t *val)
{
    return at25640b_read(dev, addr, val, 1);
}

int at25640b_write_byte(at25640b_t *dev, uint16_t addr, uint8_t val)
{
    return at25640b_write(dev, addr, &val, 1);
}
