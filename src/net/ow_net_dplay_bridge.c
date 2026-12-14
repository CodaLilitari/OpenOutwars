#include "net/ow_net_transport.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * DirectPlay 5 / IDirectPlay3A Wire Contract Constants
 * Matches outwars.exe retail 0x526734 / 0x4DAA9F / 0x4DAFCD / 0x4DA91C.
 * --------------------------------------------------------------------------- */

#define OW_DP_SESSIONDESC2_SIZE_32   0x50u
#define OW_DP_OPEN_JOIN              0x00000001u
#define OW_DP_OPEN_CREATE            0x00000002u
#define OW_DP_OPEN_RETURNSTATUS      0x00000080u
#define OW_DP_SEND_GUARANTEED        0x00000001u
#define OW_DP_ID_ALLPLAYERS          0x00000000u

static void dp_copy_str(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) {
        len = cap - 1u;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

/* ---------------------------------------------------------------------------
 * Cross-Platform DirectPlay Wire Adapter Helpers (unit-tested on all OSes)
 * --------------------------------------------------------------------------- */

int ow_net_dplay_is_supported(void)
{
#if defined(_WIN32)
    return 1;
#else
    return 0;
#endif
}

int ow_net_dplay_validate_app_guid(const ow_net_guid *guid)
{
    ow_net_guid expected = ow_net_guid_outwars();
    return ow_net_guid_equal(guid, &expected);
}

int ow_net_dplay_pack_session_desc(const ow_net_session_desc *in_desc,
                                   ow_dp_wire_session_desc *out_wire)
{
    ow_net_guid app_guid;
    if (in_desc == NULL || out_wire == NULL) {
        return OW_NET_ERR_INVALID;
    }
    app_guid = ow_net_guid_is_zero(&in_desc->app_guid)
             ? ow_net_guid_outwars()
             : in_desc->app_guid;
    if (!ow_net_dplay_validate_app_guid(&app_guid)) {
        return OW_NET_ERR_INVALID;
    }
    if (in_desc->max_players > OW_NET_MAX_PEERS) {
        return OW_NET_ERR_INVALID;
    }

    memset(out_wire, 0, sizeof(*out_wire));
    out_wire->dw_size            = OW_DP_SESSIONDESC2_SIZE_32;
    out_wire->dw_flags           = in_desc->flags;
    out_wire->guid_instance      = in_desc->instance_guid;
    out_wire->guid_application   = app_guid;
    out_wire->dw_max_players     = (in_desc->max_players == 0u)
                                 ? OW_NET_MAX_PEERS
                                 : in_desc->max_players;
    out_wire->dw_current_players = in_desc->cur_players;
    dp_copy_str(out_wire->session_name, sizeof(out_wire->session_name), in_desc->name);
    dp_copy_str(out_wire->password, sizeof(out_wire->password), in_desc->password);
    out_wire->dw_user1           = in_desc->user1;
    out_wire->dw_user2           = in_desc->user2;
    out_wire->dw_user3           = in_desc->user3;
    out_wire->dw_user4           = in_desc->user4;
    return OW_NET_OK;
}

int ow_net_dplay_unpack_session_desc(const ow_dp_wire_session_desc *in_wire,
                                     ow_net_session_desc *out_desc)
{
    if (in_wire == NULL || out_desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    if (in_wire->dw_size != OW_DP_SESSIONDESC2_SIZE_32) {
        return OW_NET_ERR_INVALID;
    }
    if (!ow_net_dplay_validate_app_guid(&in_wire->guid_application)) {
        return OW_NET_ERR_INVALID;
    }
    if (in_wire->dw_max_players == 0u || in_wire->dw_max_players > OW_NET_MAX_PEERS) {
        return OW_NET_ERR_INVALID;
    }

    ow_net_session_desc_defaults(out_desc);
    out_desc->app_guid      = in_wire->guid_application;
    out_desc->instance_guid = in_wire->guid_instance;
    out_desc->flags         = in_wire->dw_flags;
    out_desc->max_players   = in_wire->dw_max_players;
    out_desc->cur_players   = in_wire->dw_current_players;
    dp_copy_str(out_desc->name, sizeof(out_desc->name), in_wire->session_name);
    dp_copy_str(out_desc->password, sizeof(out_desc->password), in_wire->password);
    out_desc->user1         = in_wire->dw_user1;
    out_desc->user2         = in_wire->dw_user2;
    out_desc->user3         = in_wire->dw_user3;
    out_desc->user4         = in_wire->dw_user4;
    return OW_NET_OK;
}

uint32_t ow_net_dplay_send_flags(int reliable)
{
    return reliable ? OW_DP_SEND_GUARANTEED : 0u;
}

/* ---------------------------------------------------------------------------
 * Platform Bridge Implementation
 * --------------------------------------------------------------------------- */

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>

/* Minimal binary-exact IDirectPlay3A / DPSESSIONDESC2 definitions so the bridge
 * compiles cleanly with both MSVC and MinGW without depending on legacy dplay.h. */
typedef uint32_t ow_dpid;

typedef struct ow_dpsessiondesc2_win32 {
    DWORD   dwSize;
    DWORD   dwFlags;
    GUID    guidInstance;
    GUID    guidApplication;
    DWORD   dwMaxPlayers;
    DWORD   dwCurrentPlayers;
    LPSTR   lpszSessionNameA;
    LPSTR   lpszPasswordA;
    DWORD   dwReserved1;
    DWORD   dwReserved2;
    DWORD   dwUser1;
    DWORD   dwUser2;
    DWORD   dwUser3;
    DWORD   dwUser4;
} ow_dpsessiondesc2_win32;

typedef struct ow_dpname_win32 {
    DWORD dwSize;
    DWORD dwFlags;
    LPSTR lpszShortNameA;
    LPSTR lpszLongNameA;
} ow_dpname_win32;

typedef HRESULT (WINAPI *ow_dp_create_fn)(LPGUID lpGUID, void **lplpDP, IUnknown *pUnk);

/* Standard DirectPlay TCP/IP service provider GUID: {36E95EE0-8577-11cf-960C-0080C7534E82} */
static const GUID k_dpspgui_tcpip = {
    0x36E95EE0u, 0x8577u, 0x11CFu,
    { 0x96u, 0x0Cu, 0x00u, 0x80u, 0xC7u, 0x53u, 0x4Eu, 0x82u }
};

/* IID_IDirectPlay3A: {133EFE40-32DC-11d0-9CFB-00A0C90A43CB} */
static const GUID k_iid_idirectplay3a = {
    0x133EFE40u, 0x32DCu, 0x11D0u,
    { 0x9Cu, 0xFBu, 0x00u, 0xA0u, 0xC9u, 0x0Au, 0x43u, 0xCBu }
};

/* IDirectPlay3A COM vtable (0-based slots matching DX5 dplay.h / outwars.exe):
 *  0..2   IUnknown (QueryInterface, AddRef, Release)
 *  3      AddPlayerToGroup
 *  4      Close           (+0x10 on 32-bit)
 *  5      CreateGroup
 *  6      CreatePlayer    (+0x18)
 *  7..8   DeletePlayerFromGroup, DestroyGroup
 *  9      DestroyPlayer   (+0x24)
 * 10..12  EnumGroupPlayers, EnumGroups, EnumPlayers
 * 13      EnumSessions    (+0x34)
 * 14..21  GetCaps..GetPlayerName (8 slots; GetCaps at +0x38)
 * 22      GetSessionDesc  (+0x58)
 * 23      Initialize
 * 24      Open            (+0x60)
 * 25      Receive         (+0x64)
 * 26      Send            (+0x68)
 * 27..30  SetGroupData..SetPlayerName (4 slots)
 * 31      SetSessionDesc  (+0x7C)
 */
typedef struct ow_idirectplay3a_vtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void *This, const GUID *riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(void *This);
    ULONG   (STDMETHODCALLTYPE *Release)(void *This);
    void   *reserved_03;    /* 3: AddPlayerToGroup */
    HRESULT (STDMETHODCALLTYPE *Close)(void *This); /* 4 (+0x10) */
    void   *reserved_05;    /* 5: CreateGroup */
    HRESULT (STDMETHODCALLTYPE *CreatePlayer)(void *This, ow_dpid *lpidPlayer,
                                              ow_dpname_win32 *lpPlayerName,
                                              HANDLE hEvent, void *lpData,
                                              DWORD dwDataSize, DWORD dwFlags); /* 6 (+0x18) */
    void   *reserved_07[2]; /* 7..8: DeletePlayerFromGroup, DestroyGroup */
    HRESULT (STDMETHODCALLTYPE *DestroyPlayer)(void *This, ow_dpid idPlayer); /* 9 (+0x24) */
    void   *reserved_10[3]; /* 10..12: EnumGroupPlayers, EnumGroups, EnumPlayers */
    HRESULT (STDMETHODCALLTYPE *EnumSessions)(void *This, ow_dpsessiondesc2_win32 *lpsd,
                                              DWORD dwTimeout, void *lpEnumCb,
                                              void *lpContext, DWORD dwFlags); /* 13 (+0x34) */
    void   *reserved_14[8]; /* 14..21: GetCaps..GetPlayerName */
    HRESULT (STDMETHODCALLTYPE *GetSessionDesc)(void *This, void *lpData,
                                                DWORD *lpdwDataSize); /* 22 (+0x58) */
    void   *reserved_23;    /* 23: Initialize */
    HRESULT (STDMETHODCALLTYPE *Open)(void *This, ow_dpsessiondesc2_win32 *lpsd,
                                      DWORD dwFlags); /* 24 (+0x60) */
    HRESULT (STDMETHODCALLTYPE *Receive)(void *This, ow_dpid *lpidFrom, ow_dpid *lpidTo,
                                         DWORD dwFlags, void *lpData,
                                         DWORD *lpdwDataSize); /* 25 (+0x64) */
    HRESULT (STDMETHODCALLTYPE *Send)(void *This, ow_dpid idFrom, ow_dpid idTo,
                                      DWORD dwFlags, void *lpData,
                                      DWORD dwDataSize); /* 26 (+0x68) */
    void   *reserved_27[4]; /* 27..30: SetGroupData, SetGroupName, SetPlayerData, SetPlayerName */
    HRESULT (STDMETHODCALLTYPE *SetSessionDesc)(void *This, ow_dpsessiondesc2_win32 *lpSessDesc,
                                                DWORD dwFlags); /* 31 (+0x7C) */
} ow_idirectplay3a_vtbl;

#define OW_DP3_CHECK_SLOT(member, slot) \
    typedef char ow_dp3_slot_##member[(offsetof(ow_idirectplay3a_vtbl, member) == (size_t)(slot) * sizeof(void *)) ? 1 : -1]

OW_DP3_CHECK_SLOT(Close,          4);
OW_DP3_CHECK_SLOT(CreatePlayer,   6);
OW_DP3_CHECK_SLOT(DestroyPlayer,  9);
OW_DP3_CHECK_SLOT(EnumSessions,   13);
OW_DP3_CHECK_SLOT(GetSessionDesc, 22);
OW_DP3_CHECK_SLOT(Open,           24);
OW_DP3_CHECK_SLOT(Receive,        25);
OW_DP3_CHECK_SLOT(Send,           26);
OW_DP3_CHECK_SLOT(SetSessionDesc, 31);
#undef OW_DP3_CHECK_SLOT

typedef struct ow_idirectplay3a {
    const ow_idirectplay3a_vtbl *lpVtbl;
} ow_idirectplay3a;

typedef struct ow_dplay_impl {
    int                 initialized;
    int                 in_session;
    int                 is_host;
    HMODULE             dplayx_mod;
    ow_dp_create_fn     fn_create;
    ow_idirectplay3a   *dp3;
    ow_dpid             local_id;
    char                callsign[OW_NET_NAME_CAP];
    ow_net_session_desc session;
    uint8_t            *recv_buf;
    uint32_t            recv_cap;
} ow_dplay_impl;

static void guid_to_win32(const ow_net_guid *src, GUID *dst)
{
    dst->Data1 = src->data1;
    dst->Data2 = src->data2;
    dst->Data3 = src->data3;
    memcpy(dst->Data4, src->data4, 8u);
}

static int dplay_open_interface(ow_dplay_impl *st)
{
    void *dp1 = NULL;
    void *dp3 = NULL;
    GUID sp = k_dpspgui_tcpip;
    HRESULT hr;

    if (st->dp3 != NULL) {
        return OW_NET_OK;
    }
    if (st->fn_create == NULL) {
        return OW_NET_ERR_UNSUPPORTED;
    }
    hr = st->fn_create(&sp, &dp1, NULL);
    if (FAILED(hr) || dp1 == NULL) {
        return OW_NET_ERR_IO;
    }
    {
        ow_idirectplay3a *base = (ow_idirectplay3a *)dp1;
        hr = base->lpVtbl->QueryInterface(dp1, &k_iid_idirectplay3a, &dp3);
        base->lpVtbl->Release(dp1);
    }
    if (FAILED(hr) || dp3 == NULL) {
        return OW_NET_ERR_UNSUPPORTED;
    }
    st->dp3 = (ow_idirectplay3a *)dp3;
    return OW_NET_OK;
}

static int dplay_init(ow_net_transport *self, const ow_net_config *cfg)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    if (st == NULL) {
        return OW_NET_ERR_INVALID;
    }
    dp_copy_str(st->callsign, sizeof(st->callsign),
                (cfg != NULL && cfg->local_callsign != NULL) ? cfg->local_callsign : "Pilot");
    st->dplayx_mod = LoadLibraryA("DPLAYX.dll");
    if (st->dplayx_mod != NULL) {
        /* Outwars imports DPLAYX.dll ordinal 1 (DirectPlayCreate). */
        FARPROC proc = GetProcAddress(st->dplayx_mod, "DirectPlayCreate");
        if (proc == NULL) {
            proc = GetProcAddress(st->dplayx_mod, MAKEINTRESOURCEA(1));
        }
        if (proc != NULL) {
            memcpy(&st->fn_create, &proc, sizeof(st->fn_create));
        }
    }
    st->initialized = 1;
    return OW_NET_OK;
}

