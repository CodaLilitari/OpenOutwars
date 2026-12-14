#include "standalone/ow_mcp_server.h"

#include "platform/ow_dik_map.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ow_mcp_server {
    ow_game *game;
    int      owns_game;
    int      initialized;
};

/* ---------------------------------------------------------------------------
 * Minimal Self-Contained C11 JSON String Builder & Value Extractors
 * --------------------------------------------------------------------------- */

typedef struct jbuf {
    char  *data;
    size_t len;
    size_t cap;
    int    oom;
} jbuf;

static void jb_free(jbuf *jb)
{
    free(jb->data);
    jb->data = NULL;
    jb->len  = 0u;
    jb->cap  = 0u;
    jb->oom  = 0;
}

static int jb_grow(jbuf *jb, size_t extra)
{
    size_t need;
    if (jb->oom) return 0;
    need = jb->len + extra + 1u;
    if (need <= jb->cap) return 1;
    {
        size_t ncap = (jb->cap == 0u) ? 1024u : (jb->cap * 2u);
        char *p;
        while (ncap < need) ncap *= 2u;
        p = (char *)realloc(jb->data, ncap);
        if (p == NULL) {
            jb->oom = 1;
            return 0;
        }
        jb->data = p;
        jb->cap  = ncap;
        return 1;
    }
}

static void jb_putn(jbuf *jb, const char *s, size_t n)
{
    if (!jb_grow(jb, n)) return;
    if (n > 0u) {
        memcpy(jb->data + jb->len, s, n);
        jb->len += n;
    }
    jb->data[jb->len] = '\0';
}

static void jb_puts(jbuf *jb, const char *s)
{
    if (s != NULL) jb_putn(jb, s, strlen(s));
}

static void jb_put_json_str(jbuf *jb, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    jb_putn(jb, "\"", 1u);
    while (*p != '\0') {
        unsigned char c = *p++;
        char esc[8];
        if (c == '"')       jb_putn(jb, "\\\"", 2u);
        else if (c == '\\') jb_putn(jb, "\\\\", 2u);
        else if (c == '\n') jb_putn(jb, "\\n", 2u);
        else if (c == '\r') jb_putn(jb, "\\r", 2u);
        else if (c == '\t') jb_putn(jb, "\\t", 2u);
        else if (c < 0x20u) {
            snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
            jb_putn(jb, esc, 6u);
        } else {
            char ch = (char)c;
            jb_putn(jb, &ch, 1u);
        }
    }
    jb_putn(jb, "\"", 1u);
}

static const char *skip_ws(const char *p)
{
    while (p != NULL && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
        p++;
    }
    return p;
}

static const char *skip_json_value(const char *p);

static const char *skip_json_string(const char *p)
{
    if (*p != '"') return p;
    p++;
    while (*p != '\0') {
        if (*p == '\\' && p[1] != '\0') {
            p += 2;
        } else if (*p == '"') {
            return p + 1;
        } else {
            p++;
        }
    }
    return p;
}

static const char *skip_json_value(const char *p)
{
    p = skip_ws(p);
    if (*p == '"') {
        return skip_json_string(p);
    }
    if (*p == '{' || *p == '[') {
        char open = *p;
        char close = (open == '{') ? '}' : ']';
        int depth = 0;
        while (*p != '\0') {
            if (*p == '"') {
                p = skip_json_string(p);
                continue;
            }
            if (*p == open) depth++;
            else if (*p == close) {
                depth--;
                if (depth == 0) return p + 1;
            }
            p++;
        }
        return p;
    }
    while (*p != '\0' && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        p++;
    }
    return p;
}

/* Decode a JSON string literal starting at *p == '"' into out_buf. */
static int decode_json_string(const char *p, char *out_buf, size_t out_cap)
{
    size_t o = 0u;
    if (p == NULL || *p != '"' || out_buf == NULL || out_cap == 0u) return 0;
    p++;
    while (*p != '\0' && *p != '"') {
        char ch;
        if (*p == '\\' && p[1] != '\0') {
            p++;
            switch (*p) {
            case '"':  ch = '"'; break;
            case '\\': ch = '\\'; break;
            case '/':  ch = '/'; break;
            case 'n':  ch = '\n'; break;
            case 'r':  ch = '\r'; break;
            case 't':  ch = '\t'; break;
            case 'b':  ch = '\b'; break;
            case 'f':  ch = '\f'; break;
            default:   ch = *p; break;
            }
            p++;
        } else {
            ch = *p++;
        }
        if (o + 1u < out_cap) {
            out_buf[o++] = ch;
        }
    }
    out_buf[o] = '\0';
    return (*p == '"') ? 1 : 0;
}

