/* test_wasm_net.c - the transport of the browser's version (src/wasm/ow_net_webrtc_wasm.c), without a browser
 *
 * The page gives it everything as it comes, also while it is hidden and nobody reads. Nothing of it may get lost or
 * change its order, and what has been read keeps its bytes until the next time. */
#include "../../src/wasm/ow_net_webrtc_wasm.c"

#include "../phase3/ow_test.h"

static int joined, closed;
static char door[1024]; /* where he has knocked, and as whom */
static uint32_t sent_size;
static uint8_t sent[64];

int ow_js_webrtc_join(const char *endpoint, const char *callsign, const char *password, const char *ice)
{
    (void)snprintf(door, sizeof door, "%s %s %s%s", endpoint, callsign, password, ice);
    joined++;
    return 0;
}

int ow_js_webrtc_send(const uint8_t *frame, uint32_t len, int reliable)
{
    sent_size = len;
    if (len <= sizeof sent) memcpy(sent, frame, len);
    return reliable ? 0 : -1;
}

void ow_js_webrtc_close(void) { closed++; }

static ow_net_transport *open_one(void)
{
    ow_net_transport *t = ow_net_create_webrtc();
    ow_net_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.local_callsign = "Red";
    if (t == NULL || t->vtbl->init(t, &cfg) != OW_NET_OK || t->vtbl->join(t, "http://host", NULL) != OW_NET_OK) return NULL;
    ow_wasm_webrtc_on_connected(2u, "The Den", "rag2m");
    return t;
}

/* The n-th message, of a length of its own */
static void comes(uint32_t n)
{
    uint8_t f[40];
    memset(f, 0, sizeof f);
    f[0] = 1u;
    wr_le32(f + 4u, 7u);
    wr_le32(f + 12u, n);
    ow_wasm_webrtc_on_frame(f, 16u + n % 20u, 1);
}

static void test_nothing_gets_lost(void)
{
    ow_net_transport *t = open_one();
    ow_net_event ev[16];
    uint32_t came = 0u, got = 0u, n, i, k, round;
    OW_ASSERT(t != NULL && joined == 1);
    OW_ASSERT_STREQ(door, "http://host Red ");
    n = t->vtbl->poll(t, ev, 16u);
    OW_ASSERT(n == 1u && ev[0].type == OW_NET_EVT_PEER_JOIN && t->vtbl->local_peer_id(t) == 2u);
    for (round = 0u; round < 200u; round++) {
        for (k = round % 7u == 0u ? 700u : round % 13u; k > 0u; k--) comes(came++);
        for (k = 0u; k < round % 60u; k++) {
            n = t->vtbl->poll(t, ev, 1u + k % 16u);
            comes(came++); /* and something more while that is being read */
            for (i = 0u; i < n; i++, got++)
                OW_ASSERT(ev[i].type == OW_NET_EVT_DATA && ev[i].peer_id == 7u && ev[i].data_len == 4u + got % 20u &&
                          rd_le32(ev[i].data) == got);
        }
    }
    while ((n = t->vtbl->poll(t, ev, 16u)) > 0u)
        for (i = 0u; i < n; i++, got++) OW_ASSERT_EQ_U32(rd_le32(ev[i].data), got);
    OW_ASSERT(came > 20000u && got == came);
    /* what is sent says from whom and to whom */
    OW_ASSERT_EQ_INT(t->vtbl->send(t, 1u, "abc", 3u, 1), 0);
    OW_ASSERT(sent_size == 15u && sent[0] == 1u && rd_le32(sent + 4) == 2u && rd_le32(sent + 8) == 1u && memcmp(sent + 12, "abc", 3u) == 0);
    comes(1u);
    t->vtbl->destroy(t);
    OW_ASSERT(sent_size == 12u && sent[0] == 5u && closed == 1);
}

static void test_too_far_behind(void)
{
    ow_net_transport *t = open_one();
    ow_net_event ev[4];
    uint32_t i;
    OW_ASSERT(t != NULL);
    for (i = 0u; i < OW_WASM_NET_QCAP; i++) comes(i);
    OW_ASSERT(t->vtbl->poll(t, ev, 4u) == 1u && ev[0].type == OW_NET_EVT_DISCONNECTED);
    OW_ASSERT_EQ_INT(t->vtbl->send(t, 1u, "abc", 3u, 1), OW_NET_ERR_STATE);
    /* too short for one, and nobody's */
    ow_wasm_webrtc_on_frame(sent, 11u, 1);
    OW_ASSERT_EQ_U32(t->vtbl->poll(t, ev, 4u), 0u);
    t->vtbl->destroy(t);
    comes(1u);
    ow_wasm_webrtc_on_disconnected();
}

int main(void)
{
    OW_RUN_TEST(test_nothing_gets_lost);
    OW_RUN_TEST(test_too_far_behind);
    OW_TEST_FINISH("test_wasm_net");
}