static void dplay_leave(ow_net_transport *self)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    if (st == NULL) {
        return;
    }
    if (st->dp3 != NULL) {
        if (st->local_id != 0u) {
            (void)st->dp3->lpVtbl->DestroyPlayer(st->dp3, st->local_id);
            st->local_id = 0u;
        }
        if (st->in_session) {
            (void)st->dp3->lpVtbl->Close(st->dp3);
        }
        st->dp3->lpVtbl->Release(st->dp3);
        st->dp3 = NULL;
    }
    st->in_session = 0;
    st->is_host    = 0;
}

static void dplay_shutdown(ow_net_transport *self)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    if (st == NULL) {
        return;
    }
    dplay_leave(self);
    free(st->recv_buf);
    st->recv_buf = NULL;
    st->recv_cap = 0u;
    if (st->dplayx_mod != NULL) {
        FreeLibrary(st->dplayx_mod);
        st->dplayx_mod = NULL;
    }
    st->fn_create   = NULL;
    st->initialized = 0;
}

static int dplay_host(ow_net_transport *self, const ow_net_session_desc *desc)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    ow_dp_wire_session_desc wire;
    ow_dpsessiondesc2_win32 dsd;
    ow_dpname_win32 dpname;
    HRESULT hr;
    int rc;

    if (st == NULL || !st->initialized || st->in_session) {
        return OW_NET_ERR_STATE;
    }
    if (st->fn_create == NULL) {
        return OW_NET_ERR_UNSUPPORTED;
    }
    ow_net_session_desc_defaults(&st->session);
    if (desc != NULL) {
        st->session = *desc;
        if (ow_net_guid_is_zero(&st->session.app_guid)) {
            st->session.app_guid = ow_net_guid_outwars();
        }
    }
    rc = ow_net_dplay_pack_session_desc(&st->session, &wire);
    if (rc != OW_NET_OK) {
        return rc;
    }
    rc = dplay_open_interface(st);
    if (rc != OW_NET_OK) {
        return rc;
    }
    memset(&dsd, 0, sizeof(dsd));
    dsd.dwSize           = sizeof(dsd);
    dsd.dwFlags          = wire.dw_flags;
    guid_to_win32(&wire.guid_instance, &dsd.guidInstance);
    guid_to_win32(&wire.guid_application, &dsd.guidApplication);
    dsd.dwMaxPlayers     = wire.dw_max_players;
    dsd.lpszSessionNameA = wire.session_name;
    dsd.lpszPasswordA    = wire.password[0] ? wire.password : NULL;
    dsd.dwUser1          = wire.dw_user1;
    dsd.dwUser2          = wire.dw_user2;
    dsd.dwUser3          = wire.dw_user3;
    dsd.dwUser4          = wire.dw_user4;

    hr = st->dp3->lpVtbl->Open(st->dp3, &dsd, OW_DP_OPEN_CREATE);
    if (FAILED(hr)) {
        dplay_leave(self);
        return OW_NET_ERR_IO;
    }
    memset(&dpname, 0, sizeof(dpname));
    dpname.dwSize         = sizeof(dpname);
    dpname.lpszShortNameA = st->callsign;
    dpname.lpszLongNameA  = st->callsign;
    hr = st->dp3->lpVtbl->CreatePlayer(st->dp3, &st->local_id, &dpname, NULL, NULL, 0u, 0u);
    if (FAILED(hr)) {
        dplay_leave(self);
        return OW_NET_ERR_IO;
    }
    st->in_session = 1;
    st->is_host    = 1;
    st->session.cur_players = 1u;
    return OW_NET_OK;
}

