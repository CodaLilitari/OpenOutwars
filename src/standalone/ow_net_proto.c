/* OpenOutwars Stage 2: OWP2 Deterministic Little-Endian Wire Protocol Codec.
 *
 * Pure C11, zero UB, strict bounds checking on every read and write.
 * Covers all 13 OWP2 packet types over ow_net_transport ("ow-rel" & "ow-unrel"):
 *   Reliable ("ow-rel"):
 *     HELLO (0x01), WELCOME (0x02), MISSION_CHANGE (0x03), LOADOUT (0x04),
 *     SPAWN (0x05), DAMAGE_EVENT (0x06), KILL_EVENT (0x07), FLAG_EVENT (0x08),
 *     SCORE_SYNC (0x09), CHAT (0x0A), MATCH_END (0x0B)
 *   Unreliable ("ow-unrel", 30Hz):
 *     CLIENT_INPUT (0x81), WORLD_SNAPSHOT (0x82)
 */

#include "standalone/ow_net_proto.h"

#include <math.h>
#include <string.h>

/* Additional OWP2 packet codecs for the 4 reliable message types whose structs
 * are kept scalar-only to preserve the frozen ow_net_proto.h header contract. */
int ow_net_proto_pack_mission_change(const char *mission, const char *custom_mis_url,
                                     uint8_t mp_mode, uint32_t seed, uint32_t seq,
                                     uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_mission_change(const uint8_t *buf, size_t len,
                                       char *out_mission, size_t mission_cap,
                                       char *out_url, size_t url_cap,
                                       uint8_t *out_mp_mode, uint32_t *out_seed,
                                       uint32_t *out_seq);

int ow_net_proto_pack_spawn(int32_t player_slot, const int32_t pos[3], float yaw_deg,
                            int32_t hp, int32_t armor, int32_t suit_class,
                            uint32_t seq, uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_spawn(const uint8_t *buf, size_t len,
                              int32_t *out_slot, int32_t out_pos[3], float *out_yaw_deg,
                              int32_t *out_hp, int32_t *out_armor, int32_t *out_suit_class,
                              uint32_t *out_seq);

int ow_net_proto_pack_score_sync(const int32_t team_scores[2],
                                 const int16_t player_scores[OW_SIM_MAX_PLAYERS],
                                 const int16_t player_kills[OW_SIM_MAX_PLAYERS],
                                 const int16_t player_deaths[OW_SIM_MAX_PLAYERS],
                                 uint32_t seq, uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_score_sync(const uint8_t *buf, size_t len,
                                   int32_t out_team_scores[2],
                                   int16_t out_player_scores[OW_SIM_MAX_PLAYERS],
                                   int16_t out_player_kills[OW_SIM_MAX_PLAYERS],
                                   int16_t out_player_deaths[OW_SIM_MAX_PLAYERS],
                                   uint32_t *out_seq);

int ow_net_proto_pack_match_end(int32_t winner_slot, int32_t winner_team,
                                const int32_t team_scores[2], uint32_t seq,
                                uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_match_end(const uint8_t *buf, size_t len,
                                  int32_t *out_winner_slot, int32_t *out_winner_team,
                                  int32_t out_team_scores[2], uint32_t *out_seq);

/* ---------------------------------------------------------------------------
 * Bounds-Checked Little-Endian Writer & Reader (Zero Strict-Aliasing UB)
 * --------------------------------------------------------------------------- */

typedef struct ow_bw {
    uint8_t *buf;
    size_t   cap;
    size_t   pos;
    int      err;
} ow_bw;

typedef struct ow_br {
    const uint8_t *buf;
    size_t         len;
    size_t         pos;
    int            err;
} ow_br;

static void bw_init(ow_bw *w, uint8_t *buf, size_t cap)
{
    w->buf = buf;
    w->cap = cap;
    w->pos = 0u;
    w->err = (buf == NULL) ? 1 : 0;
}

static void bw_u8(ow_bw *w, uint8_t v)
{
    if (w->err || w->pos + 1u > w->cap) {
        w->err = 1;
        return;
    }
    w->buf[w->pos++] = v;
}

static void bw_u16(ow_bw *w, uint16_t v)
{
    if (w->err || w->pos + 2u > w->cap) {
        w->err = 1;
        return;
    }
    w->buf[w->pos++] = (uint8_t)(v & 0xFFu);
    w->buf[w->pos++] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void bw_i16(ow_bw *w, int16_t v)
{
    bw_u16(w, (uint16_t)v);
}

static void bw_u32(ow_bw *w, uint32_t v)
{
    if (w->err || w->pos + 4u > w->cap) {
        w->err = 1;
        return;
    }
    w->buf[w->pos++] = (uint8_t)(v & 0xFFu);
    w->buf[w->pos++] = (uint8_t)((v >> 8u) & 0xFFu);
    w->buf[w->pos++] = (uint8_t)((v >> 16u) & 0xFFu);
    w->buf[w->pos++] = (uint8_t)((v >> 24u) & 0xFFu);
}

static void bw_i32(ow_bw *w, int32_t v)
{
    bw_u32(w, (uint32_t)v);
}

static void bw_u64(ow_bw *w, uint64_t v)
{
    bw_u32(w, (uint32_t)(v & 0xFFFFFFFFu));
    bw_u32(w, (uint32_t)((v >> 32u) & 0xFFFFFFFFu));
}

static void bw_f32(ow_bw *w, float f)
{
    uint32_t bits = 0u;
    if (!isfinite(f)) {
        f = 0.0f;
    }
    memcpy(&bits, &f, sizeof(bits));
    bw_u32(w, bits);
}

static void bw_str(ow_bw *w, const char *s, size_t max_field_cap)
{
    size_t slen = 0u;
    size_t max_chars = (max_field_cap > 0u) ? (max_field_cap - 1u) : 0u;
    if (s != NULL) {
        while (slen < max_chars && s[slen] != '\0') {
            slen++;
        }
    }
    if (slen > 0xFFFFu) {
        w->err = 1;
        return;
    }
    bw_u16(w, (uint16_t)slen);
    if (w->err || slen > w->cap - w->pos) {
        w->err = 1;
        return;
    }
    if (slen > 0u) {
        memcpy(w->buf + w->pos, s, slen);
        w->pos += slen;
    }
}

static void bw_hdr(ow_bw *w, ow_net_msg_type msg_type, uint32_t seq)
{
    bw_u32(w, OW_NET_PROTO_MAGIC);
    bw_u16(w, (uint16_t)OW_NET_PROTO_VERSION);
    bw_u16(w, (uint16_t)msg_type);
    bw_u32(w, seq);
}

static int bw_finish(const ow_bw *w, size_t *out_len)
{
    if (w->err) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    if (out_len != NULL) {
        *out_len = w->pos;
    }
    return 0;
}

static void br_init(ow_br *r, const uint8_t *buf, size_t len)
{
    r->buf = buf;
    r->len = len;
    r->pos = 0u;
    r->err = (buf == NULL) ? 1 : 0;
}

static uint8_t br_u8(ow_br *r)
{
    if (r->err || r->pos + 1u > r->len) {
        r->err = 1;
        return 0u;
    }
    return r->buf[r->pos++];
}

static uint16_t br_u16(ow_br *r)
{
    uint16_t v;
    if (r->err || r->pos + 2u > r->len) {
        r->err = 1;
        return 0u;
    }
    v = (uint16_t)((uint16_t)r->buf[r->pos] |
                   ((uint16_t)r->buf[r->pos + 1u] << 8u));
    r->pos += 2u;
    return v;
}

static int16_t br_i16(ow_br *r)
{
    return (int16_t)br_u16(r);
}

static uint32_t br_u32(ow_br *r)
{
    uint32_t v;
    if (r->err || r->pos + 4u > r->len) {
        r->err = 1;
        return 0u;
    }
    v = ((uint32_t)r->buf[r->pos]) |
        ((uint32_t)r->buf[r->pos + 1u] << 8u) |
        ((uint32_t)r->buf[r->pos + 2u] << 16u) |
        ((uint32_t)r->buf[r->pos + 3u] << 24u);
    r->pos += 4u;
    return v;
}

static int32_t br_i32(ow_br *r)
{
    return (int32_t)br_u32(r);
}

static uint64_t br_u64(ow_br *r)
{
    uint64_t lo = (uint64_t)br_u32(r);
    uint64_t hi = (uint64_t)br_u32(r);
    return lo | (hi << 32u);
}

static float br_f32(ow_br *r)
{
    uint32_t bits = br_u32(r);
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    if (!isfinite(f)) {
        r->err = 1;
        return 0.0f;
    }
    return f;
}

static void br_str(ow_br *r, char *dst, size_t dst_cap, size_t max_wire_len)
{
    uint16_t slen = br_u16(r);
    size_t i;
    if (r->err || (size_t)slen > max_wire_len || (size_t)slen > r->len - r->pos) {
        r->err = 1;
        if (dst != NULL && dst_cap > 0u) dst[0] = '\0';
        return;
    }
    /* Reject embedded NUL bytes inside wire strings to prevent truncation spoofing. */
    for (i = 0u; i < (size_t)slen; i++) {
        if (r->buf[r->pos + i] == 0u) {
            r->err = 1;
            if (dst != NULL && dst_cap > 0u) dst[0] = '\0';
            return;
        }
    }
    if (dst != NULL && dst_cap > 0u) {
        size_t copy_n = ((size_t)slen < dst_cap - 1u) ? (size_t)slen : (dst_cap - 1u);
        if (copy_n > 0u) {
            memcpy(dst, r->buf + r->pos, copy_n);
        }
        dst[copy_n] = '\0';
    }
    r->pos += (size_t)slen;
}

static int br_expect_hdr(ow_br *r, ow_net_msg_type expected_type, uint32_t *out_seq)
{
    uint32_t magic;
    uint16_t ver;
    uint16_t mtype;
    uint32_t seq;

    if (r->err || r->len < OW_NET_PROTO_HEADER_BYTES) {
        r->err = 1;
        return -1;
    }
    magic = br_u32(r);
    ver   = br_u16(r);
    mtype = br_u16(r);
    seq   = br_u32(r);
    if (r->err || magic != OW_NET_PROTO_MAGIC || ver != OW_NET_PROTO_VERSION ||
        mtype != (uint16_t)expected_type) {
        r->err = 1;
        return -1;
    }
    if (out_seq != NULL) {
        *out_seq = seq;
    }
    return 0;
}

static int br_finish_exact(const ow_br *r)
{
    return (!r->err && r->pos == r->len) ? 0 : -1;
}

/* ---------------------------------------------------------------------------
 * Header Peek
 * --------------------------------------------------------------------------- */

int ow_net_proto_peek_header(const uint8_t *buf, size_t len, ow_net_hdr *out_hdr)
{
    ow_br r;
    ow_net_hdr h;

    if (out_hdr != NULL) {
        memset(out_hdr, 0, sizeof(*out_hdr));
    }
    if (buf == NULL || len < OW_NET_PROTO_HEADER_BYTES || out_hdr == NULL) {
        return -1;
    }
    br_init(&r, buf, len);
    h.magic    = br_u32(&r);
    h.version  = br_u16(&r);
    h.msg_type = br_u16(&r);
    h.seq      = br_u32(&r);
    if (r.err || h.magic != OW_NET_PROTO_MAGIC || h.version != OW_NET_PROTO_VERSION) {
        return -1;
    }
    *out_hdr = h;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 1. OW_MSG_HELLO (0x01)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_hello(const ow_msg_hello *msg, uint32_t seq,
                            uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    int i;
    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_HELLO, seq);
    bw_str(&w, msg->callsign, sizeof(msg->callsign));
    bw_i32(&w, msg->suit_class);
    bw_i32(&w, msg->gender);
    for (i = 0; i < 5; i++) {
        bw_i32(&w, msg->weapons[i]);
    }
    bw_u32(&w, msg->proto_ver ? msg->proto_ver : OW_NET_PROTO_VERSION);
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_hello(const uint8_t *buf, size_t len,
                              ow_msg_hello *out, uint32_t *out_seq)
{
    ow_br r;
    ow_msg_hello tmp;
    uint32_t seq = 0u;
    int i;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_HELLO, &seq) != 0) return -1;
    br_str(&r, tmp.callsign, sizeof(tmp.callsign), sizeof(tmp.callsign) - 1u);
    tmp.suit_class = br_i32(&r);
    tmp.gender     = br_i32(&r);
    for (i = 0; i < 5; i++) {
        tmp.weapons[i] = br_i32(&r);
    }
    tmp.proto_ver = br_u32(&r);
    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.suit_class < 0 || tmp.suit_class > 4) return -1;
    if (tmp.gender < 0 || tmp.gender > 1) return -1;

    *out = tmp;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 2. OW_MSG_WELCOME (0x02)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_welcome(const ow_msg_welcome *msg, uint32_t seq,
                              uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_WELCOME, seq);
    bw_i32(&w, msg->assigned_slot);
    bw_u32(&w, msg->seed);
    bw_u8(&w, msg->mp_mode);
    bw_str(&w, msg->mission, sizeof(msg->mission));
    bw_str(&w, msg->custom_mis_url, sizeof(msg->custom_mis_url));
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_welcome(const uint8_t *buf, size_t len,
                                ow_msg_welcome *out, uint32_t *out_seq)
{
    ow_br r;
    ow_msg_welcome tmp;
    uint32_t seq = 0u;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_WELCOME, &seq) != 0) return -1;
    tmp.assigned_slot = br_i32(&r);
    tmp.seed          = br_u32(&r);
    tmp.mp_mode       = br_u8(&r);
    br_str(&r, tmp.mission, sizeof(tmp.mission), sizeof(tmp.mission) - 1u);
    br_str(&r, tmp.custom_mis_url, sizeof(tmp.custom_mis_url), sizeof(tmp.custom_mis_url) - 1u);
    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.assigned_slot < 0 || (uint32_t)tmp.assigned_slot >= OW_SIM_MAX_PLAYERS) return -1;
    if (tmp.mp_mode > (uint8_t)OW_MP_MODE_RUGBY) return -1;

    *out = tmp;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 3. OW_MSG_MISSION_CHANGE (0x03)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_mission_change(const char *mission, const char *custom_mis_url,
                                     uint8_t mp_mode, uint32_t seed, uint32_t seq,
                                     uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_MISSION_CHANGE, seq);
    bw_u8(&w, mp_mode);
    bw_u32(&w, seed);
    bw_str(&w, mission ? mission : "", OW_NET_NAME_CAP);
    bw_str(&w, custom_mis_url ? custom_mis_url : "", 256u);
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_mission_change(const uint8_t *buf, size_t len,
                                       char *out_mission, size_t mission_cap,
                                       char *out_url, size_t url_cap,
                                       uint8_t *out_mp_mode, uint32_t *out_seed,
                                       uint32_t *out_seq)
{
    ow_br r;
    uint32_t seq = 0u;
    uint8_t mode;
    uint32_t seed;
    char mission[OW_NET_NAME_CAP];
    char url[256];

    if (out_mission != NULL && mission_cap > 0u) out_mission[0] = '\0';
    if (out_url != NULL && url_cap > 0u) out_url[0] = '\0';
    if (out_mp_mode != NULL) *out_mp_mode = 0u;
    if (out_seed != NULL) *out_seed = 0u;
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_MISSION_CHANGE, &seq) != 0) return -1;
    mode = br_u8(&r);
    seed = br_u32(&r);
    br_str(&r, mission, sizeof(mission), sizeof(mission) - 1u);
    br_str(&r, url, sizeof(url), sizeof(url) - 1u);
    if (br_finish_exact(&r) != 0 || mode > (uint8_t)OW_MP_MODE_RUGBY) return -1;

    if (out_mission != NULL && mission_cap > 0u) {
        size_t n = strlen(mission);
        if (n >= mission_cap) n = mission_cap - 1u;
        memcpy(out_mission, mission, n);
        out_mission[n] = '\0';
    }
    if (out_url != NULL && url_cap > 0u) {
        size_t n = strlen(url);
        if (n >= url_cap) n = url_cap - 1u;
        memcpy(out_url, url, n);
        out_url[n] = '\0';
    }
    if (out_mp_mode != NULL) *out_mp_mode = mode;
    if (out_seed != NULL) *out_seed = seed;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 4. OW_MSG_LOADOUT (0x04)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_loadout(const ow_msg_loadout *msg, uint32_t seq,
                              uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    int i;
    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_LOADOUT, seq);
    bw_i32(&w, msg->player_slot);
    bw_i32(&w, msg->suit_class);
    bw_i32(&w, msg->gender);
    bw_i32(&w, msg->team);
    for (i = 0; i < 5; i++) {
        bw_i32(&w, msg->weapons[i]);
    }
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_loadout(const uint8_t *buf, size_t len,
                                ow_msg_loadout *out, uint32_t *out_seq)
{
    ow_br r;
    ow_msg_loadout tmp;
    uint32_t seq = 0u;
    int i;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_LOADOUT, &seq) != 0) return -1;
    tmp.player_slot = br_i32(&r);
    tmp.suit_class  = br_i32(&r);
    tmp.gender      = br_i32(&r);
    tmp.team        = br_i32(&r);
    for (i = 0; i < 5; i++) {
        tmp.weapons[i] = br_i32(&r);
    }
    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.player_slot < 0 || (uint32_t)tmp.player_slot >= OW_SIM_MAX_PLAYERS) return -1;
    if (tmp.suit_class < 0 || tmp.suit_class > 4) return -1;
    if (tmp.gender < 0 || tmp.gender > 1) return -1;
    if (tmp.team < 0 || tmp.team > 1) return -1;

    *out = tmp;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 5. OW_MSG_SPAWN (0x05)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_spawn(int32_t player_slot, const int32_t pos[3], float yaw_deg,
                            int32_t hp, int32_t armor, int32_t suit_class,
                            uint32_t seq, uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    if (pos == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_SPAWN, seq);
    bw_i32(&w, player_slot);
    bw_i32(&w, pos[0]);
    bw_i32(&w, pos[1]);
    bw_i32(&w, pos[2]);
    bw_f32(&w, yaw_deg);
    bw_i32(&w, hp);
    bw_i32(&w, armor);
    bw_i32(&w, suit_class);
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_spawn(const uint8_t *buf, size_t len,
                              int32_t *out_slot, int32_t out_pos[3], float *out_yaw_deg,
                              int32_t *out_hp, int32_t *out_armor, int32_t *out_suit_class,
                              uint32_t *out_seq)
{
    ow_br r;
    uint32_t seq = 0u;
    int32_t slot, pos[3], hp, armor, suit;
    float yaw;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_SPAWN, &seq) != 0) return -1;
    slot   = br_i32(&r);
    pos[0] = br_i32(&r);
    pos[1] = br_i32(&r);
    pos[2] = br_i32(&r);
    yaw    = br_f32(&r);
    hp     = br_i32(&r);
    armor  = br_i32(&r);
    suit   = br_i32(&r);
    if (br_finish_exact(&r) != 0) return -1;
    if (slot < 0 || (uint32_t)slot >= OW_SIM_MAX_PLAYERS) return -1;
    if (suit < 0 || suit > 4) return -1;

    if (out_slot != NULL) *out_slot = slot;
    if (out_pos != NULL) {
        out_pos[0] = pos[0];
        out_pos[1] = pos[1];
        out_pos[2] = pos[2];
    }
    if (out_yaw_deg != NULL) *out_yaw_deg = yaw;
    if (out_hp != NULL) *out_hp = hp;
    if (out_armor != NULL) *out_armor = armor;
    if (out_suit_class != NULL) *out_suit_class = suit;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 6. OW_MSG_DAMAGE_EVENT (0x06)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_damage(const ow_msg_damage_event *msg, uint32_t seq,
                             uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_DAMAGE_EVENT, seq);
    bw_i32(&w, msg->attacker_slot);
    bw_i32(&w, msg->victim_slot);
    bw_i32(&w, msg->raw_dmg);
    bw_i32(&w, msg->min_dmg);
    bw_i32(&w, msg->weapon_id);
    bw_f32(&w, msg->dir[0]);
    bw_f32(&w, msg->dir[1]);
    bw_f32(&w, msg->dir[2]);
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_damage(const uint8_t *buf, size_t len,
                               ow_msg_damage_event *out, uint32_t *out_seq)
{
    ow_br r;
    ow_msg_damage_event tmp;
    uint32_t seq = 0u;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_DAMAGE_EVENT, &seq) != 0) return -1;
    tmp.attacker_slot = br_i32(&r);
    tmp.victim_slot   = br_i32(&r);
    tmp.raw_dmg       = br_i32(&r);
    tmp.min_dmg       = br_i32(&r);
    tmp.weapon_id     = br_i32(&r);
    tmp.dir[0]        = br_f32(&r);
    tmp.dir[1]        = br_f32(&r);
    tmp.dir[2]        = br_f32(&r);
    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.attacker_slot < -1 || tmp.attacker_slot >= (int32_t)OW_SIM_MAX_PLAYERS) return -1;
    if (tmp.victim_slot < 0 || tmp.victim_slot >= (int32_t)OW_SIM_MAX_PLAYERS) return -1;

    *out = tmp;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 7. OW_MSG_KILL_EVENT (0x07)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_kill(const ow_msg_kill_event *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_KILL_EVENT, seq);
    bw_i32(&w, msg->killer_slot);
    bw_i32(&w, msg->victim_slot);
    bw_i32(&w, msg->weapon_id);
    bw_i32(&w, msg->killer_score);
    bw_i32(&w, msg->victim_deaths);
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_kill(const uint8_t *buf, size_t len,
                             ow_msg_kill_event *out, uint32_t *out_seq)
{
    ow_br r;
    ow_msg_kill_event tmp;
    uint32_t seq = 0u;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_KILL_EVENT, &seq) != 0) return -1;
    tmp.killer_slot   = br_i32(&r);
    tmp.victim_slot   = br_i32(&r);
    tmp.weapon_id     = br_i32(&r);
    tmp.killer_score  = br_i32(&r);
    tmp.victim_deaths = br_i32(&r);
    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.killer_slot < -1 || tmp.killer_slot >= (int32_t)OW_SIM_MAX_PLAYERS) return -1;
    if (tmp.victim_slot < 0 || tmp.victim_slot >= (int32_t)OW_SIM_MAX_PLAYERS) return -1;

    *out = tmp;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 8. OW_MSG_FLAG_EVENT (0x08)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_flag(const ow_msg_flag_event *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_FLAG_EVENT, seq);
    bw_i32(&w, msg->flag_team);
    bw_i32(&w, msg->actor_slot);
    bw_i32(&w, msg->event_kind);
    bw_i32(&w, msg->pos[0]);
    bw_i32(&w, msg->pos[1]);
    bw_i32(&w, msg->pos[2]);
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_flag(const uint8_t *buf, size_t len,
                             ow_msg_flag_event *out, uint32_t *out_seq)
{
    ow_br r;
    ow_msg_flag_event tmp;
    uint32_t seq = 0u;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_FLAG_EVENT, &seq) != 0) return -1;
    tmp.flag_team  = br_i32(&r);
    tmp.actor_slot = br_i32(&r);
    tmp.event_kind = br_i32(&r);
    tmp.pos[0]     = br_i32(&r);
    tmp.pos[1]     = br_i32(&r);
    tmp.pos[2]     = br_i32(&r);
    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.flag_team < 0 || tmp.flag_team >= (int32_t)OW_SIM_MAX_CTF_FLAGS) return -1;
    if (tmp.actor_slot < -1 || tmp.actor_slot >= (int32_t)OW_SIM_MAX_PLAYERS) return -1;
    if (tmp.event_kind < 0 || tmp.event_kind > 3) return -1;

    *out = tmp;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 9. OW_MSG_SCORE_SYNC (0x09)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_score_sync(const int32_t team_scores[2],
                                 const int16_t player_scores[OW_SIM_MAX_PLAYERS],
                                 const int16_t player_kills[OW_SIM_MAX_PLAYERS],
                                 const int16_t player_deaths[OW_SIM_MAX_PLAYERS],
                                 uint32_t seq, uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    uint32_t i;
    if (team_scores == NULL || player_scores == NULL ||
        player_kills == NULL || player_deaths == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_SCORE_SYNC, seq);
    bw_i32(&w, team_scores[0]);
    bw_i32(&w, team_scores[1]);
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        bw_i16(&w, player_scores[i]);
        bw_i16(&w, player_kills[i]);
        bw_i16(&w, player_deaths[i]);
    }
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_score_sync(const uint8_t *buf, size_t len,
                                   int32_t out_team_scores[2],
                                   int16_t out_player_scores[OW_SIM_MAX_PLAYERS],
                                   int16_t out_player_kills[OW_SIM_MAX_PLAYERS],
                                   int16_t out_player_deaths[OW_SIM_MAX_PLAYERS],
                                   uint32_t *out_seq)
{
    ow_br r;
    uint32_t seq = 0u;
    int32_t ts[2];
    int16_t ps[OW_SIM_MAX_PLAYERS];
    int16_t pk[OW_SIM_MAX_PLAYERS];
    int16_t pd[OW_SIM_MAX_PLAYERS];
    uint32_t i;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_SCORE_SYNC, &seq) != 0) return -1;
    ts[0] = br_i32(&r);
    ts[1] = br_i32(&r);
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        ps[i] = br_i16(&r);
        pk[i] = br_i16(&r);
        pd[i] = br_i16(&r);
    }
    if (br_finish_exact(&r) != 0) return -1;

    if (out_team_scores != NULL) {
        out_team_scores[0] = ts[0];
        out_team_scores[1] = ts[1];
    }
    if (out_player_scores != NULL) memcpy(out_player_scores, ps, sizeof(ps));
    if (out_player_kills != NULL)  memcpy(out_player_kills, pk, sizeof(pk));
    if (out_player_deaths != NULL) memcpy(out_player_deaths, pd, sizeof(pd));
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 10. OW_MSG_CHAT (0x0A)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_chat(const ow_msg_chat *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_CHAT, seq);
    bw_i32(&w, msg->sender_slot);
    bw_str(&w, msg->sender, sizeof(msg->sender));
    bw_str(&w, msg->text, sizeof(msg->text));
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_chat(const uint8_t *buf, size_t len,
                             ow_msg_chat *out, uint32_t *out_seq)
{
    ow_br r;
    ow_msg_chat tmp;
    uint32_t seq = 0u;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_CHAT, &seq) != 0) return -1;
    tmp.sender_slot = br_i32(&r);
    br_str(&r, tmp.sender, sizeof(tmp.sender), sizeof(tmp.sender) - 1u);
    br_str(&r, tmp.text, sizeof(tmp.text), sizeof(tmp.text) - 1u);
    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.sender_slot < -1 || tmp.sender_slot >= (int32_t)OW_SIM_MAX_PLAYERS) return -1;

    *out = tmp;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 11. OW_MSG_MATCH_END (0x0B)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_match_end(int32_t winner_slot, int32_t winner_team,
                                const int32_t team_scores[2], uint32_t seq,
                                uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    if (team_scores == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_MATCH_END, seq);
    bw_i32(&w, winner_slot);
    bw_i32(&w, winner_team);
    bw_i32(&w, team_scores[0]);
    bw_i32(&w, team_scores[1]);
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_match_end(const uint8_t *buf, size_t len,
                                  int32_t *out_winner_slot, int32_t *out_winner_team,
                                  int32_t out_team_scores[2], uint32_t *out_seq)
{
    ow_br r;
    uint32_t seq = 0u;
    int32_t ws, wt, ts[2];

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_MATCH_END, &seq) != 0) return -1;
    ws    = br_i32(&r);
    wt    = br_i32(&r);
    ts[0] = br_i32(&r);
    ts[1] = br_i32(&r);
    if (br_finish_exact(&r) != 0) return -1;
    if (ws < -1 || ws >= (int32_t)OW_SIM_MAX_PLAYERS) return -1;
    if (wt < -1 || wt > 1) return -1;

    if (out_winner_slot != NULL) *out_winner_slot = ws;
    if (out_winner_team != NULL) *out_winner_team = wt;
    if (out_team_scores != NULL) {
        out_team_scores[0] = ts[0];
        out_team_scores[1] = ts[1];
    }
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 12. OW_MSG_CLIENT_INPUT (0x81, Unreliable 30Hz)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_input(const ow_msg_client_input *msg,
                            uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }
    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_CLIENT_INPUT, msg->seq);
    bw_u32(&w, (uint32_t)msg->actions);
    bw_u32(&w, (uint32_t)(msg->actions >> 32));
    bw_f32(&w, msg->yaw_deg);
    bw_f32(&w, msg->pitch_deg);
    bw_i16(&w, msg->aim[0]);
    bw_i16(&w, msg->aim[1]);
    bw_i32(&w, msg->weapon_slot);
    bw_u32(&w, msg->client_tick);
    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_input(const uint8_t *buf, size_t len,
                              ow_msg_client_input *out)
{
    ow_br r;
    ow_msg_client_input tmp;
    uint32_t seq = 0u;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_CLIENT_INPUT, &seq) != 0) return -1;
    tmp.seq         = seq;
    tmp.actions     = br_u32(&r);
    tmp.actions    |= (uint64_t)br_u32(&r) << 32;
    tmp.yaw_deg     = br_f32(&r);
    tmp.pitch_deg   = br_f32(&r);
    tmp.aim[0]      = br_i16(&r);
    tmp.aim[1]      = br_i16(&r);
    tmp.weapon_slot = br_i32(&r);
    tmp.client_tick = br_u32(&r);
    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.weapon_slot < 0 || (uint32_t)tmp.weapon_slot >= OW_SIM_MAX_WEAPON_SLOTS) return -1;

    *out = tmp;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 13. OW_MSG_WORLD_SNAPSHOT (0x82, Unreliable 30Hz)
 * --------------------------------------------------------------------------- */

