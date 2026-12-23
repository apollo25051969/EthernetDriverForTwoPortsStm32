# Ethernet driver for two ports — STM32H743, bare metal

Two independent Ethernet ports on an STM32H743, without an RTOS, with an
optional lwIP (`NO_SYS=1`) binding.

The H743 has only **one** Ethernet MAC, so the second port uses an external
SPI Ethernet controller:

| Port | Hardware | Connection | Driver |
|------|----------|------------|--------|
| eth0 | Internal ETH MAC + any IEEE 802.3 PHY (LAN8742A on Nucleo) | RMII + MDIO | `drivers/stm32h7_eth` + `drivers/phy` |
| eth1 | Microchip KSZ8851SNL (MAC + PHY + 18 KB buffer) | SPI1, up to 40 MHz | `drivers/ksz8851snl` |

Both ports implement the same `eth_port_t` interface, so the application or
lwIP does not care which hardware is behind a port. Adding a different
second backend (W5500 MACRAW, ENC424J600, a switch chip, ...) means writing
one more `eth_port_ops_t`.

```
          application / lwIP (NO_SYS)
                    │
        ┌───────────┴───────────┐
        │   eth_port (common)   │   init / send / poll / callbacks
        └─────┬───────────┬─────┘
              │           │
   stm32h7_eth.c      ksz8851snl.c
   (MAC + DMA rings)  (SPI register/FIFO access)
        │                  │
    eth_phy.c          bsp SPI bus
   (MDIO, generic)         │
        │                  │
   LAN8742A ── RJ45    KSZ8851SNL ── RJ45
```

## Design

* **No OS, no interrupts required.** Everything is polled from the main loop
  via `eth_port_poll()`; callbacks run in that context, so no locking.
* **Internal MAC** is driven at register level (no HAL dependency):
  ring-mode DMA, `ETH_RX_DESC_CNT`/`ETH_TX_DESC_CNT` descriptors, one
  1536-byte buffer each, store-and-forward, FCS stripped by HW, MAC
  padding/FCS insertion on TX. Speed/duplex follow the PHY automatically.
* **DMA memory** (descriptors + buffers, ~18.6 KB) is placed in section
  `.eth_dma` at `0x30040000` (D2 SRAM3) and marked **non-cacheable by the
  MPU**, so there is no cache maintenance in the data path. The driver
  refuses to start if the section was accidentally placed in DTCM (the ETH
  DMA cannot reach DTCM).
* **PHY driver** uses only standard clause-22 registers, so it works with
  LAN8742A, DP83848, KSZ8081, RTL8201… `ETH_PHY_ADDR_AUTO` scans the bus.
* **KSZ8851SNL** driver is MCU independent; the board supplies
  `cs()`, `xfer()` and optional `hw_reset()`.
* **lwIP glue**: RX frames are copied into pool pbufs, TX pbuf chains are
  passed as a scatter/gather list (no extra copy for the KSZ8851).

## Wiring (NUCLEO-H743ZI / H743ZI2)

**eth0 — on-board LAN8742A** (nothing to wire)

| Signal | Pin | | Signal | Pin |
|---|---|---|---|---|
| REF_CLK | PA1 | | RXD0 | PC4 |
| MDIO | PA2 | | RXD1 | PC5 |
| CRS_DV | PA7 | | TX_EN | PG11 |
| MDC | PC1 | | TXD0 | PG13 |
| | | | TXD1 | PB13 |

**eth1 — KSZ8851SNL module on the Arduino header**

| KSZ8851SNL | Nucleo pin | Arduino |
|---|---|---|
| SCK | PA5 | D13 |
| SO (MISO) | PA6 | D12 |
| SI (MOSI) | PB5 | D11 |
| CSN | PD14 | D10 |
| RSTN | PD15 | D9 |
| INTRN | not used (polled) | — |
| 3V3 / GND | 3V3 / GND | |

Pins are defined in `bsp/nucleo_h743zi/bsp_eth.c`; change them there for your board.

## Layout