/* Find direct top-level key inside JSON object starting at obj ('{'). */
static const char *json_obj_find(const char *obj, const char *key)
{
    const char *p = skip_ws(obj);
    size_t klen;

    if (p == NULL || *p != '{' || key == NULL) return NULL;
    klen = strlen(key);
    p++;

    while (*p != '\0') {
        char cur_key[128];
        p = skip_ws(p);
        if (*p == '}') return NULL;
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '"') return NULL;
        if (!decode_json_string(p, cur_key, sizeof(cur_key))) return NULL;
        p = skip_json_string(p);
        p = skip_ws(p);
        if (*p != ':') return NULL;
        p = skip_ws(p + 1);
        if (strlen(cur_key) == klen && strcmp(cur_key, key) == 0) {
            return p;
        }
        p = skip_json_value(p);
    }
    return NULL;
}

static int json_obj_get_string(const char *obj, const char *key, char *out, size_t cap)
{
    const char *v = json_obj_find(obj, key);
    if (v == NULL || *v != '"') return 0;
    return decode_json_string(v, out, cap);
}

static int json_obj_get_int(const char *obj, const char *key, int64_t *out)
{
    const char *v = json_obj_find(obj, key);
    char *endp = NULL;
    long long val;
    if (v == NULL) return 0;
    if (*v != '-' && !isdigit((unsigned char)*v)) return 0;
    val = strtoll(v, &endp, 0);
    if (endp == v) return 0;
    *out = (int64_t)val;
    return 1;
}

static int json_obj_get_double(const char *obj, const char *key, double *out)
{
    const char *v = json_obj_find(obj, key);
    char *endp = NULL;
    double val;
    if (v == NULL) return 0;
    if (*v != '-' && *v != '+' && *v != '.' && !isdigit((unsigned char)*v)) return 0;
    val = strtod(v, &endp);
    if (endp == v) return 0;
    *out = val;
    return 1;
}

static int json_obj_get_bool(const char *obj, const char *key, int *out)
{
    const char *v = json_obj_find(obj, key);
    if (v == NULL) return 0;
    if (strncmp(v, "true", 4u) == 0) { *out = 1; return 1; }
    if (strncmp(v, "false", 5u) == 0) { *out = 0; return 1; }
    if (*v == '1') { *out = 1; return 1; }
    if (*v == '0') { *out = 0; return 1; }
    return 0;
}

/* Extract raw JSON token for "id" (number, string, or null). */
static int json_obj_get_raw_id(const char *obj, char *out, size_t cap)
{
    const char *v = json_obj_find(obj, "id");
    const char *end;
    size_t len;
    if (v == NULL || cap < 8u) return 0;
    end = skip_json_value(v);
    len = (size_t)(end - v);
    if (len == 0u || len >= cap) return 0;
    memcpy(out, v, len);
    out[len] = '\0';
    return 1;
}

/* Map action or key name -> OW_SIM_ACT_* bit or DIK code */
static uint32_t action_name_to_bit(const char *name)
{
    if (name == NULL) return 0u;
    if (strcmp(name, "forward") == 0 || strcmp(name, "W") == 0 || strcmp(name, "w") == 0 || strcmp(name, "UP") == 0) return OW_SIM_ACT_FORWARD;
    if (strcmp(name, "back") == 0 || strcmp(name, "S") == 0 || strcmp(name, "s") == 0 || strcmp(name, "DOWN") == 0) return OW_SIM_ACT_BACK;
    if (strcmp(name, "strafe_left") == 0 || strcmp(name, "A") == 0 || strcmp(name, "a") == 0) return OW_SIM_ACT_STRAFE_LEFT;
    if (strcmp(name, "strafe_right") == 0 || strcmp(name, "D") == 0 || strcmp(name, "d") == 0) return OW_SIM_ACT_STRAFE_RIGHT;
    if (strcmp(name, "turn_left") == 0 || strcmp(name, "LEFT") == 0) return OW_SIM_ACT_TURN_LEFT;
    if (strcmp(name, "turn_right") == 0 || strcmp(name, "RIGHT") == 0) return OW_SIM_ACT_TURN_RIGHT;
    if (strcmp(name, "jump") == 0 || strcmp(name, "SPACE") == 0 || strcmp(name, "space") == 0) return OW_SIM_ACT_JUMP;
    if (strcmp(name, "crouch") == 0) return OW_SIM_ACT_CROUCH;
    if (strcmp(name, "fire") == 0 || strcmp(name, "fire_primary") == 0 || strcmp(name, "CTRL") == 0) return OW_SIM_ACT_FIRE_PRIMARY;
    if (strcmp(name, "fire_secondary") == 0) return OW_SIM_ACT_FIRE_SECONDARY;
    if (strcmp(name, "camera") == 0 || strcmp(name, "camera_toggle") == 0 || strcmp(name, "C") == 0) return OW_SIM_ACT_CAMERA_TOGGLE;
    if (strcmp(name, "use") == 0 || strcmp(name, "E") == 0) return OW_SIM_ACT_USE;
    return 0u;
}

