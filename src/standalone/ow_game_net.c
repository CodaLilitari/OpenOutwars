/* OpenOutwars: a network game in the engine (ow_game_net.h). */

#include "standalone/ow_game_net.h"

#include "net/ow_net_lan_signal.h"
#include "renderer/ow_sha256.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_game.h"
#include "standalone/ow_json.h"
#include "vfs/ow_asset_setup.h"
#include "vfs/ow_vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOOK_AGAIN_MS 2000u
#define MISSION_BYTES (4u * 1024u * 1024u) /* nobody has a mission file as big as that */

static void copy_text(char *to, size_t cap, const char *from)
{
    size_t n = from != NULL ? strlen(from) : 0u;
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memmove(to, from, n);
    to[n] = '\0';
}

void ow_game_net_open(ow_game_net *net, const ow_game_config *cfg)
{
    memset(net, 0, sizeof *net);
    copy_text(net->backend, sizeof net->backend,
              cfg->net_backend != NULL && strcmp(cfg->net_backend, "none") != 0 ? cfg->net_backend : "webrtc");
    copy_text(net->lobby_url, sizeof net->lobby_url, cfg->mp_lobby_url);
    copy_text(net->callsign, sizeof net->callsign, cfg->net_callsign);
    copy_text(net->missions_dir, sizeof net->missions_dir, cfg->mp_missions_dir);
    if (cfg->mp_missions_dir == NULL) (void)ow_asset_default_missions_dir(net->missions_dir, sizeof net->missions_dir);
    net->launch = cfg->mp_launch;
    net->seed   = 1u;
    (void)ow_net_session_create(&net->session);
}

void ow_game_net_close(ow_game_net *net)
{
    ow_net_session_destroy(net->session);
    memset(net, 0, sizeof *net);
}

/* ---- the mission ------------------------------------------------------------- */

/* A file of this machine, or NULL. The caller frees it with free(). */
static uint8_t *file_bytes(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *bytes = NULL;
    long n;
    if (f == NULL) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && (unsigned long)n <= MISSION_BYTES &&
        fseek(f, 0, SEEK_SET) == 0 && (bytes = (uint8_t *)malloc((size_t)n)) != NULL) {
        *size = (size_t)n;
        if (fread(bytes, 1u, (size_t)n, f) != (size_t)n) {
            free(bytes);
            bytes = NULL;
        }
    }
    fclose(f);
    return bytes;
}

/* The mission with that name: one of the game's own, or one that has come from somewhere. With a hash it has to be that
 * very file. *file is where the second kind is, and empty for the first. */
static uint8_t *mission_bytes(ow_game *game, const char *dir, const char *name, const uint8_t *hash, size_t *size,
                              char *file, size_t cap)
{
    char path[OW_NET_NAME_CAP + 16];
    uint8_t digest[32], *bytes = NULL;
    size_t i;
    file[0] = '\0';
    if (name[0] == '\0' || strpbrk(name, "/\\:") != NULL || strstr(name, "..") != NULL) return NULL;
    for (i = 0u; i < 2u && ow_game_vfs(game) != NULL; i++) {
        uint8_t *own = NULL;
        (void)snprintf(path, sizeof path, i == 0u ? "netmisn/%s.mis" : "misn/%s.mis", name);
        if (ow_vfs_read_all(ow_game_vfs(game), path, &own, size) != OW_VFS_OK) continue;
        ow_sha256_bytes(own, *size, digest);
        if (hash == NULL || memcmp(digest, hash, sizeof digest) == 0) bytes = (uint8_t *)malloc(*size + 1u);
        if (bytes != NULL) memcpy(bytes, own, *size);
        ow_vfs_free(own);
        if (bytes != NULL) return bytes;
    }
    if (dir == NULL || dir[0] == '\0') return NULL;
    (void)snprintf(file, cap, "%s/%s.mis", dir, name);
    bytes = file_bytes(file, size);
    if (bytes != NULL) ow_sha256_bytes(bytes, *size, digest);
    if (bytes != NULL && (hash == NULL || memcmp(digest, hash, sizeof digest) == 0)) return bytes;
    free(bytes);
    file[0] = '\0';
    return NULL;
}