int ow_net_proto_pack_snapshot(const ow_msg_world_snapshot *msg, uint32_t seq,
                               uint8_t *out, size_t cap, size_t *out_len)
{
    ow_bw w;
    uint8_t slot_mask = 0u;
    uint8_t proj_n;
    uint32_t i;

    if (msg == NULL) {
        if (out_len != NULL) *out_len = 0u;
        return -1;
    }

    proj_n = msg->proj_count;
    if (proj_n > OW_NET_MAX_SNAP_PROJS) {
        proj_n = (uint8_t)OW_NET_MAX_SNAP_PROJS;
    }

    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        if (msg->players[i].active) {
            slot_mask |= (uint8_t)(1u << i);
        }
    }

    bw_init(&w, out, cap);
    bw_hdr(&w, OW_MSG_WORLD_SNAPSHOT, seq);
    bw_u64(&w, msg->tick);
    bw_u8(&w, msg->mp_mode);
    bw_u8(&w, msg->player_count);
    bw_u8(&w, slot_mask);
    bw_u8(&w, proj_n);
    bw_u8(&w, msg->match_over ? 1u : 0u);
    bw_i32(&w, msg->team_scores[0]);
    bw_i32(&w, msg->team_scores[1]);

    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_msg_player_snap *p = &msg->players[i];
        if ((slot_mask & (uint8_t)(1u << i)) == 0u) continue;
        bw_u8(&w, p->alive ? 1u : 0u);
        bw_u8(&w, p->team);
        bw_u8(&w, p->suit_class);
        bw_i32(&w, p->pos[0]);
        bw_i32(&w, p->pos[1]);
        bw_i32(&w, p->pos[2]);
        bw_i16(&w, p->vel[0]);
        bw_i16(&w, p->vel[1]);
        bw_i16(&w, p->vel[2]);
        bw_i16(&w, p->yaw_cdeg);
        bw_i16(&w, p->pitch_cdeg);
        bw_i16(&w, p->hp);
        bw_i16(&w, p->armor);
        bw_i16(&w, p->jet_fuel);
        bw_u8(&w, p->active_weapon);
        bw_u8(&w, p->state_bits);
        bw_i16(&w, p->score);
        bw_i16(&w, p->kills);
        bw_i16(&w, p->deaths);
    }

    for (i = 0u; i < (uint32_t)proj_n; i++) {
        const ow_msg_proj_snap *pr = &msg->projectiles[i];
        bw_u8(&w, pr->active ? 1u : 0u);
        bw_u8(&w, pr->weapon_id);
        bw_u8(&w, pr->owner_slot);
        bw_u8(&w, pr->flags);
        bw_i32(&w, pr->pos[0]);
        bw_i32(&w, pr->pos[1]);
        bw_i32(&w, pr->pos[2]);
        bw_i16(&w, pr->vel[0]);
        bw_i16(&w, pr->vel[1]);
        bw_i16(&w, pr->vel[2]);
    }

    for (i = 0u; i < OW_SIM_MAX_CTF_FLAGS; i++) {
        const ow_flag_state *fl = &msg->ctf_flags[i];
        bw_i32(&w, fl->active);
        bw_i32(&w, fl->team);
        bw_i32(&w, fl->state);
        bw_i32(&w, fl->carrier_slot);
        bw_i32(&w, fl->home_pos[0]);
        bw_i32(&w, fl->home_pos[1]);
        bw_i32(&w, fl->home_pos[2]);
        bw_i32(&w, fl->pos[0]);
        bw_i32(&w, fl->pos[1]);
        bw_i32(&w, fl->pos[2]);
        bw_i32(&w, fl->drop_timer_ms);
    }

    return bw_finish(&w, out_len);
}