/* ---------------------------------------------------------------------------
 * Tool Schemas (Draft 2020-12)
 * --------------------------------------------------------------------------- */

static const char *const k_mcp_tools_list_json =
    "{\"tools\":["
    "{\"name\":\"load_mission\","
    "\"description\":\"Mount an Outwars game directory (read-only) and load a mission (.MIS + .DPC/.TPC/.GPC/.RPC) deterministically.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{"
    "\"game_dir\":{\"type\":\"string\",\"description\":\"Read-only path to Outwars installation directory\"},"
    "\"mission_name\":{\"type\":\"string\",\"description\":\"Mission stem or relative path (e.g. Mik01, Rag01, Anub03, abyss)\"},"
    "\"mission_file\":{\"type\":\"string\",\"description\":\"Optional explicit path to an external/fan-made .mis file\"},"
    "\"seed\":{\"type\":\"integer\",\"default\":1,\"description\":\"Deterministic PRNG seed\"},"
    "\"headless\":{\"type\":\"boolean\",\"default\":true,\"description\":\"Run without interactive window/audio\"}"
    "},\"required\":[\"mission_name\"]}},"

    "{\"name\":\"step_frames\","
    "\"description\":\"Advance deterministic simulation by count fixed-timestep frames.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{"
    "\"count\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":100000,\"default\":1},"
    "\"dt_ms\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":200,\"default\":33}"
    "},\"required\":[\"count\"]}},"

    "{\"name\":\"send_input\","
    "\"description\":\"Inject deterministic keyboard keys, mouse deltas, and action flags for subsequent frames.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{"
    "\"keys\":{\"type\":\"array\",\"items\":{\"type\":[\"string\",\"integer\"]},\"description\":\"Held keys (e.g. ['W','SPACE'] or DIK scancodes)\"},"
    "\"mouse_dx\":{\"type\":\"number\",\"default\":0},"
    "\"mouse_dy\":{\"type\":\"number\",\"default\":0},"
    "\"actions\":{\"type\":[\"integer\",\"array\"],\"description\":\"Action bitmask or list of action names (forward, back, strafe_left, strafe_right, turn_left, turn_right, jump, fire, camera)\"}"
    "}}},"

    "{\"name\":\"read_state\","
    "\"description\":\"Return full deterministic JSON snapshot of tick, player XYZ/angles/HP/armor, mission result, units, flags, counters, fired triggers, and SHA-256 state hash.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\",\"properties\":{}}},"

    "{\"name\":\"run_replay\","
    "\"description\":\"Execute a deterministic CSV input replay script (inline CSV text or .csv file path) and return state hash, trajectory, and victory status.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{"
    "\"replay_csv\":{\"type\":\"string\",\"description\":\"CSV replay text or path to a .csv replay file\"},"
    "\"is_path\":{\"type\":\"boolean\",\"default\":false},"
    "\"game_dir\":{\"type\":\"string\"},"
    "\"mission_name\":{\"type\":\"string\"},"
    "\"mission_file\":{\"type\":\"string\"},"
    "\"seed\":{\"type\":\"integer\",\"default\":1},"
    "\"dt_ms\":{\"type\":\"integer\",\"default\":33},"
    "\"stop_on_end\":{\"type\":\"boolean\",\"default\":true}"
    "},\"required\":[\"replay_csv\"]}},"

    "{\"name\":\"capture_frame\","
    "\"description\":\"Render current simulation frame offscreen via OpenGL 3.3 Core / ES 3.0 to PNG and return SHA-256 receipt.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{"
    "\"out_png\":{\"type\":\"string\",\"description\":\"Destination PNG path (must stay outside git tree)\"},"
    "\"visual_mode\":{\"type\":\"string\",\"enum\":[\"classic_sw\",\"classic_d3d\",\"enhanced\"],\"default\":\"classic_d3d\"},"
    "\"width\":{\"type\":\"integer\",\"default\":0},"
    "\"height\":{\"type\":\"integer\",\"default\":0}"
    "},\"required\":[\"out_png\"]}}"
    "]}";

/* ---------------------------------------------------------------------------
 * Tool Execution Core
 * --------------------------------------------------------------------------- */

