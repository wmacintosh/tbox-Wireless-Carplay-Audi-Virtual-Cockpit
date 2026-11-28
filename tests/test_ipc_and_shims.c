#include "tbox_ipc.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* Forward shim test API */
void tbox_fwd_reset_for_test(uint16_t port);
void tbox_fwd_register_stream(void *stream);
int  tbox_fwd_is_alt_stream(const void *stream);
int  tbox_fwd_on_sample_entry(void *stream, const uint8_t *atom, size_t len);
int  tbox_fwd_on_frame(void *stream, const uint8_t *data, size_t len, uint64_t pts_ns);
void tbox_fwd_on_stop(void *stream);
int  tbox_fwd_get_display_info(tbox_display_info_t *out);

/* Reverse shim test API */
typedef int (*tbox_rev_send_fn_t)(const uint8_t *data, size_t len, uint64_t pts_ns, void *ctx);
void tbox_rev_init_state(const tbox_display_info_t *info, tbox_rev_send_fn_t send_fn, void *ctx);
int  tbox_rev_start_server(uint16_t port, uint16_t *out_port);
void tbox_rev_stop_server(void);
void tbox_rev_on_mmi_connected(void);
void tbox_rev_on_stop(void);
int  tbox_rev_has_cached_idr(void);
void tbox_rev_build_video_hdr(uint8_t hdr[128], uint32_t payload_len, uint16_t pkt_type, uint64_t pts_ns);
int  tbox_rev_send_frame_scatter(int mmi_fd, const uint8_t hdr128[128], const uint8_t *payload, size_t payload_len);

typedef struct {
    int      calls;
    uint8_t  last_first_byte;
    size_t   last_len;
    uint64_t last_pts;
    size_t   total_bytes;
} mock_mmi_t;

static int mock_mmi_send(const uint8_t *data, size_t len, uint64_t pts_ns, void *ctx) {
    mock_mmi_t *m = (mock_mmi_t *)ctx;
    m->calls++;
    m->last_first_byte = len > 0 ? data[0] : 0;
    m->last_len = len;
    m->last_pts = pts_ns;
    m->total_bytes += len;
    return 0;
}

static void test_avcc_idr_detection(void) {
    const uint8_t idr_pkt[] = {0x00, 0x00, 0x00, 0x02, 0x65, 0x88};
    const uint8_t non_idr_pkt[] = {0x00, 0x00, 0x00, 0x02, 0x41, 0x9a};
    const uint8_t multi_nal_idr[] = {
        0x00, 0x00, 0x00, 0x02, 0x67, 0x42, /* SPS */
        0x00, 0x00, 0x00, 0x02, 0x68, 0xce, /* PPS */
        0x00, 0x00, 0x00, 0x02, 0x65, 0x88  /* IDR */
    };
    const uint8_t bad_len[] = {0x00, 0x00, 0x00, 0x99, 0x65, 0x88};

    assert(tbox_avcc_has_idr(idr_pkt, sizeof(idr_pkt)) == 1);
    assert(tbox_avcc_has_idr(non_idr_pkt, sizeof(non_idr_pkt)) == 0);
    assert(tbox_avcc_has_idr(multi_nal_idr, sizeof(multi_nal_idr)) == 1);
    assert(tbox_avcc_has_idr(bad_len, sizeof(bad_len)) == 0);
    assert(tbox_avcc_has_idr(NULL, 0) == 0);
    printf("[PASS] test_avcc_idr_detection\n");
}

