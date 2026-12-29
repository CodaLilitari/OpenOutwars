#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#endif

#include "standalone/ow_mcp_server.h"
#include "standalone/ow_trace_replay.h"
#include "renderer/ow_visual_mode.h"

#include "platform/ow_dik_map.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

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

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return 10 + (int)(c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (int)(c - 'A');
    return -1;
}

static int parse_hex4(const char *s, uint32_t *out)
{
    int a, b, c, d;
    if (s == NULL) return 0;
    a = hex_nibble(s[0]);
    if (a < 0) return 0;
    b = hex_nibble(s[1]);
    if (b < 0) return 0;
    c = hex_nibble(s[2]);
    if (c < 0) return 0;
    d = hex_nibble(s[3]);
    if (d < 0) return 0;
    *out = ((uint32_t)a << 12) | ((uint32_t)b << 8) | ((uint32_t)c << 4) | (uint32_t)d;
    return 1;
}

static void emit_utf8(uint32_t cp, char *out_buf, size_t *o, size_t out_cap)
{
    uint8_t tmp[4];
    size_t n = 0u, i;
    if (cp <= 0x7Fu) {
        tmp[n++] = (uint8_t)cp;
    } else if (cp <= 0x7FFu) {
        tmp[n++] = (uint8_t)(0xC0u | (cp >> 6));
        tmp[n++] = (uint8_t)(0x80u | (cp & 0x3Fu));
    } else if (cp <= 0xFFFFu) {
        tmp[n++] = (uint8_t)(0xE0u | (cp >> 12));
        tmp[n++] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        tmp[n++] = (uint8_t)(0x80u | (cp & 0x3Fu));
    } else if (cp <= 0x10FFFFu) {
        tmp[n++] = (uint8_t)(0xF0u | (cp >> 18));
        tmp[n++] = (uint8_t)(0x80u | ((cp >> 12) & 0x3Fu));
        tmp[n++] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        tmp[n++] = (uint8_t)(0x80u | (cp & 0x3Fu));
    }
    for (i = 0u; i < n; i++) {
        if (*o + 1u < out_cap) {
            out_buf[(*o)++] = (char)tmp[i];
        }
    }
}