int ow_net_proto_unpack_snapshot(const uint8_t *buf, size_t len,
                                 ow_msg_world_snapshot *out, uint32_t *out_seq)
{
    ow_br r;
    ow_msg_world_snapshot tmp;
    uint32_t seq = 0u;
    uint8_t slot_mask;
    uint8_t active_seen = 0u;
    uint32_t i;

    if (out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    memset(&tmp, 0, sizeof(tmp));
    if (out_seq != NULL) *out_seq = 0u;

    br_init(&r, buf, len);
    if (br_expect_hdr(&r, OW_MSG_WORLD_SNAPSHOT, &seq) != 0) return -1;
    tmp.tick           = br_u64(&r);
    tmp.mp_mode        = br_u8(&r);
    tmp.player_count   = br_u8(&r);
    slot_mask          = br_u8(&r);
    tmp.proj_count     = br_u8(&r);
    tmp.match_over     = br_u8(&r);
    tmp.team_scores[0] = br_i32(&r);
    tmp.team_scores[1] = br_i32(&r);

    if (r.err || tmp.mp_mode > (uint8_t)OW_MP_MODE_RUGBY ||
        tmp.player_count > OW_SIM_MAX_PLAYERS ||
        tmp.proj_count > OW_NET_MAX_SNAP_PROJS) {
        return -1;
    }

    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        ow_msg_player_snap *p = &tmp.players[i];
        if ((slot_mask & (uint8_t)(1u << i)) == 0u) continue;
        active_seen++;
        p->active        = 1u;
        p->alive         = br_u8(&r);
        p->team          = br_u8(&r);
        p->suit_class    = br_u8(&r);
        p->pos[0]        = br_i32(&r);
        p->pos[1]        = br_i32(&r);
        p->pos[2]        = br_i32(&r);
        p->vel[0]        = br_i16(&r);
        p->vel[1]        = br_i16(&r);
        p->vel[2]        = br_i16(&r);
        p->yaw_cdeg      = br_i16(&r);
        p->pitch_cdeg    = br_i16(&r);
        p->hp            = br_i16(&r);
        p->armor         = br_i16(&r);
        p->jet_fuel      = br_i16(&r);
        p->active_weapon = br_u8(&r);
        p->state_bits    = br_u8(&r);
        p->score         = br_i16(&r);
        p->kills         = br_i16(&r);
        p->deaths        = br_i16(&r);
        if (r.err || p->suit_class > 4u || p->team > 1u ||
            p->active_weapon >= OW_SIM_MAX_WEAPON_SLOTS) {
            return -1;
        }
    }

    for (i = 0u; i < (uint32_t)tmp.proj_count; i++) {
        ow_msg_proj_snap *pr = &tmp.projectiles[i];
        pr->active     = br_u8(&r);
        pr->weapon_id  = br_u8(&r);
        pr->owner_slot = br_u8(&r);
        pr->flags      = br_u8(&r);
        pr->pos[0]     = br_i32(&r);
        pr->pos[1]     = br_i32(&r);
        pr->pos[2]     = br_i32(&r);
        pr->vel[0]     = br_i16(&r);
        pr->vel[1]     = br_i16(&r);
        pr->vel[2]     = br_i16(&r);
    }

    for (i = 0u; i < OW_SIM_MAX_CTF_FLAGS; i++) {
        ow_flag_state *fl = &tmp.ctf_flags[i];
        fl->active        = br_i32(&r);
        fl->team          = br_i32(&r);
        fl->state         = br_i32(&r);
        fl->carrier_slot  = br_i32(&r);
        fl->home_pos[0]   = br_i32(&r);
        fl->home_pos[1]   = br_i32(&r);
        fl->home_pos[2]   = br_i32(&r);
        fl->pos[0]        = br_i32(&r);
        fl->pos[1]        = br_i32(&r);
        fl->pos[2]        = br_i32(&r);
        fl->drop_timer_ms = br_i32(&r);
        if (r.err || fl->team < 0 || fl->team >= (int32_t)OW_SIM_MAX_CTF_FLAGS ||
            fl->carrier_slot < -1 || fl->carrier_slot >= (int32_t)OW_SIM_MAX_PLAYERS ||
            fl->state < OW_FLAG_AT_BASE || fl->state > OW_FLAG_DROPPED) {
            return -1;
        }
    }

    if (br_finish_exact(&r) != 0) return -1;
    if (tmp.player_count == 0u && active_seen > 0u) {
        tmp.player_count = active_seen;
    }

    *out = tmp;
    if (out_seq != NULL) *out_seq = seq;
    return 0;
}
