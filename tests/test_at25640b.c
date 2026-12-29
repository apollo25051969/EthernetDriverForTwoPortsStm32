/*
 * test_at25640b.c - Host test of the AT25640B driver against a simulated
 * chip. Run with "make test" (native gcc, no hardware).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "at25640b.h"

/* Report the line of the failed test and stop. */
static void fail(int line)
{
    printf("test_at25640b.c:%d: FAILED\n", line);
    exit(1);
}

static struct {
    uint8_t  mem[AT25640B_SIZE];
    uint8_t  bp;
    int      wel, stuck, fail, absent, writes;
    uint64_t now_us, busy_until;
} sim;

static uint32_t sim_millis(void) { return (uint32_t)(sim.now_us / 1000u); }

static int sim_transfer(void *ctx, const uint8_t *cmd, uint32_t cmd_len,
                        const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    (void)ctx;
    int busy = sim.stuck || sim.busy_until > sim.now_us;
    sim.now_us += cmd_len + len;
    if (sim.fail)
        return -1;
    if (rx)
        memset(rx, 0, len);
    if (sim.absent)
        return 0;
    if (cmd[0] == 0x05) {
        rx[0] = busy ? 0xFF : (uint8_t)((sim.bp << 2) | (sim.wel << 1));
        return 0;
    }
    if (busy)   /* the real chip would ignore the command */
        fail(__LINE__);
    if (cmd[0] == 0x06) {
        sim.wel = 1;
    } else if (cmd[0] == 0x04) {
        sim.wel = 0;
    } else {
        if (cmd_len != 3)
            fail(__LINE__);
        uint32_t a = ((uint32_t)cmd[1] << 8 | cmd[2]) % AT25640B_SIZE;
        if (cmd[0] == 0x03) {
            for (uint32_t i = 0; i < len; i++)
                rx[i] = sim.mem[(a + i) % AT25640B_SIZE];
        } else {
            if (cmd[0] != 0x02)
                fail(__LINE__);
            if (!sim.wel)
                fail(__LINE__);
            for (uint32_t i = 0; i < len; i++)   /* wraps inside the page */
                sim.mem[(a & ~31u) | ((a + i) & 31u)] = tx[i];
            sim.wel = 0;
            sim.writes++;
            sim.busy_until = sim.now_us + 5000u;
        }
    }
    return 0;
}

int main(void)
{
    static uint8_t ref[AT25640B_SIZE], buf[AT25640B_SIZE];
    const at25640b_bus_t bus = { sim_transfer, sim_millis, NULL };
    at25640b_t dev;
    uint8_t v;

    memset(sim.mem, 0xFF, sizeof sim.mem);
    memset(ref, 0xFF, sizeof ref);
    sim.now_us = 0xFFFFFFFEull * 1000u;    /* millis wraps during the test */
    sim.busy_until = sim.now_us + 3000u;   /* reset during a write cycle */
    if (at25640b_init(&dev, &bus) != AT25640B_OK)
        fail(__LINE__);
    if (sim.wel || sim.writes != 0)
        fail(__LINE__);

    /* single bytes, first and last address */
    if (at25640b_write_byte(&dev, 0, 0xA5) != AT25640B_OK)
        fail(__LINE__);
    if (at25640b_write_byte(&dev, 0x1FFF, 0x5A) != AT25640B_OK)
        fail(__LINE__);
    if (at25640b_read_byte(&dev, 0, &v) != AT25640B_OK || v != 0xA5)
        fail(__LINE__);
    if (at25640b_read_byte(&dev, 0x1FFF, &v) != AT25640B_OK || v != 0x5A)
        fail(__LINE__);
    ref[0] = 0xA5;
    ref[0x1FFF] = 0x5A;

    /* page splitting: 30..69 touches three pages */
    sim.writes = 0;
    for (unsigned i = 0; i < 40; i++)
        ref[30 + i] = (uint8_t)i;
    if (at25640b_write(&dev, 30, &ref[30], 40) != AT25640B_OK)
        fail(__LINE__);
    if (sim.writes != 3)
        fail(__LINE__);

    /* random ranges, whole array compared each time */
    srand(1);
    for (int n = 0; n < 2000; n++) {
        uint32_t a = (uint32_t)rand() % AT25640B_SIZE;
        uint32_t l = (uint32_t)rand() % 200u;
        if (l > AT25640B_SIZE - a)
            l = AT25640B_SIZE - a;
        for (uint32_t i = 0; i < l; i++)
            ref[a + i] = (uint8_t)rand();
        if (at25640b_write(&dev, (uint16_t)a, &ref[a], l) != AT25640B_OK)
            fail(__LINE__);
        if (memcmp(sim.mem, ref, sizeof ref) != 0)
            fail(__LINE__);
        if (at25640b_read(&dev, (uint16_t)a, buf, l) != AT25640B_OK)
            fail(__LINE__);
        if (memcmp(buf, &ref[a], l) != 0)
            fail(__LINE__);
    }

    /* whole chip */
    for (unsigned i = 0; i < sizeof ref; i++)
        ref[i] = (uint8_t)(i * 7u + (i >> 8));
    if (at25640b_write(&dev, 0, ref, sizeof ref) != AT25640B_OK)
        fail(__LINE__);
    if (at25640b_read(&dev, 0, buf, sizeof buf) != AT25640B_OK)
        fail(__LINE__);
    if (memcmp(buf, ref, sizeof ref) != 0)
        fail(__LINE__);

    /* bad parameters */
    sim.writes = 0;
    if (at25640b_write(&dev, 0x1FFF, ref, 2) != AT25640B_ERR_PARAM)
        fail(__LINE__);
    if (at25640b_read(&dev, 0x2000, buf, 1) != AT25640B_ERR_PARAM)
        fail(__LINE__);
    if (at25640b_read(&dev, 1, buf, 0xFFFFFFFFu) != AT25640B_ERR_PARAM)
        fail(__LINE__);
    if (at25640b_read_byte(&dev, 0, NULL) != AT25640B_ERR_PARAM)
        fail(__LINE__);
    if (at25640b_write(&dev, 0, NULL, 0) != AT25640B_OK)
        fail(__LINE__);

    /* block protection: upper half */
    sim.bp = 2;
    if (at25640b_write(&dev, 0x0FFF, ref, 2) != AT25640B_ERR_PROTECT)
        fail(__LINE__);
    if (sim.writes != 0)
        fail(__LINE__);
    if (at25640b_write_byte(&dev, 0x0FFF, 1) != AT25640B_OK)
        fail(__LINE__);
    sim.bp = 0;

    /* faults */
    sim.stuck = 1;
    if (at25640b_write_byte(&dev, 0, 1) != AT25640B_ERR_TIMEOUT)
        fail(__LINE__);
    sim.stuck = 0;
    sim.fail = 1;
    if (at25640b_read_byte(&dev, 0, &v) != AT25640B_ERR_BUS)
        fail(__LINE__);
    sim.fail = 0;
    sim.absent = 1;
    if (at25640b_init(&dev, &bus) != AT25640B_ERR_NODEV)
        fail(__LINE__);

    printf("test_at25640b: all passed\n");
    return 0;
}