static int exec_tool(ow_mcp_server *srv, const char *tool_name,
                     const char *args_json, jbuf *out_payload, int *out_is_err)
{
    char tmp[512];
    *out_is_err = 0;

    if (args_json == NULL || *skip_ws(args_json) != '{') {
        args_json = "{}";
    }

    if (strcmp(tool_name, "load_mission") == 0) {
        char game_dir[OW_PHASE3_PATH_CAP] = "";
        char mission_name[160] = "";
        char mission_file[OW_PHASE3_PATH_CAP] = "";
        int64_t seed_i = 1;
        int headless = 1;

        (void)json_obj_get_string(args_json, "game_dir", game_dir, sizeof(game_dir));
        (void)json_obj_get_string(args_json, "mission_name", mission_name, sizeof(mission_name));
        (void)json_obj_get_string(args_json, "mission_file", mission_file, sizeof(mission_file));
        (void)json_obj_get_int(args_json, "seed", &seed_i);
        (void)json_obj_get_bool(args_json, "headless", &headless);

        if (mission_name[0] == '\0' && mission_file[0] == '\0') {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"mission_name or mission_file is required\"}");
            return 0;
        }

        if (srv->game == NULL) {
            ow_game_config cfg;
            ow_game_config_defaults(&cfg);
            cfg.game_dir      = game_dir[0] ? game_dir : NULL;
            cfg.headless      = headless ? 1 : 0;
            cfg.offscreen     = headless ? 1 : 0;
            cfg.enable_audio  = 0;
            cfg.enable_input  = 0;
            cfg.renderer_name = headless ? "none" : "gl3";
            if (ow_game_create(&cfg, &srv->game) != 0) {
                *out_is_err = 1;
                jb_puts(out_payload, "{\"error\":\"failed to create game instance / mount game_dir\"}");
                return 0;
            }
            srv->owns_game = 1;
        } else if (game_dir[0] != '\0') {
            if (ow_game_mount_dir(srv->game, game_dir, NULL) != 0) {
                *out_is_err = 1;
                jb_puts(out_payload, "{\"error\":\"failed to mount game_dir\"}");
                return 0;
            }
        }

        if (ow_game_load_mission(srv->game,
                                 mission_name[0] ? mission_name : NULL,
                                 mission_file[0] ? mission_file : NULL,
                                 (uint32_t)seed_i) != 0) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"failed to load mission\"}");
            return 0;
        }

        {
            const ow_sim *sim = ow_game_sim_const(srv->game);
            char hash[OW_SHA256_HEX_SIZE];
            ow_sim_compute_state_hash(sim, hash);
            jb_puts(out_payload, "{\"ok\":true,\"mission\":");
            jb_put_json_str(out_payload, sim->mission_name);
            jb_puts(out_payload, ",\"environment\":");
            jb_put_json_str(out_payload, sim->mission.environment_file);
            snprintf(tmp, sizeof(tmp),
                     ",\"seed\":%u,\"headless\":%s,\"units\":%u,\"nav_points\":%u,"
                     "\"triggers\":%u,\"actions\":%u,\"heightfields\":%u,\"dpc_tris\":%u,"
                     "\"player_pos\":[%d,%d,%d],\"state_hash\":\"%s\"}",
                     (unsigned)sim->seed,
                     headless ? "true" : "false",
                     (unsigned)sim->unit_count,
                     (unsigned)sim->mission.nav_count,
                     (unsigned)sim->mission.trigger_count,
                     (unsigned)sim->mission.action_count,
                     (unsigned)(sim->has_dpc ? sim->dpc.heightfield_count : 0u),
                     (unsigned)(sim->has_dpc ? sim->dpc.total_tris : 0u),
                     (int)sim->player.pos[0], (int)sim->player.pos[1], (int)sim->player.pos[2],
                     hash);
            jb_puts(out_payload, tmp);
        }
        return 0;
    }

    if (strcmp(tool_name, "step_frames") == 0) {
        int64_t count_i = 1;
        int64_t dt_i    = (int64_t)OW_SIM_DEFAULT_DT_MS;
        int64_t f;
        const ow_sim *sim;
        char hash[OW_SHA256_HEX_SIZE];

        if (srv->game == NULL || !ow_game_sim_const(srv->game)->loaded) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"no mission loaded\"}");
            return 0;
        }
        (void)json_obj_get_int(args_json, "count", &count_i);
        (void)json_obj_get_int(args_json, "dt_ms", &dt_i);
        if (count_i < 1) count_i = 1;
        if (count_i > 100000) count_i = 100000;
        if (dt_i < 1) dt_i = 1;
        if (dt_i > 200) dt_i = 200;

        for (f = 0; f < count_i; f++) {
            (void)ow_game_step(srv->game, (uint32_t)dt_i);
        }
        sim = ow_game_sim_const(srv->game);
        ow_sim_compute_state_hash(sim, hash);
        snprintf(tmp, sizeof(tmp),
                 "{\"ok\":true,\"stepped\":%ld,\"tick\":%lu,\"sim_time_ms\":%lu,"
                 "\"mission_result\":%d,\"victory\":%s,\"player_pos\":[%d,%d,%d],"
                 "\"fired_triggers\":%u,\"state_hash\":\"%s\"}",
                 (long)count_i,
                 (unsigned long)sim->tick,
                 (unsigned long)(sim->sim_time_us / 1000u),
                 (int)sim->mission_result,
                 (sim->mission_result == OW_MISSION_VICTORY) ? "true" : "false",
                 (int)sim->player.pos[0], (int)sim->player.pos[1], (int)sim->player.pos[2],
                 (unsigned)sim->total_triggers_fired,
                 hash);
        jb_puts(out_payload, tmp);
        return 0;
    }

    if (strcmp(tool_name, "send_input") == 0) {
        ow_sim_input sin;
        double mdx = 0.0, mdy = 0.0;
        int64_t act_i = 0;
        const char *v;

        if (srv->game == NULL || !ow_game_sim_const(srv->game)->loaded) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"no mission loaded\"}");
            return 0;
        }
        memset(&sin, 0, sizeof(sin));
        if (json_obj_get_double(args_json, "mouse_dx", &mdx)) sin.mouse_dx = (float)mdx;
        if (json_obj_get_double(args_json, "mouse_dy", &mdy)) sin.mouse_dy = (float)mdy;

        if (json_obj_get_int(args_json, "actions", &act_i)) {
            sin.actions |= (uint32_t)act_i;
        } else if ((v = json_obj_find(args_json, "actions")) != NULL && *v == '[') {
            const char *p = v + 1;
            while (*p != '\0' && *p != ']') {
                p = skip_ws(p);
                if (*p == ',') { p++; continue; }
                if (*p == '"') {
                    char aname[64];
                    if (decode_json_string(p, aname, sizeof(aname))) {
                        sin.actions |= action_name_to_bit(aname);
                    }
                    p = skip_json_string(p);
                } else {
                    p = skip_json_value(p);
                }
            }
        }

        if ((v = json_obj_find(args_json, "keys")) != NULL && *v == '[') {
            const char *p = v + 1;
            while (*p != '\0' && *p != ']') {
                p = skip_ws(p);
                if (*p == ',') { p++; continue; }
                if (*p == '"') {
                    char kname[64];
                    if (decode_json_string(p, kname, sizeof(kname))) {
                        sin.actions |= action_name_to_bit(kname);
                    }
                    p = skip_json_string(p);
                } else if (isdigit((unsigned char)*p)) {
                    char *endp = NULL;
                    unsigned long dik = strtoul(p, &endp, 0);
                    if (dik < 256u) {
                        sin.dik_keys[dik] = 0x80u;
                        sin.has_dik = 1;
                    }
                    p = (endp != p) ? endp : (p + 1);
                } else {
                    p = skip_json_value(p);
                }
            }
        }

        ow_game_set_input(srv->game, &sin);
        snprintf(tmp, sizeof(tmp),
                 "{\"ok\":true,\"actions\":%u,\"mouse_dx\":%.3f,\"mouse_dy\":%.3f}",
                 (unsigned)sin.actions, (double)sin.mouse_dx, (double)sin.mouse_dy);
        jb_puts(out_payload, tmp);
        return 0;
    }

    if (strcmp(tool_name, "read_state") == 0) {
        char *sbuf;
        size_t scap = 65536u;
        int n;
        if (srv->game == NULL || !ow_game_sim_const(srv->game)->loaded) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"no mission loaded\"}");
            return 0;
        }
        sbuf = (char *)malloc(scap);
        if (sbuf == NULL) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"oom\"}");
            return 0;
        }
        n = ow_sim_serialize_state_json(ow_game_sim_const(srv->game), sbuf, scap);
        if (n < 0) {
            free(sbuf);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"state serialization overflow\"}");
            return 0;
        }
        jb_putn(out_payload, sbuf, (size_t)n);
        free(sbuf);
        return 0;
    }

    if (strcmp(tool_name, "run_replay") == 0) {
        char *csv_arg;
        size_t csv_cap = 16384u;
        char game_dir[OW_PHASE3_PATH_CAP] = "";
        char mission_name[160] = "";
        char mission_file[OW_PHASE3_PATH_CAP] = "";
        int is_path = 0;
        int stop_on_end = 1;
        int64_t seed_i = -1;
        int64_t dt_i = (int64_t)OW_SIM_DEFAULT_DT_MS;
        ow_replay_script script;
        ow_replay_result res;
        uint32_t ti;

        csv_arg = (char *)calloc(1u, csv_cap);
        if (csv_arg == NULL) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"oom\"}");
            return 0;
        }
        if (!json_obj_get_string(args_json, "replay_csv", csv_arg, csv_cap) || csv_arg[0] == '\0') {
            free(csv_arg);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"replay_csv is required\"}");
            return 0;
        }
        (void)json_obj_get_bool(args_json, "is_path", &is_path);
        (void)json_obj_get_bool(args_json, "stop_on_end", &stop_on_end);
        (void)json_obj_get_string(args_json, "game_dir", game_dir, sizeof(game_dir));
        (void)json_obj_get_string(args_json, "mission_name", mission_name, sizeof(mission_name));
        (void)json_obj_get_string(args_json, "mission_file", mission_file, sizeof(mission_file));
        (void)json_obj_get_int(args_json, "seed", &seed_i);
        (void)json_obj_get_int(args_json, "dt_ms", &dt_i);

        /* Auto-detect file path if no newline and looks like a .csv path */
        if (!is_path && strchr(csv_arg, '\n') == NULL) {
            size_t len = strlen(csv_arg);
            if (len >= 4u && strcmp(csv_arg + len - 4u, ".csv") == 0) {
                is_path = 1;
            }
        }

        if (mission_name[0] != '\0' || mission_file[0] != '\0') {
            if (srv->game == NULL) {
                ow_game_config cfg;
                ow_game_config_defaults(&cfg);
                cfg.game_dir      = game_dir[0] ? game_dir : NULL;
                cfg.headless      = 1;
                cfg.offscreen     = 1;
                cfg.enable_audio  = 0;
                cfg.enable_input  = 0;
                cfg.renderer_name = "none";
                if (ow_game_create(&cfg, &srv->game) != 0) {
                    free(csv_arg);
                    *out_is_err = 1;
                    jb_puts(out_payload, "{\"error\":\"failed to create game instance\"}");
                    return 0;
                }
                srv->owns_game = 1;
            } else if (game_dir[0] != '\0') {
                (void)ow_game_mount_dir(srv->game, game_dir, NULL);
            }
            if (ow_game_load_mission(srv->game,
                                     mission_name[0] ? mission_name : NULL,
                                     mission_file[0] ? mission_file : NULL,
                                     (seed_i >= 0) ? (uint32_t)seed_i : 1u) != 0) {
                free(csv_arg);
                *out_is_err = 1;
                jb_puts(out_payload, "{\"error\":\"failed to load mission for replay\"}");
                return 0;
            }
        } else if (srv->game == NULL || !ow_game_sim_const(srv->game)->loaded) {
            free(csv_arg);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"no mission loaded\"}");
            return 0;
        } else if (seed_i >= 0) {
            ow_sim_reset(ow_game_sim(srv->game), (uint32_t)seed_i);
        } else {
            ow_sim_reset(ow_game_sim(srv->game), ow_game_sim_const(srv->game)->seed);
        }

        if ((is_path ? ow_replay_load_csv_file(csv_arg, &script)
                     : ow_replay_parse_csv(csv_arg, &script)) != 0) {
            free(csv_arg);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"failed to parse replay CSV\"}");
            return 0;
        }
        free(csv_arg);

        if (ow_replay_run(ow_game_sim(srv->game), &script, (uint32_t)dt_i, stop_on_end, &res) != 0) {
            ow_replay_free(&script);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"replay execution failed\"}");
            return 0;
        }
        ow_replay_free(&script);

        snprintf(tmp, sizeof(tmp),
                 "{\"ok\":true,\"frames_executed\":%lu,\"mission_result\":%d,\"victory\":%s,"
                 "\"fired_trigger_count\":%u,\"final_pos\":[%d,%d,%d],\"state_hash\":\"%s\",\"trajectory\":[",
                 (unsigned long)res.frames_executed,
                 (int)res.mission_result,
                 res.victory ? "true" : "false",
                 (unsigned)res.fired_trigger_count,
                 (int)res.final_pos[0], (int)res.final_pos[1], (int)res.final_pos[2],
                 res.state_hash);
        jb_puts(out_payload, tmp);
        for (ti = 0u; ti < res.trajectory_count; ti++) {
            const ow_replay_sample *sp = &res.trajectory[ti];
            if (ti > 0u) jb_puts(out_payload, ",");
            snprintf(tmp, sizeof(tmp),
                     "{\"tick\":%lu,\"pos\":[%d,%d,%d],\"yaw\":%.2f,\"result\":%d}",
                     (unsigned long)sp->tick,
                     (int)sp->pos[0], (int)sp->pos[1], (int)sp->pos[2],
                     (double)sp->yaw_deg, (int)sp->mission_result);
            jb_puts(out_payload, tmp);
        }
        jb_puts(out_payload, "]}");
        return 0;
    }

    if (strcmp(tool_name, "capture_frame") == 0) {
        char out_png[OW_PHASE3_PATH_CAP] = "";
        char vmode_str[32] = "";
        int32_t vmode = -1;
        int64_t w_i = 0, h_i = 0;
        ow_capture_receipt rec;

        if (srv->game == NULL || !ow_game_sim_const(srv->game)->loaded) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"no mission loaded\"}");
            return 0;
        }
        if (!json_obj_get_string(args_json, "out_png", out_png, sizeof(out_png)) || out_png[0] == '\0') {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"out_png is required\"}");
            return 0;
        }
        if (json_obj_get_string(args_json, "visual_mode", vmode_str, sizeof(vmode_str)) && vmode_str[0] != '\0') {
            if (ow_parse_visual_mode_str(vmode_str, &vmode) != 0) {
                *out_is_err = 1;
                jb_puts(out_payload, "{\"error\":\"invalid visual_mode\"}");
                return 0;
            }
        }
        (void)json_obj_get_int(args_json, "width", &w_i);
        (void)json_obj_get_int(args_json, "height", &h_i);

        if (ow_game_capture_frame(srv->game, out_png, vmode, (int32_t)w_i, (int32_t)h_i, &rec) != 0) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"capture_frame failed (renderer unavailable or write error)\"}");
            return 0;
        }
        jb_puts(out_payload, "{\"ok\":true,\"out_png\":");
        jb_put_json_str(out_payload, rec.out_png);
        snprintf(tmp, sizeof(tmp),
                 ",\"sha256\":\"%s\",\"width\":%d,\"height\":%d,\"visual_mode\":\"%s\","
                 "\"non_black_pct\":%.2f,\"mean_rgb\":[%.2f,%.2f,%.2f]}",
                 rec.sha256_hex,
                 (int)rec.width, (int)rec.height,
                 ow_visual_mode_name(rec.visual_mode),
                 (double)rec.non_black_pct,
                 rec.mean_rgb[0], rec.mean_rgb[1], rec.mean_rgb[2]);
        jb_puts(out_payload, tmp);
        return 0;
    }

    *out_is_err = 1;
    jb_puts(out_payload, "{\"error\":\"unknown tool\"}");
    return -1;
}

