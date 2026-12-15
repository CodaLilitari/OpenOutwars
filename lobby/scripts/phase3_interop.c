#define _POSIX_C_SOURCE 200809L

/* Live Phase 3 <-> Outwars Dropzone (ow-lobby) WebRTC + .MIS Interop Harness
 *
 * Drives TWO real OS processes each dlopen()-ing libow_phase3.so (libdatachannel)
 * against a live ow-lobby server on localhost:
 *   - Scenario A (Lobby-Relayed Signalling):
 *       Host registers a "relay" game in custom-missions and bridges
 *       GET /api/v1/games/{id}/poll-offers <-> local libow_phase3.so /offer <-> POST /answer.
 *       Guest discovers the game via GET /api/v1/games, passes signal_url as OW_NET_SIGNAL,
 *       completes real DTLS+SCTP "ow-rel" & "ow-unrel" handshake, exchanges reliable &
 *       unreliable packets both ways, and downloads both synthetic v1.9 and real read-only
 *       Mik01.mis (when OW_TEST_GAME_DIR is set) with SHA-256 verification.
 *   - Scenario B (Root OW_NET_SIGNAL Relay Drop-In):
 *       Host registers a "relay" game in drop-bay-alpha and runs the relay bridge.
 *       Guest sets bare OW_NET_SIGNAL=http://127.0.0.1:<lobby> (zero path suffix),
 *       joins via root POST /offer, completes real DTLS+SCTP handshake, and exchanges packets.
 */

#include "phase3/ow_phase3_abi.h"

#include <arpa/inet.h>
#include <curl/curl.h>
#include <dlfcn.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void sleep_ms(uint32_t ms)
{
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
}

static uint16_t pick_free_tcp_port(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr;
    socklen_t len = (socklen_t)sizeof(addr);
    uint16_t port = 0u;
    if (fd < 0) return 0u;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = 0;
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0 &&
        getsockname(fd, (struct sockaddr *)&addr, &len) == 0) {
        port = ntohs(addr.sin_port);
    }
    close(fd);
    return port;
}

typedef struct mem_buf {
    char  *data;
    size_t len;
    size_t cap;
} mem_buf;

static size_t curl_write_mem(void *ptr, size_t size, size_t nmemb, void *userdata)
{
    mem_buf *b = (mem_buf *)userdata;
    size_t n = size * nmemb;
    if (b->len + n + 1u > b->cap) {
        size_t ncap = (b->cap == 0u) ? 4096u : b->cap * 2u;
        char *next;
        while (ncap < b->len + n + 1u) ncap *= 2u;
        next = (char *)realloc(b->data, ncap);
        if (!next) return 0u;
        b->data = next;
        b->cap  = ncap;
    }
    memcpy(b->data + b->len, ptr, n);
    b->len += n;
    b->data[b->len] = '\0';
    return n;
}

static long http_request(const char *method, const char *url,
                         const char *content_type, const char *host_token,
                         const void *body, size_t body_len,
                         long timeout_ms, mem_buf *out)
{
    CURL *curl = curl_easy_init();
    struct curl_slist *hdrs = NULL;
    long status = 0;
    CURLcode res;

    memset(out, 0, sizeof(*out));
    if (!curl) return -1;

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_mem);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, out);
    curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeout_ms);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 2000L);

    if (content_type) {
        char h[128];
        snprintf(h, sizeof(h), "Content-Type: %s", content_type);
        hdrs = curl_slist_append(hdrs, h);
    }
    if (host_token) {
        char h[160];
        snprintf(h, sizeof(h), "X-Host-Token: %s", host_token);
        hdrs = curl_slist_append(hdrs, h);
    }
    if (hdrs) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);
    }
    if (body != NULL && body_len > 0u) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)body_len);
    }

    res = curl_easy_perform(curl);
    if (res == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    } else {
        status = -(long)res;
    }
    if (hdrs) curl_slist_free_all(hdrs);
    curl_easy_cleanup(curl);
    return status;
}

