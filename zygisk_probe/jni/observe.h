#pragma once
#include <stdint.h>
#include <stddef.h>

namespace observe {
enum { SCREEN, VIDEO, START, DATA, STOP, COUNT };
static uintptr_t originals[COUNT] = {};
static unsigned frames = 0;
static uintptr_t original(unsigned n) { return __atomic_load_n(&originals[n], __ATOMIC_ACQUIRE); }
static int screen(void **array, const void *dict) {
    using Fn = int (*)(void **, const void *);
    auto fn = reinterpret_cast<Fn>(original(SCREEN));
    int rc = fn(array, dict);
    DIAG_LOG("screen dictionary=%p rc=%d", dict, rc);
    return rc;
}
static int video(void **array, const void *uuid, uint32_t type, uint32_t fps, uint32_t flags) {
    using Fn = int (*)(void **, const void *, uint32_t, uint32_t, uint32_t);
    auto fn = reinterpret_cast<Fn>(original(VIDEO));
    int rc = fn(array, uuid, type, fps, flags);
    DIAG_LOG("video advertisement type=%u fps=%u flags=%u uuid=%p rc=%d", type, fps, flags, uuid, rc);
    return rc;
}
static int start(void *stream, uint32_t arg1, const void *name) {
    using Fn = int (*)(void *, uint32_t, const void *);
    int rc = reinterpret_cast<Fn>(original(START))(stream, arg1, name);
    DIAG_LOG("stream start=%p arg1=%u name=%p rc=%d", stream, arg1, name, rc);
    return rc;
}
static int data(void *stream, const uint8_t *bytes, size_t len, uint64_t timestamp,
                uint32_t flags, void (*completion)(void *), void *context) {
    using Fn = int (*)(void *, const uint8_t *, size_t, uint64_t, uint32_t, void (*)(void *), void *);
    unsigned n = __atomic_add_fetch(&frames, 1u, __ATOMIC_RELAXED);
    if (n == 1 || n % 300 == 0) DIAG_LOG("frame stream=%p count=%u len=%zu timestamp=%llu", stream, n, len, (unsigned long long)timestamp);
    // Forward all arguments; the real function owns callback invocation.
    return reinterpret_cast<Fn>(original(DATA))(stream, bytes, len, timestamp, flags, completion, context);
}
static void stop(void *stream) {
    using Fn = void (*)(void *);
    reinterpret_cast<Fn>(original(STOP))(stream);
    DIAG_LOG("stream stop=%p", stream);
}
static const char *names[COUNT] = {"AirPlayInfoArrayAddScreen", "AirPlayInfoArrayAddVideoStream", "ScreenStreamStart", "ScreenStreamProcessData", "ScreenStreamStop"};
static uintptr_t replacements[COUNT] = {reinterpret_cast<uintptr_t>(screen), reinterpret_cast<uintptr_t>(video), reinterpret_cast<uintptr_t>(start), reinterpret_cast<uintptr_t>(data), reinterpret_cast<uintptr_t>(stop)};
}
