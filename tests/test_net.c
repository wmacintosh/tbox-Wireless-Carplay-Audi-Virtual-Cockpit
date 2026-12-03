#include "tbox_net.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    struct sockaddr_storage out;
    socklen_t len = 0;
    struct sockaddr_in6 v6 = {0};
    v6.sin6_family = AF_INET6;
    v6.sin6_port = htons(5000);
    v6.sin6_scope_id = 7;
    assert(inet_pton(AF_INET6, "fe80::22ff:fe44:6688", &v6.sin6_addr) == 1);
    assert(tbox_stream_peer(&out, &len, (struct sockaddr *)&v6, sizeof(v6), 6030) == 0);
    const struct sockaddr_in6 *a6 = (const struct sockaddr_in6 *)&out;
    assert(out.ss_family == AF_INET6 && len == sizeof(v6));
    assert(a6->sin6_scope_id == 7 && ntohs(a6->sin6_port) == 6030);
    assert(memcmp(&a6->sin6_addr, &v6.sin6_addr, sizeof(v6.sin6_addr)) == 0);
    assert(ntohs(v6.sin6_port) == 5000);
    assert(tbox_stream_peer(&out, &len, (struct sockaddr *)&v6, 1, 6030) == -1);
    assert(inet_pton(AF_INET6, "::1", &v6.sin6_addr) == 1);
    assert(tbox_stream_peer(&out, &len, (struct sockaddr *)&v6, sizeof(v6), 6030) == -1);
    struct sockaddr_in v4 = {0};
    v4.sin_family = AF_INET;
    assert(inet_pton(AF_INET, "192.168.200.1", &v4.sin_addr) == 1);
    assert(tbox_stream_peer(&out, &len, (struct sockaddr *)&v4, sizeof(v4), 6030) == 0);
    assert(out.ss_family == AF_INET && len == sizeof(v4));
    assert(ntohs(((struct sockaddr_in *)&out)->sin_port) == 6030);
    assert(inet_pton(AF_INET, "127.0.0.2", &v4.sin_addr) == 1);
    assert(tbox_stream_peer(&out, &len, (struct sockaddr *)&v4, sizeof(v4), 6030) == -1);
    puts("PASS: IPv6 scope preservation, IPv4, and invalid/loopback peers");
    return 0;
}