/* ---------------------------------------------------------------------------
 * Public MCP / JSON-RPC 2.0 Server API
 * --------------------------------------------------------------------------- */

ow_mcp_server *ow_mcp_server_create(ow_game *initial_game_opt)
{
    ow_mcp_server *srv = (ow_mcp_server *)calloc(1u, sizeof(ow_mcp_server));
    if (srv == NULL) return NULL;
    srv->game      = initial_game_opt;
    srv->owns_game = 0;
    return srv;
}

void ow_mcp_server_destroy(ow_mcp_server *srv)
{
    if (srv == NULL) return;
    if (srv->owns_game && srv->game != NULL) {
        ow_game_destroy(srv->game);
    }
    free(srv);
}

ow_game *ow_mcp_server_game(ow_mcp_server *srv)
{
    return (srv != NULL) ? srv->game : NULL;
}

int ow_mcp_server_handle_message(ow_mcp_server *srv, const char *req_json,
                                 char *out_resp, size_t out_cap)
{
    char method[128] = "";
    char cmd[128] = "";
    char id_raw[128] = "null";
    int has_id = 0;
    jbuf resp = { NULL, 0u, 0u, 0 };

    if (srv == NULL || req_json == NULL || out_resp == NULL || out_cap < 16u) {
        return -1;
    }
    out_resp[0] = '\0';

    /* Plain JSON control shortcut: {"cmd":"load_mission", ...} */
    if (!json_obj_get_string(req_json, "method", method, sizeof(method))) {
        if (json_obj_get_string(req_json, "cmd", cmd, sizeof(cmd))) {
            jbuf payload = { NULL, 0u, 0u, 0 };
            int is_err = 0;
            (void)exec_tool(srv, cmd, req_json, &payload, &is_err);
            if (!payload.oom && payload.data != NULL && payload.len < out_cap) {
                memcpy(out_resp, payload.data, payload.len + 1u);
                jb_free(&payload);
                return 1;
            }
            jb_free(&payload);
            return -1;
        }
        snprintf(out_resp, out_cap,
                 "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"invalid request\"}}");
        return 1;
    }

    has_id = json_obj_get_raw_id(req_json, id_raw, sizeof(id_raw));

    /* Notifications have no id and produce no reply */
    if (!has_id || strncmp(method, "notifications/", 14u) == 0) {
        if (strcmp(method, "notifications/initialized") == 0) {
            srv->initialized = 1;
        }
        return 0;
    }

    if (strcmp(method, "initialize") == 0) {
        srv->initialized = 1;
        jb_puts(&resp, "{\"jsonrpc\":\"2.0\",\"id\":");
        jb_puts(&resp, id_raw);
        jb_puts(&resp, ",\"result\":{\"protocolVersion\":\"2024-11-05\","
                       "\"capabilities\":{\"tools\":{\"listChanged\":false}},"
                       "\"serverInfo\":{\"name\":\"openoutwars-mcp\",\"version\":\"0.4.0\"}}}");
    } else if (strcmp(method, "ping") == 0) {
        jb_puts(&resp, "{\"jsonrpc\":\"2.0\",\"id\":");
        jb_puts(&resp, id_raw);
        jb_puts(&resp, ",\"result\":{}}");
    } else if (strcmp(method, "tools/list") == 0) {
        jb_puts(&resp, "{\"jsonrpc\":\"2.0\",\"id\":");
        jb_puts(&resp, id_raw);
        jb_puts(&resp, ",\"result\":");
        jb_puts(&resp, k_mcp_tools_list_json);
        jb_puts(&resp, "}");
    } else if (strcmp(method, "tools/call") == 0) {
        const char *params = json_obj_find(req_json, "params");
        char tool_name[128] = "";
        const char *arguments = NULL;
        jbuf payload = { NULL, 0u, 0u, 0 };
        int is_err = 0;

        if (params == NULL || *params != '{' ||
            !json_obj_get_string(params, "name", tool_name, sizeof(tool_name))) {
            jb_puts(&resp, "{\"jsonrpc\":\"2.0\",\"id\":");
            jb_puts(&resp, id_raw);
            jb_puts(&resp, ",\"error\":{\"code\":-32602,\"message\":\"missing params.name\"}}");
        } else {
            arguments = json_obj_find(params, "arguments");
            (void)exec_tool(srv, tool_name, arguments, &payload, &is_err);
            jb_puts(&resp, "{\"jsonrpc\":\"2.0\",\"id\":");
            jb_puts(&resp, id_raw);
            jb_puts(&resp, ",\"result\":{\"content\":[{\"type\":\"text\",\"text\":");
            jb_put_json_str(&resp, payload.data ? payload.data : "{}");
            jb_puts(&resp, "}],\"structuredContent\":");
            jb_puts(&resp, payload.data ? payload.data : "{}");
            jb_puts(&resp, ",\"isError\":");
            jb_puts(&resp, is_err ? "true" : "false");
            jb_puts(&resp, "}}");
            jb_free(&payload);
        }
    } else {
        jb_puts(&resp, "{\"jsonrpc\":\"2.0\",\"id\":");
        jb_puts(&resp, id_raw);
        jb_puts(&resp, ",\"error\":{\"code\":-32601,\"message\":\"method not found\"}}");
    }

    if (resp.oom || resp.data == NULL || resp.len >= out_cap) {
        jb_free(&resp);
        return -1;
    }
    memcpy(out_resp, resp.data, resp.len + 1u);
    jb_free(&resp);
    return 1;
}

