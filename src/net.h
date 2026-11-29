#pragma once

/* Minimal portable UDP sockets for LAN co-op (Winsock on Windows, POSIX
 * elsewhere). Non-blocking; addresses are IPv4 in host byte order. */

#include <stdint.h>

typedef intptr_t NET_SOCKET;
#define NET_INVALID_SOCKET ((NET_SOCKET)-1)

typedef struct
{
    uint32_t ip;      // host byte order, e.g. 0x7f000001 = 127.0.0.1
    uint16_t port;
} NET_ADDR;

int NET_Init(void);
void NET_Shutdown(void);

/* port 0 = any free port. Broadcast sending is enabled. */
NET_SOCKET NET_Open(uint16_t port);
void NET_Close(NET_SOCKET s);
int NET_LocalPort(NET_SOCKET s);

/* Returns bytes sent, or -1. */
int NET_Send(NET_SOCKET s, const NET_ADDR *to, const void *buf, int len);
/* Returns bytes received, 0 when nothing is waiting, or -1 on error. */
int NET_Recv(NET_SOCKET s, NET_ADDR *from, void *buf, int cap);

/* "192.168.1.20", "192.168.1.20:7400" or a host name. 1 = parsed. */
int NET_ParseAddr(const char *text, uint16_t default_port, NET_ADDR *out);
void NET_FormatAddr(const NET_ADDR *addr, char *out, int cap);
NET_ADDR NET_BroadcastAddr(uint16_t port);
int NET_SameAddr(const NET_ADDR *a, const NET_ADDR *b);

/* First non-loopback IPv4 address of this machine, for the host's
 * "tell player 2 to join ..." screen. 0 when unknown. */
uint32_t NET_LocalIPv4(void);
