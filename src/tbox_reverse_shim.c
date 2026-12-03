#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "tbox_ipc.h"
#include "tbox_cf.h"
#include "tbox_net.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>

#ifndef TBOX_HOST_TEST
#include <dlfcn.h>
#include <android/log.h>
#define TBOX_REV_LOG(...) __android_log_print(ANDROID_LOG_INFO, "TBOX_REV", __VA_ARGS__)
#else
#define TBOX_REV_LOG(...) do {} while (0)
#endif

typedef int (*tbox_rev_send_fn_t)(const uint8_t *data, size_t len, uint64_t pts_ns, void *ctx);

#define TBOX_VC_STREAM_CONN_ID 0x11100001ULL

typedef struct {
    pthread_mutex_t     lock;
    int                 listen_fd;
    int                 client_fd;
    int                 running;
    pthread_t           thread;
    uint16_t            bound_port;
    tbox_display_info_t display;
    int                 mmi_connected;
    int                 mmi_sock;
    uint16_t            mmi_port;
    struct sockaddr_storage mmi_peer;
    socklen_t           mmi_peer_len;
    int                 has_mmi_ip;
    uint8_t             session_key[16];
    int                 has_session_key;
    tbox_aes_ctr_ctx_t  aes_ctx;
    int                 aes_ready;
    uint8_t            *sps_pps;
    size_t              sps_pps_len;
    uint8_t            *cached_idr;
    size_t              cached_idr_len;
    uint64_t            cached_idr_pts;
    tbox_rev_send_fn_t  send_fn;
    void               *send_ctx;
} tbox_rev_state_t;

static tbox_rev_state_t g_rev = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .listen_fd = -1,
    .client_fd = -1,
    .running = 0,
    .bound_port = 0,
    .mmi_connected = 0,
    .mmi_sock = -1,
    .mmi_port = 0,
    .has_mmi_ip = 0,
    .has_session_key = 0,
    .aes_ready = 0,
    .sps_pps = NULL,
    .sps_pps_len = 0,
    .cached_idr = NULL,
    .cached_idr_len = 0,
    .cached_idr_pts = 0,
    .send_fn = NULL,
    .send_ctx = NULL
};

static void tbox_rev_clear_buffers_locked(void) {
    free(g_rev.sps_pps);
    g_rev.sps_pps = NULL;
    g_rev.sps_pps_len = 0;

    free(g_rev.cached_idr);
    g_rev.cached_idr = NULL;
    g_rev.cached_idr_len = 0;
    g_rev.cached_idr_pts = 0;
}

void tbox_rev_build_video_hdr(uint8_t hdr[128], uint32_t payload_len,
                              uint16_t pkt_type, uint64_t pts_ns) {
    memset(hdr, 0, 128);
    hdr[0] = (uint8_t)(payload_len & 0xFFu);
    hdr[1] = (uint8_t)((payload_len >> 8) & 0xFFu);
    hdr[2] = (uint8_t)((payload_len >> 16) & 0xFFu);
    hdr[3] = (uint8_t)((payload_len >> 24) & 0xFFu);
    hdr[4] = (uint8_t)(pkt_type & 0xFFu);
    hdr[5] = (uint8_t)((pkt_type >> 8) & 0xFFu);
    for (int i = 0; i < 8; i++) {
        hdr[8 + i] = (uint8_t)((pts_ns >> (8 * i)) & 0xFFu);
    }
}

void tbox_rev_init_state(const tbox_display_info_t *info, tbox_rev_send_fn_t send_fn, void *ctx) {
    pthread_mutex_lock(&g_rev.lock);
    tbox_rev_clear_buffers_locked();
    g_rev.mmi_connected = 0;
    if (g_rev.mmi_sock >= 0) {
        close(g_rev.mmi_sock);
        g_rev.mmi_sock = -1;
    }
    g_rev.aes_ready = 0;
    if (info != NULL) {
        g_rev.display = *info;
    } else {
        memset(&g_rev.display, 0, sizeof(g_rev.display));
        /* An empty UUID means no verified Audi secondary display yet. */
        g_rev.display.width_px = 1280;
        g_rev.display.height_px = 480;
        g_rev.display.width_mm = 276;
        g_rev.display.height_mm = 104;
        g_rev.display.max_fps = 60;
    }
    g_rev.send_fn = send_fn;
    g_rev.send_ctx = ctx;
    pthread_mutex_unlock(&g_rev.lock);
}

