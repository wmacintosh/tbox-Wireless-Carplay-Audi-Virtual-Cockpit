#ifndef TBOX_NET_H
#define TBOX_NET_H

#include <arpa/inet.h>
#include <string.h>
#include <sys/socket.h>

/* Copy a peer for a new stream without losing an IPv6 link-local scope. */
static inline int tbox_stream_peer(struct sockaddr_storage *out, socklen_t *out_len,
                                   const struct sockaddr *peer, socklen_t peer_len,
                                   uint16_t port) {
    if (!out || !out_len || !peer || !port || peer_len < (socklen_t)sizeof(peer->sa_family)) return -1;
    if (peer->sa_family == AF_INET && peer_len >= (socklen_t)sizeof(struct sockaddr_in)) {
        struct sockaddr_in a;
        memcpy(&a, peer, sizeof(a));
        if ((ntohl(a.sin_addr.s_addr) >> 24) == 127u) return -1;
        a.sin_port = htons(port);
        memset(out, 0, sizeof(*out));
        memcpy(out, &a, sizeof(a));
        *out_len = sizeof(a);
        return 0;
    }
    if (peer->sa_family == AF_INET6 && peer_len >= (socklen_t)sizeof(struct sockaddr_in6)) {
        struct sockaddr_in6 a;
        memcpy(&a, peer, sizeof(a));
        if (IN6_IS_ADDR_LOOPBACK(&a.sin6_addr)) return -1;
        a.sin6_port = htons(port);
        memset(out, 0, sizeof(*out));
        memcpy(out, &a, sizeof(a));
        *out_len = sizeof(a);
        return 0;
    }
    return -1;
}
#endif