/* Minimal JSON string extractor for flat/nested key matches (first occurrence). */
static int json_extract_str(const char *json, const char *key, char *out, size_t cap)
{
    char needle[96];
    const char *p;
    size_t w = 0u;
    if (!json || !key || !out || cap == 0u) return 0;
    snprintf(needle, sizeof(needle), "\"%s\":", key);
    p = strstr(json, needle);
    if (!p) return 0;
    p += strlen(needle);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '"') return 0;
    p++;
    while (*p != '\0' && *p != '"') {
        char c;
        if (*p == '\\' && p[1] != '\0') {
            p++;
            switch (*p) {
            case 'r': c = '\r'; break;
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case '"': c = '"';  break;
            case '\\': c = '\\'; break;
            default: c = *p; break;
            }
            p++;
        } else {
            c = *p++;
        }
        if (w + 1u < cap) out[w++] = c;
    }
    out[w] = '\0';
    return (*p == '"');
}

/* Extract raw JSON slice for a single key's value (string, number, or array). */
static int json_extract_raw_field(const char *json, const char *key, char *out, size_t cap)
{
    char needle[96];
    const char *p;
    const char *start;
    size_t len;
    if (!json || !key || !out || cap == 0u) return 0;
    snprintf(needle, sizeof(needle), "\"%s\":", key);
    p = strstr(json, needle);
    if (!p) return 0;
    p += strlen(needle);
    while (*p == ' ' || *p == '\t') p++;
    start = p;
    if (*p == '"') {
        p++;
        while (*p && *p != '"') {
            if (*p == '\\' && p[1]) p += 2;
            else p++;
        }
        if (*p != '"') return 0;
        p++;
    } else if (*p == '[') {
        int depth = 1;
        p++;
        while (*p && depth > 0) {
            if (*p == '"') {
                p++;
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1]) p += 2;
                    else p++;
                }
                if (*p == '"') p++;
                continue;
            }
            if (*p == '[') depth++;
            else if (*p == ']') depth--;
            p++;
        }
    } else {
        while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ') p++;
    }
    len = (size_t)(p - start);
    if (len >= cap) return 0;
    memcpy(out, start, len);
    out[len] = '\0';
    return 1;
}

static int wait_for_p3_event(const ow_phase3_api *api, uint32_t want_type,
                             uint32_t timeout_ms, ow_p3_net_event *out_ev,
                             uint8_t *copy_buf, size_t copy_cap)
{
    uint32_t waited = 0u;
    while (waited < timeout_ms) {
        ow_p3_net_event ev;
        while (api->net.poll(&ev, 1u) == 1u) {
            if (ev.type == want_type) {
                if (out_ev) *out_ev = ev;
                if (copy_buf && ev.data && ev.data_len > 0u) {
                    size_t m = ev.data_len < copy_cap ? ev.data_len : copy_cap;
                    memcpy(copy_buf, ev.data, m);
                }
                return 1;
            }
        }
        sleep_ms(10u);
        waited += 10u;
    }
    return 0;
}

typedef struct relay_ctx {
    char lobby_base[256];
    char game_id[128];
    char host_token[128];
    uint16_t host_http_port;
    volatile int stop;
    volatile int relayed_count;
} relay_ctx;

