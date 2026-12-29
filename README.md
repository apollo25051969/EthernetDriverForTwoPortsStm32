# Ethernet driver for STM32H743 — eth0 with two TCP/UDP ports, bare metal

Bare-metal (no RTOS) Ethernet driver for the **STM32H7x3I-EVAL2** board
(STM32H743I-EVAL2 or STM32H753I-EVAL2, main board MB1246 RevE), using the
MCU's internal Ethernet MAC (**eth0**) and the on-board LAN8742A PHY (U5), with lwIP (`NO_SYS=1`) and a small module for running **two network
ports** (TCP and/or UDP) on that one interface.

Default example:

| | Protocol | Port | Behaviour |
|---|---|---|---|
| eth0 | IPv4 static | 192.168.1.10/24 | answers ping |
| Port 1 | TCP | 5000 | echo server |
| Port 2 | UDP | 6000 | echo server |

IP address, protocols and port numbers are set in `config/app_config.h`.

```
   your code:  port1_rx()           port2_rx()
                   │                    │
               net_ports (TCP/UDP ports, lwIP raw API)
                            │
                lwIP (NO_SYS, polled from main loop)
                            │
               ethernetif (lwIP netif glue)
                            │
               eth_port  (eth0: init / send / poll)
                            │
        stm32h7_eth (MAC + DMA rings)  ── eth_phy (MDIO, generic)
                            │                    │
                         RMII ─────────── LAN8742A ── RJ45 (CN1)
```

## Design

* **No OS, no interrupts.** The main loop calls `eth_port_poll()` and
  `sys_check_timeouts()`; every callback runs in that context, so there is
  no locking.
* **MAC driver** (`drivers/stm32h7_eth`) is register level, no HAL needed:
  ring-mode DMA with 8 RX / 4 TX descriptors of 1536 bytes, store-and-forward,
  FCS stripped by hardware, padding/FCS added by the MAC on TX.
  Speed and duplex follow the PHY automatically.
* **DMA memory** (descriptors + buffers, 18.6 KB) is in section `.eth_dma`
  at `0x30040000` (D2 SRAM3) and marked **non-cacheable by the MPU**, so the
  data path needs no cache maintenance. The driver refuses to start if that
  section ends up in DTCM, which the Ethernet DMA cannot reach.
* **PHY driver** (`drivers/phy`) uses only standard IEEE 802.3 registers and
  scans the MDIO bus for the PHY address by default.
* **Two ports** (`app/net_ports`): each `net_port_t` is one local TCP or UDP
  port with its own receive callback.
  * UDP: every datagram goes to the callback; `net_port_send()` answers the
    last sender, `net_port_send_to()` sends anywhere.
  * TCP: server with one client per port; a new connection replaces the old
    one, so a client that disappeared cannot block the port.

## STM32H7x3I-EVAL2 Ethernet hardware

| Signal | Pin | | Signal | Pin |
|---|---|---|---|---|
| REF_CLK | PA1 | | RXD0 | PC4 |
| MDIO | PA2 | | RXD1 | PC5 |
| CRS_DV | PA7 | | TX_EN | PG11 |
| MDC | PC1 | | TXD0 | PG13 |
| | | | TXD1 | **PG12** |

* RMII interface, PHY U5 (LAN8742A), RJ45 connector **CN1**.
* **JP5 in its default position**: the PHY's 25 MHz crystal X3 generates the
  50 MHz RMII reference clock (the other position takes it from MCO on PA8,
  which this code does not configure). See UM2198, section "Ethernet".
* Pin mapping as in ST's STM32H743I-EVAL BSP and LwIP examples, which target
  MB1246 RevE (the EVAL2 main board).

## Using the ports

```c
static net_port_t port1, port2;

static void port1_rx(net_port_t *p, const uint8_t *data, uint16_t len)
{
    /* handle data received on TCP 5000 */
    net_port_send(p, "OK\r\n", 4);           /* reply to the connected client */
}

static void port2_rx(net_port_t *p, const uint8_t *data, uint16_t len)
{
    /* handle datagram received on UDP 6000 */
    net_port_send(p, data, len);             /* reply to the sender */
}

net_port_open(&port1, NET_PROTO_TCP, 5000, port1_rx, NULL, NULL);
net_port_open(&port2, NET_PROTO_UDP, 6000, port2_rx, NULL, NULL);
```

`net_port_send()` returns `ERR_MEM` when TX buffers are full (retry later)
and `ERR_CONN` when there is no client or peer yet. An optional
`net_conn_cb_t` tells you when a TCP client connects or disconnects.

## SPI EEPROM (AT25640B-SSHL-T)

8 KB EEPROM on **SPI1**, chip select **PK5**, through the STM32 HAL
(`HAL_SPI_Transmit` / `HAL_SPI_Receive`). It is independent of Ethernet and
only needs `HAL_Init()`:

```c
#include "bsp_eeprom.h"

static at25640b_t eeprom;
uint8_t b, buf[100];

if (bsp_eeprom_init(&eeprom) == AT25640B_OK) {      /* after HAL_Init() */
    at25640b_write_byte(&eeprom, 0x0010, 0x55);
    at25640b_read_byte(&eeprom, 0x0010, &b);

    at25640b_write(&eeprom, 0x0100, buf, sizeof buf);   /* any address/length */
    at25640b_read(&eeprom, 0x0100, buf, sizeof buf);
}
```