int ow_game_net_mission(ow_game *game, const char *mission, ow_room *out)
{
    ow_game_net *net = ow_game_net_of(game);
    ow_mis_mission *mis;
    uint8_t *bytes;
    size_t size = 0u;
    int rc = -1;
    if (net == NULL || mission == NULL || out == NULL) return -1;
    bytes = mission_bytes(game, net->missions_dir, mission, NULL, &size, net->file, sizeof net->file);
    mis   = (ow_mis_mission *)calloc(1u, sizeof *mis);
    if (bytes != NULL && mis != NULL && ow_mis_parse(bytes, size, mis) == 0 && mis->multiplayer) {
        copy_text(out->mission, sizeof out->mission, mission);
        ow_sha256_bytes(bytes, size, out->mission_hash);
        /* Whoever has not got one that is not the game's own can ask for it by its name. */
        out->mission_url[0] = '\0';
        if (net->file[0] != '\0') (void)snprintf(out->mission_url, sizeof out->mission_url, "%s.mis", mission);
        out->mode = (uint8_t)ow_peers_mode_of(mis);
        if (mis->max_players >= 2 && mis->max_players <= OW_PEERS && !ow_room_is_for_one(out))
            out->max_players = (uint8_t)mis->max_players;
        out->rules   = (out->rules & 0x07FFFF00u) | ow_peers_rules_of(mis);
        out->allowed = ow_room_of_tech(mis->tech_level);
        rc           = 0;
    }
    free(mis);
    free(bytes);
    return rc;
}

void ow_game_net_title(ow_game *game, const ow_room *room, char *out, size_t cap)
{
    ow_game_net *net = ow_game_net_of(game);
    char file[OW_NET_URL_CAP + OW_NET_NAME_CAP + 8];
    ow_mis_mission *mis;
    uint8_t *bytes;
    size_t size = 0u;
    copy_text(out, cap, room->mission);
    if (net == NULL) return;
    bytes = mission_bytes(game, net->missions_dir, room->mission, room->mission_hash, &size, file, sizeof file);
    mis   = (ow_mis_mission *)calloc(1u, sizeof *mis);
    if (bytes != NULL && mis != NULL && ow_mis_parse(bytes, size, mis) == 0 && mis->title[0] != '\0')
        copy_text(out, cap, mis->title);
    free(mis);
    free(bytes);
}

typedef struct mission_list {
    char   (*names)[OW_NET_NAME_CAP];
    uint32_t count, cap;
} mission_list;

static int mission_name(const ow_vfs_entry_view *entry, void *ctx)
{
    mission_list *l = (mission_list *)ctx;
    const char *slash = strrchr(entry->rel_orig, '/'), *base = slash != NULL ? slash + 1 : entry->rel_orig;
    const size_t n = strlen(base);
    char name[OW_NET_NAME_CAP];
    uint32_t i;
    if (n < 5u || n - 4u >= sizeof name || ow_vfs_stricmp(base + n - 4u, ".mis") != 0 || l->count >= l->cap) return 0;
    memcpy(name, base, n - 4u);
    name[n - 4u] = '\0';
    for (i = 0u; i < l->count; i++)
        if (ow_vfs_stricmp(l->names[i], name) == 0) return 0;
    memcpy(l->names[l->count++], name, sizeof name);
    return 0;
}

uint32_t ow_game_net_missions(ow_game *game, char (*names)[OW_NET_NAME_CAP], uint32_t cap)
{
    const ow_game_net *net = ow_game_net_of(game);
    mission_list l;
    ow_vfs *own = NULL;
    l.names = names;
    l.count = 0u;
    l.cap   = cap;
    if (net == NULL) return 0u;
    if (ow_game_vfs(game) != NULL) (void)ow_vfs_list_dir(ow_game_vfs(game), "netmisn", mission_name, &l);
    if (net->missions_dir[0] != '\0' && ow_vfs_mount(&own, net->missions_dir, NULL) == OW_VFS_OK) {
        (void)ow_vfs_list_dir(own, NULL, mission_name, &l);
        ow_vfs_unmount(own);
    }
    return l.count;
}

/* Whether this machine has got the room's mission. A guest who has not can ask for it, once. That can take a while, so
 * it says first that it has not. */
