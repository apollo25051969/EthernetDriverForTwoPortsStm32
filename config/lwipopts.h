/*
 * lwipopts.h - lwIP configuration for two Ethernet ports, no OS.
 */
#ifndef LWIPOPTS_H
#define LWIPOPTS_H

/* ---- No operating system: everything runs from the main loop ---- */
#define NO_SYS                       1
#define SYS_LIGHTWEIGHT_PROT         0   /* lwIP is never touched from an ISR */
#define LWIP_NETCONN                 0
#define LWIP_SOCKET                  0
#define LWIP_TIMERS                  1   /* call sys_check_timeouts() in the loop */

/* ---- Memory ---- */
#define MEM_ALIGNMENT                4
#define MEM_SIZE                     (16 * 1024)
#define MEMP_NUM_PBUF                16
#define MEMP_NUM_UDP_PCB             8
#define MEMP_NUM_TCP_PCB             8
#define MEMP_NUM_TCP_PCB_LISTEN      4
#define MEMP_NUM_TCP_SEG             32
#define PBUF_POOL_SIZE               24  /* shared by both ports */
#define PBUF_POOL_BUFSIZE            1536

/* ---- Protocols ---- */
#define LWIP_IPV4                    1
#define LWIP_IPV6                    0
#define LWIP_ARP                     1
#define LWIP_ETHERNET                1
#define LWIP_ICMP                    1
#define LWIP_RAW                     1
#define LWIP_UDP                     1
#define LWIP_TCP                     1
#define LWIP_DHCP                    0
#define LWIP_IGMP                    0
#define LWIP_DNS                     0

#define TCP_MSS                      1460
#define TCP_WND                      (4 * TCP_MSS)
#define TCP_SND_BUF                  (4 * TCP_MSS)
#define TCP_SND_QUEUELEN             (2 * TCP_SND_BUF / TCP_MSS)

#define ETH_PAD_SIZE                 0
#define ARP_TABLE_SIZE               10

/* Checksums are calculated in software (no HW offload configured). */
#define CHECKSUM_GEN_IP              1
#define CHECKSUM_GEN_UDP             1
#define CHECKSUM_GEN_TCP             1
#define CHECKSUM_CHECK_IP            1
#define CHECKSUM_CHECK_UDP           1
#define CHECKSUM_CHECK_TCP           1

/* ---- Netif ---- */
#define LWIP_NETIF_LINK_CALLBACK     1
#define LWIP_NETIF_STATUS_CALLBACK   1
#define LWIP_SINGLE_NETIF            0   /* two interfaces */

/* ---- Debug / stats ---- */
#define LWIP_STATS                   0
#define LWIP_DEBUG                   0

#endif /* LWIPOPTS_H */
