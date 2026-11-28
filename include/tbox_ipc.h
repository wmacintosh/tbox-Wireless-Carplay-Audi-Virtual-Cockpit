#ifndef TBOX_IPC_H
#define TBOX_IPC_H

#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdint.h>
#include <stddef.h>
#include <sys/socket.h>
#include <unistd.h>

#define TBOX_IPC_MAGIC 0x54425831u /* "TBX1" */
#define TBOX_IPC_DEFAULT_PORT 49111u
#define TBOX_IPC_MAX_PAYLOAD (4u * 1024u * 1024u)

enum {
    TBOX_MSG_DISPLAY_INFO = 1,
    TBOX_MSG_SPS_PPS      = 2,
    TBOX_MSG_FRAME        = 3,
    TBOX_MSG_STOP         = 4
};

enum {
    TBOX_FLAG_IDR = 1u << 0
};

typedef struct {
    uint32_t magic;
    uint32_t type;
    uint32_t flags;
    uint32_t len;
    uint64_t pts_ns;
} tbox_msg_hdr_t;

typedef struct {
    char     uuid[64];
    uint32_t width_px;
    uint32_t height_px;
    uint32_t width_mm;
    uint32_t height_mm;
    uint32_t max_fps;
} tbox_display_info_t;

static inline void tbox_set_nosigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    int yes = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#else
    (void)fd;
#endif
}

static inline void tbox_set_nodelay(int fd) {
    int yes = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
}

static inline int tbox_send_flags(void) {
#ifdef MSG_NOSIGNAL
    return MSG_NOSIGNAL;
#else
    return 0;
#endif
}

static inline int tbox_send_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, tbox_send_flags());
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

static inline int tbox_recv_all(int fd, void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, p + got, len - got, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        got += (size_t)n;
    }
    return 0;
}

static inline int tbox_send_msg(int fd, uint32_t type, uint32_t flags,
                                uint64_t pts_ns, const void *payload, uint32_t len) {
    tbox_msg_hdr_t hdr;
    hdr.magic = TBOX_IPC_MAGIC;
    hdr.type = type;
    hdr.flags = flags;
    hdr.len = len;
    hdr.pts_ns = pts_ns;
    if (tbox_send_all(fd, &hdr, sizeof(hdr)) != 0) {
        return -1;
    }
    if (len > 0 && payload != NULL) {
        if (tbox_send_all(fd, payload, len) != 0) {
            return -1;
        }
    }
    return 0;
}

static inline int tbox_recv_msg(int fd, tbox_msg_hdr_t *hdr, uint8_t *buf, size_t buf_cap) {
    if (tbox_recv_all(fd, hdr, sizeof(*hdr)) != 0) {
        return -1;
    }
    if (hdr->magic != TBOX_IPC_MAGIC || hdr->len > TBOX_IPC_MAX_PAYLOAD || hdr->len > buf_cap) {
        return -1;
    }
    if (hdr->len > 0) {
        if (tbox_recv_all(fd, buf, hdr->len) != 0) {
            return -1;
        }
    }
    return 0;
}

static inline int tbox_avcc_has_idr(const uint8_t *buf, size_t len) {
    size_t off = 0;
    if (buf == NULL || len < 5) {
        return 0;
    }
    while (off + 4 <= len) {
        uint32_t nalu_len = ((uint32_t)buf[off] << 24) |
                            ((uint32_t)buf[off + 1] << 16) |
                            ((uint32_t)buf[off + 2] << 8) |
                            (uint32_t)buf[off + 3];
        off += 4;
        if (nalu_len == 0 || nalu_len > len - off) {
            return 0;
        }
        if ((buf[off] & 0x1Fu) == 5u) {
            return 1;
        }
        off += nalu_len;
    }
    return 0;
}

#endif /* TBOX_IPC_H */
