/* OpenOutwars: what the machines of a network game say to one another around it (ow_net_proto.h). */

#include "standalone/ow_net_proto.h"

#include <string.h>

/* ---- what one can have ------------------------------------------------------ */

typedef struct room_level {
    uint8_t suits, shoulders, rifles, mines;
} room_level;
static const room_level LEVELS[4] = {{2, 3, 1, 2}, {2, 4, 2, 2}, {3, 6, 3, 3}, {4, 8, 4, 3}};

static uint32_t room_first(uint32_t n)
{
    return (1u << n) - 1u;
}

uint32_t ow_room_of_tech(int32_t level)
{
    const room_level *l = &LEVELS[level >= 1 && level <= 4 ? level - 1 : 3];
    return room_first(l->suits) << OW_ROOM_SUIT | 1u << OW_ROOM_WINGS | 1u << (OW_ROOM_TECH + (int)(l - LEVELS)) |
           room_first(l->shoulders) << OW_ROOM_SHOULDERS | room_first(l->rifles) << OW_ROOM_RIFLES |
           room_first(l->mines) << OW_ROOM_MINES;
}

int32_t ow_room_tech(uint32_t allowed)
{
    int32_t i;
    for (i = 0; i < 4; i++)
        if ((allowed >> (OW_ROOM_TECH + i) & 1u) != 0u) return i + 1;
    return 0;
}

/* The next one of n that is allowed, beginning with itself */
static uint32_t room_next(uint32_t which, uint32_t n, uint32_t allowed)
{
    uint32_t i;
    for (i = 0u; i < n; i++) {
        const uint32_t k = (which < n ? which + i : i) % n;
        if ((allowed >> k & 1u) != 0u) return k;
    }
    return which < n ? which : 0u;
}

uint32_t ow_room_fit(uint32_t looks, uint32_t allowed)
{
    uint32_t out = (looks & 0xC0000010u) | room_next(looks & 0xFu, 4u, allowed >> OW_ROOM_SUIT);
    int k;
    for (k = 0; k < 5; k++) {
        const uint32_t which = looks >> (5 + 5 * k) & 0x1Fu;
        const uint32_t fits = k < 2   ? room_next(which, 8u, allowed >> OW_ROOM_SHOULDERS)
                              : k < 4 ? room_next(which, 3u, allowed >> OW_ROOM_MINES)
                                      : room_next(which, 4u, allowed >> OW_ROOM_RIFLES);
        out |= fits << (5 + 5 * k);
    }
    return out;
}

const char *ow_room_mode_name(int32_t mode)
{
    static const char *const NAMES[6] = {"Free For All", "Assassin", "Smear the Cyborg",
                                         "Team War", "Capture the Flag", "Battlesuit Rugby"};
    return mode >= 0 && mode < 6 ? NAMES[mode] : NAMES[0];
}

/* ---- bytes ------------------------------------------------------------------ */

typedef struct wire {
    uint8_t       *out;
    const uint8_t *in;
    size_t         size, at;
    int            bad;
} wire;

static uint8_t *wire_room(wire *w, size_t n)
{
    if (w->bad || n > w->size - w->at) {
        w->bad = 1;
        return NULL;
    }
    w->at += n;
    return w->out + w->at - n;
}

static void put_bytes(wire *w, const void *bytes, size_t n)
{
    uint8_t *p = wire_room(w, n);
    if (p != NULL && n > 0u) memcpy(p, bytes, n);
}

static void put_number(wire *w, uint32_t value, int n)
{
    uint8_t *p = wire_room(w, (size_t)n);
    int i;
    for (i = 0; p != NULL && i < n; i++) p[i] = (uint8_t)(value >> (8 * i));
}

static void put_text(wire *w, const char *text, size_t cap)
{
    size_t n = 0u;
    while (n + 1u < cap && text[n] != '\0') n++;
    put_number(w, (uint32_t)n, 1);
    put_bytes(w, text, n);
}

static const uint8_t *wire_next(wire *w, size_t n)
{
    if (w->bad || n > w->size - w->at) {
        w->bad = 1;
        return NULL;
    }
    w->at += n;
    return w->in + w->at - n;
}