void tbox_rev_on_sps_pps(const uint8_t *data, size_t len) {
    uint8_t *copy;
    tbox_rev_send_fn_t fn = NULL;
    void *ctx = NULL;
    int connected = 0;

    if (data == NULL || len == 0) {
        return;
    }
    copy = (uint8_t *)malloc(len);
    if (copy == NULL) {
        return;
    }
    memcpy(copy, data, len);

    pthread_mutex_lock(&g_rev.lock);
    free(g_rev.sps_pps);
    g_rev.sps_pps = copy;
    g_rev.sps_pps_len = len;
    connected = g_rev.mmi_connected;
    fn = g_rev.send_fn;
    ctx = g_rev.send_ctx;
    pthread_mutex_unlock(&g_rev.lock);

    if (connected && fn != NULL) {
        (void)fn(copy, len, 0, ctx);
    }
}

void tbox_rev_on_frame(const uint8_t *data, size_t len, uint32_t flags, uint64_t pts_ns) {
    tbox_rev_send_fn_t fn = NULL;
    void *ctx = NULL;
    int connected = 0;

    if (data == NULL || len == 0) {
        return;
    }

    pthread_mutex_lock(&g_rev.lock);
    connected = g_rev.mmi_connected;
    fn = g_rev.send_fn;
    ctx = g_rev.send_ctx;

    if (!connected) {
        if ((flags & TBOX_FLAG_IDR) != 0u) {
            uint8_t *copy = (uint8_t *)malloc(len);
            if (copy != NULL) {
                memcpy(copy, data, len);
                free(g_rev.cached_idr);
                g_rev.cached_idr = copy;
                g_rev.cached_idr_len = len;
                g_rev.cached_idr_pts = pts_ns;
            }
        }
        pthread_mutex_unlock(&g_rev.lock);
        return;
    }
    pthread_mutex_unlock(&g_rev.lock);

    if (fn != NULL) {
        (void)fn(data, len, pts_ns, ctx);
    }
}

void tbox_rev_on_mmi_connected(void) {
    uint8_t *sps = NULL;
    size_t sps_len = 0;
    uint8_t *idr = NULL;
    size_t idr_len = 0;
    uint64_t idr_pts = 0;
    tbox_rev_send_fn_t fn = NULL;
    void *ctx = NULL;

    pthread_mutex_lock(&g_rev.lock);
    g_rev.mmi_connected = 1;
    fn = g_rev.send_fn;
    ctx = g_rev.send_ctx;

    if (g_rev.sps_pps != NULL && g_rev.sps_pps_len > 0) {
        sps = (uint8_t *)malloc(g_rev.sps_pps_len);
        if (sps != NULL) {
            memcpy(sps, g_rev.sps_pps, g_rev.sps_pps_len);
            sps_len = g_rev.sps_pps_len;
        }
    }

    /* Take ownership of cached_idr so it is replayed once and never double-encrypted. */
    idr = g_rev.cached_idr;
    idr_len = g_rev.cached_idr_len;
    idr_pts = g_rev.cached_idr_pts;
    g_rev.cached_idr = NULL;
    g_rev.cached_idr_len = 0;
    g_rev.cached_idr_pts = 0;
    pthread_mutex_unlock(&g_rev.lock);

    if (fn != NULL) {
        if (sps != NULL) {
            (void)fn(sps, sps_len, 0, ctx);
        }
        if (idr != NULL) {
            (void)fn(idr, idr_len, idr_pts, ctx);
        }
    }
    free(sps);
    free(idr);
}

void tbox_rev_on_stop(void) {
    pthread_mutex_lock(&g_rev.lock);
    g_rev.mmi_connected = 0;
    if (g_rev.mmi_sock >= 0) {
        close(g_rev.mmi_sock);
        g_rev.mmi_sock = -1;
    }
    g_rev.aes_ready = 0;
    tbox_rev_clear_buffers_locked();
    pthread_mutex_unlock(&g_rev.lock);
}

int tbox_rev_has_cached_idr(void) {
    int has;
    pthread_mutex_lock(&g_rev.lock);
    has = (g_rev.cached_idr != NULL && g_rev.cached_idr_len > 0);
    pthread_mutex_unlock(&g_rev.lock);
    return has;
}

