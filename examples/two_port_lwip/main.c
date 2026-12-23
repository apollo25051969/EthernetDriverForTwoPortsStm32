/*
 * main.c - eth0 on the STM32H7x3I-EVAL2 with two network ports, lwIP, no OS.
 *
 *   eth0  192.168.1.10/24 (app_config.h)
 *   port 1: TCP 5000  - echo server
 *   port 2: UDP 6000  - echo server
 *
 * Replace the two echo callbacks with your own protocol handling.
 *
 * Runs on the reset clock (HSI 64 MHz). Call your own clock setup (e.g. the
 * CubeMX SystemClock_Config) before SysTick_Config for 400/480 MHz; the
 * driver picks up the new clock automatically.
 */
#include "app_config.h"
#include "bsp_eth.h"
#include "eth_config.h"
#include "ethernetif.h"
#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "net_ports.h"
#include "stm32h7_eth.h"
#include "stm32h7xx.h"

/* Expands the comma-separated APP_* addresses before IP4_ADDR sees them. */
#define IP4_SET(addr, ...)  IP4_ADDR(addr, __VA_ARGS__)

static eth_port_t   s_eth0;
static struct netif s_netif;
static net_port_t   s_port1;
static net_port_t   s_port2;

void SysTick_Handler(void)
{
    bsp_eth_tick_1ms();
}

/* Port 1: echo everything back to the sender. */
static void port1_rx(net_port_t *port, const uint8_t *data, uint16_t len)
{
    net_port_send(port, data, len);
}

/* Port 2: echo everything back to the sender. */
static void port2_rx(net_port_t *port, const uint8_t *data, uint16_t len)
{
    net_port_send(port, data, len);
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

    uint8_t mac[6];
    bsp_eth_make_mac(mac);
    stm32h7_eth_port_create(&s_eth0, "eth0", mac, ETH_PHY_ADDR);

    ip4_addr_t ip, mask, gw;
    IP4_SET(&ip, APP_IP_ADDR);
    IP4_SET(&mask, APP_NETMASK);
    IP4_SET(&gw, APP_GATEWAY);
    int rc = ethernetif_add(&s_netif, &s_eth0, &ip, &mask, &gw);
    (void)rc;   /* ETH_ERR_HW: no 50 MHz REF_CLK from the PHY or PHY not found */
    netif_set_default(&s_netif);

    net_port_open(&s_port1, APP_PORT1_PROTO, APP_PORT1_NUMBER, port1_rx, NULL, NULL);
    net_port_open(&s_port2, APP_PORT2_PROTO, APP_PORT2_NUMBER, port2_rx, NULL, NULL);

    for (;;) {
        eth_port_poll(&s_eth0);
        sys_check_timeouts();
    }
}
