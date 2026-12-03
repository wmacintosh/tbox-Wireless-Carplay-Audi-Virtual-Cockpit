#include <assert.h>
#include <stdio.h>
#include <string.h>
#define TBOX_OBSERVE_HOST_TEST 1
#define DIAG_LOG(...) do {} while (0)
#include "../zygisk_probe/jni/observe.h"

static int stream, vc_stream, dict, uuid, context, calls, completed;
static unsigned char bytes[] = {0,0,0,1,0x65};
static int ipc_sps_count = 0, ipc_frame_count = 0, ipc_stop_count = 0;
static size_t ipc_last_sps_len = 0;
static uint8_t ipc_last_sps_first = 0;

static void completion(void *p) { assert(p == &context); ++completed; }

static void mock_ipc_sink(uint32_t msg_type, uint64_t pts, const uint8_t *data, size_t len) {
    if (msg_type == TBOX_MSG_SPS_PPS) {
        ++ipc_sps_count;
        ipc_last_sps_len = len;
        ipc_last_sps_first = (data && len > 0) ? data[0] : 0;
    } else if (msg_type == TBOX_MSG_FRAME) {
        assert(pts == 0x123456789abcdef0ULL && data == bytes && len == sizeof(bytes));
        ++ipc_frame_count;
    } else if (msg_type == TBOX_MSG_STOP) {
        ++ipc_stop_count;
    }
}

static int mock_screen(void **a, const void *d) { assert(a && *a == &stream && d == &dict); ++calls; return 17; }
static int mock_video(void **a, const void *u, uint32_t ox, uint32_t oy, uint32_t z) {
    assert(*a == &stream && u == &uuid && ox == 0 && oy == 0 && z == 1); ++calls; return -42;
}
static int mock_sample_entry(void *s, const uint8_t *atom, size_t len) {
    assert(s == &stream && atom != nullptr && len == 0x5e + 4); ++calls; return 5;
}
static int mock_start(void *s, uint32_t arg1, const void *name) { assert(s == &stream && arg1 == 110 && name == &uuid); ++calls; return 9; }
static void mock_stop(void *s) { assert(s == &stream); ++calls; }
static int mock_data(void *s, const uint8_t *b, size_t len, uint64_t ts, uint32_t flags, void(*done)(void *), void *ctx) {
    assert(s == &stream && b == bytes && len == sizeof(bytes) && ts == 0x123456789abcdef0ULL);
    assert(flags == 0xaabbccdd && done == completion && ctx == &context);
    ++calls; done(ctx); return -71;
}

int main() {
    observe::g_test_ipc_sink = mock_ipc_sink;
    observe::originals[observe::SCREEN] = reinterpret_cast<uintptr_t>(mock_screen);
    observe::originals[observe::VIDEO] = reinterpret_cast<uintptr_t>(mock_video);
    observe::originals[observe::SAMPLE_ENTRY] = reinterpret_cast<uintptr_t>(mock_sample_entry);
    observe::originals[observe::START] = reinterpret_cast<uintptr_t>(mock_start);
    observe::originals[observe::DATA] = reinterpret_cast<uintptr_t>(mock_data);
    observe::originals[observe::STOP] = reinterpret_cast<uintptr_t>(mock_stop);

    /* 1. Main stream (110) must pass through untouched */
    uint8_t atom[0x5e + 4];
    memset(atom, 0, sizeof(atom));
    atom[0x5e] = 0x01; /* avcC configurationVersion = 1 */
    atom[0x5f] = 0x64;
    atom[0x60] = 0x00;
    atom[0x61] = 0x28;

    void *array = &stream;
    assert(observe::screen(&array, &dict) == 17);
    assert(observe::video(&array, &uuid, 0, 0, 1) == -42);
    assert(observe::sample_entry(&stream, atom, sizeof(atom)) == 5);
    assert(observe::start(&stream, 110, &uuid) == 9);
    assert(observe::data(&stream, bytes, sizeof(bytes), 0x123456789abcdef0ULL, 0xaabbccdd, completion, &context) == -71);
    observe::stop(&stream);
    assert(calls == 6 && completed == 1 && array == &stream && bytes[4] == 0x65);

    /* 2. Stream 111 (VC) must be intercepted, strip 0x5e avcC header, invoke completion(ctx), and never call main mocks */
    assert(observe::start(&vc_stream, 111, &uuid) == 0);
    assert(observe::sample_entry(&vc_stream, atom, sizeof(atom)) == 0);
    assert(observe::data(&vc_stream, bytes, sizeof(bytes), 0x123456789abcdef0ULL, 0, completion, &context) == 0);
    observe::stop(&vc_stream);
    assert(calls == 6); /* main mocks were NOT called for stream 111 */
    assert(completed == 2); /* completion(context) WAS invoked for stream 111 */
    assert(ipc_sps_count == 1 && ipc_last_sps_len == 4 && ipc_last_sps_first == 0x01);
    assert(ipc_frame_count == 1 && ipc_stop_count == 1);

    for (unsigned i = 0; i < observe::COUNT; ++i) assert(observe::names[i] && observe::replacements[i]);
    puts("PASS: observer preserves main stream and intercepts stream 111 cleanly");
    return 0;
}