int tbox_rev_send_frame_scatter(int mmi_fd, const uint8_t hdr128[128],
                                const uint8_t *payload, size_t payload_len) {
    struct iovec iov[2];
    struct msghdr msg;
    ssize_t n;

    if (mmi_fd < 0 || hdr128 == NULL) {
        return -1;
    }
    iov[0].iov_base = (void *)hdr128;
    iov[0].iov_len = 128;
    iov[1].iov_base = (void *)payload;
    iov[1].iov_len = payload_len;

    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = iov;
    msg.msg_iovlen = (payload != NULL && payload_len > 0) ? 2 : 1;

    n = sendmsg(mmi_fd, &msg, tbox_send_flags());
    return (n == (ssize_t)(128 + payload_len)) ? 0 : -1;
}

static void *tbox_rev_server_thread(void *arg) {
    uint8_t *rx_buf = (uint8_t *)malloc(TBOX_IPC_MAX_PAYLOAD);
    (void)arg;

    if (rx_buf == NULL) {
        return NULL;
    }

    for (;;) {
        int lfd;
        int cfd;
        tbox_display_info_t info;

        pthread_mutex_lock(&g_rev.lock);
        if (!g_rev.running || g_rev.listen_fd < 0) {
            pthread_mutex_unlock(&g_rev.lock);
            break;
        }
        lfd = g_rev.listen_fd;
        pthread_mutex_unlock(&g_rev.lock);

        cfd = accept(lfd, NULL, NULL);
        if (cfd < 0) {
            break;
        }
        tbox_set_nosigpipe(cfd);
        tbox_set_nodelay(cfd);

        pthread_mutex_lock(&g_rev.lock);
        g_rev.client_fd = cfd;
        info = g_rev.display;
        pthread_mutex_unlock(&g_rev.lock);

        (void)tbox_send_msg(cfd, TBOX_MSG_DISPLAY_INFO, 0, 0, &info, (uint32_t)sizeof(info));

        for (;;) {
            tbox_msg_hdr_t hdr;
            if (tbox_recv_msg(cfd, &hdr, rx_buf, TBOX_IPC_MAX_PAYLOAD) != 0) {
                break;
            }
            if (hdr.type == TBOX_MSG_SPS_PPS) {
                tbox_rev_on_sps_pps(rx_buf, hdr.len);
            } else if (hdr.type == TBOX_MSG_FRAME) {
                tbox_rev_on_frame(rx_buf, hdr.len, hdr.flags, hdr.pts_ns);
            } else if (hdr.type == TBOX_MSG_STOP) {
                tbox_rev_on_stop();
            }
        }

        pthread_mutex_lock(&g_rev.lock);
        if (g_rev.client_fd == cfd) {
            g_rev.client_fd = -1;
        }
        pthread_mutex_unlock(&g_rev.lock);
        close(cfd);
    }

    free(rx_buf);
    return NULL;
}

int tbox_rev_start_server(uint16_t port, uint16_t *out_port) {
    struct sockaddr_in addr;
    socklen_t alen = sizeof(addr);
    int yes = 1;
    int fd;

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(fd, 4) != 0) {
        close(fd);
        return -1;
    }
    if (getsockname(fd, (struct sockaddr *)&addr, &alen) != 0) {
        close(fd);
        return -1;
    }

    pthread_mutex_lock(&g_rev.lock);
    g_rev.listen_fd = fd;
    g_rev.bound_port = ntohs(addr.sin_port);
    g_rev.running = 1;
    if (out_port != NULL) {
        *out_port = g_rev.bound_port;
    }
    pthread_mutex_unlock(&g_rev.lock);

    if (pthread_create(&g_rev.thread, NULL, tbox_rev_server_thread, NULL) != 0) {
        pthread_mutex_lock(&g_rev.lock);
        g_rev.running = 0;
        g_rev.listen_fd = -1;
        pthread_mutex_unlock(&g_rev.lock);
        close(fd);
        return -1;
    }
    return 0;
}

