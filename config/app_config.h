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

/* EEPROM example: 1 byte (boot counter) and a 32-byte buffer. The example
 * OVERWRITES these addresses, 0x1FC0 and 0x1FD0..0x1FEF by default. Set
 * APP_EEPROM_EXAMPLE to 0 to leave the EEPROM and SPI1 alone. */
#ifndef APP_EEPROM_EXAMPLE
#define APP_EEPROM_EXAMPLE    1
#endif
#ifndef APP_EEPROM_BYTE_ADDR
#define APP_EEPROM_BYTE_ADDR  0x1FC0u
#endif
#ifndef APP_EEPROM_BUF_ADDR
#define APP_EEPROM_BUF_ADDR   0x1FD0u   /* crosses a page boundary on purpose */
#endif

#endif /* APP_CONFIG_H */