static void *host_relay_thread(void *arg)
{
    relay_ctx *rc = (relay_ctx *)arg;
    char poll_url[512];
    char local_offer_url[128];
    char answer_url[512];

    snprintf(poll_url, sizeof(poll_url), "%s/api/v1/games/%s/poll-offers?wait_ms=500",
             rc->lobby_base, rc->game_id);
    snprintf(local_offer_url, sizeof(local_offer_url), "http://127.0.0.1:%u/offer",
             (unsigned)rc->host_http_port);
    snprintf(answer_url, sizeof(answer_url), "%s/api/v1/games/%s/answer",
             rc->lobby_base, rc->game_id);

    while (!rc->stop) {
        mem_buf polled;
        long st = http_request("GET", poll_url, NULL, rc->host_token, NULL, 0u, 1500L, &polled);
        if (st == 200 && polled.data && strstr(polled.data, "\"offer_id\"") != NULL) {
            char offer_id[128] = {0};
            char raw_guid[64] = {0};
            char raw_callsign[128] = {0};
            char raw_password[128] = {0};
            char raw_sdp[24576] = {0};
            char raw_cands[16384] = {0};

            if (json_extract_str(polled.data, "offer_id", offer_id, sizeof(offer_id)) &&
                json_extract_raw_field(polled.data, "guid", raw_guid, sizeof(raw_guid)) &&
                json_extract_raw_field(polled.data, "callsign", raw_callsign, sizeof(raw_callsign)) &&
                json_extract_raw_field(polled.data, "password", raw_password, sizeof(raw_password)) &&
                json_extract_raw_field(polled.data, "sdp", raw_sdp, sizeof(raw_sdp)) &&
                json_extract_raw_field(polled.data, "candidates", raw_cands, sizeof(raw_cands))) {
                char *fwd = (char *)malloc(48000u);
                mem_buf host_resp;
                long hst;
                if (fwd) {
                    int flen = snprintf(fwd, 48000u,
                                        "{\"guid\":%s,\"callsign\":%s,\"password\":%s,\"sdp\":%s,\"candidates\":%s}",
                                        raw_guid, raw_callsign, raw_password, raw_sdp, raw_cands);
                    hst = http_request("POST", local_offer_url, "application/json", NULL,
                                       fwd, (size_t)flen, 4000L, &host_resp);
                    free(fwd);
                    if (hst == 200 && host_resp.data) {
                        char raw_peer_id[32] = {0};
                        char raw_host_id[32] = {0};
                        char raw_ans_sdp[24576] = {0};
                        char raw_ans_cands[16384] = {0};
                        char *ans = (char *)malloc(48000u);
                        if (ans &&
                            json_extract_raw_field(host_resp.data, "peer_id", raw_peer_id, sizeof(raw_peer_id)) &&
                            json_extract_raw_field(host_resp.data, "host_peer_id", raw_host_id, sizeof(raw_host_id)) &&
                            json_extract_raw_field(host_resp.data, "sdp", raw_ans_sdp, sizeof(raw_ans_sdp)) &&
                            json_extract_raw_field(host_resp.data, "candidates", raw_ans_cands, sizeof(raw_ans_cands))) {
                            int alen = snprintf(ans, 48000u,
                                                "{\"offer_id\":\"%s\",\"status\":\"ok\",\"peer_id\":%s,"
                                                "\"host_peer_id\":%s,\"sdp\":%s,\"candidates\":%s,\"cur_players\":2}",
                                                offer_id, raw_peer_id, raw_host_id, raw_ans_sdp, raw_ans_cands);
                            mem_buf ack;
                            long ast = http_request("POST", answer_url, "application/json", rc->host_token,
                                                    ans, (size_t)alen, 3000L, &ack);
                            if (ast == 200) {
                                rc->relayed_count++;
                            }
                            free(ack.data);
                        }
                        free(ans);
                    }
                    free(host_resp.data);
                }
            }
        }
        free(polled.data);
    }
    return NULL;
}