void tbox_rev_stop_server(void) {
    pthread_t th;
    int was_running = 0;

    pthread_mutex_lock(&g_rev.lock);
    was_running = g_rev.running;
    g_rev.running = 0;
    if (g_rev.client_fd >= 0) {
        shutdown(g_rev.client_fd, SHUT_RDWR);
        close(g_rev.client_fd);
        g_rev.client_fd = -1;
    }
    if (g_rev.listen_fd >= 0) {
        shutdown(g_rev.listen_fd, SHUT_RDWR);
        close(g_rev.listen_fd);
        g_rev.listen_fd = -1;
    }
    th = g_rev.thread;
    pthread_mutex_unlock(&g_rev.lock);

    if (was_running) {
        pthread_join(th, NULL);
    }
    tbox_rev_on_stop();
}

#ifndef TBOX_HOST_TEST

static tbox_cf_api_t g_cf;
static __thread int t_in_cf_hook = 0;

static int tbox_rev_vc_enabled(void) {
    const char *value = getenv("TBOX_VC_ENABLE");
    return value != NULL && strcmp(value, "1") == 0;
}

static void tbox_rev_ensure_aes_ready(void) {
    uint8_t session_key[16];
    uint8_t key_digest[64];
    uint8_t iv_digest[64];
    char key_salt[64];
    char iv_salt[64];
    tbox_sha512_ctx_t sha;
    int need_derive = 0;

    tbox_cf_resolve(&g_cf);
    pthread_mutex_lock(&g_rev.lock);
    if (!g_rev.aes_ready && g_rev.has_session_key) {
        memcpy(session_key, g_rev.session_key, sizeof(session_key));
        need_derive = 1;
    }
    pthread_mutex_unlock(&g_rev.lock);

    if (!need_derive || !g_cf.SHA512_Init_compat || !g_cf.SHA512_Update_compat ||
        !g_cf.SHA512_Final_compat || !g_cf.AES_CTR_Init) {
        memset(session_key, 0, sizeof(session_key));
        return;
    }

    int klen = snprintf(key_salt, sizeof(key_salt), "AirPlayStreamKey%llu",
                        (unsigned long long)TBOX_VC_STREAM_CONN_ID);
    int ivlen = snprintf(iv_salt, sizeof(iv_salt), "AirPlayStreamIV%llu",
                         (unsigned long long)TBOX_VC_STREAM_CONN_ID);
    if (klen > 0 && (size_t)klen < sizeof(key_salt) &&
        ivlen > 0 && (size_t)ivlen < sizeof(iv_salt)) {
        g_cf.SHA512_Init_compat(&sha);
        g_cf.SHA512_Update_compat(&sha, key_salt, (size_t)klen);
        g_cf.SHA512_Update_compat(&sha, session_key, sizeof(session_key));
        g_cf.SHA512_Final_compat(key_digest, &sha);

        g_cf.SHA512_Init_compat(&sha);
        g_cf.SHA512_Update_compat(&sha, iv_salt, (size_t)ivlen);
        g_cf.SHA512_Update_compat(&sha, session_key, sizeof(session_key));
        g_cf.SHA512_Final_compat(iv_digest, &sha);

        pthread_mutex_lock(&g_rev.lock);
        if (!g_rev.aes_ready) {
            g_cf.AES_CTR_Init(&g_rev.aes_ctx, key_digest, iv_digest);
            g_rev.aes_ready = 1;
            TBOX_REV_LOG("derived stream 111 AES-128-CTR key/iv scid=%llu",
                         (unsigned long long)TBOX_VC_STREAM_CONN_ID);
        }
        pthread_mutex_unlock(&g_rev.lock);
    }
    memset(key_digest, 0, sizeof(key_digest));
    memset(iv_digest, 0, sizeof(iv_digest));
    memset(session_key, 0, sizeof(session_key));
}

