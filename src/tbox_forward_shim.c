#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "tbox_ipc.h"
#include "tbox_cf.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef TBOX_HOST_TEST
#include <dlfcn.h>
#endif

typedef struct {
    pthread_mutex_t lock;
    int             ipc_fd;
    uint16_t        port;
    void           *main_stream;
    void           *alt_stream;
    tbox_display_info_t display_info;
    int             has_display_info;
} tbox_fwd_state_t;

static tbox_fwd_state_t g_fwd = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .ipc_fd = -1,
    .port = TBOX_IPC_DEFAULT_PORT,
    .main_stream = NULL,
    .alt_stream = NULL,
    .has_display_info = 0
};

void tbox_fwd_reset_for_test(uint16_t port) {
    pthread_mutex_lock(&g_fwd.lock);
    if (g_fwd.ipc_fd >= 0) {
        close(g_fwd.ipc_fd);
        g_fwd.ipc_fd = -1;
    }
    g_fwd.port = port ? port : (uint16_t)TBOX_IPC_DEFAULT_PORT;
    g_fwd.main_stream = NULL;
    g_fwd.alt_stream = NULL;
    memset(&g_fwd.display_info, 0, sizeof(g_fwd.display_info));
    g_fwd.has_display_info = 0;
    pthread_mutex_unlock(&g_fwd.lock);
}

static int tbox_fwd_connect_locked(void) {
    struct sockaddr_in addr;
    int fd;
    tbox_msg_hdr_t hdr;
    tbox_display_info_t info;

    if (g_fwd.ipc_fd >= 0) {
        return g_fwd.ipc_fd;
    }

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    tbox_set_nosigpipe(fd);
    tbox_set_nodelay(fd);

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(g_fwd.port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }

    /* Read initial display info banner if server sends it immediately. */
    if (tbox_recv_msg(fd, &hdr, (uint8_t *)&info, sizeof(info)) == 0 &&
        hdr.type == TBOX_MSG_DISPLAY_INFO && hdr.len == sizeof(info)) {
        g_fwd.display_info = info;
        g_fwd.has_display_info = 1;
    }

    g_fwd.ipc_fd = fd;
    return fd;
}

void tbox_fwd_register_stream(void *stream) {
    if (stream == NULL) {
        return;
    }
    pthread_mutex_lock(&g_fwd.lock);
    if (g_fwd.main_stream == NULL) {
        g_fwd.main_stream = stream;
    } else if (stream != g_fwd.main_stream && g_fwd.alt_stream == NULL) {
        g_fwd.alt_stream = stream;
    }
    pthread_mutex_unlock(&g_fwd.lock);
}

int tbox_fwd_is_alt_stream(const void *stream) {
    int res;
    pthread_mutex_lock(&g_fwd.lock);
    res = (stream != NULL && stream == g_fwd.alt_stream);
    pthread_mutex_unlock(&g_fwd.lock);
    return res;
}

int tbox_fwd_on_sample_entry(void *stream, const uint8_t *atom, size_t len) {
    int fd;
    int rc = 0;

    if (!tbox_fwd_is_alt_stream(stream) || atom == NULL || len == 0) {
        return 0;
    }
    pthread_mutex_lock(&g_fwd.lock);
    fd = tbox_fwd_connect_locked();
    if (fd >= 0) {
        rc = tbox_send_msg(fd, TBOX_MSG_SPS_PPS, 0, 0, atom, (uint32_t)len);
        if (rc != 0) {
            close(g_fwd.ipc_fd);
            g_fwd.ipc_fd = -1;
        }
    } else {
        rc = -1;
    }
    pthread_mutex_unlock(&g_fwd.lock);
    return rc;
}

