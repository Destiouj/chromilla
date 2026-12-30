#ifndef CHROMILLA_OS9_NETINET_IN_H_
#define CHROMILLA_OS9_NETINET_IN_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef AF_INET
#define AF_INET 2
#endif
#ifndef AF_INET6
#define AF_INET6 10
#endif

#ifndef IPPROTO_TCP
#define IPPROTO_TCP 6
#endif
#ifndef IPPROTO_UDP
#define IPPROTO_UDP 17
#endif

#ifndef INADDR_ANY
#define INADDR_ANY ((uint32_t)0x00000000u)
#endif
#ifndef INADDR_LOOPBACK
#define INADDR_LOOPBACK ((uint32_t)0x7f000001u)
#endif
#ifndef INADDR_NONE
#define INADDR_NONE ((uint32_t)0xffffffffu)
#endif

#ifndef INET_ADDRSTRLEN
#define INET_ADDRSTRLEN 16
#endif
#ifndef INET6_ADDRSTRLEN
#define INET6_ADDRSTRLEN 46
#endif

typedef uint32_t in_addr_t;
typedef uint16_t in_port_t;

struct in_addr {
    in_addr_t s_addr;
};

struct in6_addr {
    uint8_t s6_addr[16];
};

struct sockaddr_in {
    uint16_t sin_family;
    in_port_t sin_port;
    struct in_addr sin_addr;
    uint8_t sin_zero[8];
};

struct sockaddr_in6 {
    uint16_t sin6_family;
    in_port_t sin6_port;
    uint32_t sin6_flowinfo;
    struct in6_addr sin6_addr;
    uint32_t sin6_scope_id;
};

#ifndef __CHROMILLA_OS9_BYTEORDER_DEFINED__
#define __CHROMILLA_OS9_BYTEORDER_DEFINED__
/* Classic Mac OS 9 PPC32 is Big-Endian: network byte order == host byte order. */
static inline uint16_t htons(uint16_t x) { return x; }
static inline uint16_t ntohs(uint16_t x) { return x; }
static inline uint32_t htonl(uint32_t x) { return x; }
static inline uint32_t ntohl(uint32_t x) { return x; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_NETINET_IN_H_ */
