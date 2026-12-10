/* The shell script (.SPT) tokenizer, transcribed from the GOG exe:
 * spt_read_token (0x493508) over injected getc/ungetc and the game's
 * ctype table, and spt_keyword_id (0x4936A0), which linear-scans the
 * keyword table at
 * 0x52A040 - 87 entries of 81 bytes, an id byte then the name - with
 * strcmp and returns the matching id in AL, or 0xFF. The original
 * leaves the last strcmp result in EAX's upper bytes on the miss path
 * (it only ever writes AL); every parser caller consumes the byte, and
 * the replacement returns the clean value. */
#include "owhook.h"
#include <string.h>

static uint32_t spt_class(const uint8_t *ctable, uint8_t b)
{
    return ctable[(uint8_t)(b + 1)];
}

int32_t ow_spt_read_token(const uint8_t *ctable,
                          const ow_spt_stream_ops *ops,
                          void *stream, char *buf)
{
    uint8_t cur;
    int32_t s; /* the current byte sign-extended, as the original's
                  [esp-3] sar trick computes it */

    buf[0] = '\0';
    for (;;) {
        cur = (uint8_t)ops->getc_fn(stream);
        if (!(spt_class(ctable, cur) & 2))
            break;
    }
    s = (int8_t)cur;
    if (s == 0 || s == -1)
        return 0;

    if (s == ';') {
        do {
            cur = (uint8_t)ops->getc_fn(stream);
            s = (int8_t)cur;
        } while (s != '\n');
        (void)ow_spt_read_token(ctable, ops, stream, buf);
        return 1; /* the original forces 1 after the recursive call */
    }

    if (s == '"') {
        uint32_t n = 0;
        for (;;) {
            cur = (uint8_t)ops->getc_fn(stream);
            s = (int8_t)cur;
            if (s == '"')
                break;
            buf[n++] = (char)cur;
        }
        buf[n] = '\0';
        return 1;
    }

    if ((spt_class(ctable, cur) & 0xC0) || s == '_') {
        uint32_t n = 0;
        for (;;) {
            if (!(spt_class(ctable, cur) & 0xE0) && s != '_' && s != '.')
                break;
            buf[n++] = (char)cur;
            cur = (uint8_t)ops->getc_fn(stream);
            s = (int8_t)cur;
        }
        buf[n] = '\0';
        ops->ungetc_fn(stream, cur);
        return 1;
    }

    if ((spt_class(ctable, cur) & 0x20) || s == '-' || s == '+' || s == '#') {
        uint32_t n = 0;
        buf[n++] = (char)cur;
        for (;;) {
            cur = (uint8_t)ops->getc_fn(stream);
            if (!(spt_class(ctable, cur) & 0x20))
                break;
            buf[n++] = (char)cur;
        }
        buf[n] = '\0';
        ops->ungetc_fn(stream, cur);
        return 1;
    }

    return 1; /* any other character: consumed, token stays empty */
}

int32_t ow_atoi(const uint8_t *ctable, const char *s)
{
    const uint8_t *p = (const uint8_t *)s;
    uint32_t acc = 0;
    uint8_t sign;

    while (spt_class(ctable, *p) & 2)
        p++;
    sign = *p;
    if (sign == '+' || sign == '-')
        p++;
    while (spt_class(ctable, *p) & 0x20) {
        acc = acc * 10u + (uint32_t)(*p - '0');
        p++;
    }
    if (sign == '-')
        acc = 0u - acc;
    return (int32_t)acc;
}

int32_t ow_spt_keyword_id(const uint8_t *table, const char *token)
{
    int32_t i;
    for (i = 0; i <= 0x56; i++) {
        const uint8_t *entry = table + (size_t)i * 0x51;
        if (strcmp(token, (const char *)entry + 1) == 0)
            return entry[0];
    }
    return 0xFF;
}

/* control_ctor (0x490B34) and label_ctor (0x491618):
 * field initializers over the SPT control record. The
 * dword at +0xD8 is the class table pointer the caller
 * supplies (game values 0x526FB0 / 0x526F7C). */

static void spt_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}

static uint32_t spt_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

uint8_t *ow_control_ctor(uint8_t *record, uint32_t vtable)
{
    spt_wr32(record, 0x00, 0xFFFFFFFFu);
    record[0x04] = 0;
    spt_wr32(record, 0x18, 0xFFFFu);
    spt_wr32(record, 0x1C, 0x1414u);
    spt_wr32(record, 0x30, 0);
    spt_wr32(record, 0x88, 0);
    spt_wr32(record, 0x90, 0);
    spt_wr32(record, 0xBC, 0);
    spt_wr32(record, 0xC0, 0);
    spt_wr32(record, 0xD0, 0);
    spt_wr32(record, 0xD4, 0);
    spt_wr32(record, 0xA0, 0);
    spt_wr32(record, 0xC4, 1);
    spt_wr32(record, 0xC8, 0);
    spt_wr32(record, 0xCC, 0);
    spt_wr32(record, 0xA8, 0xFFFFFFFFu);
    spt_wr32(record, 0x0C, 0);
    spt_wr32(record, 0xA4, 0);
    spt_wr32(record, 0xB8, 0);
    spt_wr32(record, 0xD8, vtable);
    spt_wr32(record, 0x8C, spt_rd32(record, 0x90));
    {
        uint32_t a0 = spt_rd32(record, 0xA0);
        uint32_t c = spt_rd32(record, 0x0C);
        spt_wr32(record, 0x9C, a0);
        spt_wr32(record, 0x98, a0);
        spt_wr32(record, 0x94, a0);
        spt_wr32(record, 0x08, c);
        spt_wr32(record, 0x14, c);
        spt_wr32(record, 0x10, c);
    }
    return record;
}

uint8_t *ow_label_ctor(uint8_t *record, uint32_t control_vtable,
                       uint32_t label_vtable)
{
    size_t at;
    (void)ow_control_ctor(record, control_vtable);
    spt_wr32(record, 0x10F4, 0);
    for (at = 0x10F8; at <= 0x1110; at += 4)
        spt_wr32(record, at, 0);
    spt_wr32(record, 0xD8, label_vtable);
    record[0xDC] = 0;
    spt_wr32(record, 0x1118, 0);
    spt_wr32(record, 0x10DC, 0xFFFFFFu);
    spt_wr32(record, 0x10E0, 0xCEu);
    spt_wr32(record, 0x10E4, 0xFFFFu);
    spt_wr32(record, 0x10E8, 0x3F3F3Fu);
    spt_wr32(record, 0x10EC, 0xFF00u);
    spt_wr32(record, 0x10F0, 0);
    spt_wr32(record, 0x1114, spt_rd32(record, 0x1118));
    return record;
}