static int dplay_discover(ow_net_transport *self, ow_net_session_desc *out_list,
                          uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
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
    if (st->fn_create == NULL) {
        return OW_NET_ERR_UNSUPPORTED;
    }
    return OW_NET_OK;
}

static int dplay_join(ow_net_transport *self, const char *addr_or_session,
                      const ow_net_session_desc *desc)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    ow_dp_wire_session_desc wire;
    ow_dpsessiondesc2_win32 dsd;
    ow_dpname_win32 dpname;
    HRESULT hr;
    int rc;
    (void)addr_or_session;

    if (st == NULL || !st->initialized || st->in_session) {
        return OW_NET_ERR_STATE;
    }
    if (st->fn_create == NULL) {
        return OW_NET_ERR_UNSUPPORTED;
    }
    if (desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    rc = ow_net_dplay_pack_session_desc(desc, &wire);
    if (rc != OW_NET_OK) {
        return rc;
    }
    rc = dplay_open_interface(st);
    if (rc != OW_NET_OK) {
        return rc;
    }
    memset(&dsd, 0, sizeof(dsd));
    dsd.dwSize        = sizeof(dsd);
    guid_to_win32(&wire.guid_instance, &dsd.guidInstance);
    guid_to_win32(&wire.guid_application, &dsd.guidApplication);
    dsd.lpszPasswordA = wire.password[0] ? wire.password : NULL;

    hr = st->dp3->lpVtbl->Open(st->dp3, &dsd, OW_DP_OPEN_JOIN | OW_DP_OPEN_RETURNSTATUS);
    if (FAILED(hr)) {
        dplay_leave(self);
        return OW_NET_ERR_IO;
    }
    memset(&dpname, 0, sizeof(dpname));
    dpname.dwSize         = sizeof(dpname);
    dpname.lpszShortNameA = st->callsign;
    dpname.lpszLongNameA  = st->callsign;
    hr = st->dp3->lpVtbl->CreatePlayer(st->dp3, &st->local_id, &dpname, NULL, NULL, 0u, 0u);
    if (FAILED(hr)) {
        dplay_leave(self);
        return OW_NET_ERR_IO;
    }
    st->session    = *desc;
    st->in_session = 1;
    st->is_host    = 0;
    return OW_NET_OK;
}

