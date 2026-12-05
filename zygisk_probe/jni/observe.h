#include <stdlib.h>
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#ifndef TBOX_OBSERVE_HOST_TEST
#include <dlfcn.h>
#endif
#include "../../include/tbox_ipc.h"
#include "audi_vc_metadata.h"

namespace observe {

enum { SCREEN, VIDEO, SAMPLE_ENTRY, START, DATA, STOP, SNAPSHOT, COUNT };
static uintptr_t originals[COUNT] = {};
static bool vc_mode = true; // Set before installing callbacks.
static unsigned frames = 0;
static unsigned vc_frames = 0;

static constexpr size_t AVCC_ATOM_HEADER_LEN = 0x5e; /* 86-byte avc1 + 8-byte avcC header */
static constexpr size_t MAX_AVCC_LEN = 1024;

struct AvccSlot {
    void *stream;
    uint8_t data[MAX_AVCC_LEN];
    size_t len;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_ipc_fd = -1;
static void *g_vc_stream = nullptr;
static AvccSlot g_avcc_slots[2] = {};
#ifndef TBOX_OBSERVE_HOST_TEST
static tbox_display_info_t g_display = {};
static int g_has_display = 0;
static __thread int t_in_adv = 0;
static uintptr_t g_cf_str_create = 0;
static uintptr_t g_cf_release = 0;
static uintptr_t g_cf_dict_get = 0;
static uintptr_t g_alt_dict_create = 0;
static uintptr_t g_cf_plist_parse = 0;
static uintptr_t g_supports_alt_screen = 0;
#endif

#ifdef TBOX_OBSERVE_HOST_TEST
using TestIpcSink = void (*)(uint32_t msg_type, uint64_t pts, const uint8_t *data, size_t len);
static TestIpcSink g_test_ipc_sink = nullptr;
#endif

static uintptr_t original(unsigned n) { return __atomic_load_n(&originals[n], __ATOMIC_ACQUIRE); }

static void close_ipc_locked() {
    if (g_ipc_fd >= 0) {
        close(g_ipc_fd);
        g_ipc_fd = -1;
    }
}

static void cache_avcc_locked(void *stream, const uint8_t *avcc, size_t len) {
    if (!stream || !avcc || len == 0 || len > MAX_AVCC_LEN) return;
    int target = 0;
    for (int i = 0; i < 2; ++i) {
        if (g_avcc_slots[i].stream == stream) { target = i; break; }
        if (g_avcc_slots[i].stream == nullptr) target = i;
    }
    g_avcc_slots[target].stream = stream;
    memcpy(g_avcc_slots[target].data, avcc, len);
    g_avcc_slots[target].len = len;
}

static size_t copy_cached_avcc_locked(void *stream, uint8_t *out, size_t max_len) {
    for (int i = 0; i < 2; ++i) {
        if (g_avcc_slots[i].stream == stream && g_avcc_slots[i].len > 0 && g_avcc_slots[i].len <= max_len) {
            memcpy(out, g_avcc_slots[i].data, g_avcc_slots[i].len);
            return g_avcc_slots[i].len;
        }
    }
    return 0;
}

#ifndef TBOX_OBSERVE_HOST_TEST
static int connect_ipc_locked() {
    if (g_ipc_fd >= 0) return g_ipc_fd;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 200000; /* 200ms timeout so we never stall main CarPlay */
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    tbox_set_nosigpipe(fd);
    tbox_set_nodelay(fd);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)TBOX_IPC_DEFAULT_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }

    tbox_msg_hdr_t reply;
    if (tbox_recv_all(fd, &reply, sizeof(reply)) != 0 ||
        reply.magic != TBOX_IPC_MAGIC ||
        reply.type != TBOX_MSG_DISPLAY_INFO ||
        reply.len != sizeof(tbox_display_info_t)) {
        close(fd);
        return -1;
    }
    tbox_display_info_t info;
    if (tbox_recv_all(fd, &info, sizeof(info)) != 0) {
        close(fd);
        return -1;
    }
    if (info.uuid[0] != '\0') {
        g_display = info;
        g_has_display = 1;
        DIAG_LOG("IPC display info uuid=%s %ux%u@%u", info.uuid, info.width_px, info.height_px, info.max_fps);
    }
    /* Clear receive timeout for long-lived streaming; keep send timeout bounded. */
    tv.tv_sec = 0;
    tv.tv_usec = 500000;
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    g_ipc_fd = fd;
    return fd;
}
#endif