int tbox_fwd_on_frame(void *stream, const uint8_t *data, size_t len, uint64_t pts_ns) {
    int fd;
    int rc = 0;
    uint32_t flags;

    if (!tbox_fwd_is_alt_stream(stream) || data == NULL || len == 0) {
        return 0;
    }
    flags = tbox_avcc_has_idr(data, len) ? TBOX_FLAG_IDR : 0u;
    pthread_mutex_lock(&g_fwd.lock);
    fd = tbox_fwd_connect_locked();
    if (fd >= 0) {
        rc = tbox_send_msg(fd, TBOX_MSG_FRAME, flags, pts_ns, data, (uint32_t)len);
        if (rc != 0) {
            close(g_fwd.ipc_fd);
            g_fwd.ipc_fd = -1;
        }
    } else {
        rc = -1;
    }
    pthread_mutex_unlock(&g_fwd.lock);
    return rc;
}

void tbox_fwd_on_stop(void *stream) {
    pthread_mutex_lock(&g_fwd.lock);
    if (stream == g_fwd.alt_stream) {
        if (g_fwd.ipc_fd >= 0) {
            (void)tbox_send_msg(g_fwd.ipc_fd, TBOX_MSG_STOP, 0, 0, NULL, 0);
            close(g_fwd.ipc_fd);
            g_fwd.ipc_fd = -1;
        }
        g_fwd.alt_stream = NULL;
    } else if (stream == g_fwd.main_stream) {
        g_fwd.main_stream = NULL;
    }
    pthread_mutex_unlock(&g_fwd.lock);
}

int tbox_fwd_get_display_info(tbox_display_info_t *out) {
    int ok;
    pthread_mutex_lock(&g_fwd.lock);
    ok = g_fwd.has_display_info;
    if (ok && out != NULL) {
        *out = g_fwd.display_info;
    }
    pthread_mutex_unlock(&g_fwd.lock);
    return ok;
}

#ifndef TBOX_HOST_TEST

__attribute__((constructor))
static void tbox_fwd_ctor(void) {
    /* Prevent 64-bit child processes (e.g. /system/bin/sh via system()) from inheriting 32-bit LD_PRELOAD. */
    unsetenv("LD_PRELOAD");
}

static tbox_cf_api_t g_cf;
static __thread int t_in_hook = 0;

static void tbox_fwd_get_alt_geometry(tbox_display_info_t *out) {
    const char *fps_env = getenv("TBOX_ALT_MAX_FPS");
    if (!tbox_fwd_get_display_info(out)) {
        memset(out, 0, sizeof(*out));
        snprintf(out->uuid, sizeof(out->uuid), "altScreen-audi-vc");
        out->width_px = 1280;
        out->height_px = 480;
        out->width_mm = 276;
        out->height_mm = 104;
        out->max_fps = 60;
    }
    if (fps_env != NULL && atoi(fps_env) > 0) {
        out->max_fps = (uint32_t)atoi(fps_env);
    }
}

int AirPlayInfoArrayAddScreen(CFMutableArrayRef *ioArray, CFDictionaryRef screenDict) {
    typedef int (*fn_t)(CFMutableArrayRef *, CFDictionaryRef);
    static fn_t real_fn = NULL;
    int rc;

    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "AirPlayInfoArrayAddScreen");
    }
    rc = real_fn ? real_fn(ioArray, screenDict) : -1;
    if (rc != 0 || t_in_hook) {
        return rc;
    }

    t_in_hook = 1;
    tbox_cf_resolve(&g_cf);
    if (g_cf.AirPlayAltScreenDictCreate && g_cf.CFArrayCreateMutable &&
        g_cf.CFStringCreateWithCString && g_cf.CFArrayAppendValue && g_cf.CFRelease) {
        tbox_display_info_t info;
        CFMutableDictionaryRef alt_dict = NULL;
        CFMutableArrayRef urls = g_cf.CFArrayCreateMutable(NULL, 0, NULL);
        CFStringRef uuid_cf;
        CFStringRef u1, u2;

        tbox_fwd_get_alt_geometry(&info);
        uuid_cf = g_cf.CFStringCreateWithCString(NULL, info.uuid, kCFStringEncodingUTF8);
        u1 = g_cf.CFStringCreateWithCString(NULL, "maps:/car/instrumentcluster/map", kCFStringEncodingUTF8);
        u2 = g_cf.CFStringCreateWithCString(NULL, "maps:/car/instrumentcluster/instructioncard", kCFStringEncodingUTF8);
        if (urls && u1 && u2) {
            g_cf.CFArrayAppendValue(urls, u1);
            g_cf.CFArrayAppendValue(urls, u2);
        }
        if (uuid_cf && g_cf.AirPlayAltScreenDictCreate(&alt_dict, uuid_cf, info.width_px, info.height_px,
                                                        info.width_mm, info.height_mm, info.max_fps, urls) == 0 &&
            alt_dict != NULL) {
            (void)real_fn(ioArray, alt_dict);
            g_cf.CFRelease(alt_dict);
        }
        if (u1) g_cf.CFRelease(u1);
        if (u2) g_cf.CFRelease(u2);
        if (urls) g_cf.CFRelease(urls);
        if (uuid_cf) g_cf.CFRelease(uuid_cf);
    }
    t_in_hook = 0;
    return rc;
}

