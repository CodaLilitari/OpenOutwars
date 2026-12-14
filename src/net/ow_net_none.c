#include "net/ow_net_transport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Common GUID, Config, Session, and Vtable Dispatch Helpers
 * --------------------------------------------------------------------------- */

ow_net_guid ow_net_guid_outwars(void)
{
    ow_net_guid g = OW_OUTWARS_APP_GUID_INIT;
    return g;
}

int ow_net_guid_is_zero(const ow_net_guid *g)
{
    size_t i;
    if (g == NULL) {
        return 1;
    }
    if (g->data1 != 0u || g->data2 != 0u || g->data3 != 0u) {
        return 0;
    }
    for (i = 0u; i < 8u; i++) {
        if (g->data4[i] != 0u) {
            return 0;
        }
    }
    return 1;
}

int ow_net_guid_equal(const ow_net_guid *a, const ow_net_guid *b)
{
    if (a == NULL || b == NULL) {
        return 0;
    }
    return (a->data1 == b->data1 &&
            a->data2 == b->data2 &&
            a->data3 == b->data3 &&
            memcmp(a->data4, b->data4, 8u) == 0) ? 1 : 0;
}

int ow_net_guid_format(const ow_net_guid *g, char *out_buf, size_t out_cap)
{
    int n;
    if (g == NULL || out_buf == NULL || out_cap < 39u) {
        return OW_NET_ERR_INVALID;
    }
    n = snprintf(out_buf, out_cap,
                 "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
                 (unsigned)g->data1,
                 (unsigned)g->data2,
                 (unsigned)g->data3,
                 (unsigned)g->data4[0], (unsigned)g->data4[1],
                 (unsigned)g->data4[2], (unsigned)g->data4[3],
                 (unsigned)g->data4[4], (unsigned)g->data4[5],
                 (unsigned)g->data4[6], (unsigned)g->data4[7]);
    if (n < 0 || (size_t)n >= out_cap) {
        return OW_NET_ERR_INVALID;
    }
    return OW_NET_OK;
}

static int parse_hex_nibble(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

static int parse_hex_u32(const char *p, size_t digits, uint32_t *out_val)
{
    size_t i;
    uint32_t v = 0u;
    for (i = 0u; i < digits; i++) {
        int nib = parse_hex_nibble(p[i]);
        if (nib < 0) {
            return OW_NET_ERR_INVALID;
        }
        v = (v << 4u) | (uint32_t)nib;
    }
    *out_val = v;
    return OW_NET_OK;
}

int ow_net_guid_parse(const char *str, ow_net_guid *out_g)
{
    const char *p;
    int has_braces = 0;
    uint32_t v1 = 0u, v2 = 0u, v3 = 0u, b = 0u;
    size_t i;
    ow_net_guid g;

    if (str == NULL || out_g == NULL) {
        return OW_NET_ERR_INVALID;
    }
    p = str;
    if (*p == '{') {
        has_braces = 1;
        p++;
    }
    /* Expect 8-4-4-4-12 = 36 characters */
    if (strlen(p) < (has_braces ? 37u : 36u)) {
        return OW_NET_ERR_INVALID;
    }
    if (p[8] != '-' || p[13] != '-' || p[18] != '-' || p[23] != '-') {
        return OW_NET_ERR_INVALID;
    }
    if (has_braces) {
        if (p[36] != '}' || p[37] != '\0') {
            return OW_NET_ERR_INVALID;
        }
    } else if (p[36] != '\0') {
        return OW_NET_ERR_INVALID;
    }

    if (parse_hex_u32(p + 0, 8u, &v1) != OW_NET_OK ||
        parse_hex_u32(p + 9, 4u, &v2) != OW_NET_OK ||
        parse_hex_u32(p + 14, 4u, &v3) != OW_NET_OK) {
        return OW_NET_ERR_INVALID;
    }
    memset(&g, 0, sizeof(g));
    g.data1 = v1;
    g.data2 = (uint16_t)v2;
    g.data3 = (uint16_t)v3;

    for (i = 0u; i < 2u; i++) {
        if (parse_hex_u32(p + 19 + i * 2u, 2u, &b) != OW_NET_OK) {
            return OW_NET_ERR_INVALID;
        }
        g.data4[i] = (uint8_t)b;
    }
    for (i = 0u; i < 6u; i++) {
        if (parse_hex_u32(p + 24 + i * 2u, 2u, &b) != OW_NET_OK) {
            return OW_NET_ERR_INVALID;
        }
        g.data4[2u + i] = (uint8_t)b;
    }

    *out_g = g;
    return OW_NET_OK;
}

void ow_net_session_desc_defaults(ow_net_session_desc *desc)
{
    if (desc == NULL) {
        return;
    }
    memset(desc, 0, sizeof(*desc));
    desc->app_guid    = ow_net_guid_outwars();
    desc->max_players = OW_NET_MAX_PEERS;
    desc->lan_port    = OW_NET_DEFAULT_LAN_PORT;
    desc->signal_port = OW_NET_DEFAULT_SIGNAL_PORT;
}

void ow_net_config_defaults(ow_net_config *cfg)
{
    if (cfg == NULL) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->local_callsign = "Pilot";
    cfg->signal_url     = "lan";
    cfg->lan_port       = OW_NET_DEFAULT_LAN_PORT;
    cfg->signal_port    = OW_NET_DEFAULT_SIGNAL_PORT;
}

/* ---------------------------------------------------------------------------
 * Transport Vtable Dispatch Wrappers
 * --------------------------------------------------------------------------- */

int ow_net_init(ow_net_transport *t, const ow_net_config *cfg)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->init == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return t->vtbl->init(t, cfg);
}