static void send_ipc_msg(uint32_t type, uint32_t flags, uint64_t pts, const uint8_t *payload, size_t len) {
#ifdef TBOX_OBSERVE_HOST_TEST
    (void)flags;
    if (g_test_ipc_sink) g_test_ipc_sink(type, pts, payload, len);
#else
    pthread_mutex_lock(&g_lock);
    int fd = connect_ipc_locked();
    if (fd >= 0) {
        tbox_msg_hdr_t hdr;
        hdr.magic = TBOX_IPC_MAGIC;
        hdr.type = type;
        hdr.flags = flags;
        hdr.len = static_cast<uint32_t>(len);
        hdr.pts_ns = pts;
        if (tbox_send_all(fd, &hdr, sizeof(hdr)) != 0 ||
            (len > 0 && payload && tbox_send_all(fd, payload, len) != 0)) {
            close_ipc_locked();
        }
    }
    pthread_mutex_unlock(&g_lock);
#endif
}

static int screen(void **array, const void *dict) {
    using Fn = int (*)(void **, const void *);
    auto fn = reinterpret_cast<Fn>(original(SCREEN));
    int rc = fn(array, dict);
    DIAG_LOG("screen dictionary=%p rc=%d", dict, rc);
#ifndef TBOX_OBSERVE_HOST_TEST
    if (vc_mode && rc == 0 && !t_in_adv && array) {
        t_in_adv = 1;
        tbox_display_info_t info;
        int have_disp = 0;
        pthread_mutex_lock(&g_lock);
        if (!g_has_display) (void)connect_ipc_locked();
        if (g_has_display && g_display.uuid[0] != '\0') {
            info = g_display;
            have_disp = 1;
        }
        pthread_mutex_unlock(&g_lock);

        if (have_disp && strcmp(info.uuid, audi_vc::UUID) == 0 &&
            info.width_px == 1440 && info.height_px == 542 && info.max_fps == 30) {
            using CreateStrFn = const void *(*)(const void *, const char *, uint32_t);
            using ReleaseFn = void (*)(const void *);
            using DictGetFn = const void *(*)(const void *, const void *);
            using ParseFn = const void *(*)(const uint8_t *, size_t, int *);
            auto cf_str = reinterpret_cast<CreateStrFn>(__atomic_load_n(&g_cf_str_create, __ATOMIC_ACQUIRE));
            auto cf_rel = reinterpret_cast<ReleaseFn>(__atomic_load_n(&g_cf_release, __ATOMIC_ACQUIRE));
            auto cf_get = reinterpret_cast<DictGetFn>(__atomic_load_n(&g_cf_dict_get, __ATOMIC_ACQUIRE));
            auto cf_parse = reinterpret_cast<ParseFn>(__atomic_load_n(&g_cf_plist_parse, __ATOMIC_ACQUIRE));
            if (cf_str && cf_rel && cf_get && cf_parse && dict) {
                const void *k_fps = cf_str(nullptr, "maxFPS", 0x08000100u);
                const void *k_initial = cf_str(nullptr, "initialVideoStreams", 0x08000100u);
                const void *k_video = cf_str(nullptr, "videoStreams", 0x08000100u);
                bool is_panel = (k_initial && cf_get(dict, k_initial)) ||
                                (k_video && cf_get(dict, k_video));
                bool is_display = k_fps && cf_get(dict, k_fps) && !is_panel;
                if (k_fps) cf_rel(k_fps);
                if (k_initial) cf_rel(k_initial);
                if (k_video) cf_rel(k_video);
                if (is_panel || is_display) {
                    int err = 0;
                    const uint8_t *bytes = is_panel ? audi_vc::panel : audi_vc::display;
                    size_t len = is_panel ? sizeof(audi_vc::panel) : sizeof(audi_vc::display);
                    const void *extra = cf_parse(bytes, len, &err);
                    if (extra && err == 0) {
                        int arc = fn(array, extra);
                        DIAG_LOG("VC metadata-v03 appended %s uuid=%s rc=%d",
                                 is_panel ? "panel" : "display", info.uuid, arc);
                    } else {
                        DIAG_LOG("VC metadata-v03 parse failed panel=%d err=%d", is_panel, err);
                    }
                    if (extra) cf_rel(extra);
                }
            } else {
                DIAG_LOG("VC metadata-v03 skipped: CF helpers not ready");
            }
        } else if (have_disp) {
            DIAG_LOG("VC metadata-v03 skipped: unexpected display metadata");
        }
        t_in_adv = 0;
    }
#endif
    return rc;
}

