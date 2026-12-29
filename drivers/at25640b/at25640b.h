/*
 * at25640b.h - Microchip/Atmel AT25640B 64-Kbit (8192 x 8) SPI EEPROM.
 *
 * Blocking, no interrupts, not reentrant: call from the main loop only.
 * The bus is reached through at25640b_bus_t; bsp/bsp_eeprom.c provides it
 * for SPI1 with chip select on PK5.
 */
#ifndef AT25640B_H
#define AT25640B_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AT25640B_SIZE        8192u   /* bytes, addresses 0x0000..0x1FFF */
#define AT25640B_PAGE_SIZE   32u

#define AT25640B_OK            0
#define AT25640B_ERR_PARAM    (-1)   /* NULL pointer or range outside the chip */
#define AT25640B_ERR_BUS      (-2)   /* SPI transfer failed */
#define AT25640B_ERR_TIMEOUT  (-3)   /* chip stayed busy */
#define AT25640B_ERR_NODEV    (-4)   /* chip does not accept Write Enable */
#define AT25640B_ERR_PROTECT  (-5)   /* range is block protected (BP1:BP0) */

typedef struct {
    /* One chip-select cycle: CS low, send cmd[cmd_len], then either receive
     * len bytes into rx or send len bytes from tx, CS high. At most one of
     * tx and rx is set; both are NULL when len is 0. Returns 0 on success. */
    int      (*transfer)(void *ctx, const uint8_t *cmd, uint32_t cmd_len,
                         const uint8_t *tx, uint8_t *rx, uint32_t len);
    uint32_t (*millis)(void);        /* free-running ms counter */
    void      *ctx;
} at25640b_bus_t;

typedef struct {
    at25640b_bus_t bus;
} at25640b_t;

/* Store the bus and check that the chip answers. Does not change memory. */
int at25640b_init(at25640b_t *dev, const at25640b_bus_t *bus);

int at25640b_read_byte(at25640b_t *dev, uint16_t addr, uint8_t *val);
int at25640b_write_byte(at25640b_t *dev, uint16_t addr, uint8_t val);

/* Any address and length inside the chip; len == 0 does nothing.
 * Writes are split at page boundaries and return once the data is stored
 * (up to 5 ms per page). If a write fails midway, earlier pages keep the
 * new data. The data is not read back. */
int at25640b_read(at25640b_t *dev, uint16_t addr, void *buf, uint32_t len);
int at25640b_write(at25640b_t *dev, uint16_t addr, const void *buf, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* AT25640B_H */