static void net_looks(ow_game *game, ow_game_net *net, const ow_room *room, uint32_t dt_ms)
{
    uint8_t *bytes;
    size_t size = 0u;
    if (strcmp(net->mission, room->mission) != 0 || memcmp(net->hash, room->mission_hash, sizeof net->hash) != 0) {
        copy_text(net->mission, sizeof net->mission, room->mission);
        memcpy(net->hash, room->mission_hash, sizeof net->hash);
        net->has      = 0;
        net->fetched  = 0;
        net->again_ms = 0u;
    } else if (net->has || net->again_ms > dt_ms) {
        net->again_ms -= net->has ? 0u : dt_ms;
        return;
    }
    net->again_ms = LOOK_AGAIN_MS;
    bytes = mission_bytes(game, net->missions_dir, net->mission, net->hash, &size, net->file, sizeof net->file);
    if (bytes == NULL && net->fetched == 0) {
        net->fetched  = 1;
        net->again_ms = 0u;
    } else if (bytes == NULL && net->fetched == 1) {
        net->fetched = 2;
        if (ow_net_session_fetch_mission(net->session) != NULL)
            bytes = mission_bytes(game, net->missions_dir, net->mission, net->hash, &size, net->file, sizeof net->file);
    }
    net->has = bytes != NULL;
    free(bytes);
    (void)ow_net_session_set_lacks(net->session, !net->has);
}

/* ---- a frame ------------------------------------------------------------------- */

/* Whoever has no menus: he is ready, and the host launches when enough are. */
static void net_launches(ow_game_net *net, const ow_room *room)
{
    int32_t n = 0;
    int i;
    if (net->launch <= 0 || ow_net_session_state(net->session) != OW_ROOM_WAITING || room->on != 0u || !net->has) return;
    if (!room->seat[room->own].ready) (void)ow_net_session_set_ready(net->session, 1);
    for (i = 0; i < OW_PEERS; i++) n += room->seat[i].there != 0u;
    if (n >= net->launch) (void)ow_net_session_launch(net->session);
}

int ow_game_net_step(ow_game *game, ow_game_net *net, uint32_t dt_ms)
{
    ow_net_session *s = net->session;
    const ow_room *room;
    if (ow_net_session_get_role(s) == OW_NET_ROLE_OFFLINE) return OW_GAME_NET_NOTHING;
    net->seed = net->seed * 0x343FDu + 0x269EC3u + dt_ms; /* no two games begin alike */
    (void)ow_net_session_step(s, ow_game_sim(game), dt_ms);
    room = ow_net_session_room(s);
    if (room == NULL) return OW_GAME_NET_NOTHING;
    net_looks(game, net, room, dt_ms);
    net_launches(net, room);
    if (ow_net_session_wants(s))
        ow_net_session_loaded(s, net->has && ow_game_load_mission(game, net->mission, net->file[0] ? net->file : NULL,
                                                                  net->seed) == 0);
    switch (ow_net_session_state(s)) {
    case OW_ROOM_LOADING: return OW_GAME_NET_WAITS;
    case OW_ROOM_PLAYING: return ow_room_is_for_one(room) ? OW_GAME_NET_NOTHING : OW_GAME_NET_GOES_ON;
    default:              return OW_GAME_NET_NOTHING;
    }
}

/* ---- hosting and joining ---------------------------------------------------------- */

static void net_config(const ow_game_net *net, ow_net_session_config *cfg, const char *password)
{
    ow_net_session_config_defaults(cfg);
    cfg->backend             = net->backend;
    cfg->lobby_url           = net->lobby_url[0] ? net->lobby_url : NULL;
    cfg->callsign            = net->callsign;
    cfg->password            = password;
    cfg->custom_missions_dir = net->missions_dir[0] ? net->missions_dir : NULL;
    cfg->serve_missions_dir  = cfg->custom_missions_dir;
    cfg->looks               = net->looks;
    cfg->seed                = net->seed;
}

/* Somebody who types an address leaves out what is always the same. */
static void net_address(const char *text, char *out, size_t cap)
{
    const char *end;
    while (*text == ' ') text++;
    end = text + strlen(text);
    while (end > text && end[-1] == ' ') end--;
    if (strstr(text, "://") != NULL) {
        (void)snprintf(out, cap, "%.*s", (int)(end - text), text);
    } else {
        const char *colon = strrchr(text, ':'), *bracket = strrchr(text, ']');
        const int has_port = colon != NULL && (bracket == NULL || colon > bracket);
        (void)snprintf(out, cap, "http://%.*s", (int)(end - text), text);
        if (!has_port && strlen(out) + 7u < cap)
            (void)snprintf(out + strlen(out), cap - strlen(out), ":%u", OW_NET_DEFAULT_SIGNAL_PORT);
    }
}