static void test_loopback_ipc_and_idr_replay(void) {
    mock_mmi_t mmi;
    tbox_display_info_t expected_info;
    tbox_display_info_t got_info;
    uint16_t port = 0;
    int main_stream_dummy = 1;
    int alt_stream_dummy = 2;

    const uint8_t sps_pps[] = {0x01, 0x42, 0x80, 0x1f};
    const uint8_t idr_frame[] = {0x00, 0x00, 0x00, 0x03, 0x65, 0x88, 0x99};
    const uint8_t p_frame[] = {0x00, 0x00, 0x00, 0x03, 0x41, 0x11, 0x22};

    memset(&mmi, 0, sizeof(mmi));
    memset(&expected_info, 0, sizeof(expected_info));
    snprintf(expected_info.uuid, sizeof(expected_info.uuid), "audi-vc-1280x480");
    expected_info.width_px = 1280;
    expected_info.height_px = 480;
    expected_info.width_mm = 276;
    expected_info.height_mm = 104;
    expected_info.max_fps = 60;

    tbox_rev_init_state(&expected_info, mock_mmi_send, &mmi);
    assert(tbox_rev_start_server(0, &port) == 0);
    assert(port != 0);

    tbox_fwd_reset_for_test(port);
    tbox_fwd_register_stream(&main_stream_dummy);
    tbox_fwd_register_stream(&alt_stream_dummy);
    assert(tbox_fwd_is_alt_stream(&main_stream_dummy) == 0);
    assert(tbox_fwd_is_alt_stream(&alt_stream_dummy) == 1);

    /* Main stream frames must be ignored by forward tap. */
    assert(tbox_fwd_on_frame(&main_stream_dummy, p_frame, sizeof(p_frame), 100) == 0);
    assert(mmi.calls == 0);

    /* Secondary stream SPS/PPS + IDR arrive before MMI connects. */
    assert(tbox_fwd_on_sample_entry(&alt_stream_dummy, sps_pps, sizeof(sps_pps)) == 0);
    assert(tbox_fwd_on_frame(&alt_stream_dummy, idr_frame, sizeof(idr_frame), 1000) == 0);

    assert(tbox_fwd_get_display_info(&got_info) == 1);
    assert(strcmp(got_info.uuid, "audi-vc-1280x480") == 0);
    assert(got_info.width_px == 1280 && got_info.height_px == 480);

    /* Wait briefly for reverse server thread to cache SPS/PPS + IDR. */
    for (int i = 0; i < 50 && !tbox_rev_has_cached_idr(); i++) {
        usleep(5000);
    }
    assert(tbox_rev_has_cached_idr() == 1);
    assert(mmi.calls == 0);

    /* MMI connects: cached SPS/PPS + IDR must replay once, then cached IDR is cleared. */
    tbox_rev_on_mmi_connected();
    assert(mmi.calls == 2);
    assert(mmi.last_len == sizeof(idr_frame));
    assert(mmi.last_pts == 1000);
    assert(tbox_rev_has_cached_idr() == 0);

    /* Subsequent live P-frame streams directly without double-replay. */
    assert(tbox_fwd_on_frame(&alt_stream_dummy, p_frame, sizeof(p_frame), 2000) == 0);
    for (int i = 0; i < 50 && mmi.calls < 3; i++) {
        usleep(5000);
    }
    assert(mmi.calls == 3);
    assert(mmi.last_len == sizeof(p_frame));
    assert(mmi.last_pts == 2000);

    tbox_fwd_on_stop(&alt_stream_dummy);
    tbox_fwd_on_stop(&main_stream_dummy);
    tbox_rev_stop_server();
    printf("[PASS] test_loopback_ipc_and_idr_replay\n");
}

static void test_video_header_and_scatter_send(void) {
    int sv[2];
    uint8_t hdr[128];
    const uint8_t payload[] = {0x00, 0x00, 0x00, 0x02, 0x65, 0x88};
    uint8_t rx[128 + sizeof(payload)];
    const uint64_t pts = 0x0102030405060708ULL;

    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    tbox_rev_build_video_hdr(hdr, (uint32_t)sizeof(payload), 1u, pts);
    assert(tbox_rev_send_frame_scatter(sv[0], hdr, payload, sizeof(payload)) == 0);
    assert(tbox_recv_all(sv[1], rx, sizeof(rx)) == 0);

    assert(rx[0] == sizeof(payload) && rx[1] == 0 && rx[2] == 0 && rx[3] == 0);
    assert(rx[4] == 1 && rx[5] == 0);
    assert(rx[8] == 0x08 && rx[15] == 0x01);
    assert(memcmp(rx + 128, payload, sizeof(payload)) == 0);

    close(sv[0]);
    close(sv[1]);
    printf("[PASS] test_video_header_and_scatter_send\n");
}

int main(void) {
    test_avcc_idr_detection();
    test_loopback_ipc_and_idr_replay();
    test_video_header_and_scatter_send();
    printf("ALL TBOX HOST TESTS PASSED\n");
    return 0;
}
