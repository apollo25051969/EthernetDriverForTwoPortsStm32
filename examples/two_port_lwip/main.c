/*
 * main.c - Two Ethernet ports on an STM32H743 with lwIP, no OS.
 *
 *   eth0: internal MAC + LAN8742A   192.168.1.10/24
 *   eth1: KSZ8851SNL on SPI1        192.168.2.10/24
 *
 * Both answer ping. Runs on the reset clock (HSI 64 MHz); call your own
 * clock setup (e.g. CubeMX SystemClock_Config) before SysTick_Config if you
 * want 480 MHz, the drivers pick up the new clock automatically.
 */
#include "bsp_eth.h"
#include "eth_config.h"
#include "eth_platform.h"
#include "ethernetif.h"
#include "ksz8851snl.h"
#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "stm32h7_eth.h"
#include "stm32h7xx.h"

static eth_port_t   s_port0;
static eth_port_t   s_port1;
static ksz8851_t    s_ksz;
static struct netif s_netif0;
static struct netif s_netif1;

void SysTick_Handler(void)
{
    bsp_eth_tick_1ms();
}

int main(void)
{
    SystemCoreClockUpdate();
    SysTick_Config(SystemCoreClock / 1000u);

    /* The DMA region must be non-cacheable before the D-cache is enabled. */
    bsp_eth_mpu_config();
    SCB_EnableICache();
    SCB_EnableDCache();

    lwip_init();

    uint8_t mac0[6], mac1[6];
    bsp_eth_make_mac(mac0, 0);
    bsp_eth_make_mac(mac1, 1);

    stm32h7_eth_port_create(&s_port0, "eth0", mac0, ETH_PHY_ADDR);

    bsp_ksz8851_bus_init(&s_ksz.bus);
    ksz8851_port_create(&s_port1, &s_ksz, "eth1", mac1);

    ip4_addr_t ip, mask, gw;
    IP4_ADDR(&mask, 255, 255, 255, 0);

    IP4_ADDR(&ip, 192, 168, 1, 10);
    IP4_ADDR(&gw, 192, 168, 1, 1);
    int rc0 = ethernetif_add(&s_netif0, &s_port0, &ip, &mask, &gw);

    IP4_ADDR(&ip, 192, 168, 2, 10);
    IP4_ADDR(&gw, 192, 168, 2, 1);
    int rc1 = ethernetif_add(&s_netif1, &s_port1, &ip, &mask, &gw);

    netif_set_default(&s_netif0);
    (void)rc0;   /* != ETH_OK: check REF_CLK / PHY wiring (eth0) or SPI wiring (eth1) */
    (void)rc1;

    for (;;) {
        eth_port_poll(&s_port0);
        eth_port_poll(&s_port1);
        sys_check_timeouts();
    }
}
