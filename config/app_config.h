/*
 * app_config.h - Network settings for the example (override with -D).
 */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* eth0 static IPv4 configuration */
#ifndef APP_IP_ADDR
#define APP_IP_ADDR        192, 168, 1, 10
#endif
#ifndef APP_NETMASK
#define APP_NETMASK        255, 255, 255, 0
#endif
#ifndef APP_GATEWAY
#define APP_GATEWAY        192, 168, 1, 1
#endif

/* The two ports opened on eth0. Protocol: NET_PROTO_TCP or NET_PROTO_UDP. */
#ifndef APP_PORT1_PROTO
#define APP_PORT1_PROTO    NET_PROTO_TCP
#endif
#ifndef APP_PORT1_NUMBER
#define APP_PORT1_NUMBER   5000
#endif

#ifndef APP_PORT2_PROTO
#define APP_PORT2_PROTO    NET_PROTO_UDP
#endif
#ifndef APP_PORT2_NUMBER
#define APP_PORT2_NUMBER   6000
#endif

#endif /* APP_CONFIG_H */