static int video(void **array, const void *uuid, uint32_t origin_x, uint32_t origin_y, uint32_t z_index) {
    using Fn = int (*)(void **, const void *, uint32_t, uint32_t, uint32_t);
    auto fn = reinterpret_cast<Fn>(original(VIDEO));
    int rc = fn(array, uuid, origin_x, origin_y, z_index);
    DIAG_LOG("video advertisement origin=(%u,%u) z=%u uuid=%p rc=%d", origin_x, origin_y, z_index, uuid, rc);
    return rc;
}

static int sample_entry(void *stream, const uint8_t *atom, size_t len) {
    using Fn = int (*)(void *, const uint8_t *, size_t);
    int is_vc = 0;
    const uint8_t *avcc = nullptr;
    size_t avcc_len = 0;
    if (atom && len > AVCC_ATOM_HEADER_LEN) {
        avcc = atom + AVCC_ATOM_HEADER_LEN;
        avcc_len = len - AVCC_ATOM_HEADER_LEN;
    }
    pthread_mutex_lock(&g_lock);
    if (avcc && avcc_len > 0) {
        cache_avcc_locked(stream, avcc, avcc_len);
    }
    is_vc = (g_vc_stream != nullptr && stream == g_vc_stream);
    pthread_mutex_unlock(&g_lock);

    if (is_vc) {
        if (avcc && avcc_len > 0) {
            DIAG_LOG("VC sample_entry stream=%p avcC_len=%zu", stream, avcc_len);
            send_ipc_msg(TBOX_MSG_SPS_PPS, 0u, 0, avcc, avcc_len);
        }
        return 0;
    }
    return reinterpret_cast<Fn>(original(SAMPLE_ENTRY))(stream, atom, len);
}

static int start(void *stream, uint32_t arg1, const void *name) {
    using Fn = int (*)(void *, uint32_t, const void *);
    if (vc_mode && arg1 == 111u) {
        uint8_t cached_avcc[MAX_AVCC_LEN];
        size_t cached_len = 0;
        pthread_mutex_lock(&g_lock);
        g_vc_stream = stream;
        cached_len = copy_cached_avcc_locked(stream, cached_avcc, sizeof(cached_avcc));
        pthread_mutex_unlock(&g_lock);
        DIAG_LOG("VC stream 111 start=%p name=%p cached_avcC=%zu", stream, name, cached_len);
        if (cached_len > 0) {
            send_ipc_msg(TBOX_MSG_SPS_PPS, 0u, 0, cached_avcc, cached_len);
        }
        return 0;
    }
    int rc = reinterpret_cast<Fn>(original(START))(stream, arg1, name);
    DIAG_LOG("stream start=%p arg1=%u name=%p rc=%d", stream, arg1, name, rc);
    return rc;
}

