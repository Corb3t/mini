#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile
import unittest

from tools.tests.test_esp_peer_source_transport import function

ROOT = Path(__file__).resolve().parents[2]
CORE = ROOT / "third_party/esp_peer/src/core"


class EspPeerSctpSackTest(unittest.TestCase):
    def test_delayed_sack_coalescing_and_immediate_exceptions(self) -> None:
        source = (CORE / "sctp.c").read_text()
        extracted = "\n".join(
            function(source, name)
            for name in (
                "parse_data_chunk",
                "do_sack",
                "jetkvm_vendor_check_sack",
                "sctp_main_loop",
                "check_send_one_frame",
                "jetkvm_vendor_packet_hdlr",
                "sctp_incoming_data",
            )
        )
        harness = r"""
#include <arpa/inet.h>
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LOCAL static
#define SCTP_STREAM_SLOTS 10
#define PPID_CONTROL 50U
#define PPID_STRING 51U
#define PPID_BINARY 53U
#define SCTP_ROLE_CLIENT 0
#define SCTP_ROLE_SERVER 1
#define TSN_GT(a,b) (((a) > (b) && (a) < (b) + UINT32_C(0x80000000)) || ((b) - (a) > UINT32_C(0x80000000)))
#define TSN_LT(a,b) (((a) < (b) && (b) < (a) + UINT32_C(0x80000000)) || ((a) - (b) > UINT32_C(0x80000000)))
#define LOGE log_off
#define LOGW log_off
#define LOGI log_off

typedef void *sctp_handle_t;
typedef void buf_mngr_t;
typedef enum {
    SCTP_DATA = 0,
    SCTP_INIT = 1,
    SCTP_INIT_ACK = 2,
    SCTP_SACK = 3,
    SCTP_HEARTBEAT = 4,
    SCTP_ABORT = 6,
    SCTP_SHUTDOWN = 7,
    SCTP_COOKIE_ECHO = 10,
    SCTP_COOKIE_ACK = 11,
    SCTP_ASCONF = 130,
    SCTP_FORWARD_TSN = 192,
} sctp_chunk_type_t;

typedef enum {
    SCTP_STATE_NONE,
    SCTP_STATE_INIT_ACKED,
    SCTP_STATE_CONNECTED,
    SCTP_STATE_DISCONNECTED,
} sctp_state_t;

typedef struct { uint16_t type, length; uint8_t value[]; } sctp_chunk_param_t;
typedef struct { uint8_t type, flags; uint16_t length; } sctp_chunk_t;
typedef struct { uint16_t src_port, dst_port; uint32_t verification_tag, checksum; } sctp_header_t;
typedef struct { sctp_header_t header; sctp_chunk_t chunks[]; } sctp_packet_t;
typedef struct {
    sctp_chunk_t common;
    uint32_t cumulative_tsn_ack, wnd_size;
    uint16_t ack_block_num, dup_tsn_num;
    uint16_t blocks[];
} sctp_sack_chunk_t;
typedef struct {
    sctp_chunk_t common;
    uint32_t cumulative_tsn;
    uint16_t stream_info[];
} sctp_forward_tsn_chunk_t;
typedef struct {
    uint8_t type, payload_type;
    uint16_t length;
    uint32_t tsn;
    uint16_t si, seq_num;
    uint32_t ppid;
    uint8_t data[];
} sctp_data_chunk_t;
typedef struct {
    sctp_chunk_t common;
    uint32_t initiate_tag, wnd_size;
    uint16_t out_stream_num, in_stream_num;
    uint32_t initial_tsn;
    sctp_chunk_param_t param[];
} sctp_init_chunk_t;

typedef struct sctp_frame_t {
    struct sctp_frame_t *next;
    uint32_t seq_num, min_tsn, max_tsn;
    uint16_t fill_num, ppid;
    uint8_t frame_flag, stream_idx;
} sctp_frame_t;

typedef struct {
    sctp_frame_t *frames;
    uint16_t stream_id;
    uint32_t last_sent_seq;
    bool used, reliable, un_ordered, frame_sent;
} sctp_stream_t;

typedef struct {
    struct {
        bool reliable_transport;
        int role;
        int (*on_message)(uint32_t ppid, uint16_t stream_id, uint8_t *data, int size, void *ctx);
        void *ctx;
    } cfg;
    uint16_t remote_port;
    uint32_t peer_tag;
    sctp_state_t state;
    uint8_t buf[1200];
    buf_mngr_t *send_buf_mngr;
    buf_mngr_t *recv_buf_mngr;
    uint8_t stream_num;
    uint32_t acked_tsn, latest_recv_tsn;
    uint16_t received_packets;
    uint8_t last_sack_count;
    uint32_t sack_send_time;
    bool support_forward_tsn, need_forward;
    void *lock, *send_lock;
    sctp_stream_t streams[SCTP_STREAM_SLOTS];
} sctp_t;

static int64_t fake_now_us;
static bool held_tsn[64];
static bool refuse_next_data;
static int sack_writes;
static uint32_t last_sack_tsn;
static uint16_t last_sack_blocks;
static int delivered_frames;
static int resend_checks;
static int recfg_calls;
static sctp_frame_t frame_slot;

static int64_t esp_timer_get_time(void) { return fake_now_us; }
static void log_off(const char *fmt, ...) { (void)fmt; }
static bool sctp_details_enabled(void) { return false; }
static void media_lib_mutex_lock(void *l, int t) { (void)l; (void)t; }
static void media_lib_mutex_unlock(void *l) { (void)l; }
static void sctp_add_ref(sctp_t *s) { (void)s; }
static void sctp_dec_ref(sctp_t *s) { (void)s; }
static bool sctp_verify_packet(sctp_t *s, const uint8_t *b, int n)
{
    (void)s; (void)b;
    return n >= (int)sizeof(sctp_header_t);
}
static const char *chunk_type_to_name(uint8_t t) { (void)t; return "CHUNK"; }
static void sctp_set_state(sctp_t *s, sctp_state_t st) { s->state = st; }
static void sctp_do_connect(sctp_t *s) { (void)s; }
static void sctp_update_forward(sctp_t *s) { (void)s; }
static bool do_forward_tsn(sctp_t *s) { (void)s; return false; }
static void resend_not_sacked(sctp_t *s) { (void)s; ++resend_checks; }
static void buf_mngr_check_overdue(buf_mngr_t *m) { (void)m; }
static void remove_acked_packets(sctp_t *s, uint32_t acked) { (void)s; (void)acked; }
static uint32_t jetkvm_sctp_receive_window(buf_mngr_t *m) { (void)m; return 98304U; }
static void sctp_handle_dcep(sctp_t *s, sctp_data_chunk_t *c, uint16_t n) { (void)s; (void)c; (void)n; }
static int sctp_direct_data_hdlr(sctp_t *s, sctp_data_chunk_t *c, bool a) { (void)s; (void)c; (void)a; return 0; }
static uint8_t *get_cookie_data(const uint8_t *b, int *n) { (void)b; *n = 0; return NULL; }
static int sctp_client_send_echo_chunk(sctp_t *s, uint8_t *c, int n) { (void)s; (void)c; (void)n; return 0; }
static int sctp_client_send_init_ack_chunk(sctp_t *s) { (void)s; return 0; }
static int sctp_client_send_echo_ack(sctp_t *s) { (void)s; return 0; }
static void handle_sack(sctp_t *s, sctp_sack_chunk_t *c, uint16_t n) { (void)s; (void)c; (void)n; }
static int remove_for_full(sctp_t *s, sctp_stream_t *st) { (void)s; (void)st; return 0; }
static void remove_frame(sctp_t *s, sctp_stream_t *st, sctp_frame_t *f) { (void)s; (void)f; st->frames = NULL; }

static int jetkvm_sctp_handle_recfg(sctp_t *s, const void *c)
{
    (void)s; (void)c;
    ++recfg_calls;
    return 0;
}

static void jetkvm_sctp_handle_forward_tsn(sctp_t *s, const void *chunk)
{
    const sctp_forward_tsn_chunk_t *fwd = chunk;
    uint32_t tsn = ntohl(fwd->cumulative_tsn);
    if (TSN_GT(tsn, s->acked_tsn)) {
        for (uint32_t t = s->acked_tsn + 1U; !TSN_GT(t, tsn); ++t) {
            if (t < 64U) held_tsn[t] = true;
        }
        while (s->acked_tsn + 1U < 64U && held_tsn[s->acked_tsn + 1U]) {
            s->acked_tsn++;
        }
    }
}

static sctp_stream_t *jetkvm_sctp_get_stream(sctp_t *s, uint16_t id)
{
    s->streams[0].used = true;
    s->streams[0].reliable = true;
    s->streams[0].un_ordered = true;
    s->streams[0].stream_id = id;
    s->stream_num = 1;
    return &s->streams[0];
}

static bool buf_mngr_try_advance_empty(buf_mngr_t *m, uint32_t tsn)
{
    (void)m;
    assert(tsn < 64U);
    for (uint32_t t = tsn; t < 64U; ++t) {
        if (held_tsn[t]) return false;
    }
    held_tsn[tsn] = true;
    return true;
}

static int test_on_message(uint32_t ppid, uint16_t stream_id, uint8_t *data, int size, void *ctx)
{
    (void)ppid; (void)stream_id; (void)data; (void)size; (void)ctx;
    ++delivered_frames;
    return 0;
}

static int buf_mngr_add_reliable(buf_mngr_t *m, bool rel, bool end, uint32_t tsn,
                                 uint16_t sid, uint32_t pid, uint8_t *buf, int size)
{
    (void)m; (void)rel; (void)end; (void)sid; (void)pid; (void)buf; (void)size;
    assert(tsn < 64U);
    if (held_tsn[tsn]) return 1;
    held_tsn[tsn] = true;
    return 0;
}

static sctp_frame_t *jetkvm_sctp_get_frame(sctp_t *s, sctp_stream_t *st, const void *chunk)
{
    (void)s;
    const sctp_data_chunk_t *c = chunk;
    frame_slot = (sctp_frame_t){
        .seq_num = c->seq_num,
        .min_tsn = c->tsn,
        .max_tsn = c->tsn,
        .ppid = c->ppid,
        .stream_idx = 0,
    };
    st->frames = &frame_slot;
    return &frame_slot;
}

static void update_receive_ack_tsn(sctp_t *s, bool check_send, int line)
{
    (void)check_send; (void)line;
    while (s->acked_tsn + 1U < 64U && held_tsn[s->acked_tsn + 1U]) {
        s->acked_tsn++;
    }
}

static bool buf_mngr_is_frame_complete(buf_mngr_t *m, uint32_t a, uint32_t b, uint32_t *sz)
{
    (void)m; (void)a; (void)b;
    *sz = 4;
    return true;
}

static sctp_frame_t *check_send_all_stream(sctp_t *s, bool send)
{
    (void)s; (void)send;
    return NULL;
}

static void send_all_frames(sctp_t *s, sctp_frame_t *f)
{
    (void)s;
    while (f) {
        ++delivered_frames;
        f = f->next;
    }
}

static int buf_mngr_get_ack_data(buf_mngr_t *m, uint32_t *acked, uint16_t *blocks, uint16_t limit)
{
    (void)m; (void)limit;
    while (*acked + 1U < 64U && held_tsn[*acked + 1U]) {
        (*acked)++;
    }
    int count = 0;
    uint32_t t = *acked + 2U;
    while (t < 64U) {
        if (!held_tsn[t]) {
            ++t;
            continue;
        }
        uint32_t start = t;
        while (t + 1U < 64U && held_tsn[t + 1U]) ++t;
        blocks[count * 2] = htons((uint16_t)(start - *acked));
        blocks[count * 2 + 1] = htons((uint16_t)(t - *acked));
        ++count;
        ++t;
    }
    return count;
}

static int jetkvm_vendor_fill_header_and_write(sctp_t *s, uint8_t *buf, int len)
{
    (void)s;
    assert(len >= (int)(sizeof(sctp_header_t) + sizeof(sctp_sack_chunk_t)));
    const sctp_sack_chunk_t *sack = (const sctp_sack_chunk_t *)(buf + sizeof(sctp_header_t));
    if (sack->common.type == SCTP_SACK) {
        ++sack_writes;
        last_sack_tsn = ntohl(sack->cumulative_tsn_ack);
        last_sack_blocks = ntohs(sack->ack_block_num);
    }
    return 0;
}

int jetkvm_vendor_check_sack(sctp_t *sctp);
int jetkvm_vendor_packet_hdlr(sctp_t *sctp, sctp_data_chunk_t *data_chunk, int add_only);

static int jetkvm_sctp_check_sack(sctp_t *s)
{
    return jetkvm_vendor_check_sack(s);
}

static int jetkvm_sctp_receive_data(sctp_t *s, const void *chunk, int control)
{
    if (refuse_next_data) {
        refuse_next_data = false;
        s->last_sack_count = 0;
        return -1;
    }
    return jetkvm_vendor_packet_hdlr(s, (sctp_data_chunk_t *)chunk, control);
}
""" + extracted + r"""
static size_t append_data_chunk(uint8_t *buf, size_t offset, uint32_t tsn, uint16_t seq)
{
    sctp_data_chunk_t chunk = {
        .type = SCTP_DATA,
        .payload_type = 3,
        .length = htons((uint16_t)(sizeof(sctp_data_chunk_t) + 4U)),
        .tsn = htonl(tsn),
        .si = htons(1),
        .seq_num = htons(seq),
        .ppid = htonl(PPID_BINARY),
    };
    memcpy(buf + offset, &chunk, sizeof(chunk));
    memset(buf + offset + sizeof(chunk), 0x42, 4);
    return offset + sizeof(chunk) + 4U;
}

static void send_packet_1(sctp_t *s, uint32_t tsn, uint16_t seq)
{
    uint8_t pkt[128] = {0};
    size_t len = append_data_chunk(pkt, sizeof(sctp_header_t), tsn, seq);
    sctp_incoming_data(s, pkt, (int)len);
}

static void reset_env(sctp_t *s)
{
    static int dummy_buf_mngr;
    memset(s, 0, sizeof(*s));
    memset(held_tsn, 0, sizeof(held_tsn));
    s->state = SCTP_STATE_CONNECTED;
    s->cfg.on_message = test_on_message;
    s->recv_buf_mngr = &dummy_buf_mngr;
    s->send_buf_mngr = &dummy_buf_mngr;
    s->acked_tsn = 0;
    fake_now_us = 1000 * 1000;
    refuse_next_data = false;
    sack_writes = 0;
    last_sack_tsn = 0;
    last_sack_blocks = 0;
    delivered_frames = 0;
    resend_checks = 0;
    recfg_calls = 0;
}

int main(void)
{
    sctp_t sctp;

    /* 1. Single sequential packet: delivered immediately, 1 SACK at step end,
     *    0 duplicate SACKs across 25 subsequent 1 ms idle passes. */
    reset_env(&sctp);
    send_packet_1(&sctp, 1, 0);
    assert(delivered_frames == 1);
    assert(sack_writes == 0);
    assert(sctp.received_packets == 1);
    sctp_main_loop(&sctp);
    assert(sack_writes == 1 && last_sack_tsn == 1 && sctp.received_packets == 0);
    for (int i = 0; i < 25; ++i) {
        fake_now_us += 1000;
        sctp_main_loop(&sctp);
    }
    assert(sack_writes == 1);
    assert(resend_checks >= 25);

    /* 2. Even burst of 8 packets in one receive step: 4 SACKs (packets 2,4,6,8). */
    reset_env(&sctp);
    for (uint32_t tsn = 1; tsn <= 8; ++tsn) {
        send_packet_1(&sctp, tsn, (uint16_t)(tsn - 1));
        assert(sack_writes == (int)(tsn / 2U));
    }
    assert(delivered_frames == 8);
    sctp_main_loop(&sctp);
    assert(sack_writes == 4 && last_sack_tsn == 8);

    /* 3. Odd burst of 5 packets in one receive step: 2 SACKs in-step + 1 at step end. */
    reset_env(&sctp);
    for (uint32_t tsn = 1; tsn <= 5; ++tsn) {
        send_packet_1(&sctp, tsn, (uint16_t)(tsn - 1));
    }
    assert(sack_writes == 2 && last_sack_tsn == 4 && sctp.received_packets == 1);
    sctp_main_loop(&sctp);
    assert(sack_writes == 3 && last_sack_tsn == 5 && sctp.received_packets == 0);

    /* 4. Bundled packet with 3 sequential DATA chunks counts as 1 packet (RFC 9260 6.2). */
    reset_env(&sctp);
    {
        uint8_t pkt[256] = {0};
        size_t len = sizeof(sctp_header_t);
        len = append_data_chunk(pkt, len, 1, 0);
        len = append_data_chunk(pkt, len, 2, 1);
        len = append_data_chunk(pkt, len, 3, 2);
        sctp_incoming_data(&sctp, pkt, (int)len);
        assert(delivered_frames == 3);
        assert(sack_writes == 0 && sctp.received_packets == 1);
        sctp_main_loop(&sctp);
        assert(sack_writes == 1 && last_sack_tsn == 3);
    }

    /* 5. Out-of-order gap and gap-fill each send an immediate SACK. */
    reset_env(&sctp);
    send_packet_1(&sctp, 1, 0);
    sctp_main_loop(&sctp);
    assert(sack_writes == 1 && last_sack_tsn == 1);
    send_packet_1(&sctp, 3, 2);
    assert(sack_writes == 2 && last_sack_tsn == 1 && last_sack_blocks == 1);
    send_packet_1(&sctp, 2, 1);
    assert(sack_writes == 3 && last_sack_tsn == 3 && last_sack_blocks == 0);

    /* 6. Duplicate DATA chunk sends an immediate SACK. */
    send_packet_1(&sctp, 2, 1);
    assert(sack_writes == 4 && last_sack_tsn == 3);
    sctp_main_loop(&sctp);
    assert(sack_writes == 4);

    /* 7. Refused above-window chunk and FORWARD-TSN each send an immediate SACK. */
    refuse_next_data = true;
    send_packet_1(&sctp, 10, 9);
    assert(sack_writes == 5 && last_sack_tsn == 3);
    {
        uint8_t pkt[64] = {0};
        sctp_forward_tsn_chunk_t fwd = {
            .common = { .type = SCTP_FORWARD_TSN, .length = htons(sizeof(fwd)) },
            .cumulative_tsn = htonl(5),
        };
        memcpy(pkt + sizeof(sctp_header_t), &fwd, sizeof(fwd));
        sctp_incoming_data(&sctp, pkt, (int)(sizeof(sctp_header_t) + sizeof(fwd)));
        assert(sack_writes == 6 && last_sack_tsn == 5);
    }

    /* 8. RE-CONFIG flushes a pending unacknowledged DATA packet immediately. */
    send_packet_1(&sctp, 6, 5);
    assert(sack_writes == 6 && sctp.received_packets == 1);
    {
        uint8_t pkt[64] = {0};
        sctp_chunk_t asconf = { .type = SCTP_ASCONF, .length = htons(4) };
        memcpy(pkt + sizeof(sctp_header_t), &asconf, sizeof(asconf));
        sctp_incoming_data(&sctp, pkt, (int)(sizeof(sctp_header_t) + sizeof(asconf)));
        assert(recfg_calls == 1 && sack_writes == 7 && last_sack_tsn == 6);
    }

    puts("SCTP RFC 9260 delayed SACK coalescing: PASS");
    return 0;
}
"""
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            (work / "test.c").write_text(harness)
            subprocess.run(
                ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-Wno-unused-parameter", "-Wno-format",
                 "-fsanitize=address,undefined", str(work / "test.c"),
                 "-o", str(work / "test")],
                check=True,
            )
            subprocess.run([str(work / "test")], check=True)


if __name__ == "__main__":
    unittest.main()