static int dplay_send(ow_net_transport *self, uint32_t peer_id,
                      const void *bytes, uint32_t len, int reliable)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    ow_dpid target;
    HRESULT hr;

    if (st == NULL || !st->in_session || st->dp3 == NULL) {
        return OW_NET_ERR_STATE;
    }
    if ((bytes == NULL && len > 0u) || len > OW_NET_MAX_PACKET_BYTES) {
        return OW_NET_ERR_INVALID;
    }
    target = (peer_id == OW_NET_PEER_BROADCAST) ? OW_DP_ID_ALLPLAYERS : peer_id;
    hr = st->dp3->lpVtbl->Send(st->dp3, st->local_id, target,
                               ow_net_dplay_send_flags(reliable),
                               (void *)bytes, len);
    return SUCCEEDED(hr) ? OW_NET_OK : OW_NET_ERR_IO;
}

static uint32_t dplay_poll(ow_net_transport *self, ow_net_event *out_events, uint32_t max_events)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    ow_dpid id_from = 0u;
    ow_dpid id_to = 0u;
    DWORD sz = 0u;
    HRESULT hr;

    if (st == NULL || !st->in_session || st->dp3 == NULL ||
        out_events == NULL || max_events == 0u) {
        return 0u;
    }
    if (st->recv_buf == NULL) {
        st->recv_cap = OW_NET_MAX_PACKET_BYTES;
        st->recv_buf = (uint8_t *)malloc(st->recv_cap);
        if (st->recv_buf == NULL) {
            return 0u;
        }
    }
    sz = st->recv_cap;
    hr = st->dp3->lpVtbl->Receive(st->dp3, &id_from, &id_to, 1u /* DPRECEIVE_ALL */,
                                  st->recv_buf, &sz);
    if (FAILED(hr)) {
        return 0u;
    }
    memset(&out_events[0], 0, sizeof(out_events[0]));
    out_events[0].type     = OW_NET_EVT_DATA;
    out_events[0].peer_id  = id_from;
    out_events[0].reliable = 1u;
    out_events[0].data_len = (uint32_t)sz;
    out_events[0].data     = st->recv_buf;
    return 1u;
}