void ow_net_shutdown(ow_net_transport *t)
{
    if (t != NULL && t->vtbl != NULL && t->vtbl->shutdown != NULL) {
        t->vtbl->shutdown(t);
    }
}

int ow_net_host(ow_net_transport *t, const ow_net_session_desc *desc)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->host == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return t->vtbl->host(t, desc);
}

int ow_net_discover(ow_net_transport *t, ow_net_session_desc *out_list,
                    uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->discover == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return t->vtbl->discover(t, out_list, max_items, out_count, timeout_ms);
}

int ow_net_join(ow_net_transport *t, const char *addr_or_session,
                const ow_net_session_desc *desc)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->join == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return t->vtbl->join(t, addr_or_session, desc);
}

void ow_net_leave(ow_net_transport *t)
{
    if (t != NULL && t->vtbl != NULL && t->vtbl->leave != NULL) {
        t->vtbl->leave(t);
    }
}

int ow_net_send(ow_net_transport *t, uint32_t peer_id,
                const void *bytes, uint32_t len, int reliable)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->send == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return t->vtbl->send(t, peer_id, bytes, len, reliable);
}

uint32_t ow_net_poll(ow_net_transport *t, ow_net_event *out_events, uint32_t max_events)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->poll == NULL) {
        return 0u;
    }
    return t->vtbl->poll(t, out_events, max_events);
}

uint32_t ow_net_local_peer_id(const ow_net_transport *t)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->local_peer_id == NULL) {
        return OW_NET_PEER_NONE;
    }
    return t->vtbl->local_peer_id(t);
}

int ow_net_get_session_desc(const ow_net_transport *t, ow_net_session_desc *out_desc)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->get_session_desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return t->vtbl->get_session_desc(t, out_desc);
}

int ow_net_set_session_desc(ow_net_transport *t, const ow_net_session_desc *desc)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->set_session_desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return t->vtbl->set_session_desc(t, desc);
}