int ow_game_net_host(ow_game *game, const char *mission, int mode, const char *lobby_url,
                     const char *name, const char *password)
{
    ow_game_net *net = ow_game_net_of(game);
    ow_net_session_config cfg;
    int rc;
    if (net == NULL || net->session == NULL) return OW_NET_ERR_INVALID;
    net_config(net, &cfg, password);
    if (lobby_url != NULL) cfg.lobby_url = lobby_url[0] ? lobby_url : NULL;
    if (cfg.lobby_url == NULL) { /* then the others have to know where */
        cfg.signal_port = OW_NET_DEFAULT_SIGNAL_PORT;
        cfg.lan_port    = OW_NET_DEFAULT_LAN_PORT;
    }
    if (ow_game_net_mission(game, mission, &cfg.game) != 0) return OW_NET_ERR_NOT_FOUND;
    if (mode >= 0 && mode <= OW_MP_MODE_CTF) cfg.game.mode = (uint8_t)mode;
    copy_text(cfg.game.name, sizeof cfg.game.name, name);
    rc = ow_net_session_host(net->session, &cfg);
    if (rc == OW_NET_OK || cfg.lobby_url != NULL) return rc;
    cfg.signal_port = cfg.lan_port = 0u; /* another game is there already */
    return ow_net_session_host(net->session, &cfg);
}

int ow_game_net_alone(ow_game *game, const char *mission)
{
    ow_game_net *net = ow_game_net_of(game);
    ow_net_session_config cfg;
    if (net == NULL || net->session == NULL) return OW_NET_ERR_INVALID;
    net_config(net, &cfg, NULL);
    cfg.backend          = "loopback"; /* it never leaves this program */
    cfg.lobby_url        = NULL;
    cfg.game.max_players = 1u;
    if (ow_game_net_mission(game, mission, &cfg.game) != 0) return OW_NET_ERR_NOT_FOUND;
    return ow_net_session_host(net->session, &cfg);
}

int ow_game_net_connect(ow_game *game, const char *signal_url, const char *callsign, const char *password)
{
    ow_game_net *net = ow_game_net_of(game);
    ow_net_session_config cfg;
    char url[OW_NET_URL_CAP];
    if (net == NULL || net->session == NULL || signal_url == NULL || signal_url[0] == '\0') return OW_NET_ERR_INVALID;
    net_config(net, &cfg, password);
    net_address(signal_url, url, sizeof url);
    cfg.signal_url = url;
    if (callsign != NULL && callsign[0] != '\0') cfg.callsign = callsign;
    return ow_net_session_join(net->session, &cfg);
}

void ow_game_net_disconnect(ow_game *game)
{
    ow_game_net *net = ow_game_net_of(game);
    if (net != NULL && net->session != NULL) ow_net_session_disconnect(net->session);
}

void ow_game_net_wear(ow_game *game, uint32_t looks)
{
    ow_game_net *net = ow_game_net_of(game);
    const ow_room *room;
    if (net == NULL) return;
    net->looks = looks & 0x3FFFFFFFu;
    room       = ow_net_session_room(net->session);
    if (room != NULL) (void)ow_net_session_set_looks(net->session, net->looks | (room->seat[room->own].looks & 0xC0000000u));
}

