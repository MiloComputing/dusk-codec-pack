/* getaddrinfo/freeaddrinfo for Windows 98/Me (Winsock 2 has neither).
   IPv4 only, built on gethostbyname/getservbyname. Each result node is one
   heap block: the addrinfo, its sockaddr_in, then the canonical name. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include "w9xutil.h"
#include <stdlib.h>

static struct addrinfo *node_new(u_long addr, u_short port, int socktype,
                                 int proto, int flags, const char *canon)
{
    size_t cl = canon ? lstrlenA(canon) + 1 : 0;
    struct addrinfo *ai = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                    sizeof *ai + sizeof(struct sockaddr_in) + cl);
    struct sockaddr_in *sin;
    if (!ai)
        return NULL;
    sin = (struct sockaddr_in *)(ai + 1);
    sin->sin_family = AF_INET;
    sin->sin_port = port;
    sin->sin_addr.s_addr = addr;
    ai->ai_flags = flags;
    ai->ai_family = AF_INET;
    ai->ai_socktype = socktype;
    ai->ai_protocol = proto;
    ai->ai_addrlen = sizeof *sin;
    ai->ai_addr = (struct sockaddr *)sin;
    if (cl) {
        ai->ai_canonname = (char *)(sin + 1);
        CopyMemory(ai->ai_canonname, canon, cl);
    }
    return ai;
}

void WSAAPI w9x_freeaddrinfo(struct addrinfo *ai)
{
    while (ai) {
        struct addrinfo *next = ai->ai_next;
        HeapFree(GetProcessHeap(), 0, ai);
        ai = next;
    }
}

static int is_numeric(const char *s)
{
    if (!*s)
        return 0;
    for (; *s; s++)
        if (*s < '0' || *s > '9')
            return 0;
    return 1;
}

INT WSAAPI w9x_getaddrinfo(PCSTR node, PCSTR service, const ADDRINFOA *hints, PADDRINFOA *res)
{
    int family = hints ? hints->ai_family : AF_UNSPEC;
    int flags = hints ? hints->ai_flags : 0;
    int socktype = hints ? hints->ai_socktype : 0;
    int proto = hints ? hints->ai_protocol : 0;
    u_long addrs[36];
    int naddr = 0, i, t;
    u_short port = 0;
    const char *canon = NULL;
    struct addrinfo *head = NULL, **tail = &head;
    static const int types[2][2] = { { SOCK_STREAM, IPPROTO_TCP }, { SOCK_DGRAM, IPPROTO_UDP } };

    if (!res)
        return WSA_INVALID_PARAMETER;
    *res = NULL;
    if (!node && !service)
        return EAI_NONAME;
    if (family != AF_UNSPEC && family != AF_INET)
        return EAI_FAMILY;
    if (socktype && socktype != SOCK_STREAM && socktype != SOCK_DGRAM)
        return EAI_SOCKTYPE;

    if (service) {
        if (is_numeric(service)) {
            port = htons((u_short)atoi(service));
        } else if (flags & AI_NUMERICSERV) {
            return EAI_NONAME;
        } else {
            struct servent *se = getservbyname(service, socktype == SOCK_DGRAM ? "udp" : "tcp");
            if (!se)
                return EAI_SERVICE;
            port = se->s_port;
        }
    }

    if (!node) {
        addrs[naddr++] = htonl((flags & AI_PASSIVE) ? INADDR_ANY : INADDR_LOOPBACK);
    } else {
        u_long a = inet_addr(node);
        if (a != INADDR_NONE || !lstrcmpA(node, "255.255.255.255")) {
            addrs[naddr++] = a;
            if (flags & AI_CANONNAME)
                canon = node;
        } else if (flags & AI_NUMERICHOST) {
            return EAI_NONAME;
        } else {
            struct hostent *he = gethostbyname(node);
            if (!he) {
                int e = WSAGetLastError();
                return e == WSATRY_AGAIN ? EAI_AGAIN : e == WSANO_RECOVERY ? EAI_FAIL : EAI_NONAME;
            }
            if (he->h_addrtype != AF_INET || he->h_length != 4)
                return EAI_FAMILY;
            for (i = 0; he->h_addr_list[i] && naddr < 36; i++)
                CopyMemory(&addrs[naddr++], he->h_addr_list[i], 4);
            if (!naddr)
                return EAI_NONAME;
            if (flags & AI_CANONNAME)
                canon = he->h_name;   /* copied before the next Winsock call */
        }
    }

    for (i = 0; i < naddr; i++) {
        for (t = 0; t < 2; t++) {
            struct addrinfo *ai;
            if (socktype && socktype != types[t][0])
                continue;
            ai = node_new(addrs[i], port, types[t][0], proto ? proto : types[t][1],
                          flags, head ? NULL : canon);
            if (!ai) {
                w9x_freeaddrinfo(head);
                return EAI_MEMORY;
            }
            *tail = ai;
            tail = &ai->ai_next;
        }
    }
    *res = head;
    return 0;
}