static uint32_t dplay_local_peer_id(const ow_net_transport *self)
{
    const ow_dplay_impl *st = (const ow_dplay_impl *)self->impl;
    return (st != NULL && st->in_session) ? st->local_id : OW_NET_PEER_NONE;
}

static int dplay_get_session_desc(const ow_net_transport *self, ow_net_session_desc *out_desc)
{
    const ow_dplay_impl *st = (const ow_dplay_impl *)self->impl;
    if (out_desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    if (st == NULL || !st->in_session) {
        return OW_NET_ERR_STATE;
    }
    *out_desc = st->session;
    return OW_NET_OK;
}

static int dplay_set_session_desc(ow_net_transport *self, const ow_net_session_desc *desc)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    ow_dp_wire_session_desc wire;
    ow_dpsessiondesc2_win32 dsd;
    HRESULT hr;
    int rc;

    if (st == NULL || !st->in_session || !st->is_host || st->dp3 == NULL) {
        return OW_NET_ERR_STATE;
    }
    rc = ow_net_dplay_pack_session_desc(desc, &wire);
    if (rc != OW_NET_OK) {
        return rc;
    }
    memset(&dsd, 0, sizeof(dsd));
    dsd.dwSize           = sizeof(dsd);
    dsd.dwFlags          = wire.dw_flags;
    guid_to_win32(&wire.guid_instance, &dsd.guidInstance);
    guid_to_win32(&wire.guid_application, &dsd.guidApplication);
    dsd.dwMaxPlayers     = wire.dw_max_players;
    dsd.lpszSessionNameA = wire.session_name;
    dsd.lpszPasswordA    = wire.password[0] ? wire.password : NULL;
    dsd.dwUser1          = wire.dw_user1;
    dsd.dwUser2          = wire.dw_user2;
    dsd.dwUser3          = wire.dw_user3;
    dsd.dwUser4          = wire.dw_user4;
    hr = st->dp3->lpVtbl->SetSessionDesc(st->dp3, &dsd, 0u);
    if (FAILED(hr)) {
        return OW_NET_ERR_IO;
    }
    st->session = *desc;
    return OW_NET_OK;
}