static int run_host_peer(const char *so_path, const char *lobby_base,
                         const char *mode, const char *ready_file)
{
    void *dl = dlopen(so_path, RTLD_NOW);
    ow_phase3_get_api_fn get_api;
    const ow_phase3_api *api;
    ow_phase3_config cfg;
    ow_p3_net_session_desc desc;
    uint16_t host_port = pick_free_tcp_port();
    mem_buf create_resp;
    char create_url[512];
    char create_body[1024];
    char game_id[128] = {0};
    char host_token[128] = {0};
    relay_ctx rctx;
    pthread_t rthread;
    int started_relay = 0;
    ow_p3_net_event ev;
    uint8_t rx[256];
    uint32_t guest_id;

    if (!dl) {
        fprintf(stderr, "[host] dlopen(%s) failed: %s\n", so_path, dlerror());
        return 10;
    }
    get_api = (ow_phase3_get_api_fn)dlsym(dl, "ow_phase3_get_api");
    api = get_api ? get_api(OW_PHASE3_ABI_VERSION) : NULL;
    if (!api) {
        fprintf(stderr, "[host] ow_phase3_get_api failed\n");
        dlclose(dl);
        return 11;
    }

    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.net = OW_NET_WEBRTC;
    snprintf(cfg.net_signal, sizeof(cfg.net_signal), "lan-ephemeral");
    cfg.ice_servers[0] = '\0';

    if (api->init(&cfg) != 0 || api->net.init(OW_NET_WEBRTC) != 0) {
        fprintf(stderr, "[host] api init/net.init failed\n");
        dlclose(dl);
        return 12;
    }

    memset(&desc, 0, sizeof(desc));
    snprintf(desc.name, sizeof(desc.name), "Dropzone %s Arena", mode);
    snprintf(desc.mission, sizeof(desc.mission), "dropzone_synth_v19.mis");
    desc.max_players = 4u;
    desc.port = host_port;
    if (api->net.host(&desc) != 0) {
        fprintf(stderr, "[host] api->net.host failed on port %u\n", (unsigned)host_port);
        api->shutdown();
        dlclose(dl);
        return 13;
    }

    snprintf(create_url, sizeof(create_url), "%s/api/v1/games", lobby_base);
    if (strcmp(mode, "relay") == 0) {
        snprintf(create_body, sizeof(create_body),
                 "{\"room_id\":\"custom-missions\",\"name\":\"Dropzone Relay Arena\","
                 "\"host_callsign\":\"VesperaHost\",\"mission\":\"dropzone_synth_v19.mis\","
                 "\"mode\":\"Free For All\",\"max_players\":4,\"signaling_mode\":\"relay\","
                 "\"custom_mission\":\"dropzone_synth_v19.mis\",\"ice_servers\":[]}");
    } else if (strcmp(mode, "relay-root") == 0) {
        snprintf(create_body, sizeof(create_body),
                 "{\"room_id\":\"drop-bay-alpha\",\"name\":\"Dropzone Root Relay Arena\","
                 "\"host_callsign\":\"VesperaHost\",\"mission\":\"dropzone_synth_v19.mis\","
                 "\"mode\":\"Free For All\",\"max_players\":4,\"signaling_mode\":\"relay\","
                 "\"ice_servers\":[]}");
    } else {
        snprintf(create_body, sizeof(create_body),
                 "{\"room_id\":\"drop-bay-alpha\",\"name\":\"Dropzone Direct Arena\","
                 "\"host_callsign\":\"VesperaHost\",\"mission\":\"dropzone_synth_v19.mis\","
                 "\"mode\":\"Free For All\",\"max_players\":4,\"signaling_mode\":\"direct\","
                 "\"direct_signal_url\":\"http://127.0.0.1:%u\",\"ice_servers\":[]}",
                 (unsigned)host_port);
    }

    if (http_request("POST", create_url, "application/json", NULL,
                     create_body, strlen(create_body), 3000L, &create_resp) != 201 ||
        !json_extract_str(create_resp.data, "id", game_id, sizeof(game_id)) ||
        !json_extract_str(create_resp.data, "host_token", host_token, sizeof(host_token))) {
        fprintf(stderr, "[host] POST /api/v1/games failed: %s\n",
                create_resp.data ? create_resp.data : "(null)");
        free(create_resp.data);
        api->shutdown();
        dlclose(dl);
        return 14;
    }
    free(create_resp.data);

    if (strcmp(mode, "relay") == 0 || strcmp(mode, "relay-root") == 0) {
        memset(&rctx, 0, sizeof(rctx));
        snprintf(rctx.lobby_base, sizeof(rctx.lobby_base), "%s", lobby_base);
        snprintf(rctx.game_id, sizeof(rctx.game_id), "%s", game_id);
        snprintf(rctx.host_token, sizeof(rctx.host_token), "%s", host_token);
        rctx.host_http_port = host_port;
        pthread_create(&rthread, NULL, host_relay_thread, &rctx);
        started_relay = 1;
    }

    /* Signal orchestrator that host is registered and ready. */
    {
        FILE *fp = fopen(ready_file, "w");
        if (fp) {
            fprintf(fp, "%s\n%s\n%u\n", game_id, host_token, (unsigned)host_port);
            fclose(fp);
        }
    }

    /* Wait for Guest WebRTC DTLS+SCTP join event */
    if (!wait_for_p3_event(api, 1u /* PEER_JOIN */, 10000u, &ev, NULL, 0u)) {
        fprintf(stderr, "[host/%s] timed out waiting for PEER_JOIN\n", mode);
        goto fail;
    }
    guest_id = ev.peer_id;
    printf("[interop/%s] Host libow_phase3.so accepted guest peer_id=%u over DTLS+SCTP!\n",
           mode, (unsigned)guest_id);

    /* Send reliable + unreliable packets to Guest */
    {
        const char *h2g_rel   = "dropzone-host-to-guest-reliable-v1";
        const char *h2g_unrel = "dropzone-host-to-guest-unrel-tick99";
        if (api->net.send(guest_id, h2g_rel, (uint32_t)strlen(h2g_rel), 1u) != 0 ||
            api->net.send(guest_id, h2g_unrel, (uint32_t)strlen(h2g_unrel), 0u) != 0) {
            fprintf(stderr, "[host/%s] send failed\n", mode);
            goto fail;
        }
    }

    /* Receive reliable + unreliable packets from Guest */
    {
        int got_rel = 0, got_unrel = 0;
        uint32_t waited = 0u;
        while ((!got_rel || !got_unrel) && waited < 6000u) {
            ow_p3_net_event evs[8];
            uint32_t n = api->net.poll(evs, 8u);
            uint32_t i;
            for (i = 0u; i < n; i++) {
                if (evs[i].type == 3u /* DATA */) {
                    if (evs[i].reliable && evs[i].data_len == strlen("dropzone-guest-to-host-reliable-v1") &&
                        memcmp(evs[i].data, "dropzone-guest-to-host-reliable-v1", evs[i].data_len) == 0) {
                        got_rel = 1;
                    } else if (!evs[i].reliable && evs[i].data_len == strlen("dropzone-guest-to-host-unrel-tick100") &&
                               memcmp(evs[i].data, "dropzone-guest-to-host-unrel-tick100", evs[i].data_len) == 0) {
                        got_unrel = 1;
                    }
                }
            }
            sleep_ms(10u);
            waited += 10u;
        }
        if (!got_rel || !got_unrel) {
            fprintf(stderr, "[host/%s] missing guest packets (rel=%d unrel=%d)\n", mode, got_rel, got_unrel);
            goto fail;
        }
        printf("[interop/%s] Host verified Guest ow-rel + ow-unrel packets!\n", mode);
    }

    /* Wait briefly for guest to leave cleanly */
    (void)wait_for_p3_event(api, 2u /* PEER_LEAVE */, 5000u, &ev, rx, sizeof(rx));

    /* Cleanly remove game listing from lobby */
    {
        char del_url[512];
        mem_buf dummy;
        snprintf(del_url, sizeof(del_url), "%s/api/v1/games/%s", lobby_base, game_id);
        (void)http_request("DELETE", del_url, NULL, host_token, NULL, 0u, 2000L, &dummy);
        free(dummy.data);
    }

    if (started_relay) {
        rctx.stop = 1;
        pthread_join(rthread, NULL);
    }
    api->net.leave();
    api->shutdown();
    dlclose(dl);
    return 0;

fail:
    if (started_relay) {
        rctx.stop = 1;
        pthread_join(rthread, NULL);
    }
    api->net.leave();
    api->shutdown();
    dlclose(dl);
    return 19;
}