int ow_mcp_server_run_stdio(ow_mcp_server *srv, FILE *in_fp, FILE *out_fp)
{
    char *line = NULL;
    char *resp = NULL;
    size_t line_cap = 65536u;
    size_t resp_cap = 131072u;

    if (srv == NULL || in_fp == NULL || out_fp == NULL) return -1;
    line = (char *)malloc(line_cap);
    resp = (char *)malloc(resp_cap);
    if (line == NULL || resp == NULL) {
        free(line);
        free(resp);
        return -1;
    }

    while (fgets(line, (int)line_cap, in_fp) != NULL) {
        int use_content_length = 0;
        const char *p = skip_ws(line);
        if (*p == '\0') continue;

        /* Detect Content-Length: N framed MCP/LSP message */
        if (strncmp(p, "Content-Length:", 15u) == 0 || strncmp(p, "content-length:", 15u) == 0) {
            size_t clen = (size_t)strtoul(p + 15u, NULL, 10);
            use_content_length = 1;
            /* Consume remaining headers until blank line */
            while (fgets(line, (int)line_cap, in_fp) != NULL) {
                if (line[0] == '\r' || line[0] == '\n') break;
            }
            if (clen == 0u || clen >= line_cap) continue;
            if (fread(line, 1u, clen, in_fp) != clen) break;
            line[clen] = '\0';
        }

        if (ow_mcp_server_handle_message(srv, line, resp, resp_cap) == 1) {
            if (use_content_length) {
                fprintf(out_fp, "Content-Length: %lu\r\n\r\n%s",
                        (unsigned long)strlen(resp), resp);
            } else {
                fprintf(out_fp, "%s\n", resp);
            }
            fflush(out_fp);
        }
    }

    free(line);
    free(resp);
    return 0;
}
