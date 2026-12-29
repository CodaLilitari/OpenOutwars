#include "standalone/ow_trace_replay.h"

#include "platform/ow_dik_map.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_picture.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Divergence category bitmask bits (internal to compare + replay_diff). */
enum {
    TR_CAT_POS      = 1u << 0,
    TR_CAT_HEADING  = 1u << 1,
    TR_CAT_VEL      = 1u << 2,
    TR_CAT_HP       = 1u << 3,
    TR_CAT_ARMOUR   = 1u << 4,
    TR_CAT_FUEL     = 1u << 5,
    TR_CAT_WEAPON   = 1u << 6,
    TR_CAT_GROUNDED = 1u << 7,
    TR_CAT_MODE     = 1u << 8,
    TR_CAT_RESULT   = 1u << 9,
    TR_CAT_TRIGGERS = 1u << 10,
    TR_CAT_UNITS    = 1u << 11,
    TR_CAT_UNIT_FLAGS = 1u << 12
};

#define OW_TRACE_DUMP_LINE_CAP 49152u
#define OW_TRACE_SOUNDS_CAP    16384u

void ow_trace_diff_opts_defaults(ow_trace_diff_opts *opts)
{
    if (opts == NULL) return;
    memset(opts, 0, sizeof(*opts));
    opts->pos_tol        = 0;
    opts->angle_tol      = 0;
    opts->vel_tol        = 0;
    opts->stat_tol       = 0;
    opts->unit_pos_tol   = 0;
    opts->check_vel      = 1;
    opts->check_triggers = 1;
    opts->check_units    = 1;
    opts->dump_path      = NULL;
}

void ow_trace_file_free(ow_trace_file *tf)
{
    uint32_t i;
    int k;
    if (tf == NULL) return;
    for (i = 0u; i < tf->frame_count && tf->has_net; i++)
        for (k = 0; k < 5; k++) free((void *)(uintptr_t)tf->frames[i].net[k]);
    free(tf->frames);
    memset(tf, 0, sizeof(*tf));
}

static int trace_push_frame(ow_trace_file *tf, const ow_trace_frame *fr)
{
    if (tf->frame_count >= tf->frame_cap) {
        uint32_t ncap = (tf->frame_cap == 0u) ? 256u : (tf->frame_cap * 2u);
        ow_trace_frame *nf = (ow_trace_frame *)realloc(
            tf->frames, (size_t)ncap * sizeof(ow_trace_frame));
        if (nf == NULL) return -1;
        tf->frames    = nf;
        tf->frame_cap = ncap;
    }
    tf->frames[tf->frame_count++] = *fr;
    return 0;
}

static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

/* Require a whole token. In particular, a minus sign cannot separate two
 * columns and a suffix on a header value cannot be silently discarded. */
static int tok_end(char c)
{
    return c == '\0' || c == ' ' || c == '\t' || c == ',' || c == ';' || c == '|';
}

static int parse_i32_tok(const char **pp, int32_t *out)
{
    const char *p = skip_ws(*pp);
    char *end;
    long long v;
    if (*p != '-' && !isdigit((unsigned char)*p)) return -1;
    errno = 0;
    v = strtoll(p, &end, 10);
    if (errno == ERANGE || end == p || !tok_end(*end) ||
        v < INT32_MIN || v > INT32_MAX) return -1;
    *out = (int32_t)v;
    *pp = end;
    return 0;
}

/* So many numbers with a certain character after each, one of those that are given. '\0' is the end of a word. */
static int parse_i32_list(const char **pp, const char *after, size_t n, int32_t *out)
{
    const char *p = *pp;
    size_t i;
    for (i = 0u; i < n; i++) {
        char *end;
        long long v;
        if (*p != '-' && !isdigit((unsigned char)*p)) return -1;
        errno = 0;
        v = strtoll(p, &end, 10);
        if (errno == ERANGE || end == p || v < INT32_MIN || v > INT32_MAX) return -1;
        if (after[i] != '\0' ? *end != after[i] : !tok_end(*end)) return -1;
        out[i] = (int32_t)v;
        p = after[i] != '\0' ? end + 1 : end;
    }
    *pp = p;
    return 0;
}

static int parse_u32_tok(const char **pp, uint32_t *out)
{
    const char *p = skip_ws(*pp);
    char *end;
    unsigned long long v;
    if (!isdigit((unsigned char)*p)) return -1;
    errno = 0;
    v = strtoull(p, &end, 10);
    if (errno == ERANGE || !tok_end(*end) || v > UINT32_MAX) return -1;
    *out = (uint32_t)v;
    *pp = end;
    return 0;
}

static int parse_hex64_tok(const char **pp, uint64_t *out)
{
    const char *p = skip_ws(*pp);
    char *end;
    unsigned long long v;
    if (p[0] != '0' || p[1] != 'x' || !isxdigit((unsigned char)p[2])) return -1;
    v = strtoull(p, &end, 16);
    if (end - p > 18 || !tok_end(*end)) return -1; /* at most 16 hex digits */
    *out = (uint64_t)v;
    *pp = end;
    return 0;
}

static int parse_hex_tok(const char **pp, uint32_t *out)
{
    const char *p = skip_ws(*pp), *end = p;
    uint64_t v;
    if (parse_hex64_tok(&end, &v) != 0 || end - p > 10) return -1; /* at most 8 of them */
    *out = (uint32_t)v;
    *pp = end;
    return 0;
}

/* OWTR v1 has fixed, ordered keys. Match a complete key including '='. */
static int take_key(const char **pp, const char *key)
{
    const char *p = skip_ws(*pp);
    size_t n = strlen(key);
    if (p == *pp || strncmp(p, key, n) != 0 || p[n] == '\0' ||
        p[n] == ' ' || p[n] == '\t') return 0;
    *pp = p + n;
    return 1;
}

static const char *const NET_MODES[] = {"all", "assassin", "cyborg", "teams", "flags", "ball"};

/* SLOT,MODE,RULES wings=0|1 spawn=SEED clock=MS,US pictures=N delay=N players=LOOKS;LOOKS... : the first
 * of them is the host. Then waits=TICKS[,STATE];... for each picture before the first update, and in an
 * assassins' game victims=SLOT,SLOT..., whom everybody is after. */
static int parse_net_header(const char **pp, ow_trace_file *out)
{
    ow_peers_setup *net = &out->net;
    const char *p = *pp;
    int k;
    if (parse_i32_tok(&p, &net->own) != 0 || *p++ != ',') return -1;
    for (k = 0; k < 6; k++) {
        const size_t n = strlen(NET_MODES[k]);
        if (strncmp(p, NET_MODES[k], n) == 0 && p[n] == ',') break;
    }
    if (k == 6) return -1;
    net->mode = k;
    p += strlen(NET_MODES[k]) + 1u;
    if (parse_hex_tok(&p, &net->rules) != 0) return -1;
    if (!take_key(&p, "wings=") || parse_i32_tok(&p, &net->wings) != 0) return -1;
    if (!take_key(&p, "spawn=") || parse_hex_tok(&p, &net->spawn_seed) != 0) return -1;
    if (!take_key(&p, "clock=") || parse_u32_tok(&p, &net->begun_ms) != 0 || *p++ != ',' ||
        parse_u32_tok(&p, &out->net_clock) != 0)
        return -1;
    if (!take_key(&p, "pictures=") || parse_u32_tok(&p, &out->net_pictures) != 0) return -1;
    if (!take_key(&p, "delay=") || parse_i32_tok(&p, &out->net_delay) != 0) return -1;
    if (!take_key(&p, "players=")) return -1;
    for (k = 0; k < OW_PEERS; k++) {
        if (parse_hex_tok(&p, &net->looks[k]) != 0) return -1;
        net->there[k] = 1u;
        snprintf(net->name[k], sizeof net->name[k], "Player %d", k + 1);
        if (*p != ';') break;
        p++;
    }
    if (take_key(&p, "waits=")) {
        while (*p == '-' || isdigit((unsigned char)*p)) {
            const uint32_t n = out->net_wait_count;
            if (n == OW_TRACE_WAITS || parse_i32_tok(&p, &out->net_wait[n].ticks) != 0) return -1;
            out->net_wait[n].has_rng = *p == ',';
            if (*p == ',' && (p++, parse_hex_tok(&p, &out->net_wait[n].rng)) != 0) return -1;
            out->net_wait_count++;
            if (*p != ';') break;
            p++;
        }
    }
    if (take_key(&p, "victims=")) {
        net->has_victims = 1;
        for (k = 0; k < OW_PEERS; k++) {
            if (parse_i32_tok(&p, &net->victim[k]) != 0 || net->victim[k] < -1 || net->victim[k] >= OW_PEERS) return -1;
            if (*p == ',') p++;
        }
    }
    if (take_key(&p, "leaves=") && parse_i32_tok(&p, &out->net_leaves) != 0) return -1;
    out->has_net = 1;
    *pp = p;
    return net->own >= 0 && net->own < OW_PEERS && net->there[net->own] ? 0 : -1;
}

int ow_trace_parse_net(const char *text, ow_trace_file *out)
{
    return text != NULL && out != NULL && parse_net_header(&text, out) == 0 && *skip_ws(text) == '\0' ? 0 : -1;
}