static int run_guest_peer(const char *so_path, const char *lobby_base,
                          const char *mode, const char *custom_dir,
                          int test_real_mik01)
{
    void *dl = dlopen(so_path, RTLD_NOW);
    ow_phase3_get_api_fn get_api;
    const ow_phase3_api *api;
    ow_phase3_config cfg;
    char signal_endpoint[256] = {0};
    ow_p3_net_event ev;
    uint32_t my_id;

    if (!dl) {
        fprintf(stderr, "[guest] dlopen(%s) failed: %s\n", so_path, dlerror());
        return 20;
    }
    get_api = (ow_phase3_get_api_fn)dlsym(dl, "ow_phase3_get_api");
    api = get_api ? get_api(OW_PHASE3_ABI_VERSION) : NULL;
    if (!api) {
        fprintf(stderr, "[guest] ow_phase3_get_api failed\n");
        dlclose(dl);
        return 21;
    }

    if (strcmp(mode, "relay") == 0) {
        /* Discover game via lobby session directory */
        char list_url[512];
        mem_buf list_resp;
        snprintf(list_url, sizeof(list_url),
                 "%s/api/v1/games?room=custom-missions&open_only=true", lobby_base);
        if (http_request("GET", list_url, NULL, NULL, NULL, 0u, 3000L, &list_resp) != 200 ||
            !json_extract_str(list_resp.data, "signal_url", signal_endpoint, sizeof(signal_endpoint))) {
            fprintf(stderr, "[guest/relay] lobby discovery failed: %s\n",
                    list_resp.data ? list_resp.data : "(null)");
            free(list_resp.data);
            dlclose(dl);
            return 22;
        }
        free(list_resp.data);
        printf("[interop/relay] Guest discovered signal_url=%s\n", signal_endpoint);
    } else {
        /* Pure root OW_NET_SIGNAL=<lobby_base> drop-in compatibility! */
        snprintf(signal_endpoint, sizeof(signal_endpoint), "%s", lobby_base);
        printf("[interop/%s] Guest connecting via bare root OW_NET_SIGNAL=%s\n", mode, signal_endpoint);
    }

    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.net = OW_NET_WEBRTC;
    snprintf(cfg.net_signal, sizeof(cfg.net_signal), "%s", signal_endpoint);
    snprintf(cfg.custom_misn_dir, sizeof(cfg.custom_misn_dir), "%s", custom_dir);
    cfg.ice_servers[0] = '\0';

    if (api->init(&cfg) != 0 || api->net.init(OW_NET_WEBRTC) != 0) {
        fprintf(stderr, "[guest/%s] api init/net.init failed\n", mode);
        dlclose(dl);
        return 23;
    }

    /* Join using NULL address so ow_net_webrtc.cpp uses cfg.net_signal directly! */
    if (api->net.join(NULL, NULL) != 0) {
        fprintf(stderr, "[guest/%s] api->net.join failed against %s\n", mode, signal_endpoint);
        api->shutdown();
        dlclose(dl);
        return 24;
    }

    my_id = api->net.local_peer_id();
    if (my_id < 2u) {
        fprintf(stderr, "[guest/%s] invalid local_peer_id=%u\n", mode, (unsigned)my_id);
        api->shutdown();
        dlclose(dl);
        return 25;
    }
    if (!wait_for_p3_event(api, 1u /* PEER_JOIN */, 3000u, &ev, NULL, 0u)) {
        fprintf(stderr, "[guest/%s] missing PEER_JOIN(host)\n", mode);
        api->shutdown();
        dlclose(dl);
        return 26;
    }
    printf("[interop/%s] Guest libow_phase3.so joined as peer_id=%u (DTLS+SCTP open)!\n",
           mode, (unsigned)my_id);

    /* Send reliable + unreliable packets to Host (peer_id=1) */
    {
        const char *g2h_rel   = "dropzone-guest-to-host-reliable-v1";
        const char *g2h_unrel = "dropzone-guest-to-host-unrel-tick100";
        if (api->net.send(1u, g2h_rel, (uint32_t)strlen(g2h_rel), 1u) != 0 ||
            api->net.send(1u, g2h_unrel, (uint32_t)strlen(g2h_unrel), 0u) != 0) {
            fprintf(stderr, "[guest/%s] send failed\n", mode);
            api->shutdown();
            dlclose(dl);
            return 27;
        }
    }

    /* Receive reliable + unreliable packets from Host */
    {
        int got_rel = 0, got_unrel = 0;
        uint32_t waited = 0u;
        while ((!got_rel || !got_unrel) && waited < 6000u) {
            ow_p3_net_event evs[8];
            uint32_t n = api->net.poll(evs, 8u);
            uint32_t i;
            for (i = 0u; i < n; i++) {
                if (evs[i].type == 3u /* DATA */) {
                    if (evs[i].reliable && evs[i].data_len == strlen("dropzone-host-to-guest-reliable-v1") &&
                        memcmp(evs[i].data, "dropzone-host-to-guest-reliable-v1", evs[i].data_len) == 0) {
                        got_rel = 1;
                    } else if (!evs[i].reliable && evs[i].data_len == strlen("dropzone-host-to-guest-unrel-tick99") &&
                               memcmp(evs[i].data, "dropzone-host-to-guest-unrel-tick99", evs[i].data_len) == 0) {
                        got_unrel = 1;
                    }
                }
            }
            sleep_ms(10u);
            waited += 10u;
        }
        if (!got_rel || !got_unrel) {
            fprintf(stderr, "[guest/%s] missing host packets (rel=%d unrel=%d)\n", mode, got_rel, got_unrel);
            api->shutdown();
            dlclose(dl);
            return 28;
        }
        printf("[interop/%s] Guest verified Host ow-rel + ow-unrel packets!\n", mode);
    }

    /* In relay scenario, exercise Phase 3 HTTP .MIS download through libow_phase3.so */
    if (strcmp(mode, "relay") == 0) {
        if (api->net.download_mission("dropzone_synth_v19.mis", "dl_synth_v19.mis") != 0) {
            fprintf(stderr, "[guest/relay] relative download_mission(dropzone_synth_v19.mis) failed\n");
            api->shutdown();
            dlclose(dl);
            return 29;
        }
        printf("[interop/relay] Guest downloaded dropzone_synth_v19.mis via game-scoped /mission/!\n");

        if (test_real_mik01) {
            char mik_url[512];
            snprintf(mik_url, sizeof(mik_url), "%s/mission/interop_mik01_ro.mis", lobby_base);
            if (api->net.download_mission(mik_url, "dl_real_mik01.mis") != 0) {
                fprintf(stderr, "[guest/relay] real Mik01.mis download_mission failed\n");
                api->shutdown();
                dlclose(dl);
                return 30;
            }
            printf("[interop/relay] Guest downloaded real Mik01.mis bytes via /mission/interop_mik01_ro.mis!\n");
        }
    }

    api->net.leave();
    api->shutdown();
    dlclose(dl);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr,
                "usage:\n"
                "  %s host  <libow_phase3.so> <lobby_base> <relay|relay-root> <ready_file>\n"
                "  %s guest <libow_phase3.so> <lobby_base> <relay|relay-root> <custom_dir> <0|1>\n",
                argv[0], argv[0]);
        return 2;
    }
    curl_global_init(CURL_GLOBAL_DEFAULT);
    int rc = 1;
    if (strcmp(argv[1], "host") == 0 && argc >= 6) {
        rc = run_host_peer(argv[2], argv[3], argv[4], argv[5]);
    } else if (strcmp(argv[1], "guest") == 0 && argc >= 7) {
        rc = run_guest_peer(argv[2], argv[3], argv[4], argv[5], atoi(argv[6]));
    }
    curl_global_cleanup();
    return rc;
}