int AirPlayInfoArrayAddVideoStream(CFMutableArrayRef *ioArray, CFStringRef uuid,
                                   uint32_t type, uint32_t max_fps, uint32_t flags) {
    typedef int (*fn_t)(CFMutableArrayRef *, CFStringRef, uint32_t, uint32_t, uint32_t);
    static fn_t real_fn = NULL;
    int rc;

    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "AirPlayInfoArrayAddVideoStream");
    }
    rc = real_fn ? real_fn(ioArray, uuid, type, max_fps, flags) : -1;
    if (rc == 0 && !t_in_hook && type == 110u) {
        tbox_display_info_t info;
        t_in_hook = 1;
        tbox_cf_resolve(&g_cf);
        tbox_fwd_get_alt_geometry(&info);
        if (g_cf.CFStringCreateWithCString && g_cf.CFRelease) {
            CFStringRef alt_uuid = g_cf.CFStringCreateWithCString(NULL, info.uuid, kCFStringEncodingUTF8);
            if (alt_uuid) {
                (void)real_fn(ioArray, alt_uuid, 111u, info.max_fps, 1u);
                g_cf.CFRelease(alt_uuid);
            }
        }
        t_in_hook = 0;
    }
    return rc;
}

int ScreenStreamStart(void *stream, uint32_t arg1, CFStringRef name) {
    typedef int (*fn_t)(void *, uint32_t, CFStringRef);
    static fn_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "ScreenStreamStart");
    }
    tbox_fwd_register_stream(stream);
    if (tbox_fwd_is_alt_stream(stream)) {
        return 0;
    }
    return real_fn ? real_fn(stream, arg1, name) : -1;
}

int ScreenStreamSetSampleEntryAtom(void *stream, const uint8_t *atom, size_t len) {
    typedef int (*fn_t)(void *, const uint8_t *, size_t);
    static fn_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "ScreenStreamSetSampleEntryAtom");
    }
    if (tbox_fwd_is_alt_stream(stream)) {
        (void)tbox_fwd_on_sample_entry(stream, atom, len);
        return 0;
    }
    return real_fn ? real_fn(stream, atom, len) : -1;
}

int ScreenStreamProcessData(void *stream, const uint8_t *data, size_t len, uint64_t pts_ns,
                            uint32_t flags, void (*completion)(void *), void *ctx) {
    typedef int (*fn_t)(void *, const uint8_t *, size_t, uint64_t, uint32_t, void (*)(void *), void *);
    static fn_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "ScreenStreamProcessData");
    }
    if (tbox_fwd_is_alt_stream(stream)) {
        (void)tbox_fwd_on_frame(stream, data, len, pts_ns);
        if (completion) completion(ctx);
        return 0;
    }
    return real_fn ? real_fn(stream, data, len, pts_ns, flags, completion, ctx) : -1;
}

void ScreenStreamStop(void *stream) {
    typedef void (*fn_t)(void *);
    static fn_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_t)dlsym(RTLD_NEXT, "ScreenStreamStop");
    }
    if (tbox_fwd_is_alt_stream(stream)) {
        tbox_fwd_on_stop(stream);
        return;
    }
    tbox_fwd_on_stop(stream);
    if (real_fn) real_fn(stream);
}

#endif /* !TBOX_HOST_TEST */

