/*
 * net_ports.h - TCP/UDP ports on top of lwIP (raw API, NO_SYS).
 *
 * A net_port_t is one local TCP or UDP port with its own receive callback.
 * Open as many as needed (the example opens two on eth0).
 *
 *   UDP: every datagram is delivered to rx_cb. net_port_send() replies to
 *        the sender of the last datagram; net_port_send_to() picks the peer.
 *   TCP: server, one client at a time. A new connection replaces the old
 *        one. net_port_send() sends to the connected client.
 *
 * All functions must be called from the main loop (same context as
 * eth_port_poll() / sys_check_timeouts()).
 */
#ifndef NET_PORTS_H
#define NET_PORTS_H

#include <stdbool.h>
#include <stdint.h>

#include "lwip/ip_addr.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NET_PROTO_UDP,
    NET_PROTO_TCP
} net_proto_t;

typedef struct net_port net_port_t;

/* data is only valid during the call. */
typedef void (*net_rx_cb_t)(net_port_t *port, const uint8_t *data, uint16_t len);
/* TCP only: a client connected (true) or went away (false). May be NULL. */
typedef void (*net_conn_cb_t)(net_port_t *port, bool connected);

struct net_port {
    net_proto_t    proto;
    uint16_t       local_port;
    net_rx_cb_t    rx_cb;
    net_conn_cb_t  conn_cb;
    void          *user;

    /* internal */
    void          *pcb;          /* udp_pcb or listening tcp_pcb */
    void          *client;       /* TCP: connected tcp_pcb */
    ip_addr_t      peer_ip;      /* last UDP sender / TCP client */
    uint16_t       peer_port;
    bool           has_peer;
    uint32_t       rx_bytes;
    uint32_t       tx_bytes;
};

/* Returns 0 on success, negative lwIP err_t on failure. */
int  net_port_open(net_port_t *port, net_proto_t proto, uint16_t local_port,
                   net_rx_cb_t rx_cb, net_conn_cb_t conn_cb, void *user);
void net_port_close(net_port_t *port);

/* Returns 0 on success, ERR_MEM (-1) if TX buffers are full (retry later),
 * ERR_CONN (-11) if there is no peer / client. */
int  net_port_send(net_port_t *port, const void *data, uint16_t len);
int  net_port_send_to(net_port_t *port, const ip_addr_t *ip, uint16_t remote_port,
                      const void *data, uint16_t len);   /* UDP only */

bool net_port_connected(const net_port_t *port);

#ifdef __cplusplus
}
#endif

#endif /* NET_PORTS_H */