uint32_t ow_game_net_look(ow_game *game, ow_game_net_found *out, uint32_t cap, int *lobby)
{
    const ow_game_net *net = ow_game_net_of(game);
    uint32_t n = 0u, i, got = 0u;
    *lobby = OW_NET_OK;
    if (net == NULL) return 0u;
    /* A page cannot ask its network, and a program without WebRTC (on Android) could not go there. */
#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET && defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC && !defined(__EMSCRIPTEN__)
    if (strcmp(net->backend, "webrtc") == 0) {
        static ow_net_session_desc near_by[8];
        if (ow_lan_signal_discover(OW_NET_DEFAULT_LAN_PORT, NULL, 400u, near_by, 8u, &got) != OW_NET_OK) got = 0u;
        for (i = 0u; i < got && n < cap; i++) {
            ow_game_net_found *f = &out[n];
            memset(f, 0, sizeof *f);
            if (near_by[i].host_addr[0] == '\0' || near_by[i].signal_port == 0u) continue;
            copy_text(f->name, sizeof f->name, near_by[i].name);
            copy_text(f->mission, sizeof f->mission, near_by[i].mission);
            (void)snprintf(f->url, sizeof f->url, "http://%s:%u", near_by[i].host_addr, (unsigned)near_by[i].signal_port);
            f->players     = near_by[i].cur_players;
            f->max_players = near_by[i].max_players;
            f->close       = 1u;
            n++;
        }
    }
#endif
    if (net->lobby_url[0] != '\0') {
        static ow_lobby_game_info games[16];
        got    = 0u;
        *lobby = ow_lobby_list_games(net->lobby_url, NULL, games, 16u, &got);
        for (i = 0u; *lobby == OW_NET_OK && i < got && i < 16u && n < cap; i++) {
            ow_game_net_found *f = &out[n];
            if (games[i].signal_url[0] == '\0') continue;
            memset(f, 0, sizeof *f);
            copy_text(f->name, sizeof f->name, games[i].name);
            copy_text(f->mission, sizeof f->mission, games[i].mission);
            copy_text(f->mode, sizeof f->mode, games[i].mode);
            copy_text(f->url, sizeof f->url, games[i].signal_url);
            f->players     = games[i].cur_players;
            f->max_players = games[i].max_players;
            f->locked      = games[i].has_password != 0;
            f->playing     = games[i].playing != 0;
            n++;
        }
    }
    return n;
}

/* ---- for a page or a test ------------------------------------------------------------- */

static void json_number(ow_json_out *w, const char *key, long value)
{
    ow_json_raw(w, ",\"");
    ow_json_raw(w, key);
    ow_json_raw(w, "\":");
    ow_json_int(w, value);
}

int ow_game_net_json(ow_game *game, char *out, size_t cap)
{
    ow_game_net *net = ow_game_net_of(game);
    const ow_sim *sim = game != NULL ? ow_game_sim_const(game) : NULL;
    ow_json_out w;
    int i, k, n, any = 0;
    ow_json_begin(&w, out, cap);
    ow_json_raw(&w, "{\"session\":");
    if (w.overflow) return -1;
    n = ow_net_session_json(net != NULL ? net->session : NULL, out + w.pos, cap - w.pos);
    if (n < 0) return -1;
    w.pos += (size_t)n;
    if (sim != NULL && sim->peers != NULL) {
        const ow_peers *ps = sim->peers;
        json_number(&w, "tick", (long)sim->tick);
        json_number(&w, "ended", sim->ended);
        json_number(&w, "blue", ow_peers_team_score(sim, 0));
        json_number(&w, "red", ow_peers_team_score(sim, 1));
        ow_json_raw(&w, ",\"table\":[");
        for (i = 0; i < OW_PEERS; i++) {
            const ow_sim_remote_player *rp = &sim->players[i];
            long kills = 0, deaths = 0;
            if (!ps->set.there[i]) continue;
            for (k = 0; k < OW_PEERS; k++) {
                kills += ps->kills[i][k];
                deaths += ps->kills[k][i];
            }
            ow_json_raw(&w, any++ ? ",{\"slot\":" : "{\"slot\":");
            ow_json_int(&w, i);
            ow_json_raw(&w, ",\"name\":");
            ow_json_str(&w, ps->set.name[i]);
            json_number(&w, "here", rp->active);
            json_number(&w, "points", ow_peers_score(sim, i));
            json_number(&w, "kills", kills);
            json_number(&w, "deaths", deaths);
            json_number(&w, "leads", ow_peers_leads(sim, i));
            json_number(&w, "hp", rp->hp);
            json_number(&w, "x", rp->pos[0]);
            json_number(&w, "y", rp->pos[1]);
            json_number(&w, "z", rp->pos[2]);
            ow_json_raw(&w, "}");
        }
        ow_json_raw(&w, "]");
    }
    ow_json_raw(&w, "}");
    return w.overflow ? -1 : (int)w.pos;
}