/* Decode a JSON string literal starting at *p == '"' into out_buf (supports \uXXXX + UTF-16 surrogates). */
static int decode_json_string(const char *p, char *out_buf, size_t out_cap)
{
    size_t o = 0u;
    if (p == NULL || *p != '"' || out_buf == NULL || out_cap == 0u) return 0;
    p++;
    while (*p != '\0' && *p != '"') {
        if ((unsigned char)*p < 0x20u) {
            return 0; /* Unescaped control characters are invalid JSON */
        }
        if (*p == '\\') {
            p++;
            if (*p == '\0') return 0;
            if (*p == 'u') {
                uint32_t cp = 0u;
                p++;
                if (!parse_hex4(p, &cp) || cp == 0u) return 0;
                p += 4;
                /* Combine UTF-16 surrogate pair if present */
                if (cp >= 0xD800u && cp <= 0xDBFFu && p[0] == '\\' && p[1] == 'u') {
                    uint32_t low = 0u;
                    if (parse_hex4(p + 2, &low) && low >= 0xDC00u && low <= 0xDFFFu) {
                        cp = 0x10000u + ((cp - 0xD800u) << 10) + (low - 0xDC00u);
                        p += 6;
                    }
                }
                emit_utf8(cp, out_buf, &o, out_cap);
            } else {
                char ch;
                switch (*p) {
                case '"':  ch = '"'; break;
                case '\\': ch = '\\'; break;
                case '/':  ch = '/'; break;
                case 'n':  ch = '\n'; break;
                case 'r':  ch = '\r'; break;
                case 't':  ch = '\t'; break;
                case 'b':  ch = '\b'; break;
                case 'f':  ch = '\f'; break;
                default:   return 0;
                }
                p++;
                if (o + 1u < out_cap) {
                    out_buf[o++] = ch;
                }
            }
        } else {
            char ch = *p++;
            if (o + 1u < out_cap) {
                out_buf[o++] = ch;
            }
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

static int is_json_delim(char c)
{
    return c == '\0' || c == ',' || c == '}' || c == ']' ||
           c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* Validate & extract raw JSON token for "id" (strictly JSON string, finite number, or null).
 * Returns: 1 = valid id extracted, 0 = "id" key absent, -1 = "id" key present but invalid. */
static int json_obj_get_raw_id(const char *obj, char *out, size_t cap)
{
    const char *v = json_obj_find(obj, "id");
    const char *end;
    size_t len;

    if (v == NULL) return 0;
    if (cap < 8u) return -1;

    if (strncmp(v, "null", 4u) == 0 && is_json_delim(v[4])) {
        memcpy(out, "null", 5u);
        return 1;
    }

    if (*v == '"') {
        const char *q = v + 1;
        while (*q != '\0' && *q != '"') {
            if ((unsigned char)*q < 0x20u) return -1;
            if (*q == '\\') {
                q++;
                if (*q == '\0') return -1;
                if (*q == 'u') {
                    uint32_t dummy = 0u;
                    if (!parse_hex4(q + 1, &dummy) || dummy == 0u) return -1;
                    q += 5;
                    continue;
                }
                if (*q != '"' && *q != '\\' && *q != '/' && *q != 'b' &&
                    *q != 'f' && *q != 'n' && *q != 'r' && *q != 't') {
                    return -1;
                }
            }
            q++;
        }
        if (*q != '"' || !is_json_delim(q[1])) return -1;
        end = q + 1;
    } else if (*v == '-' || isdigit((unsigned char)*v)) {
        const char *q = v;
        if (*q == '-') q++;
        if (*q == '0') {
            q++;
            if (isdigit((unsigned char)*q)) return -1; /* no leading zeros in JSON */
        } else if (isdigit((unsigned char)*q)) {
            while (isdigit((unsigned char)*q)) q++;
        } else {
            return -1;
        }
        if (*q == '.') {
            q++;
            if (!isdigit((unsigned char)*q)) return -1;
            while (isdigit((unsigned char)*q)) q++;
        }
        if (*q == 'e' || *q == 'E') {
            q++;
            if (*q == '+' || *q == '-') q++;
            if (!isdigit((unsigned char)*q)) return -1;
            while (isdigit((unsigned char)*q)) q++;
        }
        if (!is_json_delim(*q)) return -1;
        end = q;
    } else {
        return -1;
    }

    len = (size_t)(end - v);
    if (len == 0u || len >= cap) return -1;
    memcpy(out, v, len);
    out[len] = '\0';
    return 1;
}

/* What the names of actions stand for. The first ten do what the original's keys do, on foot and
 * with his wings out. */
static const struct {
    const char *name;
    uint64_t    acts;
} ACTION_NAMES[] = {
    {"forward", OW_SIM_ACT_FORWARD | OW_SIM_ACT_NOSE_DOWN},
    {"back", OW_SIM_ACT_BACK | OW_SIM_ACT_NOSE_UP},
    {"turn_left", OW_SIM_ACT_TURN_LEFT | OW_SIM_ACT_BANK_LEFT},
    {"turn_right", OW_SIM_ACT_TURN_RIGHT | OW_SIM_ACT_BANK_RIGHT},
    {"strafe_left", OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_ROLL_LEFT},
    {"strafe_right", OW_SIM_ACT_STRAFE_RIGHT | OW_SIM_ACT_ROLL_RIGHT},
    {"UP", OW_SIM_ACT_FORWARD | OW_SIM_ACT_NOSE_DOWN},
    {"DOWN", OW_SIM_ACT_BACK | OW_SIM_ACT_NOSE_UP},
    {"LEFT", OW_SIM_ACT_TURN_LEFT | OW_SIM_ACT_BANK_LEFT},
    {"RIGHT", OW_SIM_ACT_TURN_RIGHT | OW_SIM_ACT_BANK_RIGHT},
    {"nose_down", OW_SIM_ACT_NOSE_DOWN},
    {"nose_up", OW_SIM_ACT_NOSE_UP},
    {"bank_left", OW_SIM_ACT_BANK_LEFT},
    {"bank_right", OW_SIM_ACT_BANK_RIGHT},
    {"roll_left", OW_SIM_ACT_ROLL_LEFT},
    {"roll_right", OW_SIM_ACT_ROLL_RIGHT},
    {"quick_turn", OW_SIM_ACT_QUICK_TURN},
    {"jump", OW_SIM_ACT_JUMP},
    {"crouch", OW_SIM_ACT_CROUCH},
    {"glider", OW_SIM_ACT_GLIDER},
    {"light", OW_SIM_ACT_LIGHT},
    {"fire", OW_SIM_ACT_FIRE_PRIMARY},
    {"fire_primary", OW_SIM_ACT_FIRE_PRIMARY},
    {"CTRL", OW_SIM_ACT_FIRE_PRIMARY},
    {"fire_secondary", OW_SIM_ACT_FIRE_SECONDARY},
    {"fire_weapon_1", OW_SIM_ACT_FIRE_WEAPON(0)},
    {"fire_weapon_2", OW_SIM_ACT_FIRE_WEAPON(1)},
    {"fire_weapon_3", OW_SIM_ACT_FIRE_WEAPON(2)},
    {"fire_weapon_4", OW_SIM_ACT_FIRE_WEAPON(3)},
    {"fire_weapon_5", OW_SIM_ACT_FIRE_WEAPON(4)},
    {"fire_weapon_6", OW_SIM_ACT_FIRE_WEAPON(5)},
    {"weapon_1", OW_SIM_ACT_WEAPON(0)},
    {"weapon_2", OW_SIM_ACT_WEAPON(1)},
    {"weapon_3", OW_SIM_ACT_WEAPON(2)},
    {"weapon_4", OW_SIM_ACT_WEAPON(3)},
    {"weapon_5", OW_SIM_ACT_WEAPON(4)},
    {"weapon_6", OW_SIM_ACT_WEAPON(5)},
    {"weapon_next", OW_SIM_ACT_WEAP_NEXT},
    {"weapon_prev", OW_SIM_ACT_WEAP_PREV},
    {"aim_up", OW_SIM_ACT_AIM_UP},
    {"aim_down", OW_SIM_ACT_AIM_DOWN},
    {"aim_left", OW_SIM_ACT_AIM_LEFT},
    {"aim_right", OW_SIM_ACT_AIM_RIGHT},
    {"aim_center", OW_SIM_ACT_AIM_CENTER},
    {"aim_only", OW_SIM_ACT_AIM_ONLY},
    {"aim_toggle", OW_SIM_ACT_AIM_TOGGLE},
    {"lock_target", OW_SIM_ACT_LOCK},
    {"unlock_target", OW_SIM_ACT_UNLOCK},
    {"camera", OW_SIM_ACT_CAMERA_TOGGLE},
    {"camera_toggle", OW_SIM_ACT_CAMERA_TOGGLE},
    {"remote_det", OW_SIM_ACT_REMOTE_DET},
    {"suit_next", OW_SIM_ACT_SUIT_NEXT},
    {"squad_menu", OW_SIM_ACT_SQUAD_MENU},
    {"squad_attack", OW_SIM_ACT_SQUAD_ATTACK},
    {"squad_hunt", OW_SIM_ACT_SQUAD_HUNT},
    {"squad_rejoin", OW_SIM_ACT_SQUAD_REJOIN},
    {"squad_hold", OW_SIM_ACT_SQUAD_HOLD},
    {"squad_withdraw", OW_SIM_ACT_SQUAD_WITHDRAW},
    {"squad_fire", OW_SIM_ACT_SQUAD_FIRE}
};

static uint64_t action_name_to_bit(const char *name)
{
    size_t k;
    for (k = 0u; k < sizeof ACTION_NAMES / sizeof ACTION_NAMES[0]; k++)
        if (strcmp(name, ACTION_NAMES[k].name) == 0) return ACTION_NAMES[k].acts;
    return 0u;
}

/* An action or a key by its name. A few are both. */
static void mcp_press(const char *name, int key_first, ow_sim_input *in, jbuf *unknown)
{
    const uint64_t acts = action_name_to_bit(name);
    const uint8_t dik   = ow_dik_from_name(name);
    if (acts != 0u && (dik == OW_DIK_NONE || !key_first)) {
        in->actions |= acts;
    } else if (dik != OW_DIK_NONE) {
        in->dik_keys[dik] = 0x80u;
        in->has_dik       = 1;
    } else {
        jb_puts(unknown, unknown->len != 0u ? "," : "");
        jb_put_json_str(unknown, name);
    }
}

/* How far a mouse has gone, in whole counts */
static int32_t mcp_counts(double moved)
{
    return moved >= -1.0e6 && moved <= 1.0e6 ? (int32_t)lround(moved) : 0;
}

/* ---------------------------------------------------------------------------
 * Tool Schemas (Draft 2020-12)
 * --------------------------------------------------------------------------- */

static const char *const k_mcp_tools_prefix =
    "{\"tools\":["
    "{\"name\":\"load_mission\","
    "\"description\":\"Mount an Outwars game directory (read-only) and load a mission (.MIS + .DPC/.TPC/.GPC/.RPC) deterministically.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{"
    "\"game_dir\":{\"type\":\"string\",\"description\":\"Read-only path to Outwars installation directory\"},"
    "\"mission_name\":{\"type\":\"string\",\"description\":\"Mission stem or relative path (e.g. Mik01, Rag01, Anub03, abyss)\"},"
    "\"mission_file\":{\"type\":\"string\",\"description\":\"Optional explicit path to an external/fan-made .mis file\"},"
    "\"detail\":{\"type\":\"string\",\"enum\":[\"low\",\"medium\",\"high\"],"
    "\"default\":\"high\",\"description\":\"Select before stepping. Detail changes picture RNG consumption.\"},"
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
    "\"mouse_dx\":{\"type\":\"number\",\"default\":0,\"description\":\"Counts of the mouse to the right in the next frame. On foot 5.7 of them turn the player one degree\"},"
    "\"mouse_dy\":{\"type\":\"number\",\"default\":0,\"description\":\"Counts towards the player. On foot 11.4 of them aim one degree lower; with the wings out they raise the nose\"},"
    "\"actions\":{\"type\":[\"integer\",\"array\"],\"description\":\"Action bitmask or list of action names (forward, back, strafe_left, strafe_right, turn_left, turn_right, quick_turn, jump, crouch (he walks); aim_up, aim_down, aim_left, aim_right, aim_center, aim_only, aim_toggle; fire, fire_weapon_1 to fire_weapon_6, weapon_1 to weapon_6, weapon_next, weapon_prev, remote_det, lock_target, unlock_target; glider, light, nose_up, nose_down, bank_left, bank_right, roll_left, roll_right; camera (the next view), suit_next, and for the squad squad_attack (his target), squad_hunt, squad_rejoin, squad_hold, squad_withdraw, squad_fire (cease fire, then fire at will), squad_menu)\"}"
    "}}},"

    "{\"name\":\"read_state\","
    "\"description\":\"Read tick, seed, current RNG state, player, lantern, target and squad, result, unit types, order indices, materialization, flags, counters, triggers and state hash.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\",\"properties\":{}}},";

static const char *const k_replay_and_capture =
    "{\"name\":\"run_replay\","
    "\"description\":\"Execute a deterministic CSV input replay script (inline CSV text or .csv file path) and return state hash, trajectory, and victory status.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{"
    "\"detail\":{\"type\":\"string\",\"enum\":[\"low\",\"medium\",\"high\"],"
    "\"description\":\"Default to the active detail setting, initially high.\"},"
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
    "\"description\":\"Save a PNG and return its SHA-256. Use classic_sw at 640 by 480 after stepping for the CPU scene and cockpit.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{"
    "\"out_png\":{\"type\":\"string\",\"description\":\"Destination PNG path (must stay outside git tree)\"},"
    "\"visual_mode\":{\"type\":\"string\",\"enum\":[\"classic_sw\",\"classic_d3d\",\"enhanced\"],\"default\":\"classic_d3d\"},"
    "\"width\":{\"type\":\"integer\",\"default\":0},"
    "\"height\":{\"type\":\"integer\",\"default\":0}"
    "},\"required\":[\"out_png\"]}}"
    ",";

/* Split the tool list to keep individual C string literals under 4095 bytes. */
static const char *const k_trace_tool_and_end =
    "{\"name\":\"compare_trace\","
    "\"description\":\"Compare an OWTR recording in a separate headless simulation. Returns the CLI report, synchronized tick count and RNG comparison coverage. A mismatch is a successful comparison.\","
    "\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\","
    "\"properties\":{\"game_dir\":{\"type\":\"string\",\"minLength\":1,\"description\":\"Read-only game directory\"},"
    "\"trace_path\":{\"type\":\"string\",\"minLength\":1,\"description\":\"Local OWTR file. The header selects the mission.\"},"
    "\"detail\":{\"type\":\"string\",\"enum\":[\"low\",\"medium\",\"high\"],"
    "\"default\":\"high\",\"description\":\"Use the recording's detail setting in an isolated game.\"},"
    "\"continuous\":{\"type\":\"boolean\",\"default\":false,\"description\":\"Use only the first tick's random state. Always compare subsequent starts.\"}},"
    "\"required\":[\"game_dir\",\"trace_path\"]}}]}";

/* ---------------------------------------------------------------------------
 * Path Sandboxing & String Helpers
 * --------------------------------------------------------------------------- */

static int ci_eq_n(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0u; i < n; i++) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
    }
    return 1;
}

static void normalize_slashes(const char *in, char *out, size_t cap)
{
    size_t i = 0u;
    if (in == NULL || out == NULL || cap == 0u) return;
    while (in[i] != '\0' && i + 1u < cap) {
        out[i] = (in[i] == '\\') ? '/' : in[i];
        i++;
    }
    out[i] = '\0';
    while (i > 1u && out[i - 1u] == '/') {
        /* Preserve drive root like "C:/" */
        if (i == 3u && out[1] == ':') break;
        out[--i] = '\0';
    }
}

static int path_is_within(const char *candidate, const char *root)
{
    char c_norm[2048], r_norm[2048];
    size_t clen, rlen;
    if (candidate == NULL || root == NULL || root[0] == '\0') return 0;
    normalize_slashes(candidate, c_norm, sizeof(c_norm));
    normalize_slashes(root, r_norm, sizeof(r_norm));
    clen = strlen(c_norm);
    rlen = strlen(r_norm);
    if (rlen == 0u || clen < rlen) return 0;
#if defined(_WIN32)
    if (!ci_eq_n(c_norm, r_norm, rlen)) return 0;
#else
    if (memcmp(c_norm, r_norm, rlen) != 0) return 0;
#endif
    if (clen == rlen) return 1;
    if (r_norm[rlen - 1u] == '/') return 1;
    return c_norm[rlen] == '/';
}

static int path_has_forbidden_segment(const char *path)
{
    const char *p = path;
    while (*p != '\0') {
        const char *start;
        size_t len;
        while (*p == '/' || *p == '\\') p++;
        if (*p == '\0') break;
        start = p;
        while (*p != '\0' && *p != '/' && *p != '\\') p++;
        len = (size_t)(p - start);
        if (len == 2u && start[0] == '.' && start[1] == '.') return 1;
        if (len == 4u && ci_eq_n(start, ".git", 4u)) return 1;
    }
    return 0;
}

static int resolve_existing_dir(const char *dir, char *out, size_t cap)
{
#if defined(_WIN32)
    char tmp[1024];
    if (_fullpath(tmp, dir, sizeof(tmp)) == NULL) return 0;
    normalize_slashes(tmp, out, cap);
    return 1;
#else
    char tmp[PATH_MAX];
    if (realpath(dir, tmp) == NULL) return 0;
    normalize_slashes(tmp, out, cap);
    return 1;
#endif
}

static int path_is_symlink_or_reparse(const char *path)
{
    if (path == NULL || path[0] == '\0') return 0;
#if defined(_WIN32)
    {
        DWORD attrs = GetFileAttributesA(path);
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) {
            return 1;
        }
    }
    return 0;
#else
    {
        struct stat st;
        if (lstat(path, &st) == 0 && S_ISLNK(st.st_mode)) {
            return 1;
        }
    }
    return 0;
#endif
}

static int is_dos_reserved_stem(const char *filename)
{
    static const char *const k_reserved[] = {
        "CON", "PRN", "AUX", "NUL",
        "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
        "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
    };
    const char *dot;
    size_t stem_len;
    size_t i;

    if (filename == NULL || filename[0] == '\0') return 1;
    dot = strchr(filename, '.');
    stem_len = (dot != NULL) ? (size_t)(dot - filename) : strlen(filename);
    while (stem_len > 0u && filename[stem_len - 1u] == ' ') {
        stem_len--;
    }
    if (stem_len == 0u) return 1;
    for (i = 0u; i < sizeof(k_reserved) / sizeof(k_reserved[0]); i++) {
        size_t rlen = strlen(k_reserved[i]);
        if (stem_len == rlen && ci_eq_n(filename, k_reserved[i], rlen)) {
            return 1;
        }
    }
    return 0;
}

static int path_is_regular_file_nonblock(const char *path)
{
    if (path == NULL || path[0] == '\0') return 0;
#if defined(_WIN32)
    {
        HANDLE h = CreateFileA(path, GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD ft;
        if (h == INVALID_HANDLE_VALUE) return 0;
        ft = GetFileType(h);
        CloseHandle(h);
        return (ft == FILE_TYPE_DISK) ? 1 : 0;
    }
#else
    {
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        struct stat st;
        int ok = 0;
        if (fd < 0) return 0;
        if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
            ok = 1;
        }
        close(fd);
        return ok;
    }
#endif
}

static int path_is_inside_git_worktree(const char *resolved_dir)
{
    char cur[2048];
    char probe[2064];

    if (resolved_dir == NULL || resolved_dir[0] == '\0') return 1;
    normalize_slashes(resolved_dir, cur, sizeof(cur));
    if (cur[0] == '\0') return 1;

    for (;;) {
        size_t clen = strlen(cur);
        char *slash;
        if (clen > 0u && cur[clen - 1u] == '/') {
            snprintf(probe, sizeof(probe), "%s.git", cur);
        } else {
            snprintf(probe, sizeof(probe), "%s/.git", cur);
        }
#if defined(_WIN32)
        if (GetFileAttributesA(probe) != INVALID_FILE_ATTRIBUTES) {
            return 1;
        }
#else
        {
            struct stat st;
            if (lstat(probe, &st) == 0) {
                return 1;
            }
        }
#endif
        if (clen <= 1u) break;
        if (clen == 3u && cur[1] == ':' && cur[2] == '/') break;
        slash = strrchr(cur, '/');
        if (slash == NULL) break;
        if (slash == cur) {
            cur[1] = '\0';
        } else if (slash == cur + 2 && cur[1] == ':') {
            cur[3] = '\0';
        } else {
            *slash = '\0';
        }
    }
    return 0;
}

static int resolve_default_capture_dir(char *out, size_t cap)
{
    char raw_dir[1024];
#if defined(_WIN32)
    char tmp_base[512];
    DWORD n = GetTempPathA((DWORD)sizeof(tmp_base), tmp_base);
    DWORD attrs;
    if (n == 0u || n >= sizeof(tmp_base)) return 0;
    snprintf(raw_dir, sizeof(raw_dir), "%sopenoutwars-mcp-captures", tmp_base);
    (void)_mkdir(raw_dir);
    attrs = GetFileAttributesA(raw_dir);
    if (attrs == INVALID_FILE_ATTRIBUTES ||
        (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0u ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) {
        return 0;
    }
#else
    const char *tmp_base = getenv("TMPDIR");
    struct stat st;
    uid_t my_uid = geteuid();
    size_t tlen;
    int n;
    if (tmp_base == NULL || tmp_base[0] == '\0') {
        tmp_base = "/tmp";
    }
    tlen = strlen(tmp_base);
    while (tlen > 1u && tmp_base[tlen - 1u] == '/') {
        tlen--;
    }
    if (tlen >= sizeof(raw_dir)) {
        return 0;
    }
    n = snprintf(raw_dir, sizeof(raw_dir), "%.*s%sopenoutwars-mcp-captures-%lu",
                 (int)tlen, tmp_base,
                 (tlen == 1u && tmp_base[0] == '/') ? "" : "/",
                 (unsigned long)my_uid);
    if (n < 0 || (size_t)n >= sizeof(raw_dir)) {
        return 0;
    }
    if (mkdir(raw_dir, 0700) != 0 && errno != EEXIST) {
        return 0;
    }
    if (lstat(raw_dir, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode) ||
        st.st_uid != my_uid || (st.st_mode & 0077) != 0) {
        return 0;
    }
    if (!resolve_existing_dir(raw_dir, out, cap)) {
        return 0;
    }
    if (lstat(out, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode) ||
        st.st_uid != my_uid || (st.st_mode & 0077) != 0) {
        return 0;
    }
    return 1;
#endif
#if defined(_WIN32)
    return resolve_existing_dir(raw_dir, out, cap);
#endif
}

static int validate_capture_png_path(const char *out_png, const char *game_dir,
                                     char *out_resolved, size_t out_resolved_cap,
                                     char *err_msg, size_t err_cap)
{
    const char *cap_dir = getenv("OW_CAPTURE_DIR");
    const char *p;
    const char *last_sep = NULL;
    size_t len;
    char parent[OW_PHASE3_PATH_CAP];
    char resolved_parent[1024];
    char resolved_target[2048];
    char resolved_sandbox[1024];
    const char *base_name;

    if (out_resolved != NULL && out_resolved_cap > 0u) {
        out_resolved[0] = '\0';
    }
    if (out_png == NULL || out_png[0] == '\0') {
        snprintf(err_msg, err_cap, "out_png is required");
        return -1;
    }
    len = strlen(out_png);
    if (len >= OW_PHASE3_PATH_CAP) {
        snprintf(err_msg, err_cap, "out_png path too long");
        return -1;
    }
    for (p = out_png; *p != '\0'; p++) {
        if ((unsigned char)*p < 0x20u || (unsigned char)*p == 0x7Fu) {
            snprintf(err_msg, err_cap, "out_png contains control characters");
            return -1;
        }
        if (*p == '/' || *p == '\\') {
            last_sep = p;
        }
    }
    if (len < 4u || !ci_eq_n(out_png + len - 4u, ".png", 4u)) {
        snprintf(err_msg, err_cap, "out_png must end with .png");
        return -1;
    }
    if (path_has_forbidden_segment(out_png)) {
        snprintf(err_msg, err_cap, "out_png contains forbidden path component (.. or .git)");
        return -1;
    }

    if (last_sep != NULL) {
        size_t plen = (size_t)(last_sep - out_png);
        base_name = last_sep + 1;
        if (plen == 0u) {
            snprintf(parent, sizeof(parent), "/");
        } else if (plen == 2u && out_png[1] == ':') {
            snprintf(parent, sizeof(parent), "%c:/", out_png[0]);
        } else {
            if (plen >= sizeof(parent)) plen = sizeof(parent) - 1u;
            memcpy(parent, out_png, plen);
            parent[plen] = '\0';
        }
    } else {
        snprintf(parent, sizeof(parent), ".");
        base_name = out_png;
    }

    if (base_name[0] == '\0' || strcmp(base_name, ".") == 0 || strcmp(base_name, "..") == 0 ||
        is_dos_reserved_stem(base_name)) {
        snprintf(err_msg, err_cap, "invalid out_png filename");
        return -1;
    }

    if (!resolve_existing_dir(parent, resolved_parent, sizeof(resolved_parent))) {
        snprintf(err_msg, err_cap, "out_png parent directory does not exist");
        return -1;
    }
    {
        size_t rp_len = strlen(resolved_parent);
        if (rp_len > 0u && resolved_parent[rp_len - 1u] == '/') {
            snprintf(resolved_target, sizeof(resolved_target), "%s%s", resolved_parent, base_name);
        } else {
            snprintf(resolved_target, sizeof(resolved_target), "%s/%s", resolved_parent, base_name);
        }
    }

    /* Reject dangling or existing symlinks / reparse points outright */
    if (path_is_symlink_or_reparse(out_png) || path_is_symlink_or_reparse(resolved_target)) {
        snprintf(err_msg, err_cap, "out_png cannot be a symlink");
        return -1;
    }

    if (path_has_forbidden_segment(resolved_target)) {
        snprintf(err_msg, err_cap, "resolved out_png targets forbidden .git path");
        return -1;
    }

    /* Block writes anywhere inside ANY git repository or worktree */
    if (path_is_inside_git_worktree(resolved_parent)) {
        snprintf(err_msg, err_cap, "out_png cannot write inside a git worktree");
        return -1;
    }

    /* If the file itself already exists, resolve its real target and re-check extension & path */
    {
        char resolved_existing[1024];
        if (resolve_existing_dir(out_png, resolved_existing, sizeof(resolved_existing))) {
            if (path_has_forbidden_segment(resolved_existing)) {
                snprintf(err_msg, err_cap, "resolved out_png target is forbidden");
                return -1;
            }
            snprintf(resolved_target, sizeof(resolved_target), "%s", resolved_existing);
        }
    }
    {
        size_t rt_len = strlen(resolved_target);
        if (rt_len < 4u || !ci_eq_n(resolved_target + rt_len - 4u, ".png", 4u)) {
            snprintf(err_msg, err_cap, "resolved out_png target must end with .png");
            return -1;
        }
    }

    if (game_dir != NULL && game_dir[0] != '\0') {
        char resolved_game[1024];
        const char *gcheck = resolve_existing_dir(game_dir, resolved_game, sizeof(resolved_game))
                           ? resolved_game : game_dir;
        if (path_is_within(resolved_target, gcheck)) {
            snprintf(err_msg, err_cap, "out_png cannot write inside read-only game_dir");
            return -1;
        }
    }

    /* Enforce sandbox directory: OW_CAPTURE_DIR when set, or dedicated temp sandbox by default */
    if (cap_dir != NULL && cap_dir[0] != '\0') {
        if (!resolve_existing_dir(cap_dir, resolved_sandbox, sizeof(resolved_sandbox))) {
            snprintf(err_msg, err_cap, "OW_CAPTURE_DIR does not exist");
            return -1;
        }
        if (!path_is_within(resolved_target, resolved_sandbox)) {
            snprintf(err_msg, err_cap, "out_png must stay inside OW_CAPTURE_DIR");
            return -1;
        }
    } else {
        if (!resolve_default_capture_dir(resolved_sandbox, sizeof(resolved_sandbox))) {
            snprintf(err_msg, err_cap, "failed to initialize default capture sandbox directory");
            return -1;
        }
        if (!path_is_within(resolved_target, resolved_sandbox)) {
            snprintf(err_msg, err_cap, "out_png must stay inside default capture sandbox (or set OW_CAPTURE_DIR)");
            return -1;
        }
    }

    if (out_resolved != NULL && out_resolved_cap > 0u) {
        size_t rlen = strlen(resolved_target);
        if (rlen >= out_resolved_cap) {
            snprintf(err_msg, err_cap, "resolved out_png path too long");
            return -1;
        }
        memcpy(out_resolved, resolved_target, rlen + 1u);
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Tool Execution Core
 * --------------------------------------------------------------------------- */

/* Reuse the zero-tolerance CLI comparator. Never reset or advance the
 * server's game, consume its queued input, or write a trace dump.
 * chosen: the call has named the detail. Otherwise the recording may. */
static int compare_trace(const char *args, int32_t detail, int chosen, jbuf *out, int *is_err)
{
    char dir[OW_PHASE3_PATH_CAP], path[OW_PHASE3_PATH_CAP];
    char report[4096], counts[192];
    ow_trace_file tf = {0};
    ow_trace_diff_opts opts;
    ow_trace_diff_report result;
    ow_game_config cfg;
    ow_game *game = NULL;
    const char *error = NULL;
    uint32_t i, ends = 0, next = 0;
    int continuous = 0;

    if (!json_obj_get_string(args, "game_dir", dir, sizeof dir) || !dir[0] ||
        !json_obj_get_string(args, "trace_path", path, sizeof path) || !path[0]) {
        error = "game_dir and trace_path are required";
        goto done;
    }
    {
        const char *value = json_obj_find(args, "continuous");
        if (value != NULL) {
            if (strncmp(value, "true", 4u) == 0 && is_json_delim(value[4])) continuous = 1;
            else if (strncmp(value, "false", 5u) != 0 || !is_json_delim(value[5])) {
                error = "continuous must be a boolean";
                goto done;
            }
        }
    }
    if (!path_is_regular_file_nonblock(path) || ow_trace_load_file(path, &tf) != 0) {
        error = "cannot read a valid OWTR recording";
        goto done;
    }
    if (!chosen && tf.has_detail) detail = tf.detail;
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.detail_level = detail;
    cfg.headless = 1;
    cfg.enable_audio = 0;
    cfg.enable_input = 0;
    cfg.renderer_name = "none";
    if (ow_game_create(&cfg, &game) != 0 ||
        ow_game_load_mission(game, tf.mission, NULL, 1u) != 0) {
        error = "cannot mount game_dir or load the recorded mission";
        goto done;
    }
    ow_trace_diff_opts_defaults(&opts);
    opts.continuous = continuous;
    if (ow_trace_replay_diff(ow_game_sim(game), &tf, &opts, &result) != 0 ||
        ow_trace_format_report_json(&tf, &result, report, sizeof report) < 0) {
        error = "trace comparison failed";
        goto done;
    }
    /* The comparator prefers an explicit e= over the following r=. */
    for (i = 0; i < result.ticks_compared; ++i) {
        const ow_trace_frame *fr = &tf.frames[i];
        if (fr->has_rng_end) ++ends;
        else if (fr->has_rng && i + 1u < tf.frame_count && tf.frames[i + 1u].has_rng) ++next;
    }
    snprintf(counts, sizeof counts,
             "{\"detail\":\"%s\",\"rng_coverage\":{\"synchronized_ticks\":%u,\"recorded_ends\":%u,"
             "\"next_starts\":%u},\"report\":", ow_detail_level_name(detail),
             (unsigned)result.synchronized_ticks, (unsigned)ends, (unsigned)next);
    jb_puts(out, counts);
    jb_puts(out, report);
    jb_puts(out, "}");
done:
    ow_game_destroy(game);
    ow_trace_file_free(&tf);
    if (error) {
        *is_err = 1;
        jb_puts(out, "{\"error\":");
        jb_put_json_str(out, error);
        jb_puts(out, "}");
    }
    return 0;
}

static int exec_tool(ow_mcp_server *srv, const char *tool_name,
                     const char *args_json, jbuf *out_payload, int *out_is_err)
{
    char tmp[512];
    int32_t detail = (int32_t)OW_DETAIL_HIGH;
    *out_is_err = 0;

    if (args_json == NULL || *skip_ws(args_json) != '{') {
        args_json = "{}";
    }

    /* Detail affects the simulation's draw order before it affects pixels.
     * Select it at the start of a play, never as a capture-only override. */
    if (strcmp(tool_name, "load_mission") == 0 || strcmp(tool_name, "run_replay") == 0 ||
        strcmp(tool_name, "compare_trace") == 0) {
        if (json_obj_find(args_json, "detail") != NULL) {
            char name[16];
            if (!json_obj_get_string(args_json, "detail", name, sizeof name) ||
                ow_parse_detail_level_str(name, &detail) != 0 ||
                strcmp(name, ow_detail_level_name(detail)) != 0) {
                *out_is_err = 1;
                jb_puts(out_payload, "{\"error\":\"detail must be low, medium or high\"}");
                return 0;
            }
        } else if (strcmp(tool_name, "run_replay") == 0 && srv->game != NULL) {
            detail = ow_game_get_detail_level(srv->game);
        }
    }
    if (strcmp(tool_name, "compare_trace") == 0)
        return compare_trace(args_json, detail, json_obj_find(args_json, "detail") != NULL, out_payload, out_is_err);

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
        /* Stdio MCP mode always forces headless=1 so tool calls never spawn
         * an unresponsive interactive GUI window without a UI event pump. */
        headless = 1;

        if (mission_name[0] == '\0' && mission_file[0] == '\0') {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"mission_name or mission_file is required\"}");
            return 0;
        }
        if (mission_file[0] != '\0' && !path_is_regular_file_nonblock(mission_file)) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"mission_file must be a readable regular file\"}");
            return 0;
        }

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

        (void)ow_game_set_detail_level(srv->game, detail);
        {
            const ow_sim *sim = ow_game_sim_const(srv->game);
            char hash[OW_SHA256_HEX_SIZE];
            ow_sim_compute_state_hash(sim, hash);
            jb_puts(out_payload, "{\"ok\":true,\"mission\":");
            jb_put_json_str(out_payload, sim->mission_name);
            jb_puts(out_payload, ",\"environment\":");
            jb_put_json_str(out_payload, sim->mission.environment_file);
            snprintf(tmp, sizeof(tmp),
                     ",\"detail\":\"%s\",\"seed\":%u,\"headless\":%s,\"units\":%u,\"nav_points\":%u,"
                     "\"triggers\":%u,\"actions\":%u,\"heightfields\":%u,\"dpc_tris\":%u,"
                     "\"player_pos\":[%d,%d,%d],\"state_hash\":\"%s\"}",
                     ow_detail_level_name(detail), (unsigned)sim->seed,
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
        jbuf unknown = {0};

        if (srv->game == NULL || !ow_game_sim_const(srv->game)->loaded) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"no mission loaded\"}");
            return 0;
        }
        memset(&sin, 0, sizeof(sin));
        if (json_obj_get_double(args_json, "mouse_dx", &mdx)) sin.mouse_dx = mcp_counts(mdx);
        if (json_obj_get_double(args_json, "mouse_dy", &mdy)) sin.mouse_dy = mcp_counts(mdy);

        if (json_obj_get_int(args_json, "actions", &act_i)) {
            sin.actions |= (uint64_t)act_i;
        } else if ((v = json_obj_find(args_json, "actions")) != NULL && *v == '[') {
            const char *p = v + 1;
            while (*p != '\0' && *p != ']') {
                p = skip_ws(p);
                if (*p == ',') { p++; continue; }
                if (*p == '"') {
                    char aname[64];
                    if (decode_json_string(p, aname, sizeof(aname))) mcp_press(aname, 0, &sin, &unknown);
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
                    if (decode_json_string(p, kname, sizeof(kname))) mcp_press(kname, 1, &sin, &unknown);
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
                 "{\"ok\":true,\"actions\":%" PRIu64 ",\"mouse_dx\":%d,\"mouse_dy\":%d",
                 ow_sim_resolve_actions(&sin), (int)sin.mouse_dx, (int)sin.mouse_dy);
        jb_puts(out_payload, tmp);
        if (unknown.len != 0u) { /* whoever has asked for something that there is not is told so */
            jb_puts(out_payload, ",\"unknown\":[");
            jb_puts(out_payload, unknown.data);
            jb_puts(out_payload, "]");
        }
        jb_puts(out_payload, "}");
        jb_free(&unknown);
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

        if (mission_file[0] != '\0' && !path_is_regular_file_nonblock(mission_file)) {
            free(csv_arg);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"mission_file must be a readable regular file\"}");
            return 0;
        }
        if (is_path && !path_is_regular_file_nonblock(csv_arg)) {
            free(csv_arg);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"replay_csv path must be a readable regular file\"}");
            return 0;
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

        if (script.total_frames > OW_REPLAY_MCP_MAX_FRAMES) {
            ow_replay_free(&script);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"replay exceeds maximum frame limit (100000)\"}");
            return 0;
        }

        (void)ow_game_set_detail_level(srv->game, detail);
        if (ow_replay_run(ow_game_sim(srv->game), &script, (uint32_t)dt_i, stop_on_end, &res) != 0) {
            ow_replay_free(&script);
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"replay execution failed\"}");
            return 0;
        }
        ow_replay_free(&script);

        snprintf(tmp, sizeof(tmp),
                 "{\"ok\":true,\"detail\":\"%s\",\"frames_executed\":%" PRIu64 ",\"mission_result\":%d,\"victory\":%s,"
                 "\"fired_trigger_count\":%u,\"final_pos\":[%d,%d,%d],\"state_hash\":\"%s\",\"trajectory\":[",
                 ow_detail_level_name(detail), res.frames_executed,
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
                     "{\"tick\":%" PRIu64 ",\"pos\":[%d,%d,%d],\"yaw\":%.2f,\"result\":%d}",
                     sp->tick,
                     (int)sp->pos[0], (int)sp->pos[1], (int)sp->pos[2],
                     (double)sp->yaw_deg, (int)sp->mission_result);
            jb_puts(out_payload, tmp);
        }
        jb_puts(out_payload, "]}");
        return 0;
    }

    if (strcmp(tool_name, "capture_frame") == 0) {
        char out_png[OW_PHASE3_PATH_CAP] = "";
        char resolved_png[2048] = "";
        char vmode_str[32] = "";
        char path_err[256] = "";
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
        if (validate_capture_png_path(out_png, ow_game_game_dir(srv->game),
                                      resolved_png, sizeof(resolved_png),
                                      path_err, sizeof(path_err)) != 0) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":");
            jb_put_json_str(out_payload, path_err);
            jb_puts(out_payload, "}");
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
        if (w_i < 0 || h_i < 0 ||
            (w_i > 0 && (w_i < 320 || w_i > 4096)) ||
            (h_i > 0 && (h_i < 320 || h_i > 4096))) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"invalid capture dimensions (expected 0 or 320..4096)\"}");
            return 0;
        }

        if (ow_game_capture_frame(srv->game, resolved_png, vmode, (int32_t)w_i, (int32_t)h_i, &rec) != 0) {
            *out_is_err = 1;
            jb_puts(out_payload, "{\"error\":\"capture_frame failed (renderer unavailable or write error)\"}");
            return 0;
        }
        jb_puts(out_payload, "{\"ok\":true,\"out_png\":");
        jb_put_json_str(out_payload, rec.out_png);
        jb_puts(out_payload, ",\"backend\":");
        jb_put_json_str(out_payload, rec.backend);
        jb_puts(out_payload, ",\"driver\":");
        jb_put_json_str(out_payload, rec.driver);
        snprintf(tmp, sizeof(tmp),
                 ",\"sha256\":\"%s\",\"width\":%d,\"height\":%d,\"visual_mode\":\"%s\","
                 "\"detail\":\"%s\",\"non_black_pct\":%.2f,\"mean_rgb\":[%.2f,%.2f,%.2f],\"collected_faces\":%u}",
                 rec.sha256_hex,
                 (int)rec.width, (int)rec.height,
                 ow_visual_mode_name(rec.visual_mode),
                 ow_detail_level_name(ow_game_get_detail_level(srv->game)),
                 (double)rec.non_black_pct,
                 rec.mean_rgb[0], rec.mean_rgb[1], rec.mean_rgb[2], (unsigned)rec.collected_faces);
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
    if (has_id < 0) {
        snprintf(out_resp, out_cap,
                 "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"invalid request id\"}}");
        return 1;
    }

    /* Notifications have no id and produce no reply */
    if (has_id == 0 || strncmp(method, "notifications/", 14u) == 0) {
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
        jb_puts(&resp, k_mcp_tools_prefix);
        jb_puts(&resp, k_replay_and_capture);
        jb_puts(&resp, k_trace_tool_and_end);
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

static int is_http_header_line(const char *p)
{
    const char *q = p;
    if (p == NULL || !isalpha((unsigned char)*q)) return 0;
    while (*q != '\0' && (isalnum((unsigned char)*q) || *q == '-' || *q == '_')) {
        q++;
    }
    return (*q == ':') ? 1 : 0;
}

static void drain_bytes(FILE *fp, uint64_t count)
{
    char scratch[4096];
    while (count > 0u) {
        size_t chunk = (count > sizeof(scratch)) ? sizeof(scratch) : (size_t)count;
        size_t got = fread(scratch, 1u, chunk, fp);
        if (got == 0u) break;
        count -= (uint64_t)got;
    }
}

static void emit_framed_or_line(FILE *out_fp, int framed, const char *payload)
{
    if (framed) {
        fprintf(out_fp, "Content-Length: %lu\r\n\r\n%s",
                (unsigned long)strlen(payload), payload);
    } else {
        fprintf(out_fp, "%s\n", payload);
    }
    fflush(out_fp);
}

int ow_mcp_server_run_stdio(ow_mcp_server *srv, FILE *in_fp, FILE *out_fp)
{
    char *line = NULL;
    char *resp = NULL;
    size_t line_cap = 65536u;
    size_t resp_cap = 131072u;

    if (srv == NULL || in_fp == NULL || out_fp == NULL) return -1;

#if defined(_WIN32)
    if (in_fp == stdin) {
        (void)_setmode(_fileno(stdin), _O_BINARY);
    }
    if (out_fp == stdout) {
        (void)_setmode(_fileno(stdout), _O_BINARY);
    }
#endif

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

        /* Detect HTTP/LSP-style framed headers in any order (e.g. Content-Type before Content-Length) */
        if (*p != '{' && *p != '[' && is_http_header_line(p)) {
            uint64_t clen = 0u;
            int has_clen = 0;
            int invalid_clen = 0;
            use_content_length = 1;

            for (;;) {
                const char *hp = skip_ws(line);
                if (*hp == '\0') {
                    break; /* Blank line terminates header block */
                }
                if (strlen(hp) >= 15u && ci_eq_n(hp, "content-length:", 15u)) {
                    const char *vp = skip_ws(hp + 15u);
                    char *endp = NULL;
                    errno = 0;
                    if (!isdigit((unsigned char)*vp)) {
                        invalid_clen = 1;
                    } else {
                        clen = (uint64_t)strtoull(vp, &endp, 10);
                        if (errno == ERANGE || endp == vp || *skip_ws(endp) != '\0') {
                            invalid_clen = 1;
                        } else {
                            has_clen = 1;
                        }
                    }
                }
                if (fgets(line, (int)line_cap, in_fp) == NULL) {
                    free(line);
                    free(resp);
                    return 0;
                }
            }

            if (!has_clen || invalid_clen || clen == 0u) {
                emit_framed_or_line(out_fp, 1,
                    "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"missing or invalid Content-Length\"}}");
                continue;
            }
            if (clen >= (uint64_t)line_cap) {
                drain_bytes(in_fp, clen);
                emit_framed_or_line(out_fp, 1,
                    "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"message too large\"}}");
                continue;
            }
            if (fread(line, 1u, (size_t)clen, in_fp) != (size_t)clen) {
                break;
            }
            line[(size_t)clen] = '\0';
        }

        if (ow_mcp_server_handle_message(srv, line, resp, resp_cap) == 1) {
            emit_framed_or_line(out_fp, use_content_length, resp);
        }
    }

    free(line);
    free(resp);
    return 0;
}
