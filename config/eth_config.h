/*
 * eth_config.h - Build-time configuration. Every value can be overridden
 * with a -D compiler flag.
 */
#ifndef ETH_CONFIG_H
#define ETH_CONFIG_H

/* ---- Internal MAC (port 0) ------------------------------------------- */

/* DMA ring sizes. Each descriptor owns one ETH_BUF_SIZE buffer. */
#ifndef ETH_RX_DESC_CNT
#define ETH_RX_DESC_CNT        8u
#endif
#ifndef ETH_TX_DESC_CNT
#define ETH_TX_DESC_CNT        4u
#endif

/* Must be a multiple of 32 (cache line) and hold a full frame. */
#ifndef ETH_BUF_SIZE
#define ETH_BUF_SIZE           1536u
#endif

/* Linker section that holds the DMA descriptors and buffers. It must be in
 * memory the ETH DMA can reach (AXI SRAM or D2 SRAM, NOT DTCM) and must be
 * marked non-cacheable by the MPU (see bsp_eth_mpu_config()). */
#ifndef ETH_DMA_SECTION_NAME
#define ETH_DMA_SECTION_NAME   ".eth_dma"
#endif
#ifndef ETH_DMA_REGION_BASE
#define ETH_DMA_REGION_BASE    0x30040000u  /* D2 SRAM3 */
#endif
#ifndef ETH_DMA_REGION_SIZE
#define ETH_DMA_REGION_SIZE    (32u * 1024u)
#endif
#ifndef ETH_MPU_REGION_NUMBER
#define ETH_MPU_REGION_NUMBER  15u          /* highest priority region */
#endif

/* PHY address on the MDIO bus. LAN8742A on NUCLEO-H743ZI = 0.
 * ETH_PHY_ADDR_AUTO scans addresses 0..31 and takes the first PHY found. */
#ifndef ETH_PHY_ADDR
#define ETH_PHY_ADDR           0u
#endif

/* ---- Generic ------------------------------------------------------- */

/* How often eth_port_poll() reads the PHY link state. */
#ifndef ETH_LINK_POLL_MS
#define ETH_LINK_POLL_MS       250u
#endif

/* Max frames handled per eth_port_poll() call (keeps the main loop fair
 * between the two ports). */
#ifndef ETH_RX_BUDGET
#define ETH_RX_BUDGET          8u
#endif

/* ---- KSZ8851SNL (port 1) -------------------------------------------- */

/* SPI clock = 64 MHz (HSI, per_ck) / prescaler. KSZ8851SNL max is 40 MHz. */
#ifndef KSZ8851_SPI_PRESCALER_BITS
#define KSZ8851_SPI_PRESCALER_BITS 1u       /* MBR=1 -> /4 -> 16 MHz */
#endif

#endif /* ETH_CONFIG_H */