The example `main.c` does this at start-up: it counts resets in one byte
(0x1FC0) and stores a 32-byte buffer (0x1FD0), **overwriting those
addresses**. Look at `g_eeprom_result` (0 = OK) and `g_eeprom_boot_count` in
the debugger. Addresses and the on/off switch `APP_EEPROM_EXAMPLE` are in
`config/app_config.h`.

| Signal | Default pin | Alternatives |
|---|---|---|
| CS | PK5 | any GPIO |
| SCK | PA5 | PB3 |
| MISO | PG9 | PA6, PB4 |
| MOSI | PB5 | PD7 |

* Pins are set in `config/eeprom_config.h`. PA7 and PG11 also carry SPI1 but belong to RMII.
* On an unmodified EVAL2 board PK5 is LTDC_B6 (display), and PA5 and
  PB5 are USB ULPI_CK and ULPI_D7. The USB PHY drives PA5, so it must be
  disconnected or held in reset for SPI1 to work on these pins.
* The chip's WP and HOLD pins must be high.
* SCK is 8 MHz, derived from HSI (needs VCC >= 2.5 V). SPI1/2/3 share one
  clock selection: `bsp_eeprom_init()` switches all three to `per_ck` (HSI).
* Calls block: a write takes up to 5 ms per 32-byte page (about 1.3 s for the
  whole chip), and `eth_port_poll()` does not run meanwhile. Split large
  writes if Ethernet must stay responsive.
* `make test` runs the driver against a simulated chip on the PC.

## Layout

```
app/net_ports.[ch]           two (or more) TCP/UDP ports on lwIP raw API
config/app_config.h          IP address, port protocols and numbers
config/eth_config.h          driver options (ring sizes, PHY addr, MPU region)
config/stm32h7xx_hal_conf.h  HAL modules used (SPI, GPIO, RCC, ...)
config/eeprom_config.h       EEPROM pins and SPI clock limit
config/lwipopts.h            lwIP options (NO_SYS, single netif)
inc/eth_port.h               eth0 port API
inc/eth_platform.h           hooks the driver needs (millis, delay, RMII pins)
src/eth_port.c               link polling, stats
drivers/stm32h7_eth/         internal MAC + DMA driver
drivers/phy/                 generic IEEE 802.3 PHY driver
drivers/at25640b/            AT25640B SPI EEPROM driver
bsp/bsp_eth.[ch]             RMII pins, MPU, tick, MAC address from UID
bsp/bsp_eeprom.[ch]          SPI1 + chip select for the EEPROM
lwip_port/                   lwIP netif glue + arch/cc.h
examples/two_port_lwip/      the example above
tests/                       host test of the EEPROM driver
linker/                      linker script with the .eth_dma section
```

## Building

Needs `arm-none-eabi-gcc`, `make` and the STM32CubeH7 firmware package (for
CMSIS headers, startup file, HAL and lwIP). The toolchain and make bundled with
STM32CubeIDE work.

```bash
make CUBE_H7=~/STM32Cube/Repository/STM32Cube_FW_H7_V1.11.2
```

That builds for the STM32H743I-EVAL2. For the STM32H753I-EVAL2 add
`DEVICE=753`:

```bash
make CUBE_H7=~/STM32Cube/Repository/STM32Cube_FW_H7_V1.11.2 DEVICE=753
```

Output: `build/two_port_lwip.elf` / `.bin`.

## Testing

From a PC on 192.168.1.x:

```bash
ping 192.168.1.10
```

TCP port 1 (type text, it is echoed back):

```bash
ncat 192.168.1.10 5000
```

UDP port 2:

```bash
ncat -u 192.168.1.10 6000
```

## Using it in a STM32CubeIDE / CubeMX project

1. Add `src/`, `drivers/*`, `bsp/`, `app/` and `lwip_port/` to the build, plus
   their include paths and `config/`.
2. **Do not** enable the CubeMX ETH or LWIP middleware (this replaces them).
   If you take lwIP sources from Cube, use this repo's `lwipopts.h` and
   `ethernetif.c`.
3. Add the `.eth_dma` section to your linker script (inside `SECTIONS`):
   ```
   .eth_dma 0x30040000 (NOLOAD) : { . = ALIGN(32); *(.eth_dma) *(.eth_dma*) } >RAM_D2
   ```
4. Call `bsp_eth_mpu_config()` before enabling the D-cache (or add the same
   region in CubeMX: 0x30040000, 32 KB, TEX=1, C=0, B=0).
5. For the EEPROM enable the HAL SPI module, but do not configure SPI1 in
   CubeMX, and drop `config/stm32h7xx_hal_conf.h` in favour of your own.
6. With `USE_HAL_DRIVER` defined the BSP uses `HAL_GetTick()`; otherwise call
   `bsp_eth_tick_1ms()` from `SysTick_Handler`.

## Notes

* Compile-tested (GCC 13.3, `-Wall -Wextra`, STM32CubeH7 1.11.2), **not yet
  tested on hardware**.
* `eth_port_init()` returning `ETH_ERR_HW` almost always means the 50 MHz
  RMII REF_CLK from the PHY is missing (check JP5), or the PHY was not found
  on MDIO.
* Checksums are computed in software and frames are copied once per
  direction; hardware checksum offload and zero-copy can be added later.