int ow_net_download_mission(ow_net_transport *t, const char *url_or_name,
                            const char *dest_name, char *out_saved_path, size_t out_cap)
{
    if (t == NULL || t->vtbl == NULL || t->vtbl->download_mission == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return t->vtbl->download_mission(t, url_or_name, dest_name, out_saved_path, out_cap);
}

void ow_net_destroy(ow_net_transport *t)
{
    if (t == NULL) {
        return;
    }
    if (t->vtbl != NULL && t->vtbl->destroy != NULL) {
        t->vtbl->destroy(t);
    } else {
        free(t);
    }
}

/* ---------------------------------------------------------------------------
 * Offline "none" Stub Backend (Zero Sockets, Zero Threads)
 * --------------------------------------------------------------------------- */

typedef struct ow_net_none_impl {
    int initialized;
} ow_net_none_impl;

static int none_init(ow_net_transport *self, const ow_net_config *cfg)
{
    ow_net_none_impl *st = (ow_net_none_impl *)self->impl;
    (void)cfg;
    if (st == NULL) {
        return OW_NET_ERR_INVALID;
    }
    st->initialized = 1;
    return OW_NET_OK;
}

static void none_shutdown(ow_net_transport *self)
{
    ow_net_none_impl *st = (ow_net_none_impl *)self->impl;
    if (st != NULL) {
        st->initialized = 0;
    }
}

static int none_host(ow_net_transport *self, const ow_net_session_desc *desc)
{
    ow_net_none_impl *st = (ow_net_none_impl *)self->impl;
    (void)desc;
    if (st == NULL || !st->initialized) {
        return OW_NET_ERR_STATE;
    }
    return OW_NET_ERR_UNSUPPORTED;
}

static int none_discover(ow_net_transport *self, ow_net_session_desc *out_list,
                         uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms)
{
    ow_net_none_impl *st = (ow_net_none_impl *)self->impl;
    (void)out_list;
    (void)max_items;
    (void)timeout_ms;
    if (out_count == NULL) {
        return OW_NET_ERR_INVALID;
    }
    *out_count = 0u;
    if (st == NULL || !st->initialized) {
        return OW_NET_ERR_STATE;
    }
    return OW_NET_OK;
}

static int none_join(ow_net_transport *self, const char *addr_or_session,
                     const ow_net_session_desc *desc)
{
    ow_net_none_impl *st = (ow_net_none_impl *)self->impl;
    (void)addr_or_session;
    (void)desc;
    if (st == NULL || !st->initialized) {
        return OW_NET_ERR_STATE;
    }
    return OW_NET_ERR_UNSUPPORTED;
}

static void none_leave(ow_net_transport *self)
{
    (void)self;
}

static int none_send(ow_net_transport *self, uint32_t peer_id,
                     const void *bytes, uint32_t len, int reliable)
{
    ow_net_none_impl *st = (ow_net_none_impl *)self->impl;
    (void)peer_id;
    (void)bytes;
    (void)len;
    (void)reliable;
    if (st == NULL || !st->initialized) {
        return OW_NET_ERR_STATE;
    }
    return OW_NET_ERR_UNSUPPORTED;
}

static uint32_t none_poll(ow_net_transport *self, ow_net_event *out_events, uint32_t max_events)
{
    (void)self;
    (void)out_events;
    (void)max_events;
    return 0u;
}

static uint32_t none_local_peer_id(const ow_net_transport *self)
{
    (void)self;
    return OW_NET_PEER_NONE;
}

static int none_get_session_desc(const ow_net_transport *self, ow_net_session_desc *out_desc)
{
    const ow_net_none_impl *st = (const ow_net_none_impl *)self->impl;
    if (out_desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    if (st == NULL || !st->initialized) {
        return OW_NET_ERR_STATE;
    }
    return OW_NET_ERR_STATE;
}

static int none_set_session_desc(ow_net_transport *self, const ow_net_session_desc *desc)
{
    ow_net_none_impl *st = (ow_net_none_impl *)self->impl;
    (void)desc;
    if (st == NULL || !st->initialized) {
        return OW_NET_ERR_STATE;
    }
    return OW_NET_ERR_UNSUPPORTED;
}

static int none_download_mission(ow_net_transport *self, const char *url_or_name,
                                 const char *dest_name, char *out_saved_path, size_t out_cap)
{
    ow_net_none_impl *st = (ow_net_none_impl *)self->impl;
    (void)url_or_name;
    (void)dest_name;
    (void)out_saved_path;
    (void)out_cap;
    if (st == NULL || !st->initialized) {
        return OW_NET_ERR_STATE;
    }
    return OW_NET_ERR_UNSUPPORTED;
}

static void none_destroy(ow_net_transport *self)
{
    if (self == NULL) {
        return;
    }
    none_shutdown(self);
    free(self->impl);
    free(self);
}

static const ow_net_transport_vtbl g_none_vtbl = {
    "none",
    none_init,
    none_shutdown,
    none_host,
    none_discover,
    none_join,
    none_leave,
    none_send,
    none_poll,
    none_local_peer_id,
    none_get_session_desc,
    none_set_session_desc,
    none_download_mission,
    none_destroy
};

ow_net_transport *ow_net_create_none(void)
{
    ow_net_transport *t = (ow_net_transport *)calloc(1u, sizeof(*t));
    ow_net_none_impl *impl = (ow_net_none_impl *)calloc(1u, sizeof(*impl));
    if (t == NULL || impl == NULL) {
        free(t);
        free(impl);
        return NULL;
    }
    t->vtbl = &g_none_vtbl;
    t->impl = impl;
    return t;
}
