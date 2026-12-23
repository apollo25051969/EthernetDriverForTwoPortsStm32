/*
 * arch/cc.h - lwIP compiler/platform definitions for Cortex-M7, GCC, bare metal.
 */
#ifndef LWIP_ARCH_CC_H
#define LWIP_ARCH_CC_H

#include <stdint.h>
#include <stdlib.h>

#ifndef BYTE_ORDER
#define BYTE_ORDER LITTLE_ENDIAN
#endif

#define LWIP_PLATFORM_DIAG(x)    do { } while (0)
#define LWIP_PLATFORM_ASSERT(x)  do { for (;;) { } } while (0)

#define LWIP_RAND()              ((u32_t)rand())

#endif /* LWIP_ARCH_CC_H */