static int parse_header_line(const char *line, ow_trace_file *out)
{
    const char *p = skip_ws(line);
    size_t n;
    if (strncmp(p, "OWTR", 4u) != 0 || (p[4] != ' ' && p[4] != '\t')) return -1;
    p = skip_ws(p + 4);
    if (*p != '1') return -1;
    p++;
    out->schema_version = OW_TRACE_SCHEMA_V1;
    if (!take_key(&p, "mission=")) return -1;
    n = strspn(p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
    if (n == 0u || n >= sizeof(out->mission)) return -1;
    memcpy(out->mission, p, n);
    out->mission[n] = '\0';
    p += n;
    if (!take_key(&p, "original_sim=") || (*p != '0' && *p != '1')) return -1;
    out->original_sim = *p++ - '0';
    if (!take_key(&p, "tick_rate=") || parse_u32_tok(&p, &out->tick_rate) != 0 ||
        out->tick_rate == 0u) return -1;
    if (!take_key(&p, "seed=") || parse_u32_tok(&p, &out->seed) != 0) return -1;
    if (!take_key(&p, "driver=") || parse_i32_tok(&p, &out->driver_id) != 0) return -1;
    if (take_key(&p, "rng_at_load=")) {
        if (parse_hex_tok(&p, &out->rng_at_load) != 0) return -1;
        out->has_rng_at_load = 1;
    }
    if (take_key(&p, "rng_after_load=")) {
        if (parse_hex_tok(&p, &out->rng_after_load) != 0) return -1;
        out->has_rng_after_load = 1;
    }
    if (take_key(&p, "whole=") && parse_i32_list(&p, ",", 2u, out->whole) != 0) return -1;
    if (take_key(&p, "detail=")) {
        if (parse_i32_tok(&p, &out->detail) != 0 || out->detail < 0 || out->detail > 2) return -1;
        out->has_detail = 1;
    }
    if (take_key(&p, "net=") && parse_net_header(&p, out) != 0) return -1;
    return *skip_ws(p) == '\0' ? 0 : -1;
}

static int parse_footer_line(const char *line, ow_trace_file *out)
{
    const char *p = skip_ws(line);
    if (*p != 'E') return -1;
    p++;
    if (!take_key(&p, "ticks=") || parse_u32_tok(&p, &out->footer_ticks) != 0 ||
        out->footer_ticks != out->frame_count) return -1;
    if (!take_key(&p, "final_result=") || parse_i32_tok(&p, &out->footer_result) != 0) return -1;
    if (!take_key(&p, "final_pos=")) return -1;
    if (parse_i32_tok(&p, &out->footer_pos[0]) != 0 || *p != ',') return -1;
    p++;
    if (parse_i32_tok(&p, &out->footer_pos[1]) != 0 || *p != ',') return -1;
    p++;
    if (parse_i32_tok(&p, &out->footer_pos[2]) != 0) return -1;
    if (!take_key(&p, "final_hp=") || parse_i32_tok(&p, &out->footer_hp) != 0) return -1;
    if (!take_key(&p, "final_armour=") || parse_i32_tok(&p, &out->footer_armour) != 0) return -1;
    out->has_footer = 1;
    return *skip_ws(p) == '\0' ? 0 : -1;
}

/* FNV-1a; 0 is for none */
static uint32_t sounds_sum(const char *text, size_t n)
{
    uint32_t h = 0x811C9DC5u;
    size_t i;
    for (i = 0u; i < n; i++) h = (h ^ (uint8_t)text[i]) * 0x01000193u;
    return n == 0u ? 0u : h == 0u ? 1u : h;
}

/* In the order of a line */
static const struct {
    char name;
    int  field;
} NET_FIELDS[5] = {{'q', OW_TRACE_NET_OTHERS}, {'b', OW_TRACE_NET_POINTS}, {'g', OW_TRACE_NET_FLAGS},
                   {'n', OW_TRACE_NET_READ}, {'o', OW_TRACE_NET_SENT}};

static char *copy_text(const char *text, size_t n)
{
    char *out = (char *)malloc(n + 1u);
    if (out != NULL) {
        memcpy(out, text, n);
        out[n] = '\0';
    }
    return out;
}

static int parse_tick_line(const char *line, int has_net, ow_trace_frame *fr)
{
    const char *p = skip_ws(line);
    int i;
    memset(fr, 0, sizeof(*fr));
    if (*p != 'T' || (p[1] != ' ' && p[1] != '\t')) return -1;
    p++;

    /* Reports use signed tick indices and reserve negative values. */
    if (parse_u32_tok(&p, &fr->tick) != 0 || fr->tick > INT32_MAX) return -1;
    if (parse_i32_tok(&p, &fr->dt_ticks) != 0) return -1;
    if (parse_u32_tok(&p, &fr->dt_us) != 0) return -1;
    if (parse_hex64_tok(&p, &fr->actions) != 0) return -1;
    if (parse_i32_tok(&p, &fr->mouse_dx) != 0) return -1;
    if (parse_i32_tok(&p, &fr->mouse_dy) != 0) return -1;
    if (parse_i32_tok(&p, &fr->pos[0]) != 0) return -1;
    if (parse_i32_tok(&p, &fr->pos[1]) != 0) return -1;
    if (parse_i32_tok(&p, &fr->pos[2]) != 0) return -1;
    if (parse_i32_tok(&p, &fr->yaw) != 0) return -1;
    if (parse_i32_tok(&p, &fr->pitch) != 0) return -1;
    if (parse_i32_tok(&p, &fr->roll) != 0) return -1;
    if (parse_i32_tok(&p, &fr->vel[0]) != 0) return -1;
    if (parse_i32_tok(&p, &fr->vel[1]) != 0) return -1;
    if (parse_i32_tok(&p, &fr->vel[2]) != 0) return -1;
    if (parse_i32_tok(&p, &fr->hp) != 0) return -1;
    if (parse_i32_tok(&p, &fr->armour) != 0) return -1;
    if (parse_i32_tok(&p, &fr->fuel) != 0) return -1;
    if (parse_i32_tok(&p, &fr->weapon) != 0) return -1;
    if (parse_i32_tok(&p, &fr->grounded) != 0) return -1;
    if (parse_hex_tok(&p, &fr->mode) != 0) return -1;
    if (parse_i32_tok(&p, &fr->result) != 0) return -1;

    p = skip_ws(p);
    if (*p != '|') return -1;
    p = skip_ws(p + 1);

    /* Triggers section: '-' or comma-separated numeric IDs */
    if (*p == '-') {
        p++;
    } else {
        for (;;) {
            int32_t tid = 0;
            if (fr->trig_count >= OW_TRACE_MAX_TRIGS ||
                parse_i32_tok(&p, &tid) != 0 || tid < 0 ||
                (fr->trig_count > 0u && tid <= fr->trigs[fr->trig_count - 1u])) return -1;
            fr->trigs[fr->trig_count++] = tid;
            if (*p == ',') {
                p++;
                continue;
            }
            break;
        }
    }

    p = skip_ws(p);
    if (*p != '|') return -1;
    p = skip_ws(p + 1);

    /* Units section: '-' or semicolon-separated 6-tuples (id,x,y,z,hp,flags) */
    if (*p == '-') {
        p++;
    } else {
        for (;;) {
            ow_trace_unit u;
            memset(&u, 0, sizeof(u));
            if (fr->unit_count >= OW_TRACE_MAX_UNITS ||
                parse_i32_tok(&p, &u.unit_id) != 0 || *p != ',' || u.unit_id < 0 ||
                (fr->unit_count > 0u && u.unit_id <= fr->units[fr->unit_count - 1u].unit_id))
                return -1;
            p++;
            if (parse_i32_tok(&p, &u.pos[0]) != 0 || *p != ',') return -1;
            p++;
            if (parse_i32_tok(&p, &u.pos[1]) != 0 || *p != ',') return -1;
            p++;
            if (parse_i32_tok(&p, &u.pos[2]) != 0 || *p != ',') return -1;
            p++;
            if (parse_i32_tok(&p, &u.hp) != 0 || *p != ',') return -1;
            p++;
            if (parse_hex_tok(&p, &u.state_flags) != 0) return -1;
            fr->units[fr->unit_count++] = u;
            if (*p == ';') {
                p++;
                continue;
            }
            break;
        }
    }

    /* Optional fourth section: the game's rand() state as the tick began
     * (r=), the mission clock after it (c=) and, in a replay's dump, the
     * rand() state as it ended (e=) and after its picture (p=), the picture's
     * view (v=), the sounds of both (s=, f=) and the music (m=), in that
     * order, any of them */
    p = skip_ws(p);
    if (*p == '|') {
        p = skip_ws(p + 1);
        if (p[0] == 'r' && p[1] == '=') {
            p += 2;
            if (skip_ws(p) != p || parse_hex_tok(&p, &fr->rng_state) != 0) return -1;
            fr->has_rng = 1;
            p = skip_ws(p);
        }
        if (p[0] == 'c' && p[1] == '=') {
            p += 2;
            if (skip_ws(p) != p || parse_i32_tok(&p, &fr->clock_us) != 0) return -1;
            fr->has_clock = 1;
            p = skip_ws(p);
        }
        if (p[0] == 'e' && p[1] == '=') {
            p += 2;
            if (skip_ws(p) != p || parse_hex_tok(&p, &fr->rng_end) != 0) return -1;
            fr->has_rng_end = 1;
            p = skip_ws(p);
        }
        if (p[0] == 'p' && p[1] == '=') {
            p += 2;
            if (skip_ws(p) != p || parse_hex_tok(&p, &fr->rng_picture) != 0) return -1;
            fr->has_rng_picture = 1;
            p = skip_ws(p);
        }
        if (p[0] == 'v' && p[1] == '=') {
            int32_t v[6];
            p += 2;
            if (parse_i32_list(&p, ",,@,,", 6u, v) != 0) return -1;
            memcpy(fr->view, v, sizeof fr->view);
            memcpy(fr->eye, v + 3, sizeof fr->eye);
            fr->has_view = 1;
            p = skip_ws(p);
        }
        for (i = 0; i < 3; i++)
            if (p[0] == "sfm"[i] && p[1] == '=') {
                const size_t n = strcspn(p + 2, " \t|");
                if (n == 0u) return -1;
                fr->sounds_sum[i] = sounds_sum(p + 2, n);
                p = skip_ws(p + 2 + n);
            }
        if (!fr->has_rng && !fr->has_clock && !fr->has_rng_end && !fr->has_rng_picture && !fr->has_view) return -1;
        for (i = 0; i < 5; i++)
            if (p[0] == NET_FIELDS[i].name && p[1] == '=') {
                const size_t n = strcspn(p + 2, " \t|");
                if (n == 0u || !has_net) return -1;
                fr->net[NET_FIELDS[i].field] = copy_text(p + 2, n);
                p = skip_ws(p + 2 + n);
            }
    }
    return (*p == '\0') ? 0 : -1;
}

int ow_trace_parse(const char *text, ow_trace_file *out)
{
    const char *p;
    int got_header = 0;

    if (text == NULL || out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    p = text;

    while (*p != '\0') {
        const char *sol = p;
        size_t len;
        char *line_buf;
        char stack_buf[4096];
        const char *q;

        while (*p != '\0' && *p != '\n' && *p != '\r') p++;
        len = (size_t)(p - sol);
        while (*p == '\r' || *p == '\n') p++;

        if (len == 0u) continue;
        if (len < sizeof(stack_buf)) {
            line_buf = stack_buf;
        } else {
            line_buf = (char *)malloc(len + 1u);
            if (line_buf == NULL) {
                ow_trace_file_free(out);
                return -1;
            }
        }
        memcpy(line_buf, sol, len);
        line_buf[len] = '\0';

        q = skip_ws(line_buf);
        if (*q == '\0' || *q == '#') {
            if (line_buf != stack_buf) free(line_buf);
            continue;
        }

        if (!got_header) {
            if (parse_header_line(q, out) != 0) {
                if (line_buf != stack_buf) free(line_buf);
                ow_trace_file_free(out);
                return -1;
            }
            got_header = 1;
        } else if (*q == 'T' && !out->has_footer) {
            ow_trace_frame fr;
            if (parse_tick_line(q, out->has_net, &fr) != 0) {
                int k;
                for (k = 0; k < 5; k++) free((void *)(uintptr_t)fr.net[k]);
                if (line_buf != stack_buf) free(line_buf);
                ow_trace_file_free(out);
                return -1;
            }
            if (out->frame_count > 0u &&
                fr.tick <= out->frames[out->frame_count - 1u].tick) {
                if (line_buf != stack_buf) free(line_buf);
                ow_trace_file_free(out);
                return -1;
            }
            if (trace_push_frame(out, &fr) != 0) {
                if (line_buf != stack_buf) free(line_buf);
                ow_trace_file_free(out);
                return -1;
            }
        } else if (*q == 'E' && !out->has_footer) {
            if (parse_footer_line(q, out) != 0) {
                if (line_buf != stack_buf) free(line_buf);
                ow_trace_file_free(out);
                return -1;
            }
        } else {
            if (line_buf != stack_buf) free(line_buf);
            ow_trace_file_free(out);
            return -1;
        }

        if (line_buf != stack_buf) free(line_buf);
    }

    if (!got_header || out->frame_count == 0u) {
        ow_trace_file_free(out);
        return -1;
    }
    return 0;
}

int ow_trace_load_file(const char *path, ow_trace_file *out)
{
    FILE *fp;
    long flen;
    char *buf;
    int rc;

    if (path == NULL || out == NULL) return -1;
    fp = fopen(path, "rb");
    if (fp == NULL) return -1;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    flen = ftell(fp);
    if (flen <= 0 || flen > (64 * 1024 * 1024)) {
        fclose(fp);
        return -1;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)flen + 1u);
    if (buf == NULL) {
        fclose(fp);
        return -1;
    }
    if (fread(buf, 1u, (size_t)flen, fp) != (size_t)flen ||
        memchr(buf, '\0', (size_t)flen) != NULL) {
        free(buf);
        fclose(fp);
        return -1;
    }
    buf[flen] = '\0';
    fclose(fp);
    rc = ow_trace_parse(buf, out);
    free(buf);
    return rc;
}

/* -------------------------------------------------------------------------
 * Standalone State Snapshot Extraction
 * ------------------------------------------------------------------------- */

static int32_t deg_to_4096(float deg)
{
    double steps = floor((double)deg * (4096.0 / 360.0) + 0.5);
    int32_t v = (int32_t)fmod(steps, 4096.0);
    if (v >= 2048) v -= 4096;
    if (v < -2048) v += 4096;
    return v;
}

static int32_t angle_diff_4096(int32_t a, int32_t b)
{
    int32_t d = (int32_t)(((int64_t)a - (int64_t)b) % 4096);
    if (d > 2048)  d -= 4096;
    if (d < -2048) d += 4096;
    return (d < 0) ? -d : d;
}

static int32_t i32_abs_diff(int32_t a, int32_t b)
{
    int64_t d = (int64_t)a - (int64_t)b;
    if (d < 0) d = -d;
    return (d > 2147483647) ? 2147483647 : (int32_t)d;
}

void ow_trace_capture_sim_frame(const ow_sim *sim, uint32_t tick,
                                int32_t dt_ticks, uint32_t dt_us,
                                uint64_t actions, int32_t mdx, int32_t mdy,
                                const uint32_t *prev_trig_counts,
                                ow_trace_frame *out)
{
    uint32_t i;
    int32_t wslot, wid = -1;
    uint32_t mode = 0u;

    memset(out, 0, sizeof(*out));
    out->tick     = tick;
    out->dt_ticks = dt_ticks;
    out->dt_us    = dt_us;
    out->actions  = actions;
    out->mouse_dx = mdx;
    out->mouse_dy = mdy;

    out->pos[0]   = sim->player.pos[0];
    out->pos[1]   = sim->player.pos[1];
    out->pos[2]   = sim->player.pos[2];
    if (sim->player.combat.body.initialized) {
        out->yaw    = (int32_t)sim->player.combat.body.angles[2];
        out->pitch  = (int32_t)sim->player.combat.body.angles[0];
        out->roll   = (int32_t)sim->player.combat.body.angles[1];
        out->vel[0] = sim->player.combat.body.vel[0];
        out->vel[1] = sim->player.combat.body.vel[1];
        out->vel[2] = sim->player.combat.body.vel[2];
    } else {
        out->yaw    = deg_to_4096(sim->player.yaw_deg);
        out->pitch  = deg_to_4096(sim->player.pitch_deg);
        out->roll   = deg_to_4096(sim->player.roll_deg);
        out->vel[0] = (int32_t)lroundf(sim->player.vel[0]);
        out->vel[1] = (int32_t)lroundf(sim->player.vel[1]);
        out->vel[2] = (int32_t)lroundf(sim->player.vel[2]);
    }
    out->hp       = sim->player.hp;
    out->armour   = sim->player.armor;
    out->fuel     = sim->player.jet_fuel;

    wslot = sim->player.combat.active_weapon_slot;
    if (wslot >= 0 && (uint32_t)wslot < OW_SIM_MAX_WEAPON_SLOTS) {
        wid = sim->player.combat.weapon_ids[wslot];
    }
    out->weapon   = wid;
    out->grounded = sim->player.grounded ? 1 : 0;

    if (sim->player.combat.glider_active) {
        mode |= OW_TRACE_MODE_GLIDER;
    }
    if (sim->player.combat.body.initialized ? (sim->player.combat.body.jet_active != 0u)
        : ((actions & OW_SIM_ACT_JUMP) != 0u && !sim->player.grounded &&
           sim->player.jets_enabled && sim->player.jet_fuel > 0)) {
        mode |= OW_TRACE_MODE_JET;
    }
    if (sim->player.combat.body.in_water != 0u) {
        mode |= OW_TRACE_MODE_UNDERWATER;
    }
    if (sim->player.hp <= 0 ||
        sim->player.combat.body.death_timer_4610 > 0 ||
        sim->player.combat.body.fall_death_timer_4612 > 0 || (sim->peers != NULL && sim->peers->waits)) {
        mode |= OW_TRACE_MODE_DEAD;
    }
    if (sim->mission_result != OW_MISSION_RUNNING) {
        mode |= OW_TRACE_MODE_END_QUEUED;
    }
    out->mode   = mode;
    out->result = sim->mission_result;

    if (prev_trig_counts != NULL) {
        uint32_t tcnt = sim->mission.trigger_count;
        if (tcnt > OW_MIS_MAX_TRIGGERS) tcnt = OW_MIS_MAX_TRIGGERS;
        for (i = 0u; i < tcnt; i++) {
            if (sim->trigger_fire_count[i] > prev_trig_counts[i] &&
                out->trig_count < OW_TRACE_MAX_TRIGS) {
                out->trigs[out->trig_count++] = (int32_t)i;
            }
        }
    }

    for (i = 0u; i < sim->unit_count && out->unit_count < OW_TRACE_MAX_UNITS; i++) {
        const ow_sim_unit *su = &sim->units[i];
        /* +0xA5: one can join him (0x4146A0), and his own can turn on him (0x414804) */
        const int his = ow_ai_is_mates(sim, i);
        /* 0x530014 +0x48 is the player's own place in his squad's record. The
         * recorder takes his squadmates' (+0x54) as long as one of them lives. */
        const int32_t *at = his && !su->alive ? sim->player.pos : su->pos;
        ow_trace_unit u;
        uint32_t uf = 0u;
        /* the recorder lists the original's squads, and mission_load_entities
         * makes none for the player's unit when it has no squadmates */
        if (su->is_player && su->wingman_count <= 0)
            continue;
        if (su->active)           uf |= OW_TRACE_UFLAG_ACTIVE;
        if (su->alive)            uf |= OW_TRACE_UFLAG_ALIVE;
        if (su->lod_materialized) uf |= OW_TRACE_UFLAG_MATERIALIZED;
        if (his)                  uf |= OW_TRACE_UFLAG_PLAYER;
        u.unit_id     = (int32_t)i;
        memcpy(u.pos, at, sizeof u.pos);
        u.hp          = su->hp;
        u.state_flags = uf;
        out->units[out->unit_count++] = u;
    }
}

/* -------------------------------------------------------------------------
 * OWTR v1 Writer (standalone side of a replay, for line-by-line comparison)
 * ------------------------------------------------------------------------- */

size_t ow_trace_format_frame(char *buf, size_t cap, const ow_trace_frame *fr)
{
    size_t pos = 0u;
    uint32_t i;
    int n;

    if (buf == NULL || cap == 0u || fr == NULL) {
        return 0u;
    }
#define TR_PUT(...)                                                        \
    do {                                                                   \
        n = snprintf(buf + pos, cap - pos, __VA_ARGS__);                   \
        if (n < 0 || (size_t)n >= cap - pos) { buf[0] = '\0'; return 0u; } \
        pos += (size_t)n;                                                  \
    } while (0)

    TR_PUT("T %u %d %u 0x%" PRIx64 " %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d 0x%x %d | ",
           (unsigned)fr->tick, (int)fr->dt_ticks, (unsigned)fr->dt_us,
           fr->actions, (int)fr->mouse_dx, (int)fr->mouse_dy,
           (int)fr->pos[0], (int)fr->pos[1], (int)fr->pos[2],
           (int)fr->yaw, (int)fr->pitch, (int)fr->roll,
           (int)fr->vel[0], (int)fr->vel[1], (int)fr->vel[2],
           (int)fr->hp, (int)fr->armour, (int)fr->fuel, (int)fr->weapon,
           (int)fr->grounded, (unsigned)fr->mode, (int)fr->result);
    if (fr->trig_count == 0u) {
        TR_PUT("-");
    }
    for (i = 0u; i < fr->trig_count && i < OW_TRACE_MAX_TRIGS; i++) {
        TR_PUT(i > 0u ? ",%d" : "%d", (int)fr->trigs[i]);
    }
    TR_PUT(" | ");
    if (fr->unit_count == 0u) {
        TR_PUT("-");
    }
    for (i = 0u; i < fr->unit_count && i < OW_TRACE_MAX_UNITS; i++) {
        const ow_trace_unit *u = &fr->units[i];
        TR_PUT("%s%d,%d,%d,%d,%d,0x%x", i > 0u ? ";" : "", (int)u->unit_id,
               (int)u->pos[0], (int)u->pos[1], (int)u->pos[2], (int)u->hp,
               (unsigned)u->state_flags);
    }
    if (fr->has_rng || fr->has_clock || fr->has_rng_end || fr->has_rng_picture || fr->has_view) {
        TR_PUT(" |");
        if (fr->has_rng) {
            TR_PUT(" r=0x%x", (unsigned)fr->rng_state);
        }
        if (fr->has_clock) {
            TR_PUT(" c=%d", (int)fr->clock_us);
        }
        if (fr->has_rng_end) {
            TR_PUT(" e=0x%x", (unsigned)fr->rng_end);
        }
        if (fr->has_rng_picture) {
            TR_PUT(" p=0x%x", (unsigned)fr->rng_picture);
        }
        if (fr->has_view) {
            TR_PUT(" v=%d,%d,%d@%d,%d,%d", (int)fr->view[0], (int)fr->view[1], (int)fr->view[2],
                   (int)fr->eye[0], (int)fr->eye[1], (int)fr->eye[2]);
        }
        for (i = 0u; i < 3u; i++)
            if (fr->sounds[i] != NULL && fr->sounds[i][0] != '\0') TR_PUT(" %c=%s", "sfm"[i], fr->sounds[i]);
        for (i = 0u; i < 5u; i++) {
            const char *text = fr->net[NET_FIELDS[i].field];
            if (text != NULL && text[0] != '\0') TR_PUT(" %c=%s", NET_FIELDS[i].name, text);
        }
    }
    TR_PUT("\n");
#undef TR_PUT
    return pos;
}

/* -------------------------------------------------------------------------
 * Tick-by-Tick Diff Engine
 * ------------------------------------------------------------------------- */

static void append_field(char *buf, size_t cap, const char *name)
{
    size_t cur;
    if (buf == NULL || cap == 0u) return;
    cur = strlen(buf);
    if (cur > 0u) {
        if (cur + 2u < cap) {
            buf[cur++] = ',';
            buf[cur]   = '\0';
        }
    }
    snprintf(buf + cur, cap - cur, "%s", name);
}

static void append_detail(char *buf, size_t cap, const char *frag)
{
    size_t cur;
    if (buf == NULL || cap == 0u) return;
    cur = strlen(buf);
    if (cur > 0u) {
        if (cur + 3u < cap) {
            buf[cur++] = ';';
            buf[cur++] = ' ';
            buf[cur]   = '\0';
        }
    }
    snprintf(buf + cur, cap - cur, "%s", frag);
}

static const ow_trace_unit *find_unit_by_id(const ow_trace_frame *fr, int32_t uid)
{
    uint32_t i;
    for (i = 0u; i < fr->unit_count; i++) {
        if (fr->units[i].unit_id == uid) return &fr->units[i];
    }
    return NULL;
}

int ow_trace_compare_frames(const ow_trace_frame *orig,
                            const ow_trace_frame *sa,
                            const ow_trace_diff_opts *opts,
                            char *out_fields, size_t fields_cap,
                            char *out_detail, size_t detail_cap,
                            double *out_delta,
                            uint32_t *out_cat_mask)
{
    ow_trace_diff_opts def;
    uint32_t mask = 0u;
    double primary_delta = 0.0;
    int has_primary = 0;
    char frag[192];

    if (opts == NULL) {
        ow_trace_diff_opts_defaults(&def);
        opts = &def;
    }
    if (out_fields != NULL && fields_cap > 0u) out_fields[0] = '\0';
    if (out_detail != NULL && detail_cap > 0u) out_detail[0] = '\0';

    /* 1. Player position */
    {
        int32_t dx = i32_abs_diff(orig->pos[0], sa->pos[0]);
        int32_t dy = i32_abs_diff(orig->pos[1], sa->pos[1]);
        int32_t dz = i32_abs_diff(orig->pos[2], sa->pos[2]);
        if (dx > opts->pos_tol || dy > opts->pos_tol || dz > opts->pos_tol) {
            double dist = sqrt((double)dx * (double)dx +
                               (double)dy * (double)dy +
                               (double)dz * (double)dz);
            mask |= TR_CAT_POS;
            append_field(out_fields, fields_cap, "player.pos");
            snprintf(frag, sizeof(frag),
                     "player.pos orig=(%d,%d,%d) sa=(%d,%d,%d) delta=%.1f",
                     (int)orig->pos[0], (int)orig->pos[1], (int)orig->pos[2],
                     (int)sa->pos[0], (int)sa->pos[1], (int)sa->pos[2], dist);
            append_detail(out_detail, detail_cap, frag);
            if (!has_primary) { primary_delta = dist; has_primary = 1; }
        }
    }

    /* 2. Player heading (yaw, pitch, roll in 4096-step circle) */
    {
        int32_t dyaw   = angle_diff_4096(orig->yaw, sa->yaw);
        int32_t dpitch = angle_diff_4096(orig->pitch, sa->pitch);
        int32_t droll  = angle_diff_4096(orig->roll, sa->roll);
        int32_t dmax   = dyaw;
        if (dpitch > dmax) dmax = dpitch;
        if (droll > dmax)  dmax = droll;
        if (dmax > opts->angle_tol) {
            mask |= TR_CAT_HEADING;
            append_field(out_fields, fields_cap, "player.heading");
            snprintf(frag, sizeof(frag),
                     "player.heading orig=(%d,%d,%d) sa=(%d,%d,%d) delta=%d",
                     (int)orig->yaw, (int)orig->pitch, (int)orig->roll,
                     (int)sa->yaw, (int)sa->pitch, (int)sa->roll, (int)dmax);
            append_detail(out_detail, detail_cap, frag);
            if (!has_primary) { primary_delta = (double)dmax; has_primary = 1; }
        }
    }

    /* 3. Player velocity */
    if (opts->check_vel) {
        int32_t dvx = i32_abs_diff(orig->vel[0], sa->vel[0]);
        int32_t dvy = i32_abs_diff(orig->vel[1], sa->vel[1]);
        int32_t dvz = i32_abs_diff(orig->vel[2], sa->vel[2]);
        if (dvx > opts->vel_tol || dvy > opts->vel_tol || dvz > opts->vel_tol) {
            double vdist = sqrt((double)dvx * (double)dvx +
                                (double)dvy * (double)dvy +
                                (double)dvz * (double)dvz);
            mask |= TR_CAT_VEL;
            append_field(out_fields, fields_cap, "player.vel");
            snprintf(frag, sizeof(frag),
                     "player.vel orig=(%d,%d,%d) sa=(%d,%d,%d) delta=%.1f",
                     (int)orig->vel[0], (int)orig->vel[1], (int)orig->vel[2],
                     (int)sa->vel[0], (int)sa->vel[1], (int)sa->vel[2], vdist);
            append_detail(out_detail, detail_cap, frag);
            if (!has_primary) { primary_delta = vdist; has_primary = 1; }
        }
    }

    /* 4. HP / Armour / Fuel / Weapon / Grounded / Mode / Result */
    if (i32_abs_diff(orig->hp, sa->hp) > opts->stat_tol) {
        int32_t d = i32_abs_diff(orig->hp, sa->hp);
        mask |= TR_CAT_HP;
        append_field(out_fields, fields_cap, "player.hp");
        snprintf(frag, sizeof(frag), "player.hp orig=%d sa=%d delta=%d",
                 (int)orig->hp, (int)sa->hp, (int)d);
        append_detail(out_detail, detail_cap, frag);
        if (!has_primary) { primary_delta = (double)d; has_primary = 1; }
    }
    if (i32_abs_diff(orig->armour, sa->armour) > opts->stat_tol) {
        int32_t d = i32_abs_diff(orig->armour, sa->armour);
        mask |= TR_CAT_ARMOUR;
        append_field(out_fields, fields_cap, "player.armour");
        snprintf(frag, sizeof(frag), "player.armour orig=%d sa=%d delta=%d",
                 (int)orig->armour, (int)sa->armour, (int)d);
        append_detail(out_detail, detail_cap, frag);
        if (!has_primary) { primary_delta = (double)d; has_primary = 1; }
    }
    if (i32_abs_diff(orig->fuel, sa->fuel) > opts->stat_tol) {
        int32_t d = i32_abs_diff(orig->fuel, sa->fuel);
        mask |= TR_CAT_FUEL;
        append_field(out_fields, fields_cap, "player.fuel");
        snprintf(frag, sizeof(frag), "player.fuel orig=%d sa=%d delta=%d",
                 (int)orig->fuel, (int)sa->fuel, (int)d);
        append_detail(out_detail, detail_cap, frag);
        if (!has_primary) { primary_delta = (double)d; has_primary = 1; }
    }
    if (orig->weapon != sa->weapon) {
        int32_t d = i32_abs_diff(orig->weapon, sa->weapon);
        mask |= TR_CAT_WEAPON;
        append_field(out_fields, fields_cap, "player.weapon");
        snprintf(frag, sizeof(frag), "player.weapon orig=%d sa=%d",
                 (int)orig->weapon, (int)sa->weapon);
        append_detail(out_detail, detail_cap, frag);
        if (!has_primary) { primary_delta = (double)d; has_primary = 1; }
    }
    if (orig->grounded != sa->grounded) {
        mask |= TR_CAT_GROUNDED;
        append_field(out_fields, fields_cap, "player.grounded");
        snprintf(frag, sizeof(frag), "player.grounded orig=%d sa=%d",
                 (int)orig->grounded, (int)sa->grounded);
        append_detail(out_detail, detail_cap, frag);
        if (!has_primary) { primary_delta = 1.0; has_primary = 1; }
    }
    if ((orig->mode & 0x0Fu) != (sa->mode & 0x0Fu)) {
        mask |= TR_CAT_MODE;
        append_field(out_fields, fields_cap, "player.mode");
        snprintf(frag, sizeof(frag), "player.mode orig=0x%x sa=0x%x",
                 (unsigned)(orig->mode & 0x0Fu), (unsigned)(sa->mode & 0x0Fu));
        append_detail(out_detail, detail_cap, frag);
        if (!has_primary) { primary_delta = 1.0; has_primary = 1; }
    }
    if (orig->result != sa->result) {
        int32_t d = i32_abs_diff(orig->result, sa->result);
        mask |= TR_CAT_RESULT;
        append_field(out_fields, fields_cap, "mission_result");
        snprintf(frag, sizeof(frag), "mission_result orig=%d sa=%d",
                 (int)orig->result, (int)sa->result);
        append_detail(out_detail, detail_cap, frag);
        if (!has_primary) { primary_delta = (double)d; has_primary = 1; }
    }

    /* 5. Triggers fired on this tick */
    if (opts->check_triggers) {
        int trig_diff = (orig->trig_count != sa->trig_count);
        if (!trig_diff) {
            uint32_t i;
            for (i = 0u; i < orig->trig_count; i++) {
                if (orig->trigs[i] != sa->trigs[i]) {
                    trig_diff = 1;
                    break;
                }
            }
        }
        if (trig_diff) {
            mask |= TR_CAT_TRIGGERS;
            append_field(out_fields, fields_cap, "triggers");
            snprintf(frag, sizeof(frag), "triggers orig_n=%u sa_n=%u",
                     (unsigned)orig->trig_count, (unsigned)sa->trig_count);
            append_detail(out_detail, detail_cap, frag);
            if (!has_primary) {
                primary_delta = (double)i32_abs_diff((int32_t)orig->trig_count,
                                                     (int32_t)sa->trig_count);
                if (primary_delta == 0.0) primary_delta = 1.0;
                has_primary = 1;
            }
        }
    }

    /* 6. Active units snapshot (matched by numeric unit_id) */
    if (opts->check_units) {
        uint32_t i;
        for (i = 0u; i < orig->unit_count; i++) {
            const ow_trace_unit *ou = &orig->units[i];
            const ow_trace_unit *su = find_unit_by_id(sa, ou->unit_id);
            if (su == NULL) {
                if (mask & TR_CAT_UNITS) continue;
                mask |= TR_CAT_UNITS;
                snprintf(frag, sizeof(frag), "unit[%d]", (int)ou->unit_id);
                append_field(out_fields, fields_cap, frag);
                snprintf(frag, sizeof(frag), "unit[%d] missing in standalone", (int)ou->unit_id);
                append_detail(out_detail, detail_cap, frag);
                if (!has_primary) { primary_delta = 1.0; has_primary = 1; }
                continue;
            }
            if (ou->state_flags != su->state_flags && !(mask & TR_CAT_UNIT_FLAGS)) {
                mask |= TR_CAT_UNIT_FLAGS;
                snprintf(frag, sizeof(frag), "unit[%d].flags", (int)ou->unit_id);
                append_field(out_fields, fields_cap, frag);
                snprintf(frag, sizeof(frag), "unit[%d].flags orig=0x%x sa=0x%x",
                         (int)ou->unit_id, (unsigned)ou->state_flags, (unsigned)su->state_flags);
                append_detail(out_detail, detail_cap, frag);
                if (!has_primary) { primary_delta = 1.0; has_primary = 1; }
            }
            if (!(mask & TR_CAT_UNITS)) {
                int32_t udx = i32_abs_diff(ou->pos[0], su->pos[0]);
                int32_t udy = i32_abs_diff(ou->pos[1], su->pos[1]);
                int32_t udz = i32_abs_diff(ou->pos[2], su->pos[2]);
                int32_t uhp = i32_abs_diff(ou->hp, su->hp);
                int pos_diff = udx > opts->unit_pos_tol || udy > opts->unit_pos_tol ||
                               udz > opts->unit_pos_tol;
                if (pos_diff || uhp > opts->stat_tol) {
                    double udist = sqrt((double)udx * (double)udx +
                                        (double)udy * (double)udy +
                                        (double)udz * (double)udz);
                    mask |= TR_CAT_UNITS;
                    snprintf(frag, sizeof(frag), "unit[%d].%s",
                             (int)ou->unit_id,
                             pos_diff ? "pos" : "hp");
                    append_field(out_fields, fields_cap, frag);
                    snprintf(frag, sizeof(frag),
                             "unit[%d] orig=(%d,%d,%d,hp=%d) sa=(%d,%d,%d,hp=%d) delta=%.1f",
                             (int)ou->unit_id,
                             (int)ou->pos[0], (int)ou->pos[1], (int)ou->pos[2], (int)ou->hp,
                             (int)su->pos[0], (int)su->pos[1], (int)su->pos[2], (int)su->hp,
                             pos_diff ? udist : (double)uhp);
                    append_detail(out_detail, detail_cap, frag);
                    if (!has_primary) {
                        primary_delta = pos_diff ? udist : (double)uhp;
                        has_primary = 1;
                    }
                }
            }
        }
        /* A subset of the standalone roster is not a match. When all
         * recorded IDs were found, only a larger roster can add an ID. */
        if (!(mask & TR_CAT_UNITS) && sa->unit_count > orig->unit_count) {
            for (i = 0u; i < sa->unit_count; i++) {
                int32_t id = sa->units[i].unit_id;
                if (find_unit_by_id(orig, id) != NULL) continue;
                mask |= TR_CAT_UNITS;
                snprintf(frag, sizeof(frag), "unit[%d]", (int)id);
                append_field(out_fields, fields_cap, frag);
                snprintf(frag, sizeof(frag), "unit[%d] extra in standalone", (int)id);
                append_detail(out_detail, detail_cap, frag);
                if (!has_primary) primary_delta = 1.0;
                break;
            }
        }
    }

    if (out_delta != NULL)    *out_delta    = primary_delta;
    if (out_cat_mask != NULL) *out_cat_mask = mask;
    return (mask != 0u) ? 1 : 0;
}

/* The recorder has one bit for each pair of the original's actions of which one is for him on foot
 * and one for his wings, as his body reads them (0x428B0C to 0x428C1C) */
static uint64_t trace_actions(uint64_t bits)
{
    static const uint64_t WINGS[6] = {OW_SIM_ACT_NOSE_UP, OW_SIM_ACT_NOSE_DOWN, OW_SIM_ACT_ROLL_LEFT,
                                      OW_SIM_ACT_ROLL_RIGHT, OW_SIM_ACT_BANK_LEFT, OW_SIM_ACT_BANK_RIGHT};
    uint64_t acts = bits;
    int k;
    for (k = 0; k < 6; k++)
        if (bits & OW_SIM_ACT(k)) acts |= WINGS[k];
    return acts;
}

/* ---- a network game ------------------------------------------------------- */

static int net_write_header(FILE *dump, const ow_trace_file *trace)
{
    const ow_peers_setup *net = &trace->net;
    int k, n = trace->has_net ? fprintf(dump, " net=%d,%s,0x%x wings=%d spawn=0x%x clock=%u,%u pictures=%u delay=%d players=",
                                        (int)net->own, NET_MODES[net->mode], (unsigned)net->rules, (int)net->wings,
                                        (unsigned)net->spawn_seed, (unsigned)net->begun_ms,
                                        (unsigned)trace->net_clock, (unsigned)trace->net_pictures,
                                        (int)trace->net_delay) : 0;
    for (k = 0; k < OW_PEERS && trace->has_net && net->there[k] && n >= 0; k++)
        n = fprintf(dump, "%s0x%x", k ? ";" : "", (unsigned)net->looks[k]);
    for (k = 0; k < (int)trace->net_wait_count && n >= 0; k++) {
        n = fprintf(dump, "%s%d", k ? ";" : " waits=", (int)trace->net_wait[k].ticks);
        if (trace->net_wait[k].has_rng && n >= 0) n = fprintf(dump, ",0x%x", (unsigned)trace->net_wait[k].rng);
    }
    for (k = 0; k < OW_PEERS && trace->has_net && net->has_victims && n >= 0; k++)
        n = fprintf(dump, "%s%d", k ? "," : " victims=", (int)net->victim[k]);
    if (trace->net_leaves != 0 && n >= 0) n = fprintf(dump, " leaves=%d", (int)trace->net_leaves);
    return n < 0 ? -1 : fprintf(dump, "\n");
}

/* While they wait for one another the camera is where the level's coordinates begin, and looks ahead. */
static void net_waits(ow_sim *sim, const ow_trace_file *trace)
{
    const ow_body_camera camera = sim->camera;
    int16_t *view = sim->player.combat.body.view, was[3];
    uint32_t i;
    memcpy(was, view, sizeof was);
    memset(view, 0, sizeof was);
    memset(sim->camera.pos, 0, sizeof sim->camera.pos);
    for (i = 0u; i < trace->net_wait_count; i++) {
        sim->clock.dt_ticks = trace->net_wait[i].ticks;
        if (trace->net_wait[i].has_rng) sim->rng_state = trace->net_wait[i].rng;
        ow_peers_marks(sim);
        ow_picture_step(sim);
    }
    sim->camera = camera;
    memcpy(view, was, sizeof was);
}

int ow_trace_net_begin(ow_sim *sim, const ow_trace_file *trace)
{
    ow_peers_setup set = trace->net;
    set.clock_us = (uint64_t)trace->net_clock - (trace->frame_count ? trace->frames[0].dt_us : 0u);
    if (ow_peers_begin(sim, &set) != 0) return -1;
    net_waits(sim, trace);
    sim->clock.frame_count = trace->net_pictures - 1u; /* the first update has one more */
    return 0;
}

static int hex_digit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* One message of a list, SLOT.HEX or -.HEX. Returns where the next one begins, or NULL */
static const char *net_message(const char *p, ow_peer_message *m)
{
    const char *next = strchr(p, ';');
    const char *end = next != NULL ? next : p + strlen(p);
    m->slot = *p >= '0' && *p < '0' + OW_PEERS ? *p - '0' : -1;
    m->size = 0u;
    if (*p != '\0' && p[1] == '.')
        for (p += 2; p + 1 < end && m->size < OW_PEER_MESSAGE_CAP; p += 2)
            m->bytes[m->size++] = (uint8_t)(hex_digit(p[0]) << 4 | hex_digit(p[1]));
    return next != NULL ? next + 1 : NULL;
}

/* Whether a message has to do with the game, and not with the rooms before it or with whether
 * another one has arrived */
static int net_is_the_games(const ow_peer_message *m)
{
    if (m->size < 2u) return 0;
    if (m->bytes[0] != OW_PEER_EVENT) return 1;
    return (m->bytes[1] >= 5u && m->bytes[1] <= 0x1Du) || m->bytes[1] == 0x22u || m->bytes[1] == 0x23u;
}

static void net_comes_in(ow_sim *sim, const char *text)
{
    ow_peer_message m;
    while (text != NULL && *text != '\0') {
        text = net_message(text, &m);
        if (!net_is_the_games(&m)) continue;
        if (m.bytes[0] == OW_PEER_GONE || m.bytes[0] == OW_PEER_HOST) (void)ow_peers_hear(sim, m.slot, m.bytes[0]);
        else (void)ow_peers_receive(sim, m.slot, m.bytes, m.size);
    }
}

size_t ow_trace_put_message(const ow_peer_message *m, char *out, size_t at, size_t cap)
{
    uint32_t i;
    if (at + 2u * m->size + 8u > cap) return at;
    if (at > 0u) out[at++] = ';';
    out[at++] = (char)(m->slot < 0 ? '-' : '0' + m->slot);
    out[at++] = '.';
    for (i = 0u; i < m->size; i++) {
        static const char digits[] = "0123456789abcdef";
        out[at++] = digits[m->bytes[i] >> 4];
        out[at++] = digits[m->bytes[i] & 15u];
    }
    out[at] = '\0';
    return at;
}

static void net_goes_out(ow_sim *sim, char *out, size_t cap)
{
    ow_peer_message m;
    size_t at = 0u;
    out[0] = '\0';
    while (ow_peers_take(sim, &m)) at = ow_trace_put_message(&m, out, at, cap);
}

/* The recorded messages without those that are not the game's */
static void net_games_only(const char *text, char *out, size_t cap)
{
    ow_peer_message m;
    size_t at = 0u;
    out[0] = '\0';
    while (text != NULL && *text != '\0') {
        text = net_message(text, &m);
        if (net_is_the_games(&m)) at = ow_trace_put_message(&m, out, at, cap);
    }
}

void ow_trace_give_input(ow_sim *sim, const ow_trace_file *trace, uint32_t i)
{
    const ow_trace_frame *orig = &trace->frames[i];
    ow_sim_input in;
    memset(&in, 0, sizeof(in));
    /* OW_TR_DRIVER_IDLE through OW_TR_DRIVER_SCRIPT inject the merged
     * keys after the device poll. Manual recordings keep live input. */
    in.scripted = trace->driver_id >= 0 && trace->driver_id <= 2;
    in.actions  = trace_actions(orig->actions);
    in.mouse_dx = orig->mouse_dx;
    in.mouse_dy = orig->mouse_dy;
    if (orig->actions & OW_SIM_ACT_CAMERA_TOGGLE) {
        /* The recorder's bit is the key for the view before (0x49), and a
         * key goes before the action. */
        in.has_dik = 1;
        in.dik_keys[OW_DIK_F4] = 0x80u;
    }
    ow_sim_set_input(sim, &in);
    /* A recorded mission clock ends the tick on the original's total,
     * so time triggers and the countdown see the same seconds. */
    if (orig->has_clock) {
        sim->has_clock_target = 1;
        sim->clock_target_us  = (int64_t)orig->clock_us;
    }
    if (trace->whole[0] > 0 && sim->player.hp > 0) {
        sim->player.hp    = trace->whole[0];
        sim->player.armor = trace->whole[1];
    }
}

int ow_trace_replay_diff(ow_sim *sim, const ow_trace_file *trace,
                         const ow_trace_diff_opts *opts,
                         ow_trace_diff_report *out_report)
{
    ow_trace_diff_opts def;
    uint32_t i;
    uint32_t prev_trigs[OW_MIS_MAX_TRIGGERS];
    FILE *dump = NULL;
    char *dump_line = NULL;
    char *sounds = NULL; /* the text of the update's requests, of its picture's, and of the music */
    char *net = NULL;    /* and those of a network game, with what it should have sent */
    int k, hears = 0;
    ow_trace_frame last_sa;
    uint32_t tick_rng = 0u, load_begin, load_end;

    memset(&last_sa, 0, sizeof(last_sa));
    if (sim == NULL || !sim->loaded || trace == NULL ||
        trace->frame_count == 0u || out_report == NULL) {
        return -1;
    }
    if (opts == NULL) {
        ow_trace_diff_opts_defaults(&def);
        opts = &def;
    }

    memset(out_report, 0, sizeof(*out_report));
    out_report->matched             = 1;
    out_report->first_div_tick      = -1;
    out_report->first_pos_tick      = -1;
    out_report->first_heading_tick  = -1;
    out_report->first_vel_tick      = -1;
    out_report->first_hp_tick       = -1;
    out_report->first_armour_tick   = -1;
    out_report->first_fuel_tick     = -1;
    out_report->first_weapon_tick   = -1;
    out_report->first_grounded_tick = -1;
    out_report->first_mode_tick     = -1;
    out_report->first_result_tick   = -1;
    out_report->first_trigger_tick  = -1;
    out_report->first_unit_tick     = -1;
    out_report->first_unit_flags_tick = -1;
    out_report->max_pos_err_tick    = -1;
    out_report->draws_first_div     = -2; /* -1 once a tick has both states */
    out_report->continuous          = opts->continuous != 0;
    out_report->frame_rng_first_div = -2;
    out_report->picture_first_div   = -2;
    out_report->sounds_first_div    = -2;
    for (k = 0; k < 4; k++) out_report->net_first_div[k] = -2;
    for (i = 0u; i < trace->frame_count && !hears; i++) hears = trace->frames[i].sounds_sum[0] != 0u;

    /* Measure the actual member build. Recomputing from the mission alone
     * would count wingmen even without a loaded single-player level. */
    if (trace->has_rng_at_load)
        ow_ai_load_actors(sim, trace->rng_at_load);
    if (ow_ai_actor_load_stats(sim, &load_begin, &load_end, &out_report->load_draws) != 0)
        return -1;
    out_report->load_rng = (trace->has_rng_at_load && trace->has_rng_after_load)
                               ? (load_begin == trace->rng_at_load && load_end == trace->rng_after_load)
                               : -1;

    if (trace->has_net) {
        net = (char *)malloc(5u * OW_TRACE_SOUNDS_CAP);
        if (net == NULL || ow_trace_net_begin(sim, trace) != 0) {
            free(net);
            return -1;
        }
    }
    if (hears || opts->frame != NULL || (opts->dump_path != NULL && opts->dump_path[0] != '\0'))
        sounds = (char *)malloc(3u * OW_TRACE_SOUNDS_CAP);
    if (opts->dump_path != NULL && opts->dump_path[0] != '\0') {
        dump = fopen(opts->dump_path, "wb");
        dump_line = (char *)malloc(OW_TRACE_DUMP_LINE_CAP);
        if (dump == NULL || dump_line == NULL) {
            if (dump != NULL) fclose(dump);
            free(dump_line);
            free(sounds);
            free(net);
            return -1;
        }
        if (fprintf(dump, "# openoutwars standalone replay of %s\n"
                      "OWTR 1 mission=%s original_sim=0 tick_rate=%u seed=%u driver=%d"
                      " rng_at_load=0x%x rng_after_load=0x%x",
                trace->mission, trace->mission, (unsigned)trace->tick_rate,
                (unsigned)trace->seed, (int)trace->driver_id,
                (unsigned)load_begin, (unsigned)load_end) < 0 || net_write_header(dump, trace) < 0) {
            fclose(dump);
            free(dump_line);
            free(sounds);
            free(net);
            return -1;
        }
    }

    for (i = 0u; i < trace->frame_count; i++) {
        const ow_trace_frame *orig = &trace->frames[i];
        const ow_trace_frame *next = i + 1u < trace->frame_count ? &trace->frames[i + 1u] : NULL;
        const int boundary = orig->has_rng && next != NULL && next->has_rng;
        ow_trace_frame sa;
        uint32_t cat_mask = 0u;
        double delta = 0.0;
        char fields[OW_TRACE_FIELDS_CAP];
        char detail[OW_TRACE_DETAIL_CAP];

        memcpy(prev_trigs, sim->trigger_fire_count, sizeof(prev_trigs));


        /* Normally each update starts on the recorded stream. A continuous
         * run takes only the spawn seed, never a correction mid-flight. */
        if (orig->has_rng && (!opts->continuous || i == 0u)) {
            sim->rng_state = orig->rng_state;
            out_report->synchronized_ticks++;
        }
        tick_rng = sim->rng_state;
        ow_trace_give_input(sim, trace, i);

        sim->audio_event_count = 0u; /* nobody plays them here */
        if (net != NULL) net_comes_in(sim, orig->net[OW_TRACE_NET_READ]);
        ow_sim_step_exact(sim, orig->dt_ticks, orig->dt_us);

        ow_trace_capture_sim_frame(sim, orig->tick, orig->dt_ticks, orig->dt_us,
                                   orig->actions, orig->mouse_dx, orig->mouse_dy,
                                   prev_trigs, &sa);
        if (sounds != NULL)
            for (k = 0; k < 3; k++) {
                char *const text = sounds + (size_t)k * OW_TRACE_SOUNDS_CAP;
                text[0] = '\0';
                if (k < 2)
                    (void)ow_sound_text(sim, k, text, OW_TRACE_SOUNDS_CAP);
                else
                    (void)ow_music_text(sim, text, OW_TRACE_SOUNDS_CAP);
                sa.sounds[k] = text;
                sa.sounds_sum[k] = sounds_sum(sa.sounds[k], strlen(sa.sounds[k]));
            }
        for (k = 0; k < 4 && net != NULL; k++) {
            char *const text = net + (size_t)k * OW_TRACE_SOUNDS_CAP;
            const char *want = orig->net[k];
            if (k == OW_TRACE_NET_SENT) {
                char *const games = net + (size_t)4 * OW_TRACE_SOUNDS_CAP;
                net_goes_out(sim, text, OW_TRACE_SOUNDS_CAP);
                net_games_only(want, games, OW_TRACE_SOUNDS_CAP);
                want = games;
            } else {
                (void)ow_peers_text(sim, "qbg"[k], text, OW_TRACE_SOUNDS_CAP);
            }
            sa.net[k] = text;
            if (out_report->net_first_div[k] == -2) out_report->net_first_div[k] = -1;
            if (strcmp(text, want != NULL ? want : "") == 0)
                out_report->net_alike[k]++;
            else if (out_report->net_first_div[k] < 0)
                out_report->net_first_div[k] = (int32_t)orig->tick;
        }
        if (hears) {
            if (out_report->sounds_first_div == -2) out_report->sounds_first_div = -1;
            if (sa.sounds_sum[0] == orig->sounds_sum[0])
                out_report->sounds_alike++;
            else if (out_report->sounds_first_div < 0)
                out_report->sounds_first_div = (int32_t)orig->tick;
        }
        sa.has_rng     = 1;
        sa.rng_state   = tick_rng;
        sa.has_rng_end = 1;
        sa.rng_end     = sim->rng_updated;
        sa.has_rng_picture = 1;
        sa.rng_picture     = sim->rng_pictured;
        sa.has_view        = 1;
        for (k = 0; k < 3; k++) {
            sa.view[k] = sim->player.combat.body.view[k];
            sa.eye[k]  = sim->camera.pos[k];
        }
        /* A standalone dump records the end directly, even for its last
         * tick. Its next tick can start on a different, recorded stream. */
        if (orig->has_rng_end || boundary) {
            uint32_t expected = orig->has_rng_end ? orig->rng_end : next->rng_state;
            if (out_report->draws_first_div == -2)
                out_report->draws_first_div = -1;
            /* e= is the end of the update. The next r= is later, after the
             * picture, panel and sounds. Compare before the next reset. */
            if ((orig->has_rng_end ? sim->rng_updated : sim->rng_state) == expected) {
                out_report->draws_alike++;
            } else if (out_report->draws_first_div < 0) {
                out_report->draws_first_div = (int32_t)orig->tick;
            }
        }
        /* Also check the entire frame when the trace supplies both e= and
         * the next r=. A dump may legitimately jump between streams. */
        if (boundary) {
            if (out_report->frame_rng_compared++ == 0u) out_report->frame_rng_first_div = -1;
            if (sim->rng_state == next->rng_state)
                out_report->frame_rng_alike++;
            else if (out_report->frame_rng_first_div < 0)
                out_report->frame_rng_first_div = (int32_t)orig->tick;
        }
        if (orig->has_rng_picture) {
            if (out_report->picture_first_div == -2)
                out_report->picture_first_div = -1;
            if (sim->rng_pictured == orig->rng_picture) {
                out_report->pictures_alike++;
            } else if (out_report->picture_first_div < 0) {
                out_report->picture_first_div = (int32_t)orig->tick;
            }
        }
        sa.has_clock = 1;
        sa.clock_us  = (sim->mission_timer.accum_us > 0x7FFFFFFFu)
                           ? 0x7FFFFFFF : (int32_t)sim->mission_timer.accum_us;
        if (opts->frame != NULL) opts->frame(opts->frame_user, &sa);
        if (dump != NULL) {
            size_t n = ow_trace_format_frame(dump_line, OW_TRACE_DUMP_LINE_CAP, &sa);
            if (n == 0u || fwrite(dump_line, 1u, n, dump) != n) {
                fclose(dump);
                free(dump_line);
                free(sounds);
                free(net);
                return -1;
            }
            last_sa = sa;
        }

        out_report->orig_total_triggers += orig->trig_count;
        out_report->sa_total_triggers   += sa.trig_count;

        {
            double dx = (double)orig->pos[0] - (double)sa.pos[0];
            double dy = (double)orig->pos[1] - (double)sa.pos[1];
            double dz = (double)orig->pos[2] - (double)sa.pos[2];
            double pe = sqrt(dx * dx + dy * dy + dz * dz);
            if (pe > out_report->max_pos_err) {
                out_report->max_pos_err      = pe;
                out_report->max_pos_err_tick = (int32_t)orig->tick;
            }
        }

        if (ow_trace_compare_frames(orig, &sa, opts, fields, sizeof(fields),
                                    detail, sizeof(detail), &delta, &cat_mask) != 0) {
            if (out_report->matched) {
                out_report->matched        = 0;
                out_report->first_div_tick = (int32_t)orig->tick;
                out_report->first_div_delta = delta;
                snprintf(out_report->first_div_fields,
                         sizeof(out_report->first_div_fields), "%s", fields);
                snprintf(out_report->first_div_detail,
                         sizeof(out_report->first_div_detail), "%s", detail);
            }
            if ((cat_mask & TR_CAT_POS) && out_report->first_pos_tick < 0)
                out_report->first_pos_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_HEADING) && out_report->first_heading_tick < 0)
                out_report->first_heading_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_VEL) && out_report->first_vel_tick < 0)
                out_report->first_vel_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_HP) && out_report->first_hp_tick < 0)
                out_report->first_hp_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_ARMOUR) && out_report->first_armour_tick < 0)
                out_report->first_armour_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_FUEL) && out_report->first_fuel_tick < 0)
                out_report->first_fuel_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_WEAPON) && out_report->first_weapon_tick < 0)
                out_report->first_weapon_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_GROUNDED) && out_report->first_grounded_tick < 0)
                out_report->first_grounded_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_MODE) && out_report->first_mode_tick < 0)
                out_report->first_mode_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_RESULT) && out_report->first_result_tick < 0)
                out_report->first_result_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_TRIGGERS) && out_report->first_trigger_tick < 0)
                out_report->first_trigger_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_UNITS) && out_report->first_unit_tick < 0)
                out_report->first_unit_tick = (int32_t)orig->tick;
            if ((cat_mask & TR_CAT_UNIT_FLAGS) && out_report->first_unit_flags_tick < 0)
                out_report->first_unit_flags_tick = (int32_t)orig->tick;
        }

        out_report->ticks_compared++;

        if (i + 1u == trace->frame_count) {
            out_report->orig_final_pos[0]   = orig->pos[0];
            out_report->orig_final_pos[1]   = orig->pos[1];
            out_report->orig_final_pos[2]   = orig->pos[2];
            out_report->sa_final_pos[0]     = sa.pos[0];
            out_report->sa_final_pos[1]     = sa.pos[1];
            out_report->sa_final_pos[2]     = sa.pos[2];
            out_report->orig_final_hp       = orig->hp;
            out_report->sa_final_hp         = sa.hp;
            out_report->orig_final_armour   = orig->armour;
            out_report->sa_final_armour     = sa.armour;
            out_report->orig_final_fuel     = orig->fuel;
            out_report->sa_final_fuel       = sa.fuel;
            out_report->orig_final_grounded = orig->grounded;
            out_report->sa_final_grounded   = sa.grounded;
            out_report->orig_final_result   = trace->has_footer ? trace->footer_result : orig->result;
            out_report->sa_final_result     = sa.result;
        }
    }

    free(sounds);
    free(net);
    if (dump != NULL) {
        int written = fprintf(dump, "E ticks=%u final_result=%d final_pos=%d,%d,%d final_hp=%d final_armour=%d\n",
                (unsigned)trace->frame_count, (int)last_sa.result, (int)last_sa.pos[0],
                (int)last_sa.pos[1], (int)last_sa.pos[2], (int)last_sa.hp, (int)last_sa.armour);
        free(dump_line);
        if (fclose(dump) != 0 || written < 0) return -1;
    }
    return 0;
}

