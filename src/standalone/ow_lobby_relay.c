/* OpenOutwars: a game that we host, as the lobby has it.
 *
 *   GET  /api/v1/games/{id}/poll-offers?wait_ms=250   who wants to come in (X-Host-Token)
 *   POST http://127.0.0.1:<signal_port>/offer         our own signalling says yes or no
 *   POST /api/v1/games/{id}/answer                    which goes back (X-Host-Token)
 *   POST /api/v1/games/{id}/heartbeat                 the game is still there, and what is played
 */

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE 1
#  endif
#  if !defined(_POSIX_C_SOURCE)
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "standalone/ow_lobby_relay.h"

#if defined(__EMSCRIPTEN__) || (defined(OW_STANDALONE_HAVE_NET) && !OW_STANDALONE_HAVE_NET)

ow_lobby_relay *ow_lobby_relay_start(const char *lobby_url, const ow_lobby_created_game *game,
                                     uint16_t signal_port, const ow_lobby_shown *what)
{
    (void)lobby_url; (void)game; (void)signal_port; (void)what;
    return NULL;
}
void ow_lobby_relay_show(ow_lobby_relay *relay, const ow_lobby_shown *what) { (void)relay; (void)what; }
void ow_lobby_relay_stop(ow_lobby_relay *relay) { (void)relay; }

#else

#include "standalone/ow_json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <process.h>
typedef CRITICAL_SECTION relay_mutex;
#  define MUTEX_NEW(m)  InitializeCriticalSection(m)
#  define MUTEX_FREE(m) DeleteCriticalSection(m)
#  define LOCK(m)       EnterCriticalSection(m)
#  define UNLOCK(m)     LeaveCriticalSection(m)
#else
#  include <pthread.h>
#  include <time.h>
typedef pthread_mutex_t relay_mutex;
#  define MUTEX_NEW(m)  pthread_mutex_init((m), NULL)
#  define MUTEX_FREE(m) pthread_mutex_destroy(m)
#  define LOCK(m)       pthread_mutex_lock(m)
#  define UNLOCK(m)     pthread_mutex_unlock(m)
#endif

#define RELAY_BEAT_MS 12000u /* the lobby forgets a game after 60 seconds */
#define RELAY_SDP_CAP 24576u
#define RELAY_TEXT_CAP 52000u

struct ow_lobby_relay {
    char                  lobby_url[256];
    ow_lobby_created_game game;
    uint16_t              signal_port;
    relay_mutex           mutex; /* for the rest, which both threads use */
    ow_lobby_shown        shown;
    int                   news, stop;
#if defined(_WIN32)
    HANDLE                thread;
#else
    pthread_t             thread;
#endif
};

