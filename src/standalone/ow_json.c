/* OpenOutwars: just enough JSON for the session's state and for what goes through the lobby. */

#include "standalone/ow_json.h"

#include <stdio.h>
#include <string.h>

void ow_json_begin(ow_json_out *w, char *buf, size_t cap)
{
    w->buf      = buf;
    w->cap      = cap;
    w->pos      = 0u;
    w->overflow = cap == 0u;
    if (cap > 0u) buf[0] = '\0';
}

void ow_json_raw(ow_json_out *w, const char *text)
{
    size_t n;
    if (w->overflow || text == NULL) return;
    n = strlen(text);
    if (w->pos + n >= w->cap) {
        w->overflow = 1;
        return;
    }
    memcpy(w->buf + w->pos, text, n);
    w->pos += n;
    w->buf[w->pos] = '\0';
}

void ow_json_int(ow_json_out *w, long value)
{
    char text[32];
    (void)snprintf(text, sizeof text, "%ld", value);
    ow_json_raw(w, text);
}

void ow_json_str(ow_json_out *w, const char *text)
{
    const unsigned char *p = (const unsigned char *)(text != NULL ? text : "");
    ow_json_raw(w, "\"");
    while (*p != '\0' && !w->overflow) {
        const unsigned char c = *p++;
        char one[8];
        if (c == '"') {
            ow_json_raw(w, "\\\"");
        } else if (c == '\\') {
            ow_json_raw(w, "\\\\");
        } else if (c < 0x20u) {
            (void)snprintf(one, sizeof one, "\\u%04x", (unsigned)c);
            ow_json_raw(w, one);
        } else {
            one[0] = (char)c;
            one[1] = '\0';
            ow_json_raw(w, one);
        }
    }
    ow_json_raw(w, "\"");
}

const char *ow_json_space(const char *p)
{
    while (p != NULL && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static const char *json_skip_text(const char *p)
{
    if (p == NULL || *p != '"') return p;
    p++;
    while (*p != '\0') {
        if (*p == '\\' && p[1] != '\0') p += 2;
        else if (*p == '"') return p + 1;
        else p++;
    }
    return p;
}

const char *ow_json_skip(const char *p)
{
    p = ow_json_space(p);
    if (p == NULL || *p == '\0') return p;
    if (*p == '"') return json_skip_text(p);
    if (*p == '{' || *p == '[') {
        const char open = *p, close = open == '{' ? '}' : ']';
        int depth = 0;
        while (*p != '\0') {
            if (*p == '"') {
                p = json_skip_text(p);
                continue;
            }
            if (*p == open) depth++;
            else if (*p == close && --depth == 0) return p + 1;
            p++;
        }
        return p;
    }
    while (*p != '\0' && strchr(",}] \t\r\n", *p) == NULL) p++;
    return p;
}

int ow_json_text(const char *p, char *out, size_t cap)
{
    size_t n = 0u;
    if (p == NULL || *p != '"' || out == NULL || cap == 0u) return 0;
    p++;
    while (*p != '\0' && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            if (*p == '\0') return 0;
            c = *p++;
            if (c == 'r') c = '\r';
            else if (c == 'n') c = '\n';
            else if (c == 't') c = '\t';
        }
        if (n + 1u < cap) out[n++] = c;
    }
    if (*p != '"') return 0;
    out[n] = '\0';
    return 1;
}

const char *ow_json_find(const char *object, const char *key)
{
    const char *p = ow_json_space(object);
    if (p == NULL || *p != '{' || key == NULL) return NULL;
    p++;
    while (*p != '\0') {
        char here[64];
        p = ow_json_space(p);
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '"' || !ow_json_text(p, here, sizeof here)) return NULL; /* also at the end, a bracket */
        p = ow_json_space(json_skip_text(p));
        if (*p != ':') return NULL;
        p = ow_json_space(p + 1);
        if (strcmp(here, key) == 0) return p;
        p = ow_json_skip(p);
    }
    return NULL;
}

int ow_json_copy(const char *object, const char *key, char *out, size_t cap)
{
    const char *value = ow_json_find(object, key);
    size_t n;
    if (value == NULL || out == NULL || cap == 0u) return 0;
    n = (size_t)(ow_json_skip(value) - value);
    if (n == 0u || n >= cap) return 0;
    memcpy(out, value, n);
    out[n] = '\0';
    return 1;
}