static void json_escape(char *dst, size_t cap, const char *src)
{
    size_t pos = 0u;
    if (cap == 0u) return;
    while (*src != '\0' && pos + 2u < cap) {
        char c = *src++;
        if (c == '"' || c == '\\') {
            dst[pos++] = '\\';
            dst[pos++] = c;
        } else if ((unsigned char)c >= 0x20u) {
            dst[pos++] = c;
        }
    }
    dst[pos] = '\0';
}

int ow_trace_format_report_json(const ow_trace_file *trace,
                                const ow_trace_diff_report *rep,
                                char *out_buf, size_t out_cap)
{
    char esc_mission[128];
    char esc_fields[512];
    char esc_detail[1024];
    int n;

    if (trace == NULL || rep == NULL || out_buf == NULL || out_cap < 64u) {
        return -1;
    }
    json_escape(esc_mission, sizeof(esc_mission), trace->mission);
    json_escape(esc_fields, sizeof(esc_fields), rep->first_div_fields);
    json_escape(esc_detail, sizeof(esc_detail), rep->first_div_detail);

    n = snprintf(
        out_buf, out_cap,
        "{\"schema_version\":%u,\"mission\":\"%s\",\"original_sim\":%d,"
        "\"tick_rate\":%u,\"driver\":%d,\"ticks_compared\":%u,"
        "\"matched\":%s,\"first_div_tick\":%d,\"first_div_fields\":\"%s\","
        "\"first_div_detail\":\"%s\",\"first_div_delta\":%.2f,"
        "\"category_first_div\":{\"pos\":%d,\"heading\":%d,\"vel\":%d,"
        "\"hp\":%d,\"armour\":%d,\"fuel\":%d,\"weapon\":%d,\"grounded\":%d,"
        "\"mode\":%d,\"result\":%d,\"triggers\":%d,\"units\":%d,\"unit_flags\":%d},"
        "\"max_pos_err\":%.2f,\"max_pos_err_tick\":%d,"
        "\"orig_final\":{\"pos\":[%d,%d,%d],\"hp\":%d,\"armour\":%d,"
        "\"fuel\":%d,\"grounded\":%d,\"result\":%d,\"triggers\":%u},"
        "\"sa_final\":{\"pos\":[%d,%d,%d],\"hp\":%d,\"armour\":%d,"
        "\"fuel\":%d,\"grounded\":%d,\"result\":%d,\"triggers\":%u},"
        "\"load\":{\"draws\":%u,\"rng\":\"%s\"},"
        "\"draws\":{\"first_div\":%d,\"alike\":%u},"
        "\"frame_rng\":{\"continuous\":%s,\"synchronized_ticks\":%u,"
        "\"compared\":%u,\"alike\":%u,\"first_div\":%d},"
        "\"pictures\":{\"first_div\":%d,\"alike\":%u},"
        "\"sounds\":{\"first_div\":%d,\"alike\":%u}}",
        (unsigned)trace->schema_version,
        esc_mission,
        (int)trace->original_sim,
        (unsigned)trace->tick_rate,
        (int)trace->driver_id,
        (unsigned)rep->ticks_compared,
        rep->matched ? "true" : "false",
        (int)rep->first_div_tick,
        esc_fields,
        esc_detail,
        rep->first_div_delta,
        (int)rep->first_pos_tick,
        (int)rep->first_heading_tick,
        (int)rep->first_vel_tick,
        (int)rep->first_hp_tick,
        (int)rep->first_armour_tick,
        (int)rep->first_fuel_tick,
        (int)rep->first_weapon_tick,
        (int)rep->first_grounded_tick,
        (int)rep->first_mode_tick,
        (int)rep->first_result_tick,
        (int)rep->first_trigger_tick,
        (int)rep->first_unit_tick,
        (int)rep->first_unit_flags_tick,
        rep->max_pos_err,
        (int)rep->max_pos_err_tick,
        (int)rep->orig_final_pos[0], (int)rep->orig_final_pos[1], (int)rep->orig_final_pos[2],
        (int)rep->orig_final_hp, (int)rep->orig_final_armour,
        (int)rep->orig_final_fuel, (int)rep->orig_final_grounded,
        (int)rep->orig_final_result, (unsigned)rep->orig_total_triggers,
        (int)rep->sa_final_pos[0], (int)rep->sa_final_pos[1], (int)rep->sa_final_pos[2],
        (int)rep->sa_final_hp, (int)rep->sa_final_armour,
        (int)rep->sa_final_fuel, (int)rep->sa_final_grounded,
        (int)rep->sa_final_result, (unsigned)rep->sa_total_triggers,
        (unsigned)rep->load_draws,
        rep->load_rng < 0 ? "absent" : (rep->load_rng ? "match" : "mismatch"),
        (int)rep->draws_first_div, (unsigned)rep->draws_alike,
        rep->continuous ? "true" : "false", (unsigned)rep->synchronized_ticks,
        (unsigned)rep->frame_rng_compared, (unsigned)rep->frame_rng_alike, (int)rep->frame_rng_first_div,
        (int)rep->picture_first_div, (unsigned)rep->pictures_alike,
        (int)rep->sounds_first_div, (unsigned)rep->sounds_alike);

    if (n < 0 || (size_t)n >= out_cap) return -1;
    if (trace->has_net) {
        static const char *const names[4] = {"others", "points", "flags", "sent"};
        int k, more;
        n--; /* the last bracket */
        for (k = 0; k < 4; k++) {
            more = snprintf(out_buf + n, out_cap - (size_t)n, "%s\"%s\":{\"first_div\":%d,\"alike\":%u}%s",
                            k == 0 ? ",\"net\":{" : ",", names[k], (int)rep->net_first_div[k],
                            (unsigned)rep->net_alike[k], k == 3 ? "}}" : "");
            if (more < 0 || (size_t)more >= out_cap - (size_t)n) return -1;
            n += more;
        }
    }
    return n;
}
