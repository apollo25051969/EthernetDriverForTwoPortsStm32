/*
 * net_ports.c - TCP/UDP ports on top of lwIP (raw API, NO_SYS).
 */
#include "net_ports.h"

#include <string.h>

#include "lwip/pbuf.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

/* Deliver every segment of a pbuf chain to the user callback. */
static void deliver_chain(net_port_t *port, struct pbuf *p)
{
    for (struct pbuf *q = p; q != NULL; q = q->next) {
        port->rx_bytes += q->len;
        if (port->rx_cb != NULL && q->len > 0)
            port->rx_cb(port, q->payload, q->len);
    }
}

/* ------------------------------------------------------------------ */
/* UDP                                                                */
/* ------------------------------------------------------------------ */

static void udp_rx(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                   const ip_addr_t *addr, u16_t port_no)
{
    net_port_t *port = arg;
    (void)pcb;

    ip_addr_copy(port->peer_ip, *addr);
    port->peer_port = port_no;
    port->has_peer = true;

    deliver_chain(port, p);
    pbuf_free(p);
}

static int udp_open(net_port_t *port)
{
    struct udp_pcb *pcb = udp_new_ip_type(IPADDR_TYPE_ANY);
    if (pcb == NULL)
        return ERR_MEM;

    err_t err = udp_bind(pcb, IP_ANY_TYPE, port->local_port);
    if (err != ERR_OK) {
        udp_remove(pcb);
        return err;
    }
    udp_recv(pcb, udp_rx, port);
    port->pcb = pcb;
    return ERR_OK;
}

static int udp_send_to(net_port_t *port, const ip_addr_t *ip, uint16_t remote_port,
                       const void *data, uint16_t len)
{
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, len, PBUF_RAM);
    if (p == NULL)
        return ERR_MEM;
    memcpy(p->payload, data, len);

    err_t err = udp_sendto(port->pcb, p, ip, remote_port);
    pbuf_free(p);
    if (err == ERR_OK)
        port->tx_bytes += len;
    return err;
}

/* ------------------------------------------------------------------ */
/* TCP                                                                */
/* ------------------------------------------------------------------ */

static void tcp_client_detach(net_port_t *port)
{
    struct tcp_pcb *c = port->client;
    if (c != NULL) {
        tcp_arg(c, NULL);
        tcp_recv(c, NULL);
        tcp_err(c, NULL);
        tcp_sent(c, NULL);
    }
    port->client = NULL;
    port->has_peer = false;
}

static void tcp_client_close(net_port_t *port)
{
    struct tcp_pcb *c = port->client;
    if (c == NULL)
        return;
    tcp_client_detach(port);
    if (tcp_close(c) != ERR_OK)
        tcp_abort(c);
    if (port->conn_cb != NULL)
        port->conn_cb(port, false);
}

static err_t tcp_client_rx(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    net_port_t *port = arg;

    if (p == NULL) {
        /* Remote side closed the connection. */
        if (port != NULL && port->client == pcb)
            tcp_client_close(port);
        else
            tcp_close(pcb);
        return ERR_OK;
    }
    if (err != ERR_OK || port == NULL) {
        pbuf_free(p);
        return ERR_OK;
    }

    deliver_chain(port, p);
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static void tcp_client_err(void *arg, err_t err)
{
    net_port_t *port = arg;
    (void)err;

    /* The pcb is already freed by lwIP here (reset / abort). */
    if (port == NULL)
        return;
    port->client = NULL;
    port->has_peer = false;
    if (port->conn_cb != NULL)
        port->conn_cb(port, false);
}

static err_t tcp_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err)
{
    net_port_t *port = arg;

    if (err != ERR_OK || newpcb == NULL)
        return ERR_VAL;

    /* One client per port: the newest connection wins, so a client that
     * vanished without closing cannot block the port forever. */
    tcp_client_close(port);

    port->client = newpcb;
    ip_addr_copy(port->peer_ip, newpcb->remote_ip);
    port->peer_port = newpcb->remote_port;
    port->has_peer = true;

    tcp_arg(newpcb, port);
    tcp_recv(newpcb, tcp_client_rx);
    tcp_err(newpcb, tcp_client_err);
    tcp_nagle_disable(newpcb);

    if (port->conn_cb != NULL)
        port->conn_cb(port, true);
    return ERR_OK;
}

static int tcp_open(net_port_t *port)
{
    struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (pcb == NULL)
        return ERR_MEM;

    err_t err = tcp_bind(pcb, IP_ANY_TYPE, port->local_port);
    if (err != ERR_OK) {
        tcp_abort(pcb);
        return err;
    }

    struct tcp_pcb *lpcb = tcp_listen(pcb);   /* frees pcb on success */
    if (lpcb == NULL) {
        tcp_abort(pcb);
        return ERR_MEM;
    }
    tcp_arg(lpcb, port);
    tcp_accept(lpcb, tcp_accept_cb);
    port->pcb = lpcb;
    return ERR_OK;
}

static int tcp_send_data(net_port_t *port, const void *data, uint16_t len)
{
    struct tcp_pcb *c = port->client;
    if (c == NULL)
        return ERR_CONN;
    if (tcp_sndbuf(c) < len)
        return ERR_MEM;

    err_t err = tcp_write(c, data, len, TCP_WRITE_FLAG_COPY);
    if (err != ERR_OK)
        return err;
    port->tx_bytes += len;
    return tcp_output(c);
}

/* ------------------------------------------------------------------ */
/* Public API                                                         */
/* ------------------------------------------------------------------ */

int net_port_open(net_port_t *port, net_proto_t proto, uint16_t local_port,
                  net_rx_cb_t rx_cb, net_conn_cb_t conn_cb, void *user)
{
    if (port == NULL || local_port == 0)
        return ERR_ARG;

    memset(port, 0, sizeof(*port));
    port->proto = proto;
    port->local_port = local_port;
    port->rx_cb = rx_cb;
    port->conn_cb = conn_cb;
    port->user = user;

    return (proto == NET_PROTO_TCP) ? tcp_open(port) : udp_open(port);
}

void net_port_close(net_port_t *port)
{
    if (port == NULL || port->pcb == NULL)
        return;

    if (port->proto == NET_PROTO_TCP) {
        tcp_client_close(port);
        tcp_close(port->pcb);
    } else {
        udp_remove(port->pcb);
    }
    port->pcb = NULL;
}

int net_port_send(net_port_t *port, const void *data, uint16_t len)
{
    if (port == NULL || port->pcb == NULL || (data == NULL && len > 0))
        return ERR_ARG;

    if (port->proto == NET_PROTO_TCP)
        return tcp_send_data(port, data, len);

    if (!port->has_peer)
        return ERR_CONN;
    return udp_send_to(port, &port->peer_ip, port->peer_port, data, len);
}

int net_port_send_to(net_port_t *port, const ip_addr_t *ip, uint16_t remote_port,
                     const void *data, uint16_t len)
{
    if (port == NULL || port->pcb == NULL || port->proto != NET_PROTO_UDP || ip == NULL)
        return ERR_ARG;
    return udp_send_to(port, ip, remote_port, data, len);
}

bool net_port_connected(const net_port_t *port)
{
    return port != NULL && port->has_peer;
}
