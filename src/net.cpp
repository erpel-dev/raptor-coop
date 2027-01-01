#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int socklen_t;
#define SOCK(s) ((SOCKET)(s))
#define NET_WOULDBLOCK(e) ((e) == WSAEWOULDBLOCK || (e) == WSAECONNRESET)
static int net_lasterror(void) { return WSAGetLastError(); }
#else
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#if !defined(__ANDROID__)
#include <ifaddrs.h>
#include <net/if.h>
#endif
#define closesocket close
#define SOCK(s) ((int)(s))
#define NET_WOULDBLOCK(e) ((e) == EAGAIN || (e) == EWOULDBLOCK || (e) == ECONNREFUSED || (e) == EINTR)
static int net_lasterror(void) { return errno; }
#endif

static int net_started;

int
NET_Init(
    void
)
{
    if (net_started)
        return 1;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
        return 0;
#endif
    net_started = 1;
    return 1;
}

void
NET_Shutdown(
    void
)
{
    if (!net_started)
        return;
#ifdef _WIN32
    WSACleanup();
#endif
    net_started = 0;
}

static void
to_sockaddr(
    const NET_ADDR *a,
    struct sockaddr_in *sa
)
{
    memset(sa, 0, sizeof(*sa));
    sa->sin_family = AF_INET;
    sa->sin_addr.s_addr = htonl(a->ip);
    sa->sin_port = htons(a->port);
}

NET_SOCKET
NET_Open(
    uint16_t port
)
{
    struct sockaddr_in sa;
    int one = 1;

    if (!NET_Init())
        return NET_INVALID_SOCKET;

    NET_SOCKET s = (NET_SOCKET)socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == NET_INVALID_SOCKET)
        return NET_INVALID_SOCKET;

    setsockopt(SOCK(s), SOL_SOCKET, SO_BROADCAST, (const char *)&one, sizeof(one));

    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons(port);
    if (bind(SOCK(s), (struct sockaddr *)&sa, sizeof(sa)) != 0)
    {
        closesocket(SOCK(s));
        return NET_INVALID_SOCKET;
    }

#ifdef _WIN32
    u_long nb = 1;
    if (ioctlsocket(SOCK(s), FIONBIO, &nb) != 0)     // a blocking socket would freeze the game
    {
        closesocket(SOCK(s));
        return NET_INVALID_SOCKET;
    }
    // Don't report ICMP "port unreachable" as a socket error on later reads.
    DWORD no_reset = 0, bytes = 0;
    WSAIoctl(SOCK(s), _WSAIOW(IOC_VENDOR, 12), &no_reset, sizeof(no_reset),
             NULL, 0, &bytes, NULL, NULL);
#else
    int flags = fcntl(SOCK(s), F_GETFL, 0);
    if (flags == -1 || fcntl(SOCK(s), F_SETFL, flags | O_NONBLOCK) == -1)
    {
        closesocket(SOCK(s));                        // a blocking socket would freeze the game
        return NET_INVALID_SOCKET;
    }
#endif
    return s;
}

void
NET_Close(
    NET_SOCKET s
)
{
    if (s != NET_INVALID_SOCKET)
        closesocket(SOCK(s));
}

int
NET_LocalPort(
    NET_SOCKET s
)
{
    struct sockaddr_in sa;
    socklen_t len = sizeof(sa);
    if (s == NET_INVALID_SOCKET || getsockname(SOCK(s), (struct sockaddr *)&sa, &len) != 0)
        return 0;
    return ntohs(sa.sin_port);
}

int
NET_Send(
    NET_SOCKET s,
    const NET_ADDR *to,
    const void *buf,
    int len
)
{
    struct sockaddr_in sa;
    if (s == NET_INVALID_SOCKET || len <= 0)
        return -1;
    to_sockaddr(to, &sa);
    int n = (int)sendto(SOCK(s), (const char *)buf, len, 0, (struct sockaddr *)&sa, sizeof(sa));
    return n < 0 ? -1 : n;
}