#else /* Non-Windows: compile-safe unsupported stub preserving wire adapter tests */

typedef struct ow_dplay_impl {
    int initialized;
} ow_dplay_impl;

static int dplay_init(ow_net_transport *self, const ow_net_config *cfg)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    (void)cfg;
    if (st == NULL) {
        return OW_NET_ERR_INVALID;
    }
    st->initialized = 1;
    return OW_NET_OK;
}

static void dplay_leave(ow_net_transport *self)
{
    (void)self;
}

static void dplay_shutdown(ow_net_transport *self)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    if (st != NULL) {
        st->initialized = 0;
    }
}

static int dplay_host(ow_net_transport *self, const ow_net_session_desc *desc)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    (void)desc;
    return (st != NULL && st->initialized) ? OW_NET_ERR_UNSUPPORTED : OW_NET_ERR_STATE;
}

static int dplay_discover(ow_net_transport *self, ow_net_session_desc *out_list,
                          uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    (void)out_list;
    (void)max_items;
    (void)timeout_ms;
    if (out_count == NULL) {
        return OW_NET_ERR_INVALID;
    }
    *out_count = 0u;
    return (st != NULL && st->initialized) ? OW_NET_ERR_UNSUPPORTED : OW_NET_ERR_STATE;
}

static int dplay_join(ow_net_transport *self, const char *addr_or_session,
                      const ow_net_session_desc *desc)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    (void)addr_or_session;
    (void)desc;
    return (st != NULL && st->initialized) ? OW_NET_ERR_UNSUPPORTED : OW_NET_ERR_STATE;
}