static void get_bytes(wire *w, void *bytes, size_t n)
{
    const uint8_t *p = wire_next(w, n);
    if (p != NULL && n > 0u) memcpy(bytes, p, n);
}

static uint32_t get_number(wire *w, int n)
{
    const uint8_t *p = wire_next(w, (size_t)n);
    uint32_t value = 0u;
    int i;
    for (i = 0; p != NULL && i < n; i++) value |= (uint32_t)p[i] << (8 * i);
    return value;
}

static uint8_t get_byte(wire *w)
{
    return (uint8_t)get_number(w, 1);
}

static void get_text(wire *w, char *text, size_t cap)
{
    const size_t n = get_byte(w);
    const uint8_t *p = wire_next(w, n);
    size_t i;
    if (p == NULL || n >= cap) {
        w->bad = 1;
        return;
    }
    for (i = 0u; i < n; i++) text[i] = p[i] >= 0x20u && p[i] < 0x7Fu ? (char)p[i] : '?';
    text[n] = '\0';
}

/* ---- the room --------------------------------------------------------------- */

static void put_room(wire *w, const ow_room *r)
{
    int i;
    put_number(w, r->own, 1);
    put_number(w, r->host, 1);
    put_number(w, r->on, 1);
    put_number(w, r->mode, 1);
    put_number(w, r->max_players, 1);
    put_number(w, r->rules, 4);
    put_number(w, r->allowed, 4);
    put_number(w, r->game, 4);
    put_text(w, r->name, sizeof r->name);
    put_text(w, r->mission, sizeof r->mission);
    put_text(w, r->mission_url, sizeof r->mission_url);
    put_bytes(w, r->mission_hash, sizeof r->mission_hash);
    for (i = 0; i < OW_PEERS; i++) {
        const ow_room_seat *s = &r->seat[i];
        put_number(w, (uint32_t)((s->there != 0u) | (s->ready != 0u) << 1 | (s->lacks != 0u) << 2 | (s->plays != 0u) << 3), 1);
        if (!s->there) continue;
        put_number(w, s->looks, 4);
        put_text(w, s->name, sizeof s->name);
    }
}

static void get_room(wire *w, ow_room *r)
{
    int i;
    r->own         = get_byte(w);
    r->host        = get_byte(w);
    r->on          = get_byte(w);
    r->mode        = get_byte(w);
    r->max_players = get_byte(w);
    r->rules       = get_number(w, 4);
    r->allowed     = get_number(w, 4);
    r->game        = get_number(w, 4);
    get_text(w, r->name, sizeof r->name);
    get_text(w, r->mission, sizeof r->mission);
    get_text(w, r->mission_url, sizeof r->mission_url);
    get_bytes(w, r->mission_hash, sizeof r->mission_hash);
    for (i = 0; i < OW_PEERS; i++) {
        ow_room_seat *s = &r->seat[i];
        const uint8_t is = get_byte(w);
        s->there = is & 1u;
        if (!s->there) continue;
        s->ready = is >> 1 & 1u;
        s->lacks = is >> 2 & 1u;
        s->plays = is >> 3 & 1u;
        s->looks = get_number(w, 4);
        get_text(w, s->name, sizeof s->name);
    }
    if (r->own >= OW_PEERS || r->host >= OW_PEERS || r->mode > OW_MP_MODE_RUGBY || r->on > 2u || !r->seat[r->own].there ||
        !r->seat[r->host].there || r->max_players < 2u || r->max_players > OW_PEERS)
        w->bad = 1;
}

/* ---- a message --------------------------------------------------------------- */