static uint64_t relay_now_ms(void)
{
#if defined(_WIN32)
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0u;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

static void relay_sleep_ms(uint32_t ms)
{
#if defined(_WIN32)
    Sleep(ms);
#else
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
#endif
}

/* The room for one offer and its answer */
typedef struct relay_desk {
    char guid[128], callsign[256], password[256], peer[32], host[32];
    char sdp[RELAY_SDP_CAP], candidates[RELAY_SDP_CAP], text[RELAY_TEXT_CAP];
} relay_desk;

static void relay_answer(ow_lobby_relay *r, const ow_json_out *w)
{
    uint32_t status = 0u;
    if (w->overflow) return;
    (void)ow_lobby_http_request(r->game.answer_url, "POST", "X-Host-Token", r->game.host_token,
                                (const uint8_t *)w->buf, w->pos, 4000u, 16384u, &status, NULL, NULL);
}

/* What is written there, or something else if there is nothing */
static void relay_value(const char *object, const char *key, char *out, size_t cap, const char *otherwise)
{
    if (!ow_json_copy(object, key, out, cap)) (void)snprintf(out, cap, "%s", otherwise);
}

static void relay_offer(ow_lobby_relay *r, const char *offer)
{
    char id[128] = "", url[128];
    relay_desk *d;
    ow_json_out w;
    uint8_t *body = NULL;
    size_t size = 0u;
    uint32_t status = 0u, players;
    int came;

    if (!ow_json_text(ow_json_find(offer, "offer_id"), id, sizeof id) || id[0] == '\0') return;
    d = (relay_desk *)calloc(1u, sizeof *d);
    if (d == NULL) return;
    relay_value(offer, "guid", d->guid, sizeof d->guid, "\"" OW_OUTWARS_APP_GUID_STR "\"");
    relay_value(offer, "callsign", d->callsign, sizeof d->callsign, "\"Guest\"");
    relay_value(offer, "password", d->password, sizeof d->password, "\"\"");
    relay_value(offer, "candidates", d->candidates, sizeof d->candidates, "[]");
    if (!ow_json_copy(offer, "sdp", d->sdp, sizeof d->sdp)) {
        free(d);
        return;
    }
    ow_json_begin(&w, d->text, sizeof d->text);
    ow_json_raw(&w, "{\"guid\":");
    ow_json_raw(&w, d->guid);
    ow_json_raw(&w, ",\"callsign\":");
    ow_json_raw(&w, d->callsign);
    ow_json_raw(&w, ",\"password\":");
    ow_json_raw(&w, d->password);
    ow_json_raw(&w, ",\"sdp\":");
    ow_json_raw(&w, d->sdp);
    ow_json_raw(&w, ",\"candidates\":");
    ow_json_raw(&w, d->candidates);
    ow_json_raw(&w, "}");
    (void)snprintf(url, sizeof url, "http://127.0.0.1:%u/offer", (unsigned)r->signal_port);
    came = !w.overflow && ow_lobby_http_request(url, "POST", NULL, NULL, (const uint8_t *)w.buf, w.pos, 6000u, 65536u,
                                                &status, &body, &size) == OW_NET_OK && status == 200u && body != NULL;

    ow_json_begin(&w, d->text, sizeof d->text);
    ow_json_raw(&w, "{\"offer_id\":");
    ow_json_str(&w, id);
    if (came && ow_json_copy((const char *)body, "sdp", d->sdp, sizeof d->sdp)) {
        relay_value((const char *)body, "peer_id", d->peer, sizeof d->peer, "2");
        relay_value((const char *)body, "host_peer_id", d->host, sizeof d->host, "1");
        relay_value((const char *)body, "candidates", d->candidates, sizeof d->candidates, "[]");
        LOCK(&r->mutex);
        players = r->shown.players;
        UNLOCK(&r->mutex);
        ow_json_raw(&w, ",\"status\":\"ok\",\"peer_id\":");
        ow_json_raw(&w, d->peer);
        ow_json_raw(&w, ",\"host_peer_id\":");
        ow_json_raw(&w, d->host);
        ow_json_raw(&w, ",\"sdp\":");
        ow_json_raw(&w, d->sdp);
        ow_json_raw(&w, ",\"candidates\":");
        ow_json_raw(&w, d->candidates);
        ow_json_raw(&w, ",\"cur_players\":");
        ow_json_int(&w, (long)players);
        ow_json_raw(&w, "}");
    } else {
        ow_json_raw(&w, ",\"status\":");
        ow_json_str(&w, status == 403u ? "auth" : status == 503u ? "full" : "rejected");
        ow_json_raw(&w, ",\"error\":\"the host has not let him in\"}");
    }
    relay_answer(r, &w);
    free(body);
    free(d);
}

/* Whoever has come to the lobby's door since the last time */
static void relay_poll(ow_lobby_relay *r, const char *url)
{
    uint32_t status = 0u;
    uint8_t *body = NULL;
    size_t size = 0u;
    const char *p;
    if (ow_lobby_http_request(url, "GET", "X-Host-Token", r->game.host_token, NULL, 0u, 2000u, 131072u,
                              &status, &body, &size) != OW_NET_OK || status != 200u || body == NULL) {
        free(body);
        relay_sleep_ms(100u);
        return;
    }
    p = ow_json_find((const char *)body, "offers");
    if (p != NULL && *p == '[') {
        for (p = ow_json_space(p + 1); *p != '\0' && *p != ']'; p = ow_json_space(p)) {
            const char *next = *p == ',' ? p + 1 : ow_json_skip(p);
            if (*p == '{') relay_offer(r, p);
            if (next == p) break; /* that is no JSON */
            p = next;
        }
    }
    free(body);
}

static void relay_runs(ow_lobby_relay *r)
{
    uint64_t told = relay_now_ms();
    char url[320];
    (void)snprintf(url, sizeof url, "%s?wait_ms=250", r->game.poll_offers_url);
    for (;;) {
        ow_lobby_shown what;
        int news, stop;
        LOCK(&r->mutex);
        what    = r->shown;
        news    = r->news;
        stop    = r->stop;
        r->news = 0;
        UNLOCK(&r->mutex);
        if (stop) return;
        if (news || relay_now_ms() >= told + RELAY_BEAT_MS) {
            ow_lobby_update update;
            update.mission     = what.mission;
            update.mode        = what.mode;
            update.playing     = what.playing;
            update.players     = what.players;
            update.max_players = what.max_players;
            told = relay_now_ms();
            (void)ow_lobby_update_game(r->lobby_url, r->game.game_id, r->game.host_token, &update);
        }
        if (r->signal_port != 0u && r->game.poll_offers_url[0] != '\0') relay_poll(r, url);
        else relay_sleep_ms(200u);
    }
}

#if defined(_WIN32)
static unsigned __stdcall relay_thread(void *relay)
{
    relay_runs((ow_lobby_relay *)relay);
    return 0u;
}
#else
static void *relay_thread(void *relay)
{
    relay_runs((ow_lobby_relay *)relay);
    return NULL;
}
#endif

ow_lobby_relay *ow_lobby_relay_start(const char *lobby_url, const ow_lobby_created_game *game,
                                     uint16_t signal_port, const ow_lobby_shown *what)
{
    ow_lobby_relay *r;
    int runs;
    if (lobby_url == NULL || game == NULL || what == NULL) return NULL;
    r = (ow_lobby_relay *)calloc(1u, sizeof *r);
    if (r == NULL) return NULL;
    (void)snprintf(r->lobby_url, sizeof r->lobby_url, "%s", lobby_url);
    r->game        = *game;
    r->signal_port = signal_port;
    r->shown       = *what;
    MUTEX_NEW(&r->mutex);
#if defined(_WIN32)
    r->thread = (HANDLE)_beginthreadex(NULL, 0u, relay_thread, r, 0u, NULL);
    runs      = r->thread != NULL;
#else
    runs = pthread_create(&r->thread, NULL, relay_thread, r) == 0;
#endif
    if (!runs) {
        MUTEX_FREE(&r->mutex);
        free(r);
        return NULL;
    }
    return r;
}

void ow_lobby_relay_show(ow_lobby_relay *r, const ow_lobby_shown *what)
{
    if (r == NULL || what == NULL) return;
    LOCK(&r->mutex);
    if (strcmp(r->shown.mission, what->mission) != 0 || strcmp(r->shown.mode, what->mode) != 0 ||
        r->shown.players != what->players || r->shown.max_players != what->max_players ||
        r->shown.playing != what->playing) {
        r->shown = *what;
        r->news  = 1;
    }
    UNLOCK(&r->mutex);
}

void ow_lobby_relay_stop(ow_lobby_relay *r)
{
    if (r == NULL) return;
    LOCK(&r->mutex);
    r->stop = 1;
    UNLOCK(&r->mutex);
#if defined(_WIN32)
    (void)WaitForSingleObject(r->thread, INFINITE);
    CloseHandle(r->thread);
#else
    (void)pthread_join(r->thread, NULL);
#endif
    (void)ow_lobby_close_game(r->lobby_url, r->game.game_id, r->game.host_token);
    MUTEX_FREE(&r->mutex);
    free(r);
}

#endif
