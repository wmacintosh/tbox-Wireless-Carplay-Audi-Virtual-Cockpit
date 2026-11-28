#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "tbox_ipc.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>

#ifndef TBOX_HOST_TEST
#include <dlfcn.h>
#endif

typedef int (*tbox_rev_send_fn_t)(const uint8_t *data, size_t len, uint64_t pts_ns, void *ctx);

typedef struct {
    pthread_mutex_t     lock;
    int                 listen_fd;
    int                 client_fd;
    int                 running;
    pthread_t           thread;
    uint16_t            bound_port;
    tbox_display_info_t display;
    int                 mmi_connected;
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

void tbox_rev_init_state(const tbox_display_info_t *info, tbox_rev_send_fn_t send_fn, void *ctx) {
    pthread_mutex_lock(&g_rev.lock);
    tbox_rev_clear_buffers_locked();
    g_rev.mmi_connected = 0;
    if (info != NULL) {
        g_rev.display = *info;
    } else {
        memset(&g_rev.display, 0, sizeof(g_rev.display));
        snprintf(g_rev.display.uuid, sizeof(g_rev.display.uuid), "altScreen-audi-vc");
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

__attribute__((constructor))
static void tbox_rev_ctor(void) {
    tbox_rev_init_state(NULL, NULL, NULL);
    (void)tbox_rev_start_server((uint16_t)TBOX_IPC_DEFAULT_PORT, NULL);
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