static int data(void *stream, const uint8_t *bytes, size_t len, uint64_t timestamp,
                uint32_t flags, void (*completion)(void *), void *context) {
    using Fn = int (*)(void *, const uint8_t *, size_t, uint64_t, uint32_t, void (*)(void *), void *);
    int is_vc = 0;
    pthread_mutex_lock(&g_lock);
    is_vc = (g_vc_stream != nullptr && stream == g_vc_stream);
    pthread_mutex_unlock(&g_lock);

    if (is_vc) {
        unsigned n = __atomic_add_fetch(&vc_frames, 1u, __ATOMIC_RELAXED);
        if (n == 1 || n % 300 == 0) {
            DIAG_LOG("VC frame stream=%p count=%u len=%zu timestamp=%llu",
                     stream, n, len, (unsigned long long)timestamp);
        }
        if (bytes && len > 0) {
            uint32_t ipc_flags = tbox_avcc_has_idr(bytes, len) ? static_cast<uint32_t>(TBOX_FLAG_IDR) : 0u;
            send_ipc_msg(TBOX_MSG_FRAME, ipc_flags, timestamp ? timestamp : 1u, bytes, len);
        }
        if (completion) {
            completion(context);
        }
        return 0;
    }
    unsigned n = __atomic_add_fetch(&frames, 1u, __ATOMIC_RELAXED);
    if (n == 1 || n % 300 == 0) {
        DIAG_LOG("frame stream=%p count=%u len=%zu timestamp=%llu",
                 stream, n, len, (unsigned long long)timestamp);
    }
    // Forward all arguments; the real function owns callback invocation.
    return reinterpret_cast<Fn>(original(DATA))(stream, bytes, len, timestamp, flags, completion, context);
}

static void stop(void *stream) {
    using Fn = void (*)(void *);
    int is_vc = 0;
    pthread_mutex_lock(&g_lock);
    if (g_vc_stream != nullptr && stream == g_vc_stream) {
        g_vc_stream = nullptr;
        is_vc = 1;
    }
    pthread_mutex_unlock(&g_lock);

    if (is_vc) {
        DIAG_LOG("VC stream 111 stop=%p", stream);
        send_ipc_msg(TBOX_MSG_STOP, 0u, 0, nullptr, 0);
        pthread_mutex_lock(&g_lock);
        close_ipc_locked();
        pthread_mutex_unlock(&g_lock);
        return;
    }
    reinterpret_cast<Fn>(original(STOP))(stream);
    DIAG_LOG("stream stop=%p", stream);
}

#ifndef TBOX_OBSERVE_HOST_TEST
static uintptr_t type_id, dictionary_id;
static uintptr_t array_type, array_count, array_item, cf_equal, append_item;
#endif