```
config/eth_config.h          build-time options (ring sizes, PHY addr, MPU region…)
config/lwipopts.h            lwIP options for NO_SYS with two netifs
inc/eth_port.h               common port API
inc/eth_platform.h           hooks the drivers need (millis, delay, RMII pins)
src/eth_port.c               common port logic (link polling, stats)
drivers/stm32h7_eth/         internal MAC + DMA driver
drivers/phy/                 generic IEEE 802.3 PHY driver
drivers/ksz8851snl/          KSZ8851SNL SPI driver
bsp/nucleo_h743zi/           pins, SPI1, MPU, tick, MAC-from-UID
lwip_port/                   lwIP netif glue + arch/cc.h
examples/two_port_lwip/      ping on both ports, 192.168.1.10 and 192.168.2.10
linker/                      linker script with the .eth_dma section
```

## Usage (without lwIP)

```c
static eth_port_t eth0, eth1;
static ksz8851_t  ksz;

static void on_rx(eth_port_t *p, const uint8_t *frame, uint16_t len) { /* copy what you need */ }
static void on_link(eth_port_t *p, eth_link_t l) { /* eth_link_str(l) */ }

bsp_eth_mpu_config();                 // before SCB_EnableDCache()
stm32h7_eth_port_create(&eth0, "eth0", mac0, ETH_PHY_ADDR);
bsp_ksz8851_bus_init(&ksz.bus);
ksz8851_port_create(&eth1, &ksz, "eth1", mac1);

eth0.rx_cb = eth1.rx_cb = on_rx;
eth0.link_cb = eth1.link_cb = on_link;
eth_port_init(&eth0);
eth_port_init(&eth1);

for (;;) {
    eth_port_poll(&eth0);
    eth_port_poll(&eth1);
    /* eth_port_send(&eth0, frame, len);  frame without FCS, 14..1518 bytes */
}
```

With lwIP, use `ethernetif_add()` instead of setting the callbacks yourself
(see `examples/two_port_lwip/main.c`) and call `sys_check_timeouts()` in the loop.

## Building the example

Needs `arm-none-eabi-gcc`, `make` and the STM32CubeH7 firmware package (for
CMSIS headers, startup file and lwIP):

```bash
make CUBE_H7=~/STM32Cube/Repository/STM32Cube_FW_H7_V1.11.2
```

Produces `build/two_port_lwip.elf` / `.bin`. The STM32CubeIDE-bundled
toolchain and make work.

## Using it in a STM32CubeIDE / CubeMX project

1. Add `src/`, `drivers/*`, `bsp/nucleo_h743zi/` (or your own BSP) and
   optionally `lwip_port/` to the build, plus their include paths and `config/`.
2. **Do not** enable the CubeMX ETH or LWIP middleware (this replaces them).
   If you use the CubeMX lwIP sources only, keep our `lwipopts.h` and `ethernetif.c`.
3. Add the `.eth_dma` section to your linker script (inside `SECTIONS`):
   ```
   .eth_dma 0x30040000 (NOLOAD) : { . = ALIGN(32); *(.eth_dma) *(.eth_dma*) } >RAM_D2
   ```
4. Call `bsp_eth_mpu_config()` before enabling the D-cache (or add an
   equivalent non-cacheable MPU region in CubeMX: 0x30040000, 32 KB,
   TEX=1, C=0, B=0).
5. With `USE_HAL_DRIVER` defined the BSP uses `HAL_GetTick()`; otherwise
   call `bsp_eth_tick_1ms()` from `SysTick_Handler`.

## Notes and limitations

* Compile-tested (GCC 13.3, `-Wall -Wextra`, STM32CubeH7 1.11.2), **not yet
  tested on hardware**. Bring-up order: check `eth_port_init()` return codes,
  then link state, then ping.
* `eth_port_init()` on eth0 returns `ETH_ERR_HW` if the MAC software reset
  never completes, which almost always means the 50 MHz RMII REF_CLK from the
  PHY is missing.
* No checksum offload and no zero-copy yet; frames are copied once on RX and
  once on TX for eth0. Plenty for most bare-metal uses; both can be added
  later.
* Multicast: all multicast frames are accepted on both ports (needed for
  IPv6/mDNS); filter in software if necessary.
* Only one internal-MAC port can exist; any number of KSZ8851SNL ports can be
  added (one `ksz8851_t` + chip select each).