static int dplay_send(ow_net_transport *self, uint32_t peer_id,
                      const void *bytes, uint32_t len, int reliable)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    (void)peer_id;
    (void)bytes;
    (void)len;
    (void)reliable;
    return (st != NULL && st->initialized) ? OW_NET_ERR_UNSUPPORTED : OW_NET_ERR_STATE;
}

static uint32_t dplay_poll(ow_net_transport *self, ow_net_event *out_events, uint32_t max_events)
{
    (void)self;
    (void)out_events;
    (void)max_events;
    return 0u;
}

static uint32_t dplay_local_peer_id(const ow_net_transport *self)
{
    (void)self;
    return OW_NET_PEER_NONE;
}

static int dplay_get_session_desc(const ow_net_transport *self, ow_net_session_desc *out_desc)
{
    const ow_dplay_impl *st = (const ow_dplay_impl *)self->impl;
    if (out_desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    return (st != NULL && st->initialized) ? OW_NET_ERR_UNSUPPORTED : OW_NET_ERR_STATE;
}

static int dplay_set_session_desc(ow_net_transport *self, const ow_net_session_desc *desc)
{
    ow_dplay_impl *st = (ow_dplay_impl *)self->impl;
    (void)desc;
    return (st != NULL && st->initialized) ? OW_NET_ERR_UNSUPPORTED : OW_NET_ERR_STATE;
}

#endif /* _WIN32 */

static int dplay_download_mission(ow_net_transport *self, const char *url_or_name,
                                  const char *dest_name, char *out_saved_path, size_t out_cap)
{
    (void)self;
    (void)url_or_name;
    (void)dest_name;
    (void)out_saved_path;
    (void)out_cap;
    return OW_NET_ERR_UNSUPPORTED;
}

static void dplay_destroy(ow_net_transport *self)
{
    if (self == NULL) {
        return;
    }
    dplay_shutdown(self);
    free(self->impl);
    free(self);
}

static const ow_net_transport_vtbl g_dplay_vtbl = {
    "dplay",
    dplay_init,
    dplay_shutdown,
    dplay_host,
    dplay_discover,
    dplay_join,
    dplay_leave,
    dplay_send,
    dplay_poll,
    dplay_local_peer_id,
    dplay_get_session_desc,
    dplay_set_session_desc,
    dplay_download_mission,
    dplay_destroy
};

ow_net_transport *ow_net_create_dplay_bridge(void)
{
    ow_net_transport *t = (ow_net_transport *)calloc(1u, sizeof(*t));
    ow_dplay_impl *impl = (ow_dplay_impl *)calloc(1u, sizeof(*impl));
    if (t == NULL || impl == NULL) {
        free(t);
        free(impl);
        return NULL;
    }
    t->vtbl = &g_dplay_vtbl;
    t->impl = impl;
    return t;
}
