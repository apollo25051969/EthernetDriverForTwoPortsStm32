/*
 * ksz8851snl.h - Microchip KSZ8851SNL single-port Ethernet controller (SPI).
 *
 * The chip contains MAC + PHY + 18 KB frame buffers, so it works as a second,
 * fully independent Ethernet port. The driver is MCU independent: it only
 * needs the SPI bus functions in ksz8851_bus_t.
 */
#ifndef KSZ8851SNL_H
#define KSZ8851SNL_H

#include <stdbool.h>
#include <stdint.h>

#include "eth_config.h"
#include "eth_port.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* Drive chip select: asserted = true -> CS low. */
    void (*cs)(void *ctx, bool asserted);
    /* Full duplex transfer of len bytes. tx == NULL: send 0xFF.
     * rx == NULL: discard received bytes. */
    int  (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len);
    /* Optional hardware reset pulse on RSTN (may be NULL). */
    void (*hw_reset)(void *ctx);
    void *ctx;
} ksz8851_bus_t;

typedef struct {
    ksz8851_bus_t bus;
    uint16_t      rxqcr;      /* RXQCR base value */
    uint8_t       frame_id;
    uint16_t      chip_id;
    uint8_t       rx_buf[ETH_BUF_SIZE + 8u] __attribute__((aligned(4)));
} ksz8851_t;

/* dev->bus must be filled before calling eth_port_init(). */
void ksz8851_port_create(eth_port_t *port, ksz8851_t *dev, const char *name,
                         const uint8_t mac[ETH_MAC_LEN]);

uint16_t ksz8851_read_reg(ksz8851_t *dev, uint8_t reg);
void     ksz8851_write_reg(ksz8851_t *dev, uint8_t reg, uint16_t val);

#ifdef __cplusplus
}
#endif

#endif /* KSZ8851SNL_H */