int ow_net_pack(const ow_net_msg *m, uint8_t *out, size_t cap)
{
    wire w;
    if (m == NULL || out == NULL) return OW_NET_ERR_INVALID;
    memset(&w, 0, sizeof w);
    w.out  = out;
    w.size = cap < OW_NET_PROTO_MAX_BYTES ? cap : OW_NET_PROTO_MAX_BYTES;
    put_number(&w, OW_NET_PROTO_MAGIC, 4);
    put_number(&w, OW_NET_PROTO_VERSION, 2);
    put_number(&w, (uint32_t)m->type, 2);
    switch (m->type) {
    case OW_MSG_HELLO:
        put_number(&w, m->looks, 4);
        put_text(&w, m->text, OW_PEER_NAME_CAP);
        break;
    case OW_MSG_REFUSED:
        put_number(&w, m->why, 1);
        break;
    case OW_MSG_ROOM:
        put_room(&w, &m->room);
        break;
    case OW_MSG_LOOKS:
        put_number(&w, m->looks, 4);
        break;
    case OW_MSG_READY:
        put_number(&w, m->yes, 1);
        put_number(&w, m->lacks, 1);
        break;
    case OW_MSG_CHAT:
        put_number(&w, m->slot, 1);
        put_number(&w, m->yes, 1);
        put_text(&w, m->text, sizeof m->text);
        break;
    case OW_MSG_START:
    case OW_MSG_BACK:
        put_number(&w, m->game, 4);
        break;
    case OW_MSG_LOADED:
        put_number(&w, m->game, 4);
        put_number(&w, m->yes, 1);
        break;
    case OW_MSG_GO:
        put_number(&w, m->game, 4);
        put_number(&w, m->players, 1);
        break;
    case OW_MSG_PEER:
        if (m->size > sizeof m->bytes) return OW_NET_ERR_INVALID;
        put_number(&w, m->slot, 1);
        put_number(&w, (uint8_t)m->to, 1);
        put_number(&w, m->size, 2);
        put_bytes(&w, m->bytes, m->size);
        break;
    case OW_MSG_OUT:
        put_number(&w, m->slot, 1);
        put_number(&w, m->host, 1);
        break;
    default:
        return OW_NET_ERR_INVALID;
    }
    return w.bad ? OW_NET_ERR_INVALID : (int)w.at;
}

int ow_net_unpack(const uint8_t *bytes, size_t size, ow_net_msg *m)
{
    wire w;
    if (bytes == NULL || m == NULL) return OW_NET_ERR_INVALID;
    memset(m, 0, sizeof *m);
    memset(&w, 0, sizeof w);
    w.in   = bytes;
    w.size = size;
    if (get_number(&w, 4) != OW_NET_PROTO_MAGIC || w.bad) return OW_NET_ERR_INVALID;
    if (get_number(&w, 2) != OW_NET_PROTO_VERSION) return w.bad ? OW_NET_ERR_INVALID : OW_NET_ERR_UNSUPPORTED;
    m->type = (ow_net_msg_type)get_number(&w, 2);
    switch (m->type) {
    case OW_MSG_HELLO:
        m->looks = get_number(&w, 4);
        get_text(&w, m->text, OW_PEER_NAME_CAP);
        break;
    case OW_MSG_REFUSED:
        m->why = get_byte(&w);
        break;
    case OW_MSG_ROOM:
        get_room(&w, &m->room);
        break;
    case OW_MSG_LOOKS:
        m->looks = get_number(&w, 4);
        break;
    case OW_MSG_READY:
        m->yes   = get_byte(&w);
        m->lacks = get_byte(&w);
        break;
    case OW_MSG_CHAT:
        m->slot = get_byte(&w);
        m->yes  = get_byte(&w);
        get_text(&w, m->text, sizeof m->text);
        break;
    case OW_MSG_START:
    case OW_MSG_BACK:
        m->game = get_number(&w, 4);
        break;
    case OW_MSG_LOADED:
        m->game = get_number(&w, 4);
        m->yes  = get_byte(&w);
        break;
    case OW_MSG_GO:
        m->game    = get_number(&w, 4);
        m->players = get_byte(&w);
        break;
    case OW_MSG_PEER:
        m->slot = get_byte(&w);
        m->to   = (int8_t)get_byte(&w);
        m->size = get_number(&w, 2);
        if (m->size > sizeof m->bytes) return OW_NET_ERR_INVALID;
        get_bytes(&w, m->bytes, m->size);
        if (m->to < -1 || m->to >= OW_PEERS) w.bad = 1;
        break;
    case OW_MSG_OUT:
        m->slot = get_byte(&w);
        m->host = get_byte(&w);
        break;
    default:
        return OW_NET_ERR_INVALID;
    }
    return w.bad || w.at != w.size || m->slot >= OW_PEERS || m->host >= OW_PEERS ? OW_NET_ERR_INVALID : OW_NET_OK;
}