static int tbox_rev_mmi_send_encrypted(const uint8_t *data, size_t len, uint64_t pts_ns, void *ctx) {
    uint8_t hdr128[128];
    uint8_t *enc = NULL;
    uint16_t pkt_type = (pts_ns == 0) ? 1u : 0u;
    int fd;
    int rc;

    (void)ctx;
    tbox_rev_ensure_aes_ready();
    pthread_mutex_lock(&g_rev.lock);
    fd = g_rev.mmi_sock;
    if (fd < 0) {
        pthread_mutex_unlock(&g_rev.lock);
        return -1;
    }
    tbox_rev_build_video_hdr(hdr128, (uint32_t)len, pkt_type, pts_ns);
    if (pkt_type == 1u) {
        float w = g_rev.display.width_px ? (float)g_rev.display.width_px : 1440.0f;
        float h = g_rev.display.height_px ? (float)g_rev.display.height_px : 542.0f;
        memcpy(hdr128 + 16, &w, sizeof(w));
        memcpy(hdr128 + 20, &h, sizeof(h));
    }
    if (g_rev.aes_ready && g_cf.AES_CTR_Update && pkt_type == 0u) {
        enc = (uint8_t *)malloc(len);
        if (enc == NULL) {
            pthread_mutex_unlock(&g_rev.lock);
            return -1;
        }
        g_cf.AES_CTR_Update(&g_rev.aes_ctx, data, len, enc);
        rc = tbox_rev_send_frame_scatter(fd, hdr128, enc, len);
        free(enc);
    } else {
        rc = tbox_rev_send_frame_scatter(fd, hdr128, data, len);
    }
    pthread_mutex_unlock(&g_rev.lock);
    return rc;
}

static void tbox_rev_open_mmi_stream(uint16_t port) {
    struct sockaddr_storage addr;
    socklen_t addr_len;
    int fd;

    tbox_cf_resolve(&g_cf);
    pthread_mutex_lock(&g_rev.lock);
    if (!g_rev.has_mmi_ip || port == 0) {
        pthread_mutex_unlock(&g_rev.lock);
        return;
    }
    if (tbox_stream_peer(&addr, &addr_len,
                         (const struct sockaddr *)&g_rev.mmi_peer,
                         g_rev.mmi_peer_len, port) != 0) {
        pthread_mutex_unlock(&g_rev.lock);
        return;
    }
    g_rev.aes_ready = 0;
    pthread_mutex_unlock(&g_rev.lock);

    tbox_rev_ensure_aes_ready();

    fd = socket(addr.ss_family, SOCK_STREAM, 0);
    if (fd < 0) {
        return;
    }
    tbox_set_nosigpipe(fd);
    tbox_set_nodelay(fd);
    if (connect(fd, (struct sockaddr *)&addr, addr_len) != 0) {
        TBOX_REV_LOG("stream 111 connect failed family=%d port=%u", addr.ss_family, port);
        close(fd);
        return;
    }
    TBOX_REV_LOG("stream 111 connected family=%d port=%u fd=%d", addr.ss_family, port, fd);

    pthread_mutex_lock(&g_rev.lock);
    if (g_rev.mmi_sock >= 0) {
        close(g_rev.mmi_sock);
    }
    g_rev.mmi_sock = fd;
    g_rev.mmi_port = port;
    pthread_mutex_unlock(&g_rev.lock);

    tbox_rev_on_mmi_connected();
}

int connect(int sockfd, const struct sockaddr *addr, socklen_t addrlen) {
    typedef int (*fn_t)(int, const struct sockaddr *, socklen_t);
    static fn_t real_fn = NULL;
    int rc;

    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "connect");
    }
    rc = real_fn ? real_fn(sockfd, addr, addrlen) : -1;
    if (rc == 0 && addr != NULL) {
        struct sockaddr_storage peer;
        socklen_t peer_len;
        if (tbox_stream_peer(&peer, &peer_len, addr, addrlen, 1) == 0) {
            pthread_mutex_lock(&g_rev.lock);
            g_rev.mmi_peer = peer;
            g_rev.mmi_peer_len = peer_len;
            g_rev.has_mmi_ip = 1;
            pthread_mutex_unlock(&g_rev.lock);
        }
    }
    return rc;
}

int SHA512_Update_compat(tbox_sha512_ctx_t *ctx, const void *data, size_t len) {
    typedef int (*fn_t)(tbox_sha512_ctx_t *, const void *, size_t);
    static fn_t real_fn = NULL;
    static __thread const void *t_expect_key_ctx = NULL;

    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "SHA512_Update_compat");
    }
    if (ctx != NULL && data != NULL && len >= 16 && memcmp(data, "AirPlayStreamKey", 16) == 0) {
        t_expect_key_ctx = ctx;
    } else if (ctx != NULL && ctx == t_expect_key_ctx) {
        t_expect_key_ctx = NULL;
        if (data != NULL && len == 16) {
            pthread_mutex_lock(&g_rev.lock);
            memcpy(g_rev.session_key, data, 16);
            g_rev.has_session_key = 1;
            pthread_mutex_unlock(&g_rev.lock);
            TBOX_REV_LOG("captured 16-byte AirPlay session key");
        }
    }
    return real_fn ? real_fn(ctx, data, len) : -1;
}