int
NET_Recv(
    NET_SOCKET s,
    NET_ADDR *from,
    void *buf,
    int cap
)
{
    struct sockaddr_in sa;
    socklen_t len = sizeof(sa);
    if (s == NET_INVALID_SOCKET)
        return -1;
    for (;;)
    {
        int n = (int)recvfrom(SOCK(s), (char *)buf, cap, 0, (struct sockaddr *)&sa, &len);
        if (n >= 0)
        {
            if (from)
            {
                from->ip = ntohl(sa.sin_addr.s_addr);
                from->port = ntohs(sa.sin_port);
            }
            return n;
        }
        int e = net_lasterror();
        if (NET_WOULDBLOCK(e))
        {
#ifdef _WIN32
            if (e == WSAECONNRESET)
                continue;   // stale ICMP report; try the next datagram
#else
            if (e == ECONNREFUSED || e == EINTR)
                continue;
#endif
            return 0;
        }
        return -1;
    }
}

int
NET_ParseAddr(
    const char *text,
    uint16_t default_port,
    NET_ADDR *out
)
{
    char host[256];
    const char *colon;
    long port = default_port;

    if (!text || !*text || !out)
        return 0;

    colon = strrchr(text, ':');
    if (colon)
    {
        size_t n = (size_t)(colon - text);
        if (n == 0 || n >= sizeof(host))
            return 0;
        memcpy(host, text, n);
        host[n] = 0;
        char *end = NULL;
        port = strtol(colon + 1, &end, 10);
        if (!end || *end || port <= 0 || port > 65535)
            return 0;
    }
    else
    {
        if (strlen(text) >= sizeof(host))
            return 0;
        strcpy(host, text);
    }

    struct in_addr ia;
    if (inet_pton(AF_INET, host, &ia) == 1)
    {
        out->ip = ntohl(ia.s_addr);
        out->port = (uint16_t)port;
        return 1;
    }

    if (!NET_Init())
        return 0;
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res)
        return 0;
    out->ip = ntohl(((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr);
    out->port = (uint16_t)port;
    freeaddrinfo(res);
    return 1;
}

void
NET_FormatAddr(
    const NET_ADDR *a,
    char *out,
    int cap
)
{
    snprintf(out, (size_t)cap, "%u.%u.%u.%u:%u",
             (unsigned)(a->ip >> 24) & 255, (unsigned)(a->ip >> 16) & 255,
             (unsigned)(a->ip >> 8) & 255, (unsigned)a->ip & 255, (unsigned)a->port);
}

NET_ADDR
NET_BroadcastAddr(
    uint16_t port
)
{
    NET_ADDR a;
    a.ip = 0xffffffffu;
    a.port = port;
    return a;
}

int
NET_SameAddr(
    const NET_ADDR *a,
    const NET_ADDR *b
)
{
    return a->ip == b->ip && a->port == b->port;
}

uint32_t
NET_LocalIPv4(
    void
)
{
    uint32_t ip = 0;

    if (!NET_Init())
        return 0;

    // Routing trick: "connect" a UDP socket (sends nothing) and read its address.
    NET_SOCKET s = (NET_SOCKET)socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s != NET_INVALID_SOCKET)
    {
        struct sockaddr_in sa;
        NET_ADDR probe = { 0xC0A80001u, 9 };   // 192.168.0.1: any private address works
        to_sockaddr(&probe, &sa);
        if (connect(SOCK(s), (struct sockaddr *)&sa, sizeof(sa)) == 0)
        {
            socklen_t len = sizeof(sa);
            if (getsockname(SOCK(s), (struct sockaddr *)&sa, &len) == 0)
                ip = ntohl(sa.sin_addr.s_addr);
        }
        closesocket(SOCK(s));
    }

#if !defined(_WIN32) && !defined(__ANDROID__)
    if (ip == 0 || (ip >> 24) == 127)
    {
        struct ifaddrs *list = NULL, *it;
        ip = 0;
        if (getifaddrs(&list) == 0)
        {
            for (it = list; it && !ip; it = it->ifa_next)
            {
                if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET || (it->ifa_flags & IFF_LOOPBACK))
                    continue;
                ip = ntohl(((struct sockaddr_in *)it->ifa_addr)->sin_addr.s_addr);
            }
            freeifaddrs(list);
        }
    }
#endif
    if ((ip >> 24) == 127)
        ip = 0;
    return ip;
}