static uint8_t *snapshot(const void *obj, size_t *length, int *error) {
    using Serialize = uint8_t *(*)(const void *, size_t *, int *);
    auto serialize = reinterpret_cast<Serialize>(original(SNAPSHOT));
    size_t original_size = 0;
    auto result = serialize(obj, &original_size, error);
    if (length) *length = original_size;
#ifndef TBOX_OBSERVE_HOST_TEST
    using Type = unsigned long (*)(const void *);
    using DictType = unsigned long (*)();
    using Key = const void *(*)(const void *, const char *, uint32_t);
    using Get = const void *(*)(const void *, const void *);
    using Release = void (*)(const void *);
    auto type = reinterpret_cast<Type>(__atomic_load_n(&type_id, __ATOMIC_ACQUIRE));
    auto dtype = reinterpret_cast<DictType>(__atomic_load_n(&dictionary_id, __ATOMIC_ACQUIRE));
    auto key = reinterpret_cast<Key>(__atomic_load_n(&g_cf_str_create, __ATOMIC_ACQUIRE));
    auto get = reinterpret_cast<Get>(__atomic_load_n(&g_cf_dict_get, __ATOMIC_ACQUIRE));
    auto release = reinterpret_cast<Release>(__atomic_load_n(&g_cf_release, __ATOMIC_ACQUIRE));
    if (!result || !obj || !type || !dtype || !key || !get || !release || type(obj) != dtype()) return result;
    auto atype = reinterpret_cast<DictType>(__atomic_load_n(&array_type, __ATOMIC_ACQUIRE));
    auto count = reinterpret_cast<long (*)(const void *)>(__atomic_load_n(&array_count, __ATOMIC_ACQUIRE));
    auto item = reinterpret_cast<const void *(*)(const void *, long)>(__atomic_load_n(&array_item, __ATOMIC_ACQUIRE));
    auto equal = reinterpret_cast<unsigned char (*)(const void *,const void *)>(__atomic_load_n(&cf_equal, __ATOMIC_ACQUIRE));
    auto append = reinterpret_cast<void (*)(const void *,const void *)>(__atomic_load_n(&append_item, __ATOMIC_ACQUIRE));
    auto parse = reinterpret_cast<const void *(*)(const uint8_t *,size_t,int *)>(__atomic_load_n(&g_cf_plist_parse, __ATOMIC_ACQUIRE));
    const void *owned = nullptr;
    if (vc_mode && atype && count && item && equal && append && parse && original_size <= 262144) {
        auto field = [&](const void *dict, const char *name) -> const void * {
            auto k = key(nullptr,name,0x08000100u);
            if (!k) return nullptr;
            auto v = get(dict,k);
            release(k);
            return v;
        };
        auto uuid = key(nullptr,audi_vc::UUID,0x08000100u);
        auto contains_cluster = [&](const char *name, const char *identifier) {
            auto a = field(obj,name);
            if (!uuid || !a || type(a)!=atype()) return false;
            for (long i=0;i<count(a);++i) {
                auto d=item(a,i);
                if (!d || type(d)!=dtype()) continue;
                auto u=field(d,identifier);
                if (u && equal(u,uuid)) return true;
            }
            return false;
        };
        if (contains_cluster("displays","uuid") && contains_cluster("displayPanels","uid")) {
            int err=0;
            owned=parse(result,original_size,&err);
            auto features=(owned && !err && type(owned)==dtype()) ? field(owned,"extendedFeatures") : nullptr;
            bool ready=features && type(features)==atype();
            const char *required[]={"altScreen","viewAreas"};
            for (auto name:required) {
                if (!ready) break;
                auto feature=key(nullptr,name,0x08000100u);
                if (!feature) { ready=false; break; }
                bool present=false;
                for (long i=0;i<count(features);++i) if (equal(item(features,i),feature)) present=true;
                if (!present) {
                    long before=count(features);
                    append(features,feature);
                    ready=count(features)==before+1 && equal(item(features,before),feature);
                }
                release(feature);
            }
            if (ready) {
                size_t n=0;
                auto replacement=serialize(owned,&n,&err);
                if (replacement && !err) {
                    free(result);
                    result=replacement;
                    if (length) *length=n;
                    obj=owned;
                    DIAG_LOG("VC_FEATURES serialized altScreen and viewAreas");
                } else free(replacement);
            }
        }
        if (uuid) release(uuid);
    }
    static unsigned sequence;
    unsigned id = __atomic_add_fetch(&sequence, 1u, __ATOMIC_RELAXED);
    const char *fields[] = {"displays", "displayPanels", "extendedFeatures"};
    for (auto field : fields) {
        auto k = key(nullptr, field, 0x08000100u);
        if (!k) continue;
        auto value = get(obj, k);
        release(k);
        if (!value) continue;
        size_t n = 0;
        int err = 0;
        auto bytes = serialize(value, &n, &err);
        if (bytes && !err && n <= 65536) {
            for (size_t off = 0; off < n; off += 256) {
                char hex[513];
                size_t count = n-off < 256 ? n-off : 256;
                const char digits[] = "0123456789abcdef";
                for (size_t j=0; j<count; ++j) {
                    hex[2*j]=digits[bytes[off+j]>>4];
                    hex[2*j+1]=digits[bytes[off+j]&15];
                }
                hex[2*count]=0;
                DIAG_LOG("VC_CAPTURE mode=%s id=%u field=%s offset=%zu total=%zu hex=%s",
                         vc_mode?"vc":"stock",id,field,off,n,hex);
            }
        }
        free(bytes);
    }
    if (owned) release(owned);
#endif
    return result;
}

static const char *names[COUNT] = {
    "AirPlayInfoArrayAddScreen",
    "AirPlayInfoArrayAddVideoStream",
    "ScreenStreamSetSampleEntryAtom",
    "ScreenStreamStart",
    "ScreenStreamProcessData",
    "ScreenStreamStop", "CFBinaryPlistV0Create"
};

static uintptr_t replacements[COUNT] = {
    reinterpret_cast<uintptr_t>(screen),
    reinterpret_cast<uintptr_t>(video),
    reinterpret_cast<uintptr_t>(sample_entry),
    reinterpret_cast<uintptr_t>(start),
    reinterpret_cast<uintptr_t>(data),
    reinterpret_cast<uintptr_t>(stop), reinterpret_cast<uintptr_t>(snapshot)
};

} // namespace observe