static pid_t g_ipc_started_pid = 0;

static void tbox_rev_ensure_ipc_server(void) {
    pid_t self = getpid();
    if (g_ipc_started_pid == self) {
        return;
    }
    pthread_mutex_lock(&g_rev.lock);
    if (g_ipc_started_pid != self) {
        g_rev.listen_fd = -1;
        g_rev.running = 0;
        g_ipc_started_pid = self;
        pthread_mutex_unlock(&g_rev.lock);
        int rc = tbox_rev_start_server((uint16_t)TBOX_IPC_DEFAULT_PORT, NULL);
        TBOX_REV_LOG("worker pid=%d started ipc server port=%u rc=%d",
                     (int)self, (unsigned)TBOX_IPC_DEFAULT_PORT, rc);
        return;
    }
    pthread_mutex_unlock(&g_rev.lock);
}

CFTypeRef CFBinaryPlistV0CreateWithData(const uint8_t *bytes, size_t len, int *outErr) {
    typedef CFTypeRef (*fn_t)(const uint8_t *, size_t, int *);
    static fn_t real_fn = NULL;
    CFTypeRef plist;

    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "CFBinaryPlistV0CreateWithData");
    }
    plist = real_fn ? real_fn(bytes, len, outErr) : NULL;
    if (plist == NULL || t_in_cf_hook || !tbox_rev_vc_enabled()) {
        return plist;
    }

    tbox_rev_ensure_ipc_server();
    t_in_cf_hook = 1;
    tbox_cf_resolve(&g_cf);
    if (g_cf.CFGetTypeID && g_cf.CFDictionaryGetTypeID && g_cf.CFArrayGetTypeID &&
        g_cf.CFDictionaryGetTypedValue && g_cf.CFArrayGetCount &&
        g_cf.CFArrayGetTypedValueAtIndex && g_cf.CFDictionaryGetInt64 &&
        g_cf.CFDictionaryGetCString && g_cf.CFStringCreateWithCString && g_cf.CFRelease) {
        if (g_cf.CFGetTypeID(plist) == g_cf.CFDictionaryGetTypeID()) {
            CFStringRef k_displays = g_cf.CFStringCreateWithCString(NULL, "displays", kCFStringEncodingUTF8);
            CFStringRef k_streams = g_cf.CFStringCreateWithCString(NULL, "streams", kCFStringEncodingUTF8);
            CFArrayRef displays = k_displays ? (CFArrayRef)g_cf.CFDictionaryGetTypedValue(plist, k_displays, g_cf.CFArrayGetTypeID(), NULL) : NULL;
            CFArrayRef streams = k_streams ? (CFArrayRef)g_cf.CFDictionaryGetTypedValue(plist, k_streams, g_cf.CFArrayGetTypeID(), NULL) : NULL;

            if (displays && g_cf.CFArrayGetCount(displays) >= 2) {
                CFDictionaryRef d1 = (CFDictionaryRef)g_cf.CFArrayGetTypedValueAtIndex(displays, 1, g_cf.CFDictionaryGetTypeID(), NULL);
                if (d1) {
                    CFStringRef k_uuid = g_cf.CFStringCreateWithCString(NULL, "uuid", kCFStringEncodingUTF8);
                    CFStringRef k_w = g_cf.CFStringCreateWithCString(NULL, "widthPixels", kCFStringEncodingUTF8);
                    CFStringRef k_h = g_cf.CFStringCreateWithCString(NULL, "heightPixels", kCFStringEncodingUTF8);
                    CFStringRef k_wm = g_cf.CFStringCreateWithCString(NULL, "widthPhysical", kCFStringEncodingUTF8);
                    CFStringRef k_hm = g_cf.CFStringCreateWithCString(NULL, "heightPhysical", kCFStringEncodingUTF8);
                    CFStringRef k_fps = g_cf.CFStringCreateWithCString(NULL, "maxFPS", kCFStringEncodingUTF8);
                    tbox_display_info_t info;
                    memset(&info, 0, sizeof(info));
                    if (k_uuid) {
                        (void)g_cf.CFDictionaryGetCString(d1, k_uuid, info.uuid, sizeof(info.uuid), NULL);
                    }
                    if (info.uuid[0] != '\0') {
                        info.width_px = k_w ? (uint32_t)g_cf.CFDictionaryGetInt64(d1, k_w, NULL) : 1440u;
                        info.height_px = k_h ? (uint32_t)g_cf.CFDictionaryGetInt64(d1, k_h, NULL) : 542u;
                        info.width_mm = k_wm ? (uint32_t)g_cf.CFDictionaryGetInt64(d1, k_wm, NULL) : 292u;
                        info.height_mm = k_hm ? (uint32_t)g_cf.CFDictionaryGetInt64(d1, k_hm, NULL) : 110u;
                        info.max_fps = k_fps ? (uint32_t)g_cf.CFDictionaryGetInt64(d1, k_fps, NULL) : 30u;
                        pthread_mutex_lock(&g_rev.lock);
                        g_rev.display = info;
                        pthread_mutex_unlock(&g_rev.lock);
                        TBOX_REV_LOG("captured altScreen uuid=%s %ux%u maxFPS=%u",
                                     info.uuid, info.width_px, info.height_px, info.max_fps);
                    }
                    if (k_uuid) g_cf.CFRelease(k_uuid);
                    if (k_w) g_cf.CFRelease(k_w);
                    if (k_h) g_cf.CFRelease(k_h);
                    if (k_wm) g_cf.CFRelease(k_wm);
                    if (k_hm) g_cf.CFRelease(k_hm);
                    if (k_fps) g_cf.CFRelease(k_fps);
                }
            }

            if (streams) {
                CFIndex n = g_cf.CFArrayGetCount(streams);
                CFStringRef k_type = g_cf.CFStringCreateWithCString(NULL, "type", kCFStringEncodingUTF8);
                CFStringRef k_port = g_cf.CFStringCreateWithCString(NULL, "dataPort", kCFStringEncodingUTF8);
                for (CFIndex i = 0; i < n; i++) {
                    CFDictionaryRef s = (CFDictionaryRef)g_cf.CFArrayGetTypedValueAtIndex(streams, i, g_cf.CFDictionaryGetTypeID(), NULL);
                    if (s && k_type && k_port && g_cf.CFDictionaryGetInt64(s, k_type, NULL) == 111) {
                        uint16_t dport = (uint16_t)g_cf.CFDictionaryGetInt64(s, k_port, NULL);
                        TBOX_REV_LOG("SETUP reply stream 111 dataPort=%u", (unsigned)dport);
                        if (dport > 0) {
                            tbox_rev_open_mmi_stream(dport);
                        }
                    }
                }
                if (k_type) g_cf.CFRelease(k_type);
                if (k_port) g_cf.CFRelease(k_port);
            }

            if (k_displays) g_cf.CFRelease(k_displays);
            if (k_streams) g_cf.CFRelease(k_streams);
        }
    }
    t_in_cf_hook = 0;
    return plist;
}

uint8_t *CFBinaryPlistV0Create(CFTypeRef obj, size_t *outLen, int *outErr) {
    typedef uint8_t *(*fn_t)(CFTypeRef, size_t *, int *);
    static fn_t real_fn = NULL;

    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "CFBinaryPlistV0Create");
    }
    if (obj != NULL && !t_in_cf_hook && tbox_rev_vc_enabled()) {
        t_in_cf_hook = 1;
        tbox_cf_resolve(&g_cf);
        if (g_cf.CFGetTypeID && g_cf.CFDictionaryGetTypeID && g_cf.CFArrayGetTypeID &&
            g_cf.CFDictionaryGetTypedValue && g_cf.CFArrayGetCount &&
            g_cf.CFArrayGetTypedValueAtIndex && g_cf.CFDictionaryGetInt64 &&
            g_cf.CFDictionaryCreateMutable && g_cf.CFDictionarySetInt64 &&
            g_cf.CFDictionarySetCString && g_cf.CFArrayAppendValue &&
            g_cf.CFStringCreateWithCString && g_cf.CFRelease) {
            if (g_cf.CFGetTypeID(obj) == g_cf.CFDictionaryGetTypeID()) {
                CFStringRef k_streams = g_cf.CFStringCreateWithCString(NULL, "streams", kCFStringEncodingUTF8);
                CFMutableArrayRef streams = k_streams ? (CFMutableArrayRef)g_cf.CFDictionaryGetTypedValue(obj, k_streams, g_cf.CFArrayGetTypeID(), NULL) : NULL;
                if (streams && g_cf.CFArrayGetCount(streams) == 1) {
                    CFDictionaryRef s0 = (CFDictionaryRef)g_cf.CFArrayGetTypedValueAtIndex(streams, 0, g_cf.CFDictionaryGetTypeID(), NULL);
                    CFStringRef k_type = g_cf.CFStringCreateWithCString(NULL, "type", kCFStringEncodingUTF8);
                    if (s0 && k_type && g_cf.CFDictionaryGetInt64(s0, k_type, NULL) == 110) {
                        char alt_uuid[64];
                        pthread_mutex_lock(&g_rev.lock);
                        memcpy(alt_uuid, g_rev.display.uuid, sizeof(alt_uuid));
                        pthread_mutex_unlock(&g_rev.lock);
                        if (alt_uuid[0] != '\0' &&
                            g_cf.kCFLDictionaryKeyCallBacksCFLTypes &&
                            g_cf.kCFLDictionaryValueCallBacksCFLTypes) {
                            CFMutableDictionaryRef s111 = g_cf.CFDictionaryCreateMutable(
                                NULL, 0,
                                g_cf.kCFLDictionaryKeyCallBacksCFLTypes,
                                g_cf.kCFLDictionaryValueCallBacksCFLTypes);
                            CFStringRef k_duuid = g_cf.CFStringCreateWithCString(NULL, "displayUUID", kCFStringEncodingUTF8);
                            CFStringRef k_scid = g_cf.CFStringCreateWithCString(NULL, "streamConnectionID", kCFStringEncodingUTF8);
                            if (s111 && k_duuid && k_scid) {
                                g_cf.CFDictionarySetInt64(s111, k_type, 111);
                                g_cf.CFDictionarySetCString(s111, k_duuid, alt_uuid, strlen(alt_uuid));
                                g_cf.CFDictionarySetInt64(s111, k_scid, (int64_t)TBOX_VC_STREAM_CONN_ID);
                                g_cf.CFArrayAppendValue(streams, s111);
                                TBOX_REV_LOG("injected stream 111 into SETUP uuid=%s", alt_uuid);
                            }
                            if (s111) g_cf.CFRelease(s111);
                            if (k_duuid) g_cf.CFRelease(k_duuid);
                            if (k_scid) g_cf.CFRelease(k_scid);
                        }
                    }
                    if (k_type) g_cf.CFRelease(k_type);
                }
                if (k_streams) g_cf.CFRelease(k_streams);
            }
        }
        t_in_cf_hook = 0;
    }
    return real_fn ? real_fn(obj, outLen, outErr) : NULL;
}

__attribute__((constructor))
static void tbox_rev_ctor(void) {
    /* Prevent 64-bit child processes (e.g. /system/bin/sh via system()) from inheriting 32-bit LD_PRELOAD. */
    unsetenv("LD_PRELOAD");
    if (!tbox_rev_vc_enabled()) {
        TBOX_REV_LOG("passthrough mode: stock handshake, VC hooks disabled");
        return;
    }
    tbox_rev_init_state(NULL, tbox_rev_mmi_send_encrypted, NULL);
    TBOX_REV_LOG("ctor loaded pid=%d (ipc server deferred to forked worker)", (int)getpid());
}

__attribute__((destructor))
static void tbox_rev_dtor(void) {
    tbox_rev_stop_server();
}

void carplay_reverse_video_stop(void) {
    typedef void (*fn_t)(void);
    static fn_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "carplay_reverse_video_stop");
    }
    tbox_rev_on_stop();
    if (real_fn) {
        real_fn();
    }
}

void carplay_reverse_client_teardown(void) {
    typedef void (*fn_t)(void);
    static fn_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "carplay_reverse_client_teardown");
    }
    tbox_rev_on_stop();
    if (real_fn) {
        real_fn();
    }
}

#endif /* !TBOX_HOST_TEST */

