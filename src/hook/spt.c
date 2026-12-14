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

/* The 8-dword zeroing helper at 0x490A58 shared by the
 * derived constructors. */
void ow_spt_zero8(uint8_t *p)
{
    size_t at;
    for (at = 0; at < 0x20; at += 4)
        spt_wr32(p, at, 0);
}

static int32_t spt_call(const ow_spt_ctor_ops *ops, uint32_t va,
                        int32_t eax)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    return ops->call_regs(va, &a);
}

uint8_t *ow_scrollbar_ctor(uint8_t *record, uint32_t control_vtable,
                           uint32_t scrollbar_vtable,
                           const ow_spt_ctor_ops *ops)
{
    (void)ow_control_ctor(record, control_vtable);
    ow_spt_zero8(record + 0x1A4);
    ow_spt_zero8(record + 0x1C4);
    ow_spt_zero8(record + 0x1E4);
    ow_spt_zero8(record + 0x204);
    spt_wr32(record, 0xD8, scrollbar_vtable);
    spt_wr32(record, 0x23C, 0);
    spt_wr32(record, 0x240, 0);
    spt_wr32(record, 0x244, 0x18);
    spt_wr32(record, 0x248, 0x68);
    spt_wr32(record, 0x274, 0);
    spt_wr32(record, 0x278, 0);
    spt_wr32(record, 0xDC, spt_rd32(record, 0x23C));
    spt_wr32(record, 0xE0, spt_rd32(record, 0x240));
    spt_wr32(record, 0x10C, 1);
    spt_wr32(record, 0xE4,
             spt_rd32(record, 0x23C) + spt_rd32(record, 0x244));
    spt_wr32(record, 0x170, 2);
    spt_wr32(record, 0xE8,
             spt_rd32(record, 0x240) + spt_rd32(record, 0x248));
    spt_wr32(record, 0x24C, 1);
    spt_wr32(record, 0x270, 0);
    spt_wr32(record, 0x26C, 0);
    spt_wr32(record, 0x250, 0);
    spt_wr32(record, 0x254, 0);
    spt_wr32(record, 0x258, 0);
    spt_wr32(record, 0x160, 0);
    spt_wr32(record, 0x158, 1);
    spt_wr32(record, 0x174, 2);
    spt_wr32(record, 0xEC, 0);
    spt_wr32(record, 0xF0, 0xA);
    spt_wr32(record, 0xFC, 5);
    spt_wr32(record, 0x104, 0x14);
    spt_wr32(record, 0x108, 0x14);
    ow_scrollbar_layout_a(record);
    spt_wr32(record, 0x140, 0x14);
    spt_wr32(record, 0x144, 0x14);
    ow_scrollbar_layout_b(record);
    spt_wr32(record, 0x180, 0x808080u);
    spt_wr32(record, 0x184, 0xFFFFFFu);
    spt_wr32(record, 0x178, 0xFF0000u);
    spt_wr32(record, 0x17C, 0x3F0000u);
    spt_wr32(record, 0x15C, 1);
    spt_wr32(record, 0x100, 0xFFFFFFFFu);
    spt_wr32(record, 0x27C, 0);
    spt_wr32(record, 0x224, 0);
    spt_wr32(record, 0x228, 0);
    spt_wr32(record, 0x22C, 0);
    spt_wr32(record, 0x230, 0);
    spt_wr32(record, 0x234, 0);
    spt_wr32(record, 0x238, 0);
    spt_wr32(record, 0x268, 0);
    spt_wr32(record, 0xFC, 0);
    spt_wr32(record, 0x190, 0x8000u);
    return record;
}

uint8_t *ow_hscrollbar_ctor(uint8_t *record,
                            uint32_t control_vtable,
                            uint32_t scrollbar_vtable,
                            uint32_t hscrollbar_vtable,
                            const ow_spt_ctor_ops *ops)
{
    (void)ow_scrollbar_ctor(record, control_vtable,
                            scrollbar_vtable, ops);
    spt_wr32(record, 0xD8, hscrollbar_vtable);
    spt_wr32(record, 0x24C, 0);
    return record;
}

uint8_t *ow_vscrollbar_ctor(uint8_t *record,
                            uint32_t control_vtable,
                            uint32_t scrollbar_vtable,
                            uint32_t vscrollbar_vtable,
                            const ow_spt_ctor_ops *ops)
{
    (void)ow_scrollbar_ctor(record, control_vtable,
                            scrollbar_vtable, ops);
    spt_wr32(record, 0xD8, vscrollbar_vtable);
    spt_wr32(record, 0x24C, 1);
    return record;
}

uint8_t *ow_animation_ctor(uint8_t *record,
                           uint32_t control_vtable,
                           uint32_t animation_vtable)
{
    size_t at;
    (void)ow_control_ctor(record, control_vtable);
    spt_wr32(record, 0xD8, animation_vtable);
    for (at = 0x2F0; at <= 0x3EC; at += 4)
        spt_wr32(record, at, 0);
    spt_wr32(record, 0x2DC, 0);
    spt_wr32(record, 0xA4, 1);
    spt_wr32(record, 0x2E4, 0xFFFFFFFFu);
    spt_wr32(record, 0x2E0, 0);
    return record;
}

uint8_t *ow_textbox_ctor(uint8_t *record, uint32_t control_vtable,
                         uint32_t textbox_vtable,
                         const void *fn_table,
                         const ow_spt_ctor_ops *ops)
{
    ow_cb_args a;
    (void)ow_control_ctor(record, control_vtable);
    ow_spt_zero8(record + 0x354);
    spt_wr32(record, 0xD8, textbox_vtable);
    spt_wr32(record, 0xDC, 0);
    spt_wr32(record, 0xE0, 0);
    spt_wr32(record, 0xE4, 0);
    spt_wr32(record, 0xE8, 0);
    spt_wr32(record, 0x37C, 0);
    spt_wr32(record, 0x380, 0);
    spt_wr32(record, 0x320, 0);
    spt_wr32(record, 0x324, 0x1F1F1Fu);
    spt_wr32(record, 0x328, 0x1F1F1Fu);
    spt_wr32(record, 0x32C, 0);
    spt_wr32(record, 0x330, 0x7F7F7Fu);
    spt_wr32(record, 0x334, 0xFFFFFFu);
    spt_wr32(record, 0x338, 0xFFFFu);
    spt_wr32(record, 0x33C, 0x3F3F3Fu);
    spt_wr32(record, 0x340, 0xFF00u);
    spt_wr32(record, 0x30C, 0);
    spt_wr32(record, 0x310, 0);
    spt_wr32(record, 0x314, 0);
    spt_wr32(record, 0x318, 0);
    spt_wr32(record, 0xEC, 2);
    spt_wr32(record, 0x344, 0);
    spt_wr32(record, 0x34C, 0);
    spt_wr32(record, 0x350, 0);
    spt_wr32(record, 0x31C, 0);
    spt_wr32(record, 0x378, 0);
    spt_wr32(record, 0x2FC, 0);
    spt_wr32(record, 0x300, 0);
    spt_wr32(record, 0x304, 0);
    spt_wr32(record, 0x308, 0);
    spt_wr32(record, 0x348, 1);
    memset(&a, 0, sizeof a);
    a.stack[0] = (int32_t)(uintptr_t)(record + 0xFC);
    a.stack[1] = (int32_t)(uintptr_t)fn_table;
    (void)ops->call_indirect(&a);
    spt_wr32(record, 0x374, 0);
    return record;
}

static void spt_indirect2(const ow_spt_ctor_ops *ops, const void *arg0,
                          const void *arg1)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.stack[0] = (int32_t)(uintptr_t)arg0;
    a.stack[1] = (int32_t)(uintptr_t)arg1;
    (void)ops->call_indirect(&a);
}

/* 0x44B654. The constructor uses the same item initialization. */
uint8_t *ow_listbox_reset(uint8_t *record, const void *fn_table,
                          const ow_spt_ctor_ops *ops)
{
    int32_t i;
    spt_wr32(record, 0xB8, 1);
    for (i = 0; i < 0x96; i++) {
        uint8_t *item = record + 0x220 + (size_t)i * 0x220;
        spt_wr32(record, 0xB8, 1);
        spt_indirect2(ops, record + 0x108 + (size_t)i * 0x220,
                      fn_table);
        spt_wr32(item, 0xE8, 0);
        spt_wr32(item, 0xEC, 0xFFFFFFFFu);
        spt_wr32(item, 0xF0, 0xFFFFFFFFu);
        spt_wr32(item, 0x104, (uint32_t)i);
        spt_wr32(record, 0x13FC8 + (size_t)i * 4, 0);
    }
    spt_wr32(record, 0xE0, 0);
    spt_wr32(record, 0xE4, 0);
    spt_wr32(record, 0xE8, 0);
    spt_wr32(record, 0xDC, 0xFFFFFFFFu);
    return record;
}

uint8_t *ow_listbox_ctor(uint8_t *record, uint32_t control_vtable,
                         uint32_t scrollbar_vtable,
                         uint32_t listbox_vtable,
                         const void *fn_table,
                         const ow_spt_ctor_ops *ops)
{
    uint8_t *scrollbar;
    (void)ow_control_ctor(record, control_vtable);
    ow_spt_zero8(record + 0x14278);
    spt_wr32(record, 0xD8, listbox_vtable);
    spt_wr32(record, 0xDC, 0xFFFFFFFFu);
    spt_wr32(record, 0xE0, 0);
    spt_wr32(record, 0xE4, 0);
    spt_wr32(record, 0xE8, 0);
    spt_wr32(record, 0x142A0, 0);
    spt_wr32(record, 0x142A4, 0);
    spt_wr32(record, 0xF4, 0);
    spt_wr32(record, 0xF8, 0);
    spt_wr32(record, 0xFC, 0);
    spt_wr32(record, 0x142AC, 0);
    spt_wr32(record, 0x142B0, 1);
    spt_wr32(record, 0x14230, 0);
    spt_wr32(record, 0x1429C, 0);
    spt_wr32(record, 0x14298, 0);
    scrollbar = (uint8_t *)(uintptr_t)spt_call(ops, 0x4D91AC, 0x280);
    if (scrollbar != NULL)
        (void)ow_scrollbar_ctor(scrollbar, control_vtable,
                                scrollbar_vtable, ops);
    spt_wr32(record, 0x142A8, (uint32_t)(uintptr_t)scrollbar);
    if (scrollbar != NULL) {
        ow_scrollbar_set_224(scrollbar,
                             (int32_t)(uintptr_t)record);
        ow_scrollbar_set_15c(scrollbar, 0);
    }
    spt_wr32(record, 0x104, 1);
    spt_wr32(record, 0x100, 0);
    spt_wr32(record, 0x14234, 0xFFFFFFu);
    spt_wr32(record, 0x14238, 0xFFFFu);
    spt_wr32(record, 0x1423C, 0xFF00u);
    spt_wr32(record, 0x14240, 0x3F3F3Fu);
    spt_wr32(record, 0x14244, 0x7F0000u);
    spt_wr32(record, 0x14248, 0xFF0000u);
    spt_wr32(record, 0x1424C, 0x200000u);
    spt_wr32(record, 0x14250, 0x7F0000u);
    spt_wr32(record, 0x14254, 0xBF0000u);
    spt_wr32(record, 0x14258, 0x1F1F1Fu);
    spt_wr32(record, 0x14260, 1);
    spt_wr32(record, 0x14264, 0);
    spt_wr32(record, 0x14268, 0);
    spt_wr32(record, 0x1426C, 0x64);
    spt_wr32(record, 0x14270, 0x64);
    spt_wr32(record, 0x14274, 0);
    (void)ow_listbox_reset(record, fn_table, ops);
    spt_wr32(record, 0xCC, 1);
    return record;
}

uint8_t *ow_listview_ctor(uint8_t *record, uint32_t control_vtable,
                          uint32_t scrollbar_vtable,
                          uint32_t listview_vtable,
                          const void *item_fn_table,
                          const ow_spt_ctor_ops *ops)
{
    uint8_t *scrollbar;
    size_t at;
    int32_t i;
    (void)ow_control_ctor(record, control_vtable);
    ow_spt_zero8(record + 0xC4444);
    spt_wr32(record, 0xD8, listview_vtable);
    spt_wr32(record, 0xDC, 0xFFFFFFFFu);
    spt_wr32(record, 0xE0, 0);
    spt_wr32(record, 0xE4, 0);
    spt_wr32(record, 0xE8, 0);
    spt_wr32(record, 0xEC, 0);
    spt_wr32(record, 0xC4470, 0);
    spt_wr32(record, 0xC4474, 0);
    spt_wr32(record, 0xF4, 0);
    spt_wr32(record, 0xF8, 0);
    spt_wr32(record, 0xFC, 0);
    spt_wr32(record, 0xB8, 0);
    spt_wr32(record, 0x100, 0);
    spt_wr32(record, 0x154, 0);
    spt_wr32(record, 0x158, 0);
    spt_wr32(record, 0x15C, 1);
    spt_wr32(record, 0xC4478, 0);
    spt_wr32(record, 0xC447C, 1);
    spt_wr32(record, 0xC43FC, 0);
    spt_wr32(record, 0xC446C, 0);
    spt_wr32(record, 0xC4468, 0);
    scrollbar = (uint8_t *)(uintptr_t)spt_call(ops, 0x4D91AC, 0x280);
    if (scrollbar != NULL)
        (void)ow_scrollbar_ctor(scrollbar, control_vtable,
                                scrollbar_vtable, ops);
    spt_wr32(record, 0xC4464, (uint32_t)(uintptr_t)scrollbar);
    if (scrollbar != NULL) {
        ow_scrollbar_set_228(scrollbar,
                             (int32_t)(uintptr_t)record);
        ow_scrollbar_set_15c(scrollbar, 0);
    }
    spt_wr32(record, 0x194, 0);
    spt_wr32(record, 0x18C, 0);
    spt_wr32(record, 0x190, 0);
    spt_wr32(record, 0x198, 1);
    spt_wr32(record, 0x19C, 1);
    spt_wr32(record, 0x1A0, 0);
    spt_wr32(record, 0xC4400, 0xFFFFFFu);
    spt_wr32(record, 0xC4404, 0xFFFFu);
    spt_wr32(record, 0xC4408, 0xFF00u);
    spt_wr32(record, 0xC440C, 0x3F3F3Fu);
    spt_wr32(record, 0xC4410, 0x7F0000u);
    spt_wr32(record, 0xC4414, 0xFF0000u);
    spt_wr32(record, 0xC4418, 0x200000u);
    spt_wr32(record, 0xC441C, 0x7F0000u);
    spt_wr32(record, 0xC4420, 0xBF0000u);
    spt_wr32(record, 0xC4424, 0x1F1F1Fu);
    spt_wr32(record, 0xC442C, 1);
    spt_wr32(record, 0xC4430, 0);
    spt_wr32(record, 0xC4434, 0);
    spt_wr32(record, 0xC4438, 0x64);
    spt_wr32(record, 0xC443C, 0x64);
    spt_wr32(record, 0xC4440, 0);
    for (at = 4; at <= 0x28; at += 4) {
        spt_wr32(record, at + 0x128, 0);
        spt_wr32(record, at + 0x100, 0);
    }
    spt_wr32(record, 0xB8, 1);
    for (i = 0; i < 0x96; i++) {
        ow_listview_item_init(record, i, item_fn_table, ops);
        spt_wr32(record, 0xC4194 + (size_t)i * 4, 0);
    }
    spt_wr32(record, 0xE0, 0);
    spt_wr32(record, 0xE4, 0);
    spt_wr32(record, 0xE8, 0);
    spt_wr32(record, 0xEC, 0);
    spt_wr32(record, 0x15C, 1);
    spt_wr32(record, 0xDC, 0xFFFFFFFFu);
    spt_wr32(record, 0xCC, 1);
    return record;
}

/* scrollbar field setters (0x48ADC8, 0x48ADD0, 0x48B1E4),
 * the two scrollbar layout helpers (0x48AF7C, 0x48B0F8)
 * and listview_item_init (0x44BC40). */

void ow_scrollbar_set_224(uint8_t *scrollbar, int32_t value)
{
    spt_wr32(scrollbar, 0x224, (uint32_t)value);
}

void ow_scrollbar_set_228(uint8_t *scrollbar, int32_t value)
{
    spt_wr32(scrollbar, 0x228, (uint32_t)value);
}

void ow_scrollbar_set_15c(uint8_t *scrollbar, int32_t value)
{
    spt_wr32(scrollbar, 0x15C, (uint32_t)value);
}

static int32_t spt_s32(const uint8_t *p, size_t at)
{
    return (int32_t)spt_rd32(p, at);
}

void ow_scrollbar_layout_a(uint8_t *record)
{
    spt_wr32(record, 0x110,
             (uint32_t)(spt_s32(record, 0x23C)
                        + spt_s32(record, 0x170)));
    spt_wr32(record, 0x114,
             (uint32_t)(spt_s32(record, 0x240)
                        + spt_s32(record, 0x170)));
    spt_wr32(record, 0x118,
             (uint32_t)(spt_s32(record, 0x110)
                        + spt_s32(record, 0x104)));
    spt_wr32(record, 0x11C,
             (uint32_t)(spt_s32(record, 0x114)
                        + spt_s32(record, 0x108)));
    if (spt_s32(record, 0x24C) == 1) {
        int32_t tmp;
        spt_wr32(record, 0x120,
                 (uint32_t)(spt_s32(record, 0x23C)
                            + spt_s32(record, 0x170)));
        tmp = spt_s32(record, 0x240) + spt_s32(record, 0x248)
              - spt_s32(record, 0x170);
        spt_wr32(record, 0x12C, (uint32_t)tmp);
        spt_wr32(record, 0x124,
                 (uint32_t)(tmp - spt_s32(record, 0x108)));
        spt_wr32(record, 0x128,
                 (uint32_t)(spt_s32(record, 0x120)
                            + spt_s32(record, 0x104)));
    } else {
        spt_wr32(record, 0x128,
                 (uint32_t)(spt_s32(record, 0x23C)
                            + spt_s32(record, 0x244)
                            - spt_s32(record, 0x170)));
        spt_wr32(record, 0x124,
                 (uint32_t)(spt_s32(record, 0x240)
                            + spt_s32(record, 0x170)));
        spt_wr32(record, 0x120,
                 (uint32_t)(spt_s32(record, 0x128)
                            - spt_s32(record, 0x104)));
        spt_wr32(record, 0x12C,
                 (uint32_t)(spt_s32(record, 0x124)
                            + spt_s32(record, 0x108)));
    }
}

void ow_scrollbar_layout_b(uint8_t *record)
{
    int32_t tail;
    if (spt_s32(record, 0x24C) == 1) {
        spt_wr32(record, 0x130,
                 (uint32_t)(spt_s32(record, 0x23C)
                            + spt_s32(record, 0x170)));
        spt_wr32(record, 0x134, spt_rd32(record, 0x150));
    } else {
        spt_wr32(record, 0x130, spt_rd32(record, 0x150));
        spt_wr32(record, 0x134,
                 (uint32_t)(spt_s32(record, 0x240)
                            + spt_s32(record, 0x170)));
    }
    spt_wr32(record, 0x138,
             (uint32_t)(spt_s32(record, 0x130)
                        + spt_s32(record, 0x140)));
    tail = spt_s32(record, 0x134) + spt_s32(record, 0x144);
    spt_wr32(record, 0x13C, (uint32_t)tail);
}

void ow_listview_item_init(uint8_t *record, int32_t index,
                           const void *fn_table,
                           const ow_spt_ctor_ops *ops)
{
    uint8_t *item = record + (size_t)((uint32_t)index * 5352u);
    uint8_t *base = item + 0x1A4;
    int32_t i;
    spt_wr32(record, 0xB8, 1);
    for (i = 0; i < 10; i++) {
        spt_indirect2(ops, base + (size_t)i * 0x200, fn_table);
        spt_wr32(item, 0x15AC + (size_t)i * 4, 0xFFFFFFFFu);
    }
    spt_wr32(item, 0x15A8, 0xFFFFFFFFu);
    spt_wr32(item, 0x15D4, 0xFFFFFFFFu);
    spt_wr32(item, 0x15A4, 0);
    spt_wr32(item, 0x1688, (uint32_t)index);
}

/* container_ctor (0x4202A0), container_finish
 * (0x4203C8) and container_add (0x420400). */

uint8_t *ow_container_ctor(uint8_t *record, uint32_t control_vtable,
                           uint32_t container_vtable)
{
    size_t at;
    (void)ow_control_ctor(record, control_vtable);
    ow_spt_zero8(record + 0x13C);
    spt_wr32(record, 0xD8, container_vtable);
    spt_wr32(record, 0xDC, 0);
    spt_wr32(record, 0xE4, 0);
    for (at = 0xE8; at <= 0x10C; at += 4)
        spt_wr32(record, at, 0);
    spt_wr32(record, 0x124, 0);
    spt_wr32(record, 0x128, 0);
    spt_wr32(record, 0x12C, 0);
    spt_wr32(record, 0x130, 0xFFu);
    spt_wr32(record, 0x134, 0xFFFF00u);
    spt_wr32(record, 0x138, 0x202020u);
    spt_wr32(record, 0x120, 0);
    return record;
}

void ow_container_finish(uint8_t *record)
{
    spt_wr32(record, 0x110, spt_rd32(record, 0x8));
    spt_wr32(record, 0x114, spt_rd32(record, 0xC));
    spt_wr32(record, 0x118,
             (uint32_t)(spt_s32(record, 0x8)
                        + spt_s32(record, 0x10)));
    spt_wr32(record, 0x11C,
             (uint32_t)(spt_s32(record, 0xC)
                        + spt_s32(record, 0x14)));
}

int32_t ow_container_add(uint8_t *record, int32_t item)
{
    uint32_t count = spt_rd32(record, 0xDC);
    spt_wr32(record, 0xE8 + (size_t)count * 4, (uint32_t)item);
    count++;
    spt_wr32(record, 0xDC, count);
    return (int32_t)count;
}

/* scrollbar_finish (0x48AB40), scrollbar_set_rect
 * (0x48AC50, ret 4), scrollbar_thumb (0x48AD4C),
 * scrollbar_set_27c (0x48ADC0) and textbox_finish
 * (0x4A45E8). */

void ow_scrollbar_set_27c(uint8_t *scrollbar, int32_t value)
{
    spt_wr32(scrollbar, 0x27C, (uint32_t)value);
}

void ow_scrollbar_thumb(uint8_t *record)
{
    uint32_t range = spt_rd32(record, 0xF0) - spt_rd32(record, 0xEC);
    uint32_t span = spt_rd32(record, 0x14C)
                    - spt_rd32(record, 0x148);
    uint32_t step = (span << 8) / range;
    spt_wr32(record, 0xF4, step);
    spt_wr32(record, 0xF8, range / span);
    spt_wr32(record, 0x150,
             spt_rd32(record, 0x148)
                 + ((step * spt_rd32(record, 0xFC)) >> 8));
    spt_wr32(record, 0x154, step >> 8);
}

static void scrollbar_finish_tail(uint8_t *record)
{
    spt_wr32(record, 0xDC, spt_rd32(record, 0x23C));
    spt_wr32(record, 0xE0, spt_rd32(record, 0x240));
    spt_wr32(record, 0xE4,
             (uint32_t)(spt_s32(record, 0x23C)
                        + spt_s32(record, 0x244)));
    spt_wr32(record, 0xE8,
             (uint32_t)(spt_s32(record, 0x240)
                        + spt_s32(record, 0x248)));
    ow_scrollbar_layout_a(record);
    if (spt_s32(record, 0x24C) == 1) {
        spt_wr32(record, 0x148, spt_rd32(record, 0x11C));
        spt_wr32(record, 0x14C,
                 (uint32_t)(spt_s32(record, 0x124)
                            - spt_s32(record, 0x140)));
    } else {
        spt_wr32(record, 0x148, spt_rd32(record, 0x118));
        spt_wr32(record, 0x14C,
                 (uint32_t)(spt_s32(record, 0x120)
                            - spt_s32(record, 0x140)));
    }
    ow_scrollbar_thumb(record);
    ow_scrollbar_layout_b(record);
    spt_wr32(record, 0x22C, 1);
}

void ow_scrollbar_finish(uint8_t *record,
                         const ow_spt_ctor_ops *ops)
{
    size_t at;
    spt_wr32(record, 0x23C, spt_rd32(record, 0x8));
    spt_wr32(record, 0x240, spt_rd32(record, 0xC));
    spt_wr32(record, 0x244, spt_rd32(record, 0x10));
    spt_wr32(record, 0x248, spt_rd32(record, 0x14));
    scrollbar_finish_tail(record);
    spt_wr32(record, 0x268,
             (uint32_t)(spt_s32(record, 0x244) + 2));
    for (at = 0; at < 0x10; at += 4) {
        uint32_t v = spt_rd32(record, at + 0x204);
        if (v != 0) {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)v;
            a.edx = a.ebx = a.ecx = 0xFF; /* white color key, 0x48AC40 */
            (void)ops->call_regs(0x4F466C, &a);
        }
    }
}

void ow_scrollbar_set_rect(uint8_t *record, int32_t x, int32_t y,
                           int32_t w, int32_t h,
                           const ow_spt_ctor_ops *ops)
{
    (void)ops;
    spt_wr32(record, 0x23C, (uint32_t)x);
    spt_wr32(record, 0x240, (uint32_t)y);
    spt_wr32(record, 0x244, (uint32_t)w);
    spt_wr32(record, 0x248, (uint32_t)h);
    scrollbar_finish_tail(record);
}

void ow_textbox_finish(uint8_t *record)
{
    uint32_t f;
    if (spt_rd32(record, 0x31C) == 0) {
        spt_wr32(record, 0x30C,
                 (uint32_t)(spt_s32(record, 0x8) + 4));
        spt_wr32(record, 0x310,
                 (uint32_t)(spt_s32(record, 0xC) + 2));
        spt_wr32(record, 0x314,
                 (uint32_t)(spt_s32(record, 0x10) - 8));
        spt_wr32(record, 0x31C, 1);
        spt_wr32(record, 0x318,
                 (uint32_t)(spt_s32(record, 0x14) - 4));
    }
    spt_wr32(record, 0x2FC, spt_rd32(record, 0x8));
    spt_wr32(record, 0x300, spt_rd32(record, 0xC));
    spt_wr32(record, 0x304,
             (uint32_t)(spt_s32(record, 0x8)
                        + spt_s32(record, 0x10)));
    spt_wr32(record, 0x308,
             (uint32_t)(spt_s32(record, 0xC)
                        + spt_s32(record, 0x14)));
    /* The flag cascades below OR a bit into the low byte
     * and test the whole dword for zero, which can never
     * hold - so none of the guarded copies ever run.
     * Transcribed literally (dead as compiled). */
    f = spt_rd32(record, 0x344);
    if (((f & ~0xFFu) | ((f & 0xFFu) | 0x10u)) != 0) {
        if (((f & ~0xFFu) | ((f & 0xFFu) | 0x20u)) == 0)
            spt_wr32(record, 0x334, spt_rd32(record, 0x330));
        if (((f & ~0xFFu) | ((f & 0xFFu) | 0x40u)) == 0)
            spt_wr32(record, 0x338, spt_rd32(record, 0x330));
        if (((f & ~0xFFu) | ((f & 0xFFu) | 0x80u)) == 0)
            spt_wr32(record, 0x33C, spt_rd32(record, 0x330));
    }
    if (((f & ~0xFFu) | ((f & 0xFFu) | 0x01u)) != 0) {
        if (((f & ~0xFFu) | ((f & 0xFFu) | 0x02u)) == 0)
            spt_wr32(record, 0x324, spt_rd32(record, 0x320));
        if (((f & ~0xFFu) | ((f & 0xFFu) | 0x04u)) == 0)
            spt_wr32(record, 0x328, spt_rd32(record, 0x320));
        if (((f & ~0xFFu) | ((f & 0xFFu) | 0x08u)) == 0)
            spt_wr32(record, 0x32C, spt_rd32(record, 0x320));
    }
}

/* control_dirty (0x490C24), control_sync (0x490C7C),
 * scrollbar_dirty (0x48A9F0) and scrollbar_sync
 * (0x48AA4C): live fields are compared against /
 * copied into their shadow fields. */

int32_t ow_control_dirty(const uint8_t *record)
{
    if ((int32_t)spt_rd32(record, 1) >> 0x18
        != (int32_t)spt_rd32(record, 0xA8))
        return 1;
    if (spt_rd32(record, 0xAC) != spt_rd32(record, 0xBC))
        return 1;
    if (spt_rd32(record, 0xB0) != spt_rd32(record, 0xC4))
        return 1;
    if (spt_rd32(record, 0xB4) != spt_rd32(record, 0xC8))
        return 1;
    if (spt_rd32(record, 0xB8) != 0)
        return 1;
    return 0;
}

void ow_control_sync(uint8_t *record)
{
    spt_wr32(record, 0xB8, 0);
    spt_wr32(record, 0xA8,
             (uint32_t)((int32_t)spt_rd32(record, 1) >> 0x18));
    spt_wr32(record, 0xAC, spt_rd32(record, 0xBC));
    spt_wr32(record, 0xB0, spt_rd32(record, 0xC4));
    spt_wr32(record, 0xB4, spt_rd32(record, 0xC8));
}

int32_t ow_scrollbar_dirty(const uint8_t *record)
{
    if (ow_control_dirty(record) != 0)
        return 1;
    if (spt_rd32(record, 0x100) != spt_rd32(record, 0xFC))
        return 1;
    if (spt_rd32(record, 0x250) != spt_rd32(record, 0x25C))
        return 1;
    if (spt_rd32(record, 0x254) != spt_rd32(record, 0x260))
        return 1;
    if (spt_rd32(record, 0x264) != spt_rd32(record, 0x258))
        return 1;
    return 0;
}

void ow_scrollbar_sync(uint8_t *record)
{
    ow_control_sync(record);
    spt_wr32(record, 0x100, spt_rd32(record, 0xFC));
    spt_wr32(record, 0x25C, spt_rd32(record, 0x250));
    spt_wr32(record, 0x260, spt_rd32(record, 0x254));
    spt_wr32(record, 0x264, spt_rd32(record, 0x258));
}

/* spt_parse_common_attrs (0x49398C): the shared
 * keyword dispatch. Ids are the byte from the SPT
 * keyword table; unhandled ids return 0, handled 1. */
static int32_t ca_read_int(const uint8_t *ctable,
                           const ow_spt_stream_ops *ops,
                           void *stream, char *buf)
{
    (void)ow_spt_read_token(ctable, ops, stream, buf);
    return ow_atoi(ctable, buf);
}

static int32_t ca_read_pairs(uint8_t *record, int32_t final_field,
                             const uint8_t *ctable,
                             const ow_spt_stream_ops *ops,
                             void *stream, char *buf)
{
    uint8_t *points = record + (final_field >= 0 ? 0x58 : 0x38);
    int32_t count = 0;
    int32_t done = 0;
    while (!done) {
        int32_t c;
        uint8_t saved;
        int32_t x = ca_read_int(ctable, ops, stream, buf);
        int32_t y = ca_read_int(ctable, ops, stream, buf);
        /* Consume extra pairs without overwriting the next control field. */
        if (count < 4) {
            spt_wr32(points, (size_t)count * 8, (uint32_t)x);
            spt_wr32(points, (size_t)count * 8 + 4, (uint32_t)y);
            count++;
        }
        c = ops->getc_fn(stream);
        saved = (uint8_t)c;
        if ((c & 0xFF) == 0 || (c & 0xFF) == 0xFF) {
            done = 1;
        } else {
            ops->ungetc_fn(stream, saved);
            if (saved == ',')
                (void)ow_spt_read_token(ctable, ops, stream, buf);
            else
                done = 1;
        }
    }
    if (final_field >= 0) {
        spt_wr32(record, 0x34, (uint32_t)count);
        spt_wr32(record, (size_t)final_field,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
    } else {
        spt_wr32(record, 0x88, 1);
        spt_wr32(record, 0x30, (uint32_t)count);
    }
    return 1;
}

static void ca_rect(uint8_t *points, int32_t v0, int32_t v1,
                    int32_t v2, int32_t v3)
{
    int32_t pts[4][2];
    int32_t i;
    pts[0][0] = v0;
    pts[0][1] = v1;
    pts[1][0] = v0;
    pts[1][1] = v1 + v3;
    pts[2][0] = v0 + v2;
    pts[2][1] = v1 + v3;
    pts[3][0] = v0 + v2;
    pts[3][1] = v1;
    for (i = 0; i < 4; i++) {
        spt_wr32(points, (size_t)i * 8, (uint32_t)pts[i][0]);
        spt_wr32(points, (size_t)i * 8 + 4, (uint32_t)pts[i][1]);
    }
}

int32_t ow_spt_parse_common_attrs(uint8_t *control, int32_t keyword,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream)
{
    char buf[0x100];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    int32_t v0, v1, v2, v3;
    switch (id) {
    case 0x15: /* LOCATION */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0x08, (uint32_t)v0);
        spt_wr32(control, 0x0C, (uint32_t)v1);
        return 1;
    case 0x16: /* DIMENSIONS */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0x10, (uint32_t)v0);
        spt_wr32(control, 0x14, (uint32_t)v1);
        return 1;
    case 0x25: /* FOCUS_RECTANGLE */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        v2 = ca_read_int(ctable, ops, stream, buf);
        v3 = ca_read_int(ctable, ops, stream, buf);
        ca_rect(control + 0x58, v0, v1, v2, v3);
        spt_wr32(control, 0x34, 4);
        spt_wr32(control, 0xD0, 1);
        return 1;
    case 0x26: /* FOCUS_AREA */
        return ca_read_pairs(control, 0x94, ctable, ops, stream,
                             buf);
    case 0x3F: /* HOTSPOT */
        return ca_read_pairs(control, -1, ctable, ops, stream, buf);
    case 0x40: /* HOTSPOTRECT */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        v2 = ca_read_int(ctable, ops, stream, buf);
        v3 = ca_read_int(ctable, ops, stream, buf);
        ca_rect(control + 0x38, v0, v1, v2, v3);
        spt_wr32(control, 0x88, 1);
        spt_wr32(control, 0x30, 4);
        if (spt_rd32(control, 0xD0) == 0) {
            memcpy(control + 0x58, control + 0x38, 4 * 8);
            spt_wr32(control, 0x34, 4);
        }
        return 1;
    case 0x41: /* RIGHT */
        spt_wr32(control, 0x94,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
        return 1;
    case 0x42: /* LEFT */
        spt_wr32(control, 0x98,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
        return 1;
    case 0x43: /* ABOVE */
        spt_wr32(control, 0x9C,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
        return 1;
    case 0x44: /* BELOW */
        spt_wr32(control, 0xA0,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
        return 1;
    case 0x45: /* NEXT */
        spt_wr32(control, 0x8C,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
        return 1;
    case 0x46: /* PREV */
        spt_wr32(control, 0x90,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
        return 1;
    case 0x4A: /* INVISIBLE */
        spt_wr32(control, 0xC4, 0);
        return 1;
    case 0x4B: /* DISABLED */
        control[0x04] = 1;
        spt_wr32(control, 0xC8, 1);
        return 1;
    default:
        return 0;
    }
}

/* spt_load_picture (0x490650) and spt_parse_pictures
 * (0x4936D8). */

int32_t ow_spt_load_picture(const char *dir, const char *name,
                            uint32_t *out_slot, uint32_t pcx_vtable,
                            uint32_t tim_vtable,
                            const ow_spt_pic_ops *ops)
{
    char buf[0x200];
    size_t n = 0;
    const char *p;
    const char *ext;
    uint32_t size, vtable;
    uint8_t *obj;
    ow_cb_args a;
    for (p = dir; *p && n < sizeof buf - 1; p++)
        buf[n++] = *p;
    if (n < sizeof buf - 1)
        buf[n++] = '\\';
    for (p = name; *p && n < sizeof buf - 1; p++)
        buf[n++] = *p;
    buf[n] = '\0';
    if (ow_strcmp(name, "") == 0)
        return 0;
    ext = ow_strrchr(name, '.');
    if (ext != NULL && ow_strcmp(ext, ".pcx") == 0) {
        size = 0xB8;
        vtable = pcx_vtable;
    } else if (ext != NULL && ow_strcmp(ext, ".tim") == 0) {
        size = 0x54;
        vtable = tim_vtable;
    } else {
        return 1;
    }
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)size;
    obj = (uint8_t *)(uintptr_t)ops->call_regs(0x4D91AC, &a);
    if (obj != NULL) {
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)obj;
        (void)ops->call_regs(0x4F3EA0, &a);
        spt_wr32(obj, 0x34, vtable);
    }
    *out_slot = (uint32_t)(uintptr_t)obj;
    if (obj != NULL)
        (void)ops->call_vfunc(obj, buf, 0); /* 0x4906EC clears EBX for file input */
    return 1;
}

static int32_t pic_peek_more(const ow_spt_stream_ops *ops,
                             void *stream, char *buf,
                             const uint8_t *ctable)
{
    int32_t c = ops->getc_fn(stream);
    uint8_t saved = (uint8_t)c;
    if ((c & 0xFF) == 0 || (c & 0xFF) == 0xFF)
        return 0;
    ops->ungetc_fn(stream, saved);
    if (saved != ',')
        return 0;
    (void)ow_spt_read_token(ctable, ops, stream, buf);
    return 1;
}

static void pic_one(uint8_t *picset, int32_t slot, char *namebuf,
                    const uint32_t *pic_table,
                    const char *load_str_base,
                    const uint8_t *ctable,
                    const ow_spt_pic_ops *pic_ops,
                    uint32_t pcx_vtable, uint32_t tim_vtable)
{
    if (namebuf[0] == '#') {
        spt_wr32(picset, 0x10 + (size_t)slot * 4, 0);
        spt_wr32(picset, (size_t)slot * 4,
                 pic_table[ow_atoi(ctable, namebuf + 1)]);
    } else {
        (void)ow_spt_load_picture(
            load_str_base + slot * 2, namebuf,
            (uint32_t *)(picset + (size_t)slot * 4), pcx_vtable,
            tim_vtable, pic_ops);
        spt_wr32(picset, 0x10 + (size_t)slot * 4, 1);
    }
}

void ow_spt_parse_pictures(uint8_t *picset, char *namebuf,
                           const uint32_t *pic_table,
                           const char *load_str_base,
                           const uint8_t *ctable,
                           const ow_spt_stream_ops *ops,
                           void *stream,
                           const ow_spt_pic_ops *pic_ops,
                           uint32_t pcx_vtable,
                           uint32_t tim_vtable)
{
    int32_t slot;
    (void)ow_spt_read_token(ctable, ops, stream, namebuf);
    pic_one(picset, 0, namebuf, pic_table, load_str_base, ctable,
            pic_ops, pcx_vtable, tim_vtable);
    for (slot = 1; slot < 4; slot++) {
        if (!pic_peek_more(ops, stream, namebuf, ctable))
            return;
        (void)ow_spt_read_token(ctable, ops, stream, namebuf);
        pic_one(picset, slot, namebuf, pic_table, load_str_base,
                ctable, pic_ops, pcx_vtable, tim_vtable);
    }
}

/* spt_parse_button_attrs (0x49455C) and
 * spt_parse_toggle_attrs (0x494738). */

static void pic_one_named(uint8_t *control, size_t pic_at,
                          size_t flag_at, char *namebuf,
                          const uint32_t *pic_table,
                          const char *dir,
                          const uint8_t *ctable,
                          const ow_spt_pic_ops *pic_ops,
                          uint32_t pcx_vtable, uint32_t tim_vtable)
{
    if (namebuf[0] == '#') {
        spt_wr32(control, flag_at, 0);
        spt_wr32(control, pic_at,
                 pic_table[ow_atoi(ctable, namebuf + 1)]);
    } else {
        (void)ow_spt_load_picture(
            dir, namebuf, (uint32_t *)(control + pic_at),
            pcx_vtable, tim_vtable, pic_ops);
        spt_wr32(control, flag_at, 1);
    }
}

int32_t ow_spt_parse_button_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint32_t *pic_table,
                                  const char *load_str,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable)
{
    char buf[0x50];
    int32_t v0, v1;
    if (keyword == 0x1F)
        return 1;
    if (keyword != 0x20)
        return 0;
    (void)ow_spt_read_token(ctable, ops, stream, buf);
    pic_one_named(control, 0x111C, 0x1120, buf, pic_table,
                  load_str, ctable, pic_ops, pcx_vtable,
                  tim_vtable);
    v0 = ca_read_int(ctable, ops, stream, buf);
    v1 = ca_read_int(ctable, ops, stream, buf);
    spt_wr32(control, 0x1124, (uint32_t)v0);
    spt_wr32(control, 0x1128, (uint32_t)v1);
    return 1;
}

int32_t ow_spt_parse_toggle_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint32_t *pic_table,
                                  const char *load_str_base,
                                  const char *focus_dir,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable)
{
    char buf[0x50];
    int32_t v0, v1;
    if (keyword == 0x1F) {
        ow_spt_parse_pictures(control + 0x1138, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    }
    if (keyword == 0x20) {
        (void)ow_spt_read_token(ctable, ops, stream, buf);
        pic_one_named(control, 0x1128, 0x112C, buf, pic_table,
                      focus_dir, ctable, pic_ops,
                      pcx_vtable, tim_vtable);
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0x1130, (uint32_t)v0);
        spt_wr32(control, 0x1134, (uint32_t)v1);
        return 1;
    }
    if (keyword == 0x18) {
        spt_wr32(control, 0x111C,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
        return 1;
    }
    return 0;
}

/* spt_parse_slider_attrs (0x494948). */
int32_t ow_spt_parse_slider_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint32_t *pic_table,
                                  const char *load_str_base,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable)
{
    char buf[0x50];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    int32_t v0, v1;
    if (id < 0x2A) {
        if (id < 0x1E)
            return 0;
        if (id == 0x1E) { /* PICTURE */
            ow_spt_parse_pictures(control + 0xFC, buf, pic_table,
                                  load_str_base, ctable, ops,
                                  stream, pic_ops, pcx_vtable,
                                  tim_vtable);
            return 1;
        }
        if (id == 0x21) { /* SLIDE */
            ow_spt_parse_pictures(control + 0x11C, buf, pic_table,
                                  load_str_base, ctable, ops,
                                  stream, pic_ops, pcx_vtable,
                                  tim_vtable);
            return 1;
        }
        return 0;
    }
    if (id == 0x2A) { /* ORIENTATION */
        size_t i, len;
        (void)ow_spt_read_token(ctable, ops, stream, buf);
        /* the per-char 0x501187 results are discarded by
         * the original, leaving the compare case-sensitive */
        len = 0;
        while (buf[len] != '\0')
            len++;
        for (i = 0; i < len; i++) {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (uint8_t)buf[i];
            (void)pic_ops->call_regs(0x501187, &a);
            len = 0;
            while (buf[len] != '\0')
                len++;
        }
        if (ow_strcmp(buf, "horizontal") == 0) {
            spt_wr32(control, 0xF8, 1);
            return 1;
        }
        if (ow_strcmp(buf, "vertical") != 0)
            return 0;
        spt_wr32(control, 0xF8, 0);
        return 1;
    }
    if (id == 0x38) { /* MIN_MAX */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0xEC, (uint32_t)v0);
        spt_wr32(control, 0xF0, (uint32_t)v1);
        if (spt_s32(control, 0xF4) < spt_s32(control, 0xEC))
            spt_wr32(control, 0xF4, spt_rd32(control, 0xEC));
        if (spt_s32(control, 0xF0) < spt_s32(control, 0xF4))
            spt_wr32(control, 0xF4, spt_rd32(control, 0xF0));
        return 1;
    }
    if (id == 0x3A) { /* SLIDER_MIN */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0xDC, (uint32_t)v0);
        spt_wr32(control, 0xE0, (uint32_t)v1);
        return 1;
    }
    if (id == 0x3B) { /* SLIDER_MAX */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0xE4, (uint32_t)v0);
        spt_wr32(control, 0xE8, (uint32_t)v1);
        return 1;
    }
    return 0;
}

/* The per-control body loop shared by the button body
 * parser at 0x494610 and the toggle one at 0x494820
 * (identical apart from the attrs callee): first token
 * is an int stored at control+0, then keyword tokens
 * dispatch own-attrs, TEXT (0x1C, label_set_text by VA)
 * and PICTURE (0x1E, pictures at control+0x10F4), then
 * common attrs; ENDOBJECT (0x56) and EOF both return
 * 1, an unhandled keyword returns 0. */
static int32_t spt_body_loop(uint8_t *control, char *namebuf,
                             int32_t which,
                             const uint32_t *pic_table,
                             const char *load_str_base,
                             const char *focus_dir,
                             const char *button_dir,
                             const uint8_t *ctable,
                             const uint8_t *ktable,
                             const ow_spt_stream_ops *ops,
                             void *stream,
                             const ow_spt_pic_ops *pic_ops,
                             uint32_t pcx_vtable,
                             uint32_t tim_vtable)
{
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        int32_t handled;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56)
            return 1;
        handled = which == 0
            ? ow_spt_parse_button_attrs(control, id, pic_table,
                                        button_dir, ctable, ops,
                                        stream, pic_ops,
                                        pcx_vtable, tim_vtable)
            : ow_spt_parse_toggle_attrs(control, id, pic_table,
                                        load_str_base, focus_dir,
                                        ctable, ops, stream,
                                        pic_ops, pcx_vtable,
                                        tim_vtable);
        if (handled != 0)
            continue;
        if ((uint32_t)id >= 0x1Cu && (uint32_t)id <= 0x1Eu) {
            if (id == 0x1C) {
                ow_cb_args a;
                (void)ow_spt_read_token(ctable, ops, stream,
                                        namebuf);
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)control;
                a.edx = (int32_t)(uintptr_t)namebuf;
                (void)pic_ops->call_regs(0x491818, &a);
                handled = 1;
            } else if (id == 0x1E) {
                ow_spt_parse_pictures(control + 0x10F4, namebuf,
                                      pic_table, load_str_base,
                                      ctable, ops, stream,
                                      pic_ops, pcx_vtable,
                                      tim_vtable);
                handled = 1;
            }
        }
        if (handled != 0)
            continue;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return 0;
    }
}

int32_t ow_spt_parse_button_body(uint8_t *control, char *namebuf,
                                 const uint32_t *pic_table,
                                 const char *load_str_base,
                                 const char *button_dir,
                                 const uint8_t *ctable,
                                 const uint8_t *ktable,
                                 const ow_spt_stream_ops *ops,
                                 void *stream,
                                 const ow_spt_pic_ops *pic_ops,
                                 uint32_t pcx_vtable,
                                 uint32_t tim_vtable)
{
    return spt_body_loop(control, namebuf, 0, pic_table,
                         load_str_base, NULL, button_dir, ctable,
                         ktable, ops, stream, pic_ops, pcx_vtable,
                         tim_vtable);
}

int32_t ow_spt_parse_toggle_body(uint8_t *control, char *namebuf,
                                 const uint32_t *pic_table,
                                 const char *load_str_base,
                                 const char *focus_dir,
                                 const uint8_t *ctable,
                                 const uint8_t *ktable,
                                 const ow_spt_stream_ops *ops,
                                 void *stream,
                                 const ow_spt_pic_ops *pic_ops,
                                 uint32_t pcx_vtable,
                                 uint32_t tim_vtable)
{
    return spt_body_loop(control, namebuf, 1, pic_table,
                         load_str_base, focus_dir, NULL, ctable,
                         ktable, ops, stream, pic_ops, pcx_vtable,
                         tim_vtable);
}

/* The textbox field helpers (0x4A4710..0x4A4908). */
void ow_textbox_quad(uint8_t *record, int32_t v0, int32_t v1,
                     int32_t v2, int32_t v3)
{
    ow_spt_quad_at(record, 0x30C, v0, v1, v2, v3);
}

void ow_textbox_set_473c(uint8_t *record, int32_t value)
{
    ow_spt_set_gated_at(record, 0x348, value);
}

void ow_textbox_set_4750(uint8_t *record, int32_t value)
{
    ow_spt_store_at(record, 0x34C, value);
}

void ow_textbox_set_4758(uint8_t *record, int32_t value)
{
    ow_spt_store_at(record, 0x350, value);
}

static void tb_colour_pack(uint8_t *record, size_t field,
                           size_t flag_at, uint8_t bit,
                           int32_t v0, int32_t v1, int32_t v2)
{
    uint32_t packed = (uint32_t)(v0 & 0xFF)
        | ((uint32_t)(v1 & 0xFF) << 8)
        | ((uint32_t)(uint8_t)v2 << 16);
    spt_wr32(record, field, packed);
    record[flag_at] = (uint8_t)(record[flag_at] | bit);
}

void ow_textbox_colour_bg_normal(uint8_t *record, int32_t v0,
                                 int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x320, 0x344, 0x01, v0, v1, v2);
}

void ow_textbox_colour_bg_hilight(uint8_t *record, int32_t v0,
                                  int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x324, 0x344, 0x02, v0, v1, v2);
}

void ow_textbox_colour_bg_focus(uint8_t *record, int32_t v0,
                                int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x328, 0x344, 0x04, v0, v1, v2);
}

void ow_textbox_colour_bg_disabled(uint8_t *record, int32_t v0,
                                   int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x32C, 0x344, 0x08, v0, v1, v2);
}

void ow_textbox_colour_text(uint8_t *record, int32_t v0,
                            int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x330, 0x344, 0x10, v0, v1, v2);
}

void ow_textbox_colour_hilight(uint8_t *record, int32_t v0,
                               int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x334, 0x344, 0x20, v0, v1, v2);
}

void ow_textbox_colour_focus(uint8_t *record, int32_t v0,
                             int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x338, 0x344, 0x40, v0, v1, v2);
}

void ow_textbox_colour_disable(uint8_t *record, int32_t v0,
                               int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x33C, 0x344, 0x80, v0, v1, v2);
}

void ow_textbox_colour_cursor(uint8_t *record, int32_t v0,
                              int32_t v1, int32_t v2)
{
    tb_colour_pack(record, 0x340, 0x345, 0x02, v0, v1, v2);
}

void ow_textbox_set_text_48c8(uint8_t *record, const char *text,
                              const ow_textbox_text_ops *ops)
{
    ops->assign(record + 0xFC, text);
    spt_wr32(record, 0xE4, 0);
    spt_wr32(record, 0xE8,
             (uint32_t)ops->measure(record + 0xFC));
}

void ow_textbox_get_text_48f8(uint8_t *record, char *out,
                              const ow_textbox_text_ops *ops)
{
    ops->assign(out, record + 0xFC);
}

/* spt_parse_textbox_attrs (0x494BDC) and its body
 * parser (0x49534C). The colour triples all read three
 * ints and forward them to a colour helper each
 * (record, v0, v1, v2) - direct core calls since
 * batch 92 replaced the helpers. */
typedef void (*ow_tb_colour_fn)(uint8_t *record, int32_t v0,
                                int32_t v1, int32_t v2);

static int32_t tb_triple_fn(uint8_t *control, ow_tb_colour_fn fn,
                         const uint8_t *ctable,
                         const ow_spt_stream_ops *ops,
                         void *stream, char *buf)
{
    int32_t v0 = ca_read_int(ctable, ops, stream, buf);
    int32_t v1 = ca_read_int(ctable, ops, stream, buf);
    int32_t v2 = ca_read_int(ctable, ops, stream, buf);
    fn(control, v0, v1, v2);
    return 1;
}
int32_t ow_spt_parse_textbox_attrs(uint8_t *control,
                                   int32_t keyword,
                                   const uint32_t *pic_table,
                                   const char *load_str,
                                   const uint8_t *ctable,
                                   const ow_spt_stream_ops *ops,
                                   void *stream,
                                   const ow_spt_pic_ops *pic_ops,
                                   uint32_t pcx_vtable,
                                   uint32_t tim_vtable)
{
    char buf[0x50];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    int32_t v0, v1, v2, v3;
    ow_cb_args a;
    switch (id) {
    case 0x19: /* BG_PICTURE quad */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        v2 = ca_read_int(ctable, ops, stream, buf);
        v3 = ca_read_int(ctable, ops, stream, buf);
        ow_textbox_quad(control, v0, v1, v2, v3);
        return 1;
    case 0x1A: /* TEXTURE_FILE single */
        v0 = ca_read_int(ctable, ops, stream, buf);
        ow_textbox_set_473c(control, v0);
        return 1;
    case 0x1E: /* PICTURE */
        ow_spt_parse_pictures(control + 0x354, buf, pic_table,
                              load_str, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x20: /* FOCUS_PICTURE */
        (void)ow_spt_read_token(ctable, ops, stream, buf);
        pic_one_named(control, 0x374, 0x378, buf, pic_table,
                      load_str, ctable, pic_ops, pcx_vtable,
                      tim_vtable);
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0x37C, (uint32_t)v0);
        spt_wr32(control, 0x380, (uint32_t)v1);
        return 1;
    case 0x2B:
        return tb_triple_fn(control, ow_textbox_colour_bg_normal, ctable, ops, stream,
                         buf);
    case 0x2C:
        return tb_triple_fn(control, ow_textbox_colour_bg_hilight, ctable, ops, stream,
                         buf);
    case 0x2D: /* BG_COLOR_FOCUS */
        return tb_triple_fn(control, ow_textbox_colour_bg_focus, ctable, ops, stream,
                         buf);
    case 0x2E:
        return tb_triple_fn(control, ow_textbox_colour_bg_disabled, ctable, ops, stream,
                         buf);
    case 0x2F: /* TEXT_COLOR */
        return tb_triple_fn(control, ow_textbox_colour_text, ctable, ops, stream,
                         buf);
    case 0x30:
        return tb_triple_fn(control, ow_textbox_colour_hilight, ctable, ops, stream,
                         buf);
    case 0x31: /* FOCUS_COLOR */
        return tb_triple_fn(control, ow_textbox_colour_focus, ctable, ops, stream,
                         buf);
    case 0x32: /* DISABLE_COLOR */
        return tb_triple_fn(control, ow_textbox_colour_disable, ctable, ops, stream,
                         buf);
    case 0x35:
        return tb_triple_fn(control, ow_textbox_colour_cursor, ctable, ops, stream,
                         buf);
    case 0x37:
        ow_textbox_set_4750(control, 1);
        return 1;
    default:
        return 0;
    }
}

int32_t ow_spt_parse_textbox_body(uint8_t *control, char *namebuf,
                                  const uint32_t *pic_table,
                                  const char *load_str,
                                  const uint8_t *ctable,
                                  const uint8_t *ktable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable)
{
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56) {
            ow_textbox_finish(control);
            return 1;
        }
        if (ow_spt_parse_textbox_attrs(control, id, pic_table,
                                       load_str, ctable, ops,
                                       stream, pic_ops,
                                       pcx_vtable, tim_vtable)
            != 0)
            continue;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return 0;
    }
}

/* spt_parse_scrollbar_attrs (0x495498) and its body
 * parser (0x495D1C). */
void ow_scrollbar_rects_48b19c(uint8_t *record)
{
    spt_wr32(record, 0xDC, spt_rd32(record, 0x23C));
    spt_wr32(record, 0xE0, spt_rd32(record, 0x240));
    spt_wr32(record, 0xE4,
             spt_rd32(record, 0x23C)
                 + spt_rd32(record, 0x244));
    spt_wr32(record, 0xE8,
             spt_rd32(record, 0x240)
                 + spt_rd32(record, 0x248));
}

/* The refresh/finish measure shape shared by
 * listbox_refresh and listview_finish. */
typedef struct {
    size_t font_index;   /* unaligned dword, sar 0x18 */
    size_t latch;        /* quad-seeded flag dword */
    size_t quad;         /* quad base (latch = quad+0x10) */
    size_t width_from;   /* quad+8 source for w target */
    size_t w_target;
    size_t fields_target;
    size_t rows_target;
    size_t rect_base;
    size_t child_ptr;
    uint32_t setup_va;
    int32_t stamp_b8;
} refresh_offs;

static void refresh_run(uint8_t *record, const refresh_offs *o,
                        const ow_font_ops *ops)
{
    int32_t dc;
    int32_t height;
    uint8_t buf50[0x50];
    const uint32_t *obj;
    int32_t keep = 0;
    ow_cb_args a;
    if (o->stamp_b8)
        spt_wr32(record, 0xB8, 1);
    dc = ops->font_begin();
    obj = (const uint32_t *)ops->font_select(
        (int32_t)spt_rd32(record, o->font_index) >> 0x18);
    if (obj != NULL)
        keep = ops->font_release(dc, (int32_t)obj[0]);
    height = ops->font_height(dc);
    ops->font_fill(dc, 0x50, buf50);
    if (obj != NULL)
        (void)ops->font_release(dc, keep);
    ops->font_end(dc);
    if (spt_rd32(record, o->latch) == 0) {
        spt_wr32(record, o->quad,
                 (uint32_t)(spt_s32(record, 8) + 2));
        spt_wr32(record, o->quad + 4,
                 (uint32_t)(spt_s32(record, 0xC) + 2));
        spt_wr32(record, o->quad + 8,
                 (uint32_t)(spt_s32(record, 0x10) - 4));
        spt_wr32(record, o->quad + 0xC,
                 (uint32_t)(spt_s32(record, 0x14) - 4));
    }
    spt_wr32(record, o->w_target,
             spt_rd32(record, o->width_from));
    spt_wr32(record, o->fields_target, (uint32_t)height);
    spt_wr32(record, o->rows_target, height > 0
             ? (uint32_t)(spt_s32(record, o->quad + 0xC) / height) : 0);
    spt_wr32(record, o->rect_base, spt_rd32(record, 8));
    spt_wr32(record, o->rect_base + 4, spt_rd32(record, 0xC));
    spt_wr32(record, o->rect_base + 8,
             (uint32_t)(spt_s32(record, 8)
                        + spt_s32(record, 0x10)));
    spt_wr32(record, o->rect_base + 0xC,
             (uint32_t)(spt_s32(record, 0xC)
                        + spt_s32(record, 0x14)));
    {
        uint8_t *child = (uint8_t *)(uintptr_t)spt_rd32(
            record, o->child_ptr);
        if (spt_rd32(child, 0x22C) == 0) {
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)record;
            (void)ops->call_regs(o->setup_va, &a);
        }
    }
}

void ow_listbox_refresh(uint8_t *record,
                        const ow_font_ops *ops)
{
    static const refresh_offs o = {
        0x101, 0x14274, 0x14264, 0x1426C, 0xF4, 0xF8, 0xFC,
        0x14220, 0x142A8, 0x44A708, 1
    };
    refresh_run(record, &o, ops);
}

void ow_listview_finish(uint8_t *record,
                        const ow_font_ops *ops)
{
    static const refresh_offs o = {
        0x199, 0xC4440, 0xC4430, 0xC4438, 0x100, 0x154,
        0x158, 0xC43EC, 0xC4464, 0x44DF2C, 0
    };
    refresh_run(record, &o, ops);
}

static int32_t sb_triple(uint8_t *control, int32_t index,
                         const uint8_t *ctable,
                         const ow_spt_stream_ops *ops,
                         void *stream, char *buf)
{
    int32_t v0 = ca_read_int(ctable, ops, stream, buf);
    int32_t v1 = ca_read_int(ctable, ops, stream, buf);
    int32_t v2 = ca_read_int(ctable, ops, stream, buf);
    ow_scrollbar_colour(control, index, v0, v1, v2);
    return 1;
}

static int32_t sb_single(uint8_t *control, size_t off,
                         const uint8_t *ctable,
                         const ow_spt_stream_ops *ops,
                         void *stream, char *buf)
{
    ow_spt_store_at(control, off,
                    ca_read_int(ctable, ops, stream, buf));
    return 1;
}

static int32_t sb_pair(uint8_t *control, size_t base_off,
                       const uint8_t *ctable,
                       const ow_spt_stream_ops *ops,
                       void *stream, char *buf)
{
    int32_t v0 = ca_read_int(ctable, ops, stream, buf);
    int32_t v1 = ca_read_int(ctable, ops, stream, buf);
    ow_spt_pair_at(control, base_off, v0, v1);
    return 1;
}

int32_t ow_spt_parse_scrollbar_attrs(uint8_t *control,
                                     int32_t keyword,
                                     const uint32_t *pic_table,
                                     const char *load_str_base,
                                     const char *focus_dir,
                                     const uint8_t *ctable,
                                     const ow_spt_stream_ops *ops,
                                     void *stream,
                                     const ow_spt_pic_ops *pic_ops,
                                     uint32_t pcx_vtable,
                                     uint32_t tim_vtable)
{
    char buf[0x80];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    int32_t v0, v1;
    switch (id) {
    case 0x1B:
        return sb_single(control, 0x170, ctable, ops, stream,
                         buf);
    case 0x1E:
        ow_spt_parse_pictures(control + 0x1A4, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x20:
        (void)ow_spt_read_token(ctable, ops, stream, buf);
        pic_one_named(control, 0x26C, 0x270, buf, pic_table,
                      focus_dir, ctable, pic_ops, pcx_vtable,
                      tim_vtable);
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0x274, (uint32_t)v0);
        spt_wr32(control, 0x278, (uint32_t)v1);
        return 1;
    case 0x21:
        ow_spt_parse_pictures(control + 0x204, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x22:
        ow_spt_parse_pictures(control + 0x1C4, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x23:
        ow_spt_parse_pictures(control + 0x1E4, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x27:
        return sb_triple(control, 4, ctable, ops, stream,
                         buf);
    case 0x28:
        return sb_triple(control, 5, ctable, ops, stream,
                         buf);
    case 0x29:
        return sb_single(control, 0x174, ctable, ops, stream,
                         buf);
    case 0x2A:
        return sb_single(control, 0x24C, ctable, ops, stream,
                         buf);
    case 0x2B:
        return sb_triple(control, 0, ctable, ops, stream,
                         buf);
    case 0x2C:
        return sb_triple(control, 1, ctable, ops, stream,
                         buf);
    case 0x2D:
        return sb_triple(control, 2, ctable, ops, stream,
                         buf);
    case 0x2E:
        return sb_triple(control, 3, ctable, ops, stream,
                         buf);
    case 0x30:
        return sb_triple(control, 7, ctable, ops, stream,
                         buf);
    case 0x31:
        return sb_triple(control, 8, ctable, ops, stream,
                         buf);
    case 0x32:
        return sb_triple(control, 9, ctable, ops, stream,
                         buf);
    case 0x34:
        return sb_triple(control, 10, ctable, ops, stream,
                         buf);
    case 0x35:
        return sb_triple(control, 6, ctable, ops, stream,
                         buf);
    case 0x38:
        return sb_pair(control, 0xEC, ctable, ops, stream, buf);
    case 0x39:
        v0 = ca_read_int(ctable, ops, stream, buf);
        (void)ca_read_int(ctable, ops, stream, buf);
        ow_spt_store_at(control, 0xFC, v0);
        return 1;
    case 0x3C:
        return sb_pair(control, 0x104, ctable, ops, stream, buf);
    case 0x3D:
        return sb_pair(control, 0x140, ctable, ops, stream, buf);
    case 0x3E:
        ow_spt_set_gated012_at(control, 0x238,
                               ca_read_int(ctable, ops, stream,
                                           buf));
        return 1;
    default:
        return 0;
    }
}

int32_t ow_spt_parse_scrollbar_body(uint8_t *control,
                                    char *namebuf,
                                    const uint32_t *pic_table,
                                    const char *load_str_base,
                                    const char *focus_dir,
                                    const uint8_t *ctable,
                                    const uint8_t *ktable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream,
                                    const ow_spt_pic_ops *pic_ops,
                                    uint32_t pcx_vtable,
                                    uint32_t tim_vtable,
                                    const ow_spt_ctor_ops *ctor_ops)
{
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56) {
            ow_scrollbar_finish(control, ctor_ops);
            return 1;
        }
        if (ow_spt_parse_scrollbar_attrs(control, id, pic_table,
                                         load_str_base, focus_dir,
                                         ctable, ops, stream,
                                         pic_ops, pcx_vtable,
                                         tim_vtable) != 0)
            continue;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return 0;
    }
}

/* The shared field-helper shapes (see header). */
static uint32_t spt_pack_colour(int32_t v0, int32_t v1,
                                int32_t v2)
{
    return (uint32_t)(v0 & 0xFF)
        | ((uint32_t)(v1 & 0xFF) << 8)
        | ((uint32_t)(uint8_t)v2 << 16);
}

void ow_listbox_colour(uint8_t *record, int32_t index,
                       int32_t v0, int32_t v1, int32_t v2)
{
    spt_wr32(record, 0x14234 + (size_t)index * 4,
             spt_pack_colour(v0, v1, v2));
}

void ow_listview_colour(uint8_t *record, int32_t index,
                        int32_t v0, int32_t v1, int32_t v2)
{
    spt_wr32(record, 0xC4400 + (size_t)index * 4,
             spt_pack_colour(v0, v1, v2));
}

void ow_spt_quad_at(uint8_t *record, size_t base_off,
                    int32_t v0, int32_t v1, int32_t v2,
                    int32_t v3)
{
    spt_wr32(record, base_off + 0x10, 1);
    spt_wr32(record, base_off, (uint32_t)v0);
    spt_wr32(record, base_off + 4, (uint32_t)v1);
    spt_wr32(record, base_off + 8, (uint32_t)v2);
    spt_wr32(record, base_off + 0xC, (uint32_t)v3);
}

void ow_spt_set_gated_at(uint8_t *record, size_t off,
                         int32_t value)
{
    if (value == 1 || value == 2)
        spt_wr32(record, off, (uint32_t)value);
}

void ow_spt_store_at(uint8_t *record, size_t off,
                     int32_t value)
{
    spt_wr32(record, off, (uint32_t)value);
}
void ow_spt_pair_at(uint8_t *record, size_t base_off,
                    int32_t v0, int32_t v1)
{
    spt_wr32(record, base_off + 4, (uint32_t)v1);
    spt_wr32(record, base_off, (uint32_t)v0);
}

void ow_spt_set_gated012_at(uint8_t *record, size_t off,
                            int32_t value)
{
    if (value == 0 || value == 1 || value == 2)
        spt_wr32(record, off, (uint32_t)value);
}

void ow_scrollbar_colour(uint8_t *record, int32_t index,
                         int32_t v0, int32_t v1, int32_t v2)
{
    static const size_t fields[11] = {
        0x180, 0x184, 0x188, 0x18C, 0x178, 0x17C,
        0x190, 0x194, 0x198, 0x19C, 0x1A0
    };
    spt_wr32(record, fields[index],
             spt_pack_colour(v0, v1, v2));
}


/* spt_parse_listbox_attrs (0x495E54): jump table over
 * ids 0x19..0x3E. The colour triples and singles go
 * to their 0x44AAxx/0x44ABxx helpers by VA through
 * the shared tb_triple/sb_single/sb_pair shapes. */

static int32_t lb_triple(uint8_t *control, int32_t index,
                         const uint8_t *ctable,
                         const ow_spt_stream_ops *ops,
                         void *stream, char *buf)
{
    int32_t v0 = ca_read_int(ctable, ops, stream, buf);
    int32_t v1 = ca_read_int(ctable, ops, stream, buf);
    int32_t v2 = ca_read_int(ctable, ops, stream, buf);
    ow_listbox_colour(control, index, v0, v1, v2);
    return 1;
}

static int32_t lv_triple(uint8_t *control, int32_t index,
                         const uint8_t *ctable,
                         const ow_spt_stream_ops *ops,
                         void *stream, char *buf)
{
    int32_t v0 = ca_read_int(ctable, ops, stream, buf);
    int32_t v1 = ca_read_int(ctable, ops, stream, buf);
    int32_t v2 = ca_read_int(ctable, ops, stream, buf);
    ow_listview_colour(control, index, v0, v1, v2);
    return 1;
}

static const char *lb_find_tilde(const char *s)
{
    for (;;) {
        if (*s == '~')
            return s;
        if (*s == '\0')
            return NULL;
        s++;
        if (*s == '~')
            return s;
        if (*s == '\0')
            return NULL;
        s++;
    }
}

static int32_t lb_string_case(uint8_t *control,
                              const uint8_t *ctable,
                              const ow_spt_stream_ops *ops,
                              void *stream,
                              const ow_spt_pic_ops *pic_ops)
{
    char tok[0x100];
    char work[0x100];
    ow_cb_args a;
    const char *src;
    (void)ow_spt_read_token(ctable, ops, stream, tok);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)control;
    a.edx = (int32_t)(uintptr_t)tok;
    a.ebx = (int32_t)(uintptr_t)tok;
    (void)pic_ops->call_regs(0x44A880, &a);
    src = tok;
    for (;;) {
        const char *tilde;
        const char *next;
        size_t n = 0;
        while (src[n] != '\0') {
            work[n] = src[n];
            n++;
        }
        work[n] = '\0';
        tilde = lb_find_tilde(work);
        if (tilde != NULL)
            work[tilde - work] = '\0';
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)control;
        a.edx = (int32_t)(uintptr_t)work;
        (void)pic_ops->call_regs(0x44AB94, &a);
        next = lb_find_tilde(src);
        if (next == NULL)
            return 1;
        src = next + 1;
    }
}

int32_t ow_spt_parse_listbox_attrs(uint8_t *control,
                                   int32_t keyword,
                                   const uint32_t *pic_table,
                                   const char *load_str_base,
                                   const uint8_t *ctable,
                                   const ow_spt_stream_ops *ops,
                                   void *stream,
                                   const ow_spt_pic_ops *pic_ops,
                                   uint32_t pcx_vtable,
                                   uint32_t tim_vtable)
{
    char buf[0x80];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    int32_t v0, v1, v2, v3;
    ow_cb_args a;
    switch (id) {
    case 0x19: /* TEXT_AREA quad */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        v2 = ca_read_int(ctable, ops, stream, buf);
        v3 = ca_read_int(ctable, ops, stream, buf);
        ow_spt_quad_at(control, 0x14264, v0, v1, v2, v3);
        return 1;
    case 0x1A: /* TEXT_MODE */
        ow_spt_set_gated_at(control, 0x14260,
                            ca_read_int(ctable, ops, stream,
                                        buf));
        return 1;
    case 0x1C: /* STRING */
        return lb_string_case(control, ctable, ops, stream,
                              pic_ops);
    case 0x1D: /* TEXT_FILE */
        (void)ow_spt_read_token(ctable, ops, stream, buf);
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)control;
        a.edx = (int32_t)(uintptr_t)buf;
        (void)pic_ops->call_regs(0x44B9FC, &a);
        return 1;
    case 0x1E: /* PICTURE */
        ow_spt_parse_pictures(control + 0x1A4, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x20: { /* FOCUS_PICTURE */
        const char *focus_dir =
            (const char *)((uintptr_t)load_str_base + 0x22);
        (void)ow_spt_read_token(ctable, ops, stream, buf);
        pic_one_named(control, 0x26C, 0x270, buf, pic_table,
                      focus_dir, ctable, pic_ops, pcx_vtable,
                      tim_vtable);
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0x274, (uint32_t)v0);
        spt_wr32(control, 0x278, (uint32_t)v1);
        return 1;
    }
    case 0x21: /* SLIDE */
        ow_spt_parse_pictures(control + 0x204, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x22:
        ow_spt_parse_pictures(control + 0x1C4, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x23:
        ow_spt_parse_pictures(control + 0x1E4, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x27:
    case 0x28:
        /* three ints read and discarded into the frame */
        (void)ca_read_int(ctable, ops, stream, buf);
        (void)ca_read_int(ctable, ops, stream, buf);
        (void)ca_read_int(ctable, ops, stream, buf);
        return 1;
    case 0x29:
        (void)ca_read_int(ctable, ops, stream, buf);
        return 1;
    case 0x2B:
        return lb_triple(control, 6, ctable, ops, stream,
                         buf);
    case 0x2C:
        return lb_triple(control, 7, ctable, ops, stream,
                         buf);
    case 0x2D:
        return lb_triple(control, 8, ctable, ops, stream,
                         buf);
    case 0x2E:
        return lb_triple(control, 9, ctable, ops, stream,
                         buf);
    case 0x2F:
        return lb_triple(control, 0, ctable, ops, stream,
                         buf);
    case 0x30:
        return lb_triple(control, 1, ctable, ops, stream,
                         buf);
    case 0x31:
        return lb_triple(control, 2, ctable, ops, stream,
                         buf);
    case 0x32:
        return lb_triple(control, 3, ctable, ops, stream,
                         buf);
    case 0x34:
        return lb_triple(control, 5, ctable, ops, stream,
                         buf);
    case 0x35:
        return lb_triple(control, 4, ctable, ops, stream,
                         buf);
    case 0x37:
        ow_spt_store_at(control, 0x14230, 1);
        return 1;
    case 0x38:
        return sb_pair(control, 0xEC, ctable, ops, stream, buf);
    case 0x39:
        v0 = ca_read_int(ctable, ops, stream, buf);
        (void)ca_read_int(ctable, ops, stream, buf);
        ow_spt_store_at(control, 0xFC, v0);
        return 1;
    case 0x3C:
        return sb_pair(control, 0x104, ctable, ops, stream, buf);
    case 0x3D:
        return sb_pair(control, 0x140, ctable, ops, stream, buf);
    case 0x3E:
        ow_spt_set_gated012_at(control, 0x238,
                               ca_read_int(ctable, ops, stream,
                                           buf));
        return 1;
    default:
        return 0;
    }
}

/* spt_parse_listbox_body (0x496824): like the button
 * body but with a nested SCROLLBAR (0x0D) section
 * parsed against the scrollbar pointer at
 * control+0x142A8 (its own head int, scrollbar attrs
 * then common attrs, ENDOBJECT running
 * scrollbar_finish and returning to the outer loop,
 * an unhandled nested keyword also falling back to
 * the outer loop) and listbox_refresh (0x44A880,
 * EAX-only) on the outer ENDOBJECT. */
int32_t ow_spt_parse_listbox_body(uint8_t *control, char *namebuf,
                                  const uint32_t *pic_table,
                                  const char *load_str_base,
                                  const uint8_t *ctable,
                                  const uint8_t *ktable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable,
                                  const ow_spt_ctor_ops *ctor_ops)
{
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56) {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)control;
            (void)pic_ops->call_regs(0x44A880, &a);
            return 1;
        }
        if (id == 0x0D) {
            uint8_t *scrollbar =
                (uint8_t *)(uintptr_t)spt_rd32(control, 0x142A8);
            spt_wr32(scrollbar, 0,
                     (uint32_t)ca_read_int(ctable, ops, stream,
                                           namebuf));
            for (;;) {
                int32_t nid;
                if (ow_spt_read_token(ctable, ops, stream,
                                      namebuf) == 0)
                    break;
                nid = ow_spt_keyword_id(ktable, namebuf);
                if (nid == 0x56) {
                    ow_scrollbar_finish(scrollbar, ctor_ops);
                    break;
                }
                if (ow_spt_parse_scrollbar_attrs(
                        scrollbar, nid, pic_table, load_str_base,
                        load_str_base + 0x22, ctable, ops, stream,
                        pic_ops, pcx_vtable, tim_vtable) != 0)
                    continue;
                if (ow_spt_parse_common_attrs(scrollbar, nid,
                                              ctable, ops,
                                              stream) != 0)
                    continue;
                break;
            }
            continue;
        }
        if (ow_spt_parse_listbox_attrs(control, id, pic_table,
                                       load_str_base, ctable, ops,
                                       stream, pic_ops,
                                       pcx_vtable, tim_vtable)
            != 0)
            continue;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return 0;
    }
}

/* spt_parse_listview_attrs (0x496A24, jump table at
 * 0x4969A8 over ids 0x19..0x37) and its body parser
 * (0x4972A4). */
int32_t ow_spt_parse_listview_attrs(uint8_t *control,
                                    int32_t keyword,
                                    const uint32_t *pic_table,
                                    const char *load_str_base,
                                    const uint8_t *ctable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream,
                                    const ow_spt_pic_ops *pic_ops,
                                    uint32_t pcx_vtable,
                                    uint32_t tim_vtable)
{
    char buf[0x80];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    int32_t v0, v1, v2, v3;
    ow_cb_args a;
    switch (id) {
    case 0x19: /* TEXT_AREA quad */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        v2 = ca_read_int(ctable, ops, stream, buf);
        v3 = ca_read_int(ctable, ops, stream, buf);
        ow_spt_quad_at(control, 0xC4430, v0, v1, v2, v3);
        return 1;
    case 0x1A: /* TEXT_MODE */
        ow_spt_set_gated_at(control, 0xC442C,
                            ca_read_int(ctable, ops, stream,
                                        buf));
        return 1;
    case 0x1E: /* PICTURE */
        ow_spt_parse_pictures(control + 0xC4444, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x20: { /* FOCUS_PICTURE at +0xC4468 */
        const char *focus_dir =
            (const char *)((uintptr_t)load_str_base + 0x26);
        (void)ow_spt_read_token(ctable, ops, stream, buf);
        pic_one_named(control, 0xC4468, 0xC446C, buf, pic_table,
                      focus_dir, ctable, pic_ops, pcx_vtable,
                      tim_vtable);
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0xC4470, (uint32_t)v0);
        spt_wr32(control, 0xC4474, (uint32_t)v1);
        return 1;
    }
    case 0x27:
    case 0x28:
        (void)ca_read_int(ctable, ops, stream, buf);
        (void)ca_read_int(ctable, ops, stream, buf);
        (void)ca_read_int(ctable, ops, stream, buf);
        return 1;
    case 0x29:
        (void)ca_read_int(ctable, ops, stream, buf);
        return 1;
    case 0x2B:
        return lv_triple(control, 6, ctable, ops, stream,
                         buf);
    case 0x2C:
        return lv_triple(control, 7, ctable, ops, stream,
                         buf);
    case 0x2D:
        return lv_triple(control, 8, ctable, ops, stream,
                         buf);
    case 0x2E:
        return lv_triple(control, 9, ctable, ops, stream,
                         buf);
    case 0x2F:
        return lv_triple(control, 0, ctable, ops, stream,
                         buf);
    case 0x30:
        return lv_triple(control, 1, ctable, ops, stream,
                         buf);
    case 0x31:
        return lv_triple(control, 2, ctable, ops, stream,
                         buf);
    case 0x32:
        return lv_triple(control, 3, ctable, ops, stream,
                         buf);
    case 0x34:
        return lv_triple(control, 5, ctable, ops, stream,
                         buf);
    case 0x35:
        return lv_triple(control, 4, ctable, ops, stream,
                         buf);
    case 0x37:
        ow_spt_store_at(control, 0xC43FC, 1);
        return 1;
    default:
        return 0;
    }
}

int32_t ow_spt_parse_listview_body(uint8_t *control, char *namebuf,
                                   const uint32_t *pic_table,
                                   const char *load_str_base,
                                   const uint8_t *ctable,
                                   const uint8_t *ktable,
                                   const ow_spt_stream_ops *ops,
                                   void *stream,
                                   const ow_spt_pic_ops *pic_ops,
                                   uint32_t pcx_vtable,
                                   uint32_t tim_vtable,
                                   const ow_spt_ctor_ops *ctor_ops)
{
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56) {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)control;
            (void)pic_ops->call_regs(0x44E090, &a);
            return 1;
        }
        if (id == 0x0D) {
            uint8_t *scrollbar =
                (uint8_t *)(uintptr_t)spt_rd32(control, 0xC4464);
            spt_wr32(scrollbar, 0,
                     (uint32_t)ca_read_int(ctable, ops, stream,
                                           namebuf));
            for (;;) {
                int32_t nid;
                if (ow_spt_read_token(ctable, ops, stream,
                                      namebuf) == 0)
                    break;
                nid = ow_spt_keyword_id(ktable, namebuf);
                if (nid == 0x56) {
                    ow_scrollbar_finish(scrollbar, ctor_ops);
                    break;
                }
                if (ow_spt_parse_scrollbar_attrs(
                        scrollbar, nid, pic_table, load_str_base,
                        load_str_base + 0x22, ctable, ops, stream,
                        pic_ops, pcx_vtable, tim_vtable) != 0)
                    continue;
                if (ow_spt_parse_common_attrs(scrollbar, nid,
                                              ctable, ops,
                                              stream) != 0)
                    continue;
                break;
            }
            continue;
        }
        if (ow_spt_parse_listview_attrs(control, id, pic_table,
                                        load_str_base, ctable,
                                        ops, stream, pic_ops,
                                        pcx_vtable, tim_vtable)
            != 0)
            continue;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return 0;
    }
}

/* spt_parse_container_attrs (0x497428): colour packs
 * and the TRANSPARENT call. */
static int32_t ca_pack3(uint8_t *control, size_t field,
                        const uint8_t *ctable,
                        const ow_spt_stream_ops *ops,
                        void *stream, char *buf)
{
    uint32_t v0 = (uint32_t)ca_read_int(ctable, ops, stream, buf);
    uint32_t v1 = (uint32_t)ca_read_int(ctable, ops, stream, buf);
    uint32_t v2 = (uint32_t)ca_read_int(ctable, ops, stream, buf);
    spt_wr32(control, field,
             (v0 & 0xFFu) | ((v1 & 0xFFu) << 8) | ((v2 & 0xFFu) << 16));
    return 1;
}

int32_t ow_spt_parse_container_attrs(uint8_t *control,
                                     int32_t keyword,
                                     const uint32_t *pic_table,
                                     const char *load_str_base,
                                     const uint8_t *ctable,
                                     const ow_spt_stream_ops *ops,
                                     void *stream,
                                     const ow_spt_pic_ops *pic_ops,
                                     uint32_t pcx_vtable,
                                     uint32_t tim_vtable)
{
    char buf[0x50];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    ow_cb_args a;
    switch (id) {
    case 0x1E: /* PICTURE */
        ow_spt_parse_pictures(control + 0x13C, buf, pic_table,
                              load_str_base, ctable, ops, stream,
                              pic_ops, pcx_vtable, tim_vtable);
        return 1;
    case 0x2B:
        return ca_pack3(control, 0x120, ctable, ops, stream, buf);
    case 0x2C:
        return ca_pack3(control, 0x124, ctable, ops, stream, buf);
    case 0x2D:
        return ca_pack3(control, 0x128, ctable, ops, stream, buf);
    case 0x2E: /* BG_COLOR_DISABLED */
        return ca_pack3(control, 0x12C, ctable, ops, stream, buf);
    case 0x30: /* HILIGHT_COLOR */
        return ca_pack3(control, 0x130, ctable, ops, stream, buf);
    case 0x31: /* FOCUS_COLOR */
        return ca_pack3(control, 0x134, ctable, ops, stream, buf);
    case 0x32: /* DISABLE_COLOR */
        return ca_pack3(control, 0x138, ctable, ops, stream, buf);
    case 0x37: /* TRANSPARENT */
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)control;
        a.edx = 1;
        (void)pic_ops->call_regs(0x420708, &a);
        return 1;
    default:
        return 0;
    }
}

/* button_ctor as inlined by the container factory:
 * label_ctor plus the button stamps. */
uint8_t *ow_button_ctor(uint8_t *record, uint32_t control_vtable,
                        uint32_t label_vtable,
                        uint32_t button_vtable)
{
    (void)ow_label_ctor(record, control_vtable, label_vtable);
    spt_wr32(record, 0xD8, button_vtable);
    spt_wr32(record, 0xCC, 1);
    spt_wr32(record, 0x111C, 0xFFFFFFFFu);
    spt_wr32(record, 0x1120, 0);
    spt_wr32(record, 0x1128, 0);
    spt_wr32(record, 0x112C, 0);
    spt_wr32(record, 0x1130, 0);
    spt_wr32(record, 0x1134, 0);
    return record;
}

uint8_t *ow_toggle_ctor(uint8_t *record, uint32_t control_vtable,
                        uint32_t label_vtable,
                        uint32_t toggle_vtable)
{
    uint32_t i;
    (void)ow_label_ctor(record, control_vtable, label_vtable);
    for (i = 0; i < 8; i++)
        spt_wr32(record, 0x1138 + i * 4, 0);
    spt_wr32(record, 0xD8, toggle_vtable);
    spt_wr32(record, 0xCC, 1);
    spt_wr32(record, 0x111C, 0xFFFFFFFFu);
    spt_wr32(record, 0x1120, 0);
    spt_wr32(record, 0x1128, 0);
    spt_wr32(record, 0x112C, 0);
    spt_wr32(record, 0x1130, 0);
    spt_wr32(record, 0x1134, 0);
    return record;
}

/* The label/button inline body loop used inside the
 * container factory: same arms as the standalone
 * button body but every exit (ENDOBJECT, EOF,
 * unhandled keyword) just returns so the caller can
 * container_add the child either way. */
static void spt_inline_label_body(uint8_t *child, char *namebuf,
                                  const uint32_t *pic_table,
                                  const char *load_str_base,
                                  const char *button_dir,
                                  const uint8_t *ctable,
                                  const uint8_t *ktable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable)
{
    spt_wr32(child, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        int32_t handled;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56)
            return;
        handled = ow_spt_parse_button_attrs(child, id, pic_table,
                                            button_dir, ctable,
                                            ops, stream, pic_ops,
                                            pcx_vtable, tim_vtable);
        if (handled != 0)
            continue;
        if ((uint32_t)id >= 0x1Cu && (uint32_t)id <= 0x1Eu) {
            if (id == 0x1C) {
                ow_cb_args a;
                (void)ow_spt_read_token(ctable, ops, stream,
                                        namebuf);
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)child;
                a.edx = (int32_t)(uintptr_t)namebuf;
                (void)pic_ops->call_regs(0x491818, &a);
                handled = 1;
            } else if (id == 0x1E) {
                ow_spt_parse_pictures(child + 0x10F4, namebuf,
                                      pic_table, load_str_base,
                                      ctable, ops, stream,
                                      pic_ops, pcx_vtable,
                                      tim_vtable);
                handled = 1;
            }
        }
        if (handled != 0)
            continue;
        if (ow_spt_parse_common_attrs(child, id, ctable, ops,
                                      stream) != 0)
            continue;
        return;
    }
}

static uint8_t *spt_alloc(const ow_spt_pic_ops *ops, int32_t size)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = size;
    return (uint8_t *)(uintptr_t)ops->call_regs(0x4D91AC, &a);
}

int32_t ow_spt_parse_container_body(uint8_t *control,
                                    char *namebuf,
                                    const uint32_t *pic_table,
                                    const char *load_str_base,
                                    const uint8_t *ctable,
                                    const uint8_t *ktable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream,
                                    const ow_spt_pic_ops *pic_ops,
                                    const ow_spt_vtables *vt,
                                    const ow_spt_ctor_ops *ctor_ops)
{
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56) {
            ow_container_finish(control);
            return 1;
        }
        if (id == 0x0D) { /* SCROLLBAR nested section */
            uint8_t *scrollbar =
                (uint8_t *)(uintptr_t)spt_rd32(control, 0x142A8);
            spt_wr32(scrollbar, 0,
                     (uint32_t)ca_read_int(ctable, ops, stream,
                                           namebuf));
            for (;;) {
                int32_t nid;
                if (ow_spt_read_token(ctable, ops, stream,
                                      namebuf) == 0)
                    break;
                nid = ow_spt_keyword_id(ktable, namebuf);
                if (nid == 0x56) {
                    ow_scrollbar_finish(scrollbar, ctor_ops);
                    break;
                }
                if (ow_spt_parse_scrollbar_attrs(
                        scrollbar, nid, pic_table, load_str_base,
                        load_str_base + 0x22, ctable, ops, stream,
                        pic_ops, vt->pcx, vt->tim) != 0)
                    continue;
                if (ow_spt_parse_common_attrs(scrollbar, nid,
                                              ctable, ops,
                                              stream) != 0)
                    continue;
                break;
            }
            (void)ow_container_add(control,
                                   (int32_t)(uintptr_t)scrollbar);
            continue;
        }
        if (id == 0x05) { /* LABEL */
            uint8_t *child = spt_alloc(pic_ops, 0x111C);
            if (child != NULL)
                (void)ow_label_ctor(child, vt->control,
                                    vt->label);
            spt_inline_label_body(child, namebuf, pic_table,
                                  load_str_base, vt->button_dir,
                                  ctable, ktable, ops, stream,
                                  pic_ops, vt->pcx, vt->tim);
            (void)ow_container_add(control,
                                   (int32_t)(uintptr_t)child);
            continue;
        }
        if (id == 0x06) { /* BUTTON */
            uint8_t *child = spt_alloc(pic_ops, 0x112C);
            if (child != NULL)
                (void)ow_button_ctor(child, vt->control,
                                     vt->label, vt->button);
            spt_inline_label_body(child, namebuf, pic_table,
                                  load_str_base, vt->button_dir,
                                  ctable, ktable, ops, stream,
                                  pic_ops, vt->pcx, vt->tim);
            (void)ow_container_add(control,
                                   (int32_t)(uintptr_t)child);
            continue;
        }
        if (id == 0x07) { /* TOGGLE */
            uint8_t *child = spt_alloc(pic_ops, 0x1158);
            if (child != NULL)
                (void)ow_toggle_ctor(child, vt->control,
                                     vt->label, vt->toggle);
            spt_inline_label_body(child, namebuf, pic_table,
                                  load_str_base, vt->button_dir,
                                  ctable, ktable, ops, stream,
                                  pic_ops, vt->pcx, vt->tim);
            (void)ow_container_add(control,
                                   (int32_t)(uintptr_t)child);
            continue;
        }
        if (id == 0x09) { /* TEXTBOX */
            uint8_t *child = spt_alloc(pic_ops, 0x384);
            if (child != NULL)
                (void)ow_textbox_ctor(child, vt->control,
                                      vt->textbox,
                                      vt->textbox_empty,
                                      ctor_ops);
            (void)ow_spt_parse_textbox_body(child, namebuf,
                                            pic_table,
                                            vt->textbox_dir,
                                            ctable, ktable, ops,
                                            stream, pic_ops,
                                            vt->pcx, vt->tim);
            (void)ow_container_add(control,
                                   (int32_t)(uintptr_t)child);
            continue;
        }
        if (id == 0x0B) { /* LISTBOX */
            uint8_t *child = spt_alloc(pic_ops, 0x142B4);
            if (child != NULL)
                (void)ow_listbox_ctor(child, vt->control,
                                      vt->scrollbar, vt->listbox,
                                      vt->listbox_fn_table,
                                      ctor_ops);
            (void)ow_spt_parse_listbox_body(
                child, namebuf, pic_table, load_str_base,
                ctable, ktable, ops, stream, pic_ops, vt->pcx,
                vt->tim, ctor_ops);
            (void)ow_container_add(control,
                                   (int32_t)(uintptr_t)child);
            continue;
        }
        if (id == 0x0C) { /* LISTVIEW */
            uint8_t *child = spt_alloc(pic_ops, 0xC4480);
            if (child != NULL)
                (void)ow_listview_ctor(child, vt->control,
                                       vt->scrollbar,
                                       vt->listview,
                                       vt->listbox_fn_table,
                                       ctor_ops);
            (void)ow_spt_parse_listview_body(
                child, namebuf, pic_table, load_str_base,
                ctable, ktable, ops, stream, pic_ops, vt->pcx,
                vt->tim, ctor_ops);
            (void)ow_container_add(control,
                                   (int32_t)(uintptr_t)child);
            continue;
        }
        if (ow_spt_parse_container_attrs(control, id, pic_table,
                                         load_str_base, ctable,
                                         ops, stream, pic_ops,
                                         vt->pcx, vt->tim) != 0)
            continue;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return 0;
    }
}

/* spt_parse_animation_body (0x498290),
 * spt_parse_object3d_attrs (0x4983A0) and
 * spt_parse_object19_body (0x4984D4). */

static void spt_wr16(uint8_t *p, size_t at, uint16_t v)
{
    memcpy(p + at, &v, 2);
}

int32_t ow_spt_parse_animation_body(uint8_t *control,
                                    char *namebuf,
                                    const uint8_t *ctable,
                                    const uint8_t *ktable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream,
                                    const ow_spt_pic_ops *pic_ops)
{
    ow_cb_args a;
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    (void)ow_spt_read_token(ctable, ops, stream, namebuf);
    {
        uint8_t *dst = control + 0xDC;
        size_t i = 0;
        for (;;) {
            char ch = namebuf[i];
            dst[i] = (uint8_t)ch;
            if (ch == '\0')
                break;
            i++;
            dst[i] = (uint8_t)namebuf[i];
            if (namebuf[i] == '\0')
                break;
            i++;
        }
    }
    if (namebuf[0] == '#') {
        int32_t n = ow_atoi(ctable, namebuf + 1);
        spt_wr32(control, 0x2DC,
                 (uint32_t)ca_read_int(ctable, ops, stream,
                                       namebuf));
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)control;
        a.edx = n;
        (void)pic_ops->call_regs(0x492B38, &a);
    } else {
        spt_wr32(control, 0x2DC,
                 (uint32_t)ca_read_int(ctable, ops, stream,
                                       namebuf));
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)control;
        (void)pic_ops->call_regs(0x492A6C, &a);
    }
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56)
            return 1;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return 0;
    }
}

int32_t ow_spt_parse_object3d_attrs(uint8_t *control,
                                    int32_t keyword,
                                    const uint8_t *ctable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream)
{
    char buf[0x50];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    int32_t v0, v1, v2;
    if (id == 0x15) { /* LOCATION */
        v0 = ca_read_int(ctable, ops, stream, buf) << 5;
        v1 = ca_read_int(ctable, ops, stream, buf) << 5;
        v2 = ca_read_int(ctable, ops, stream, buf) << 5;
        spt_wr32(control, 0xDC, (uint32_t)v0);
        spt_wr32(control, 0xE0, (uint32_t)v1);
        spt_wr32(control, 0xE4, (uint32_t)v2);
        return 1;
    }
    if (id == 0x17) { /* HEADING */
        v0 = ca_read_int(ctable, ops, stream, buf);
        v1 = ca_read_int(ctable, ops, stream, buf);
        v2 = ca_read_int(ctable, ops, stream, buf);
        spt_wr16(control, 0xE8,
                 (uint16_t)(((int32_t)((uint32_t)v0 << 12))
                            / 0x168));
        spt_wr16(control, 0xEA,
                 (uint16_t)(((int32_t)((uint32_t)v1 << 12))
                            / 0x168));
        spt_wr16(control, 0xEC,
                 (uint16_t)(((int32_t)((uint32_t)v2 << 12))
                            / 0x168));
        return 1;
    }
    if (id == 0x24) { /* DRAWORDER */
        spt_wr32(control, 0xF0,
                 (uint32_t)ca_read_int(ctable, ops, stream, buf));
        return 1;
    }
    return 0;
}

int32_t ow_spt_parse_object19_body(uint8_t *control,
                                   char *namebuf,
                                   const uint8_t *ctable,
                                   const uint8_t *ktable,
                                   const ow_spt_stream_ops *ops,
                                   void *stream)
{
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    spt_wr16(control, 0xF4,
             (uint16_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56)
            return 1;
        if (ow_spt_parse_object3d_attrs(control, id, ctable, ops,
                                        stream) != 0)
            continue;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return 0;
    }
}

/* spt_parse_transrot_attrs (0x498674) and
 * spt_parse_moveto_attrs (0x4987B8). */
int32_t ow_spt_parse_transrot_attrs(uint8_t *control,
                                    int32_t keyword,
                                    const uint8_t *ctable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream)
{
    char buf[0x50];
    uint32_t id = (uint32_t)(uint8_t)keyword;
    int32_t v0, v1, v2, v3, v4, v5, v6;
    if (id == 0x51) { /* DURATION */
        int32_t v = ca_read_int(ctable, ops, stream, buf);
        spt_wr32(control, 0x10, (uint32_t)v);
        spt_wr32(control, 0x14, (uint32_t)v);
        return 1;
    }
    if (id != 0x54) /* DELTAS */
        return 0;
    v0 = ca_read_int(ctable, ops, stream, buf);
    v1 = ca_read_int(ctable, ops, stream, buf);
    v2 = ca_read_int(ctable, ops, stream, buf);
    v3 = ca_read_int(ctable, ops, stream, buf);
    v4 = ca_read_int(ctable, ops, stream, buf);
    v5 = ca_read_int(ctable, ops, stream, buf);
    v6 = ca_read_int(ctable, ops, stream, buf);
    spt_wr32(control, 0x2C,
             (uint32_t)(((int32_t)((uint32_t)v5 << 12)) / 0x168));
    spt_wr32(control, 0x28,
             (uint32_t)(((int32_t)((uint32_t)v4 << 12)) / 0x168));
    spt_wr32(control, 0x18, (uint32_t)(v0 << 5));
    spt_wr32(control, 0x24,
             (uint32_t)(((int32_t)((uint32_t)v3 << 12)) / 0x168));
    spt_wr32(control, 0x1C, (uint32_t)(v1 << 5));
    spt_wr32(control, 0x20, (uint32_t)(v2 << 5));
    spt_wr32(control, 0x30, (uint32_t)v6);
    return 1;
}

int32_t ow_spt_parse_moveto_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream)
{
    char buf[0x50];
    int32_t v0, v1, v2, v3, v4, v5, v6;
    if ((uint32_t)(uint8_t)keyword != 0x15u) /* LOCATION */
        return 0;
    v0 = ca_read_int(ctable, ops, stream, buf);
    v1 = ca_read_int(ctable, ops, stream, buf);
    v2 = ca_read_int(ctable, ops, stream, buf);
    v3 = ca_read_int(ctable, ops, stream, buf);
    v4 = ca_read_int(ctable, ops, stream, buf);
    v5 = ca_read_int(ctable, ops, stream, buf);
    v6 = ca_read_int(ctable, ops, stream, buf);
    spt_wr32(control, 0x10, 0);
    spt_wr32(control, 0x34, (uint32_t)(v2 << 5));
    spt_wr32(control, 0x3C,
             (uint32_t)(((int32_t)((uint32_t)v4 << 12)) / 0x168));
    spt_wr32(control, 0x38,
             (uint32_t)(((int32_t)((uint32_t)v3 << 12)) / 0x168));
    spt_wr32(control, 0x2C, (uint32_t)(v0 << 5));
    spt_wr32(control, 0x30, (uint32_t)(v1 << 5));
    spt_wr32(control, 0x40,
             (uint32_t)(((int32_t)((uint32_t)v5 << 12)) / 0x168));
    spt_wr32(control, 0x44, (uint32_t)v6);
    return 1;
}

/* spt_pic_table_add (0x498E8C) and
 * spt_parse_runanimation_body (0x498C80). */

void ow_spt_pic_table_add(const char *name,
                          const ow_pic_table_globals *g,
                          const ow_spt_pic_ops *pic_ops,
                          uint32_t pcx_vtable, uint32_t tim_vtable)
{
    (void)ow_spt_load_picture(g->dir, name,
                              g->table + *g->count,
                              pcx_vtable, tim_vtable, pic_ops);
    *g->count += 1;
}

int32_t ow_spt_parse_runanimation_body(uint8_t *screen,
                                       uint8_t *control,
                                       char *namebuf,
                                       const uint8_t *ctable,
                                       const uint8_t *ktable,
                                       const ow_spt_stream_ops *ops,
                                       void *stream)
{
    int32_t want;
    int32_t i;
    int32_t found = 0;
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    want = ca_read_int(ctable, ops, stream, namebuf);
    if ((int32_t)spt_rd32(screen, 0x14C) > 0) {
        for (i = 0;; i++) {
            const uint8_t *entry =
                (const uint8_t *)(uintptr_t)spt_rd32(
                    screen, 0x150 + (size_t)i * 4);
            if ((int32_t)spt_rd32(entry, 0) == want) {
                found = (int32_t)(uintptr_t)entry;
                break;
            }
            if (i + 1 >= (int32_t)spt_rd32(screen, 0x14C))
                break;
        }
    }
    spt_wr32(control, 4, (uint32_t)found);
    spt_wr32(control, 0x10,
             (uint32_t)ca_read_int(ctable, ops, stream, namebuf));
    for (;;) {
        int32_t id;
        int32_t handled = 0;
        if (ow_spt_read_token(ctable, ops, stream, namebuf) == 0)
            return 1;
        id = ow_spt_keyword_id(ktable, namebuf);
        if (id == 0x56)
            return 1;
        if (id == 0x15) { /* LOCATION */
            int32_t v0 = ca_read_int(ctable, ops, stream,
                                     namebuf);
            int32_t v1 = ca_read_int(ctable, ops, stream,
                                     namebuf);
            spt_wr32(control, 0x1C, (uint32_t)v0);
            spt_wr32(control, 0x20, (uint32_t)v1);
            handled = 1;
        } else if (id == 0x39) { /* START */
            int32_t v = ca_read_int(ctable, ops, stream,
                                    namebuf);
            uint8_t *target =
                (uint8_t *)(uintptr_t)spt_rd32(control, 4);
            spt_wr32(target, 0x2E0, (uint32_t)v);
            handled = 1;
        } else if (id == 0x52) {
            control[0x14] = 1;
            handled = 1;
        } else if (id == 0x53) {
            control[0x14] = 0;
            handled = 1;
        }
        if (handled)
            continue;
        if ((uint8_t)id == 0x50) {
            spt_wr32(control, 8, 0);
            continue;
        }
        return 0;
    }
}

/* label_set_text (0x491818). */

static const char *lst_find_tilde(const char *s)
{
    for (;;) {
        if (*s == '~')
            return s;
        if (*s == '\0')
            return NULL;
        s++;
        if (*s == '~')
            return s;
        if (*s == '\0')
            return NULL;
        s++;
    }
}

void ow_label_set_text(uint8_t *control, const char *text,
                       const ow_label_text_ops *ops)
{
    int32_t fields[5];
    int32_t i;
    int32_t handle;
    for (i = 0; i < 5; i++)
        fields[i] = 0;
    if (text == NULL) {
        ops->measure_end(control, fields);
        return;
    }
    {
        uint8_t *dst = control + 0xDC;
        size_t n = 0;
        while (text[n] != '\0' && n < 0x1000 - 1) {
            dst[n] = (uint8_t)text[n];
            n++;
        }
        dst[n] = '\0';
    }
    spt_wr32(control, 0x1114, 1);
    spt_wr32(control, 0x10F0, 1);
    handle = ops->measure_begin(control, fields);
    if (handle != 0) {
        const char *src = (const char *)(control + 0xDC);
        int32_t maxw = 0;
        int32_t lines = 0;
        for (;;) {
            const char *tilde = lst_find_tilde(src);
            int32_t len;
            int32_t w;
            if (tilde != NULL) {
                size_t a = 0, b = 0;
                while (src[a] != '\0')
                    a++;
                while (tilde[b] != '\0')
                    b++;
                len = (int32_t)(a - b);
            } else {
                size_t a = 0;
                while (src[a] != '\0')
                    a++;
                len = (int32_t)a;
            }
            w = ops->measure_seg(control, fields, src, len);
            if (w > maxw)
                maxw = w;
            {
                const char *next = lst_find_tilde(src);
                if (next == NULL)
                    break;
                lines++;
                src = next + 1;
            }
        }
        {
            int32_t height = lines * 15 + fields[1];
            if (maxw <= spt_s32(control, 0x10))
                maxw = spt_s32(control, 0x10);
            spt_wr32(control, 0x10, (uint32_t)maxw);
            if (height <= spt_s32(control, 0x14))
                height = spt_s32(control, 0x14);
            spt_wr32(control, 0x14, (uint32_t)height);
        }
    }
    ops->measure_end(control, fields);
}

/* spt_parse_file (0x498EB4): see the header comment at
 * ow_spt_file_ops for the full contract. The inline
 * loops below transcribe the bodies the original
 * inlines; blocks that call standalone body
 * functions in the game call the cores above. */

static uint16_t pf_rd16(const uint8_t *p, size_t at)
{
    uint16_t v;
    memcpy(&v, p + at, 2);
    return v;
}

static void pf_append(uint8_t *screen, size_t count_at,
                      size_t array_at, int32_t cap, uint8_t *rec)
{
    int32_t n = (int32_t)spt_rd32(screen, count_at);
    if (n >= cap)
        return;
    spt_wr32(screen, count_at, (uint32_t)(n + 1));
    spt_wr32(screen, array_at + (size_t)n * 4,
             (uint32_t)(uintptr_t)rec);
}

static uint8_t *pf_find(uint8_t *screen, int32_t id)
{
    int32_t i;
    int32_t n = (int32_t)spt_rd32(screen, 0x14C);
    for (i = 0; i < n; i++) {
        uint8_t *ctl = (uint8_t *)(uintptr_t)spt_rd32(
            screen, 0x150 + (size_t)i * 4);
        if ((int32_t)spt_rd32(ctl, 0) == id)
            return ctl;
    }
    return NULL;
}

/* The 0x49858C object19 body the id-0x13 arm calls:
 * head int, words +0xF4/+0x100, then object3d attrs
 * then common attrs; EOF/ENDOBJECT exit. (The
 * standalone ow_spt_parse_object19_body core is the
 * 0x4984D4 sibling without the +0x100 word.) */
static void pf_object19_body(uint8_t *control, char *tok,
                             const uint8_t *ctable,
                             const uint8_t *ktable,
                             const ow_spt_stream_ops *ops,
                             void *stream)
{
    spt_wr32(control, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, tok));
    spt_wr16(control, 0xF4,
             (uint16_t)ca_read_int(ctable, ops, stream, tok));
    spt_wr16(control, 0x100,
             (uint16_t)ca_read_int(ctable, ops, stream, tok));
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, tok) == 0)
            return;
        id = ow_spt_keyword_id(ktable, tok);
        if (id == 0x56)
            return;
        if (ow_spt_parse_object3d_attrs(control, id, ctable,
                                        ops, stream) != 0)
            continue;
        if (ow_spt_parse_common_attrs(control, id, ctable, ops,
                                      stream) != 0)
            continue;
        return;
    }
}

/* The label-family inline loop (LABEL/BUTTON/TOGGLE):
 * own attrs when have_attrs selects button (1) or
 * toggle (2) - LABEL passes 0 - then STRING ->
 * label_set_text and PICTURE -> parse_pictures at
 * +0x10F4, then common attrs. EOF, ENDOBJECT and an
 * unhandled keyword all just return. */
static void pf_label_loop(uint8_t *rec, int32_t have_attrs,
                          char *tok, char *str,
                          const uint8_t *ctable,
                          const uint8_t *ktable,
                          const ow_spt_stream_ops *ops,
                          void *stream,
                          const ow_spt_pic_ops *pic_ops,
                          const ow_spt_vtables *vt,
                          const ow_label_text_ops *label_ops,
                          const ow_spt_file_globals *g)
{
    spt_wr32(rec, 0,
             (uint32_t)ca_read_int(ctable, ops, stream, tok));
    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, tok) == 0)
            return;
        id = ow_spt_keyword_id(ktable, tok);
        if (id == 0x56)
            return;
        if (have_attrs == 1
            && ow_spt_parse_button_attrs(
                   rec, id, g->pic->table, g->button_load_str,
                   ctable, ops, stream, pic_ops, vt->pcx,
                   vt->tim) != 0)
            continue;
        if (have_attrs == 2
            && ow_spt_parse_toggle_attrs(
                   rec, id, g->pic->table, g->load_str_base,
                   g->toggle_focus_dir, ctable, ops, stream,
                   pic_ops, vt->pcx, vt->tim) != 0)
            continue;
        if (id == 0x1C) {
            (void)ow_spt_read_token(ctable, ops, stream, str);
            ow_label_set_text(rec, str, label_ops);
            continue;
        }
        if (id == 0x1E) {
            ow_spt_parse_pictures(rec + 0x10F4, str,
                                  g->pic->table,
                                  g->load_str_base, ctable, ops,
                                  stream, pic_ops, vt->pcx,
                                  vt->tim);
            continue;
        }
        if (ow_spt_parse_common_attrs(rec, id, ctable, ops,
                                      stream) != 0)
            continue;
        return;
    }
}

int32_t ow_spt_parse_file(uint8_t *screen, const char *path,
                          const uint8_t *ctable,
                          const uint8_t *ktable,
                          const ow_spt_stream_ops *ops,
                          const ow_spt_pic_ops *pic_ops,
                          const ow_spt_ctor_ops *ctor_ops,
                          const ow_spt_vtables *vt,
                          const ow_label_text_ops *label_ops,
                          const ow_spt_file_ops *file_ops,
                          const ow_spt_file_globals *g)
{
    char tok[0x100];
    char str[0x1000];
    char joined[0x200];
    void *stream;
    int32_t done = 0;
    int32_t i;

    stream = file_ops->fopen_fn(path, g->mode_first);
    if (stream == NULL) {
        for (i = 0; i < g->search->count; i++) {
            (void)ow_path_join(joined, 0x12C,
                               g->search->dirs[i], path);
            stream = file_ops->fopen_fn(joined,
                                        g->mode_search);
            if (stream != NULL)
                break;
        }
    }
    if (stream == NULL)
        return 0;

    for (;;) {
        int32_t id;
        if (ow_spt_read_token(ctable, ops, stream, tok) == 0)
            break;
        if (done != 0)
            break;
        id = ow_spt_keyword_id(ktable, tok);
        switch (id) {
        case 0: { /* DB */
            (void)ow_spt_read_token(ctable, ops, stream, tok);
            if (g->db_dir[0] == '.') {
                strcpy((char *)screen + 0x48, tok);
            } else {
                /* sprintf "%s\\%s" (bounded here) */
                size_t n = 0;
                size_t k;
                for (k = 0; g->db_dir[k] != '\0'
                            && n + 1 < sizeof str; k++)
                    str[n++] = g->db_dir[k];
                if (n + 1 < sizeof str)
                    str[n++] = '\\';
                for (k = 0; tok[k] != '\0'
                            && n + 1 < sizeof str; k++)
                    str[n++] = tok[k];
                str[n] = '\0';
                strcpy((char *)screen + 0x48, str);
            }
            break;
        }
        case 2: /* IMAGE_FILE */
            (void)ow_spt_read_token(ctable, ops, stream, tok);
            ow_spt_pic_table_add(tok, g->pic, pic_ops, vt->pcx,
                                 vt->tim);
            break;
        case 3: { /* BACKGROUND */
            uint8_t *bg = screen + 0x3B8;
            (void)ow_spt_read_token(ctable, ops, stream, tok);
            if (file_ops->call_stack2(0x014106D4u, bg + 8, tok)
                != 0) {
                (void)file_ops->call_stack2(0x014106DCu,
                                            bg + 0x6C,
                                            g->bg_dir);
                (void)file_ops->call_stack2(0x014106DCu, bg + 8,
                                            tok);
                spt_wr32(bg, 0xD4, 1);
            }
            break;
        }
        case 4: { /* CONTROLS */
            static const char *const names[6] = {
                "keyboard", "pad1", "pad2",
                "mouse", "joystick", "eyepoint"
            };
            int32_t fin = 0;
            spt_wr32(screen, 0x3B4, 0);
            while (fin == 0) {
                int32_t c;
                uint8_t b;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    continue; /* EOF spins in the original */
                for (i = 0; i < 6; i++) {
                    if (strcmp(tok, names[i]) == 0) {
                        spt_wr32(screen, 0x3B4,
                                 spt_rd32(screen, 0x3B4)
                                     | (uint32_t)(1 << i));
                        break;
                    }
                }
                c = ops->getc_fn(stream);
                b = (uint8_t)c;
                if (b == 0 || b == 0xFF) {
                    fin = 1;
                } else {
                    ops->ungetc_fn(stream, b);
                    if (b != ',')
                        fin = 1;
                    else
                        (void)ow_spt_read_token(
                            ctable, ops, stream, tok);
                }
            }
            break;
        }
        case 5: { /* LABEL */
            uint8_t *rec = spt_alloc(pic_ops, 0x111C);
            if (rec != NULL)
                (void)ow_label_ctor(rec, vt->control,
                                    vt->label);
            pf_label_loop(rec, 0, tok, str, ctable, ktable,
                          ops, stream, pic_ops, vt, label_ops,
                          g);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 6: { /* BUTTON (stamps differ from ow_button_ctor:
                   * +0x111C = 0 here, -1 in the container
                   * factory) */
            uint8_t *rec = spt_alloc(pic_ops, 0x112C);
            if (rec != NULL) {
                (void)ow_label_ctor(rec, vt->control,
                                    vt->label);
                spt_wr32(rec, 0xD8, vt->button);
                spt_wr32(rec, 0xCC, 1);
                spt_wr32(rec, 0x111C, 0);
                spt_wr32(rec, 0x1120, 0);
                spt_wr32(rec, 0x1124, 0);
                spt_wr32(rec, 0x1128, 0);
            }
            pf_label_loop(rec, 1, tok, str, ctable, ktable,
                          ops, stream, pic_ops, vt, label_ops,
                          g);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 7: { /* TOGGLE */
            uint8_t *rec = spt_alloc(pic_ops, 0x1158);
            if (rec != NULL)
                (void)ow_toggle_ctor(rec, vt->control,
                                     vt->label, vt->toggle);
            pf_label_loop(rec, 2, tok, str, ctable, ktable,
                          ops, stream, pic_ops, vt, label_ops,
                          g);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 8: { /* SLIDER */
            int32_t k;
            uint8_t *rec = spt_alloc(pic_ops, 0x13C);
            if (rec != NULL) {
                (void)ow_control_ctor(rec, vt->control);
                spt_wr32(rec, 0xFC, 0);
                for (k = 0; k < 8; k++)
                    spt_wr32(rec, 0x100 + (size_t)k * 4, 0);
                for (k = 0; k < 7; k++)
                    spt_wr32(rec, 0x120 + (size_t)k * 4, 0);
                spt_wr32(rec, 0xD8, g->slider_vtable);
                spt_wr32(rec, 0xEC, 0);
                spt_wr32(rec, 0xF0, 0x64);
                spt_wr32(rec, 0xF4, 0x32);
                spt_wr32(rec, 0xF8, 1);
            }
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56)
                    break;
                if (ow_spt_parse_slider_attrs(
                        rec, aid, g->pic->table,
                        g->load_str_base, ctable, ops, stream,
                        pic_ops, vt->pcx, vt->tim) != 0)
                    continue;
                if (ow_spt_parse_common_attrs(rec, aid, ctable,
                                              ops, stream) != 0)
                    continue;
                break;
            }
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 9: { /* TEXTBOX */
            uint8_t *rec = spt_alloc(pic_ops, 0x384);
            if (rec != NULL)
                (void)ow_textbox_ctor(rec, vt->control,
                                      vt->textbox,
                                      vt->textbox_empty,
                                      ctor_ops);
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56) {
                    ow_textbox_finish(rec);
                    break;
                }
                if (ow_spt_parse_textbox_attrs(
                        rec, aid, g->pic->table,
                        vt->textbox_dir, ctable, ops, stream,
                        pic_ops, vt->pcx, vt->tim) != 0)
                    continue;
                if (ow_spt_parse_common_attrs(rec, aid, ctable,
                                              ops, stream) != 0)
                    continue;
                break;
            }
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 10: { /* TEXTDISPLAY */
            uint8_t *rec = spt_alloc(pic_ops, 0x114);
            if (rec != NULL) {
                (void)ow_control_ctor(rec, vt->control);
                spt_wr32(rec, 0xD8, g->textdisplay_vtable);
                rec[0xE0] = 0;
                rec[0xDF] = 0;
                rec[0xDC] = 0xE6;
                rec[0xDD] = 0xE6;
                rec[0xDE] = 0xE6;
            }
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56)
                    break;
                if (aid == 0x1C) { /* STRING */
                    (void)ow_spt_read_token(ctable, ops, stream,
                                            str);
                    strcpy((char *)rec + 0xE0, str);
                    continue;
                }
                if (aid == 0x2F) { /* TEXT_COLOR */
                    int32_t r = ca_read_int(ctable, ops, stream,
                                            tok);
                    int32_t gg = ca_read_int(ctable, ops,
                                             stream, tok);
                    int32_t bb = ca_read_int(ctable, ops,
                                             stream, tok);
                    rec[0xDC] = (uint8_t)r;
                    rec[0xDD] = (uint8_t)gg;
                    rec[0xDE] = (uint8_t)bb;
                    continue;
                }
                if (aid == 0x36) { /* CENTERED */
                    rec[0xDF] = 1;
                    continue;
                }
                if (ow_spt_parse_common_attrs(rec, aid, ctable,
                                              ops, stream) != 0)
                    continue;
                break;
            }
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 11: { /* LISTBOX */
            uint8_t *rec = spt_alloc(pic_ops, 0x142B4);
            if (rec != NULL)
                (void)ow_listbox_ctor(rec, vt->control,
                                      vt->scrollbar,
                                      vt->listbox,
                                      vt->listbox_fn_table,
                                      ctor_ops);
            (void)ow_spt_parse_listbox_body(
                rec, tok, g->pic->table, g->load_str_base,
                ctable, ktable, ops, stream, pic_ops, vt->pcx,
                vt->tim, ctor_ops);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 12: { /* LISTVIEW */
            uint8_t *rec = spt_alloc(pic_ops, 0xC4480);
            if (rec != NULL)
                (void)ow_listview_ctor(rec, vt->control,
                                       vt->scrollbar,
                                       vt->listview,
                                       vt->listbox_fn_table,
                                       ctor_ops);
            (void)ow_spt_parse_listview_body(
                rec, tok, g->pic->table, g->load_str_base,
                ctable, ktable, ops, stream, pic_ops, vt->pcx,
                vt->tim, ctor_ops);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 13: { /* SCROLLBAR */
            uint8_t *rec = spt_alloc(pic_ops, 0x280);
            if (rec != NULL)
                (void)ow_scrollbar_ctor(rec, vt->control,
                                        vt->scrollbar, ctor_ops);
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56) {
                    ow_scrollbar_finish(rec, ctor_ops);
                    break;
                }
                if (ow_spt_parse_scrollbar_attrs(
                        rec, aid, g->pic->table,
                        g->load_str_base,
                        g->scrollbar_focus_dir, ctable, ops,
                        stream, pic_ops, vt->pcx, vt->tim) != 0)
                    continue;
                if (ow_spt_parse_common_attrs(rec, aid, ctable,
                                              ops, stream) != 0)
                    continue;
                break;
            }
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 14: { /* HSCROLLBAR: ctor + append only */
            uint8_t *rec = spt_alloc(pic_ops, 0x280);
            if (rec != NULL)
                (void)ow_hscrollbar_ctor(rec, vt->control,
                                         vt->scrollbar,
                                         g->hscrollbar_vtable,
                                         ctor_ops);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 15: { /* VSCROLLBAR: ctor + append only */
            uint8_t *rec = spt_alloc(pic_ops, 0x280);
            if (rec != NULL)
                (void)ow_vscrollbar_ctor(rec, vt->control,
                                         vt->scrollbar,
                                         g->vscrollbar_vtable,
                                         ctor_ops);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 16: { /* MOVIE */
            uint8_t *rec = spt_alloc(pic_ops, 0x2DC);
            if (rec != NULL) {
                (void)ow_control_ctor(rec, vt->control);
                spt_wr32(rec, 0xD8, g->movie_vtable);
                strcpy((char *)rec + 0xDC, g->empty_str);
            }
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            (void)ow_spt_read_token(ctable, ops, stream, tok);
            strcpy((char *)rec + 0xDC, tok);
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56)
                    break;
                if (ow_spt_parse_common_attrs(rec, aid, ctable,
                                              ops, stream) != 0)
                    continue;
                break;
            }
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 17: { /* ANIMATION */
            uint8_t *rec = spt_alloc(pic_ops, 0x3F0);
            if (rec != NULL)
                (void)ow_animation_ctor(rec, vt->control,
                                        g->animation_vtable);
            (void)ow_spt_parse_animation_body(
                rec, tok, ctable, ktable, ops, stream, pic_ops);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 18: { /* OBJECT3D / SELECT3D */
            uint8_t *rec = spt_alloc(pic_ops, 0x100);
            if (rec != NULL) {
                uint16_t w;
                int32_t v;
                (void)ow_control_ctor(rec, vt->control);
                spt_wr32(rec, 0xD8, g->object3d_vtable);
                spt_wr16(rec, 0xF4, 0);
                spt_wr32(rec, 0xF8, 0);
                spt_wr32(rec, 0xFC, 0);
                spt_wr16(rec, 0xEC, 0);
                w = pf_rd16(rec, 0xEC);
                spt_wr16(rec, 0xEA, w);
                spt_wr16(rec, 0xE8, w);
                v = (int32_t)spt_rd32(rec, 0xE6);
                spt_wr32(rec, 0xF0, 0xFFFFFFFFu);
                v >>= 16;
                spt_wr32(rec, 0xE4, (uint32_t)v);
                spt_wr32(rec, 0xE0, (uint32_t)v);
                spt_wr32(rec, 0xDC, (uint32_t)v);
            }
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            spt_wr16(rec, 0xF4,
                     (uint16_t)ca_read_int(ctable, ops, stream,
                                           tok));
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56)
                    break;
                if (ow_spt_parse_object3d_attrs(
                        rec, aid, ctable, ops, stream) != 0)
                    continue;
                if (ow_spt_parse_common_attrs(rec, aid, ctable,
                                              ops, stream) != 0)
                    continue;
                break;
            }
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 19: { /* no table keyword: object19 variant */
            uint8_t *rec = spt_alloc(pic_ops, 0x10C);
            if (rec != NULL) {
                uint16_t w;
                int32_t v;
                (void)ow_control_ctor(rec, vt->control);
                spt_wr32(rec, 0xD8, g->object3d_vtable);
                spt_wr16(rec, 0xF4, 0);
                spt_wr32(rec, 0xF8, 0);
                spt_wr32(rec, 0xFC, 0);
                spt_wr16(rec, 0xEC, 0);
                spt_wr32(rec, 0xF0, 0xFFFFFFFFu);
                spt_wr16(rec, 0x100, 0);
                spt_wr32(rec, 0x104, 0);
                spt_wr32(rec, 0x108, 0);
                w = pf_rd16(rec, 0xEC);
                spt_wr16(rec, 0xEA, w);
                spt_wr16(rec, 0xE8, w);
                v = (int32_t)spt_rd32(rec, 0xE6);
                spt_wr32(rec, 0xD8, g->object19_vtable);
                v >>= 16;
                spt_wr32(rec, 0xE4, (uint32_t)v);
                spt_wr32(rec, 0xE0, (uint32_t)v);
                spt_wr32(rec, 0xDC, (uint32_t)v);
            }
            pf_object19_body(rec, tok, ctable, ktable, ops,
                             stream);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 20: { /* CONTAINER */
            uint8_t *rec = spt_alloc(pic_ops, 0x15C);
            if (rec != NULL)
                (void)ow_container_ctor(rec, vt->control,
                                        g->container_vtable);
            (void)ow_spt_parse_container_body(
                rec, tok, g->pic->table, g->load_str_base,
                ctable, ktable, ops, stream, pic_ops, vt,
                ctor_ops);
            pf_append(screen, 0x14C, 0x150, 0x78, rec);
            break;
        }
        case 0x4C: { /* TRANSROT */
            uint8_t *rec = spt_alloc(pic_ops, 0x34);
            if (rec != NULL) {
                spt_wr32(rec, 0xC, g->anim_base_vtable);
                spt_wr32(rec, 0, 0xFFFFFFFFu);
                spt_wr32(rec, 4, 0);
                spt_wr32(rec, 8, 1);
                spt_wr32(rec, 0x14, 0xFFFFFFFFu);
                spt_wr32(rec, 0x20, 0);
                spt_wr32(rec, 0xC, g->transrot_vtable);
                spt_wr32(rec, 0x2C, 0);
                spt_wr32(rec, 0x30, 0);
                /* +0x18/+0x1C copy the just-stored +0x20
                 * and +0x24/+0x28 the +0x2C: all zero */
                spt_wr32(rec, 0x1C, 0);
                spt_wr32(rec, 0x18, 0);
                spt_wr32(rec, 0x28, 0);
                spt_wr32(rec, 0x24, 0);
            }
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            spt_wr32(rec, 4, (uint32_t)(uintptr_t)pf_find(
                                 screen,
                                 ca_read_int(ctable, ops, stream,
                                             tok)));
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56)
                    break;
                if (ow_spt_parse_transrot_attrs(
                        rec, aid, ctable, ops, stream) != 0)
                    continue;
                if (aid == 0x50) { /* INACTIVE */
                    spt_wr32(rec, 8, 0);
                    continue;
                }
                break;
            }
            pf_append(screen, 0x330, 0x334, 0x20, rec);
            break;
        }
        case 0x4D: { /* MOVETO */
            uint8_t *rec = spt_alloc(pic_ops, 0x48);
            if (rec != NULL) {
                spt_wr32(rec, 0xC, g->anim_base_vtable);
                spt_wr32(rec, 0, 0xFFFFFFFFu);
                spt_wr32(rec, 4, 0);
                spt_wr32(rec, 8, 1);
                spt_wr32(rec, 0x10, 0);
                spt_wr32(rec, 0x44, 0);
                spt_wr32(rec, 0xC, g->moveto_vtable);
            }
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            spt_wr32(rec, 4, (uint32_t)(uintptr_t)pf_find(
                                 screen,
                                 ca_read_int(ctable, ops, stream,
                                             tok)));
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56)
                    break;
                if (ow_spt_parse_moveto_attrs(
                        rec, aid, ctable, ops, stream) != 0)
                    continue;
                if (aid == 0x50) { /* INACTIVE */
                    spt_wr32(rec, 8, 0);
                    continue;
                }
                break;
            }
            pf_append(screen, 0x330, 0x334, 0x20, rec);
            break;
        }
        case 0x4E: { /* PLAYMOVIE */
            uint8_t *rec = spt_alloc(pic_ops, 0x18);
            if (rec != NULL) {
                spt_wr32(rec, 0xC, g->anim_base_vtable);
                spt_wr32(rec, 0, 0xFFFFFFFFu);
                spt_wr32(rec, 4, 0);
                spt_wr32(rec, 8, 1);
                spt_wr32(rec, 0x10, 1);
                spt_wr32(rec, 0x14, 0);
                spt_wr32(rec, 0xC, g->playmovie_vtable);
            }
            spt_wr32(rec, 0, (uint32_t)ca_read_int(
                                 ctable, ops, stream, tok));
            spt_wr32(rec, 4, (uint32_t)(uintptr_t)pf_find(
                                 screen,
                                 ca_read_int(ctable, ops, stream,
                                             tok)));
            for (;;) {
                int32_t aid;
                if (ow_spt_read_token(ctable, ops, stream, tok)
                    == 0)
                    break;
                aid = ow_spt_keyword_id(ktable, tok);
                if (aid == 0x56)
                    break;
                if (aid == 0x50) { /* INACTIVE */
                    spt_wr32(rec, 8, 0);
                    continue;
                }
                break; /* any other keyword ends the block */
            }
            pf_append(screen, 0x330, 0x334, 0x20, rec);
            break;
        }
        case 0x4F: { /* RUNANIMATION */
            uint8_t *rec = spt_alloc(pic_ops, 0x24);
            if (rec != NULL) {
                int32_t t;
                spt_wr32(rec, 0xC, g->anim_base_vtable);
                spt_wr32(rec, 0, 0xFFFFFFFFu);
                spt_wr32(rec, 4, 0);
                spt_wr32(rec, 8, 1);
                spt_wr32(rec, 0x10, 0x1E);
                rec[0x14] = 1;
                spt_wr32(rec, 0xC, g->runanim_vtable);
                spt_wr32(rec, 8, 1);
                t = file_ops->time_now();
                spt_wr32(rec, 0x1C, 0xFFFFFFFFu);
                spt_wr32(rec, 0x20, 0xFFFFFFFFu);
                spt_wr32(rec, 0x18, (uint32_t)t);
            }
            (void)ow_spt_parse_runanimation_body(
                screen, rec, tok, ctable, ktable, ops, stream);
            pf_append(screen, 0x330, 0x334, 0x20, rec);
            break;
        }
        case 0x55: /* ENDSCRIPT */
            done = 1;
            break;
        default: /* TEXTURE_FILE, attrs ids, END, unknown */
            break;
        }
    }

    { /* background finalize */
        uint8_t *bg = screen + 0x3B8;
        if (bg[8] != 0 && spt_rd32(bg, 0xD4) != 0) {
            if (spt_rd32(bg, 4) != 0) {
                file_ops->bg_release_pic(bg);
                spt_wr32(bg, 0, 0);
                spt_wr32(bg, 0xD4, 1);
                spt_wr32(bg, 4, 0);
            }
            (void)ow_spt_load_picture(
                (const char *)bg + 0x6C, (const char *)bg + 8,
                (uint32_t *)bg, vt->pcx, vt->tim, pic_ops);
            spt_wr32(bg, 4, 1);
            spt_wr32(bg, 0xD4, 0);
        }
    }
    file_ops->fclose_fn(stream);
    return 1;
}

/* shell_screen_load (0x49BA44): fresh-screen stamps,
 * the display-setup call cluster (all by VA through
 * exactly-matched watcall shapes - see the header
 * comment), then spt_parse_file; on success the
 * event handler lands at +0x494 and the byte at
 * +0x498 clears. */
int32_t ow_shell_screen_load(uint8_t *screen, const char *path,
                             const void *handler,
                             const uint8_t *ctable,
                             const uint8_t *ktable,
                             const ow_spt_stream_ops *ops,
                             const ow_spt_pic_ops *pic_ops,
                             const ow_spt_ctor_ops *ctor_ops,
                             const ow_spt_vtables *vt,
                             const ow_label_text_ops *label_ops,
                             const ow_spt_file_ops *file_ops,
                             const ow_spt_file_globals *g,
                             const ow_screen_load_ops *sl_ops,
                             const ow_screen_load_globals *sg)
{
    static const int32_t setup6[6] = {
        0, 0, (int32_t)0x3F800000, (int32_t)0x3F800000, 0x46, 0x23
    };
    ow_cb_args a;
    int32_t i;
    int32_t result;

    spt_wr32(screen, 0x30, (uint32_t)-1000);
    spt_wr32(screen, 0x34, (uint32_t)-1000);
    spt_wr32(screen, 8, 0);
    spt_wr32(screen, 0xC, 0);
    spt_wr32(screen, 0x10, 0);
    spt_wr16(screen, 0x14, 0);
    spt_wr16(screen, 0x16, 0);
    spt_wr16(screen, 0x18, 0);
    spt_wr32(screen, 0, sg->display_ptr);
    spt_wr32(screen, 4, sg->display_ptr);
    spt_wr32(screen, 0x1C, 0);

    memset(&a, 0, sizeof a);
    a.edx = 0x7F02;
    (void)sl_ops->call_regs4(0x4E7B2C, &a);

    spt_wr32(screen, 0x40, 0x280); /* 640 */
    spt_wr32(screen, 0x44, 0x1E0); /* 480 */
    *g->pic->count = 0;
    spt_wr32(screen, 0x38, 0);
    *sg->unknown_f8524c = 0;
    spt_wr32(screen, 0x3C, 0);

    memset(&a, 0, sizeof a);
    (void)sl_ops->call_regs4(0x4E08D4, &a);
    memset(&a, 0, sizeof a);
    (void)sl_ops->call_regs4(0x4CC9E0, &a);
    (void)sl_ops->call_eax_stack6(0x4E1444, 0, setup6);
    memset(&a, 0, sizeof a);
    a.ecx = 0xFF;
    (void)sl_ops->call_regs4(0x4E13A0, &a);
    for (i = 0; i < 3; i++) {
        memset(&a, 0, sizeof a);
        a.edx = i;
        a.ebx = 0xFF;
        a.ecx = 0xFF;
        a.stack[0] = 0xFF;
        (void)sl_ops->call_regs4_s1(0x4EDD6C, &a);
    }
    for (i = 0; i < 3; i++) {
        memset(&a, 0, sizeof a);
        a.edx = i;
        a.ebx = 0xC8;
        a.ecx = 0x1E;
        (void)sl_ops->call_regs4(0x4EDC6C, &a);
    }
    memset(&a, 0, sizeof a);
    a.edx = 0x20;
    a.ebx = 0x20;
    a.ecx = 0x20;
    (void)sl_ops->call_regs4(0x4EDDE4, &a);

    spt_wr32(screen, 0x20, 0x3C);
    spt_wr32(screen, 0x24, 0xFFFFFFFFu);
    spt_wr32(screen, 0x14C, 0);
    spt_wr32(screen, 0x490, 0xFFFFFFFFu);
    spt_wr32(screen, 0x330, 0);

    result = ow_spt_parse_file(screen, path, ctable, ktable,
                               ops, pic_ops, ctor_ops, vt,
                               label_ops, file_ops, g);
    if (result != 0) {
        screen[0x498] = 0;
        result = 1;
        spt_wr32(screen, 0x494,
                 (uint32_t)(uintptr_t)handler);
    }
    return result;
}


/* Rows are pointers in display order. Storage order can differ. */
static uint8_t *listbox_row(uint8_t *record, int32_t i)
{
    return (uint8_t *)(uintptr_t)spt_rd32(record, 0x13FC8 + 4u * (uint32_t)i);
}

static void listbox_thumb(uint8_t *record, int32_t i)
{
    uint8_t *bar = (uint8_t *)(uintptr_t)spt_rd32(record, 0x142A8);
    spt_wr32(bar, 0xFC, (uint32_t)i);
    /* A partially initialized control has no usable thumb geometry. */
    if (spt_rd32(bar, 0xEC) == spt_rd32(bar, 0xF0) ||
        spt_rd32(bar, 0x148) == spt_rd32(bar, 0x14C))
        return;
    ow_scrollbar_thumb(bar);
    ow_scrollbar_layout_b(bar);
}

/* 0x4493E0. The walk returns the advanced base used to index the
 * pointer table. When all rows fit the last index can be -1. */
uint32_t ow_listbox_layout(uint8_t *record)
{
    int32_t i, count = spt_s32(record, 0xE0);
    int32_t first = spt_s32(record, 0xE4), last = spt_s32(record, 0xE8);
    uint32_t result = (uint32_t)count - 1;
    if (count == 1)
        spt_wr32(record, 0xDC, 0);
    if (count <= spt_s32(record, 0xFC)) {
        first = 0;
        last = (int32_t)result;
        spt_wr32(record, 0xEC, 0);
        spt_wr32(record, 0xE4, 0);
        spt_wr32(record, 0xE8, result);
    } else {
        uint8_t *bar = (uint8_t *)(uintptr_t)spt_rd32(record, 0x142A8);
        int32_t selected = spt_s32(record, 0xDC);
        spt_wr32(record, 0xEC, (uint32_t)count);
        spt_wr32(bar, 0xF0, result);
        spt_wr32(bar, 0xEC, 0);
        listbox_thumb(record, selected == -1 ? first : selected);
        result = (uint32_t)(uintptr_t)bar;
    }
    if (count > 0 && first <= last) {
        for (i = first; i <= last; ++i) {
            uint8_t *row = listbox_row(record, i);
            uint32_t x = spt_rd32(record, 0x14264);
            uint32_t h = spt_rd32(record, 0xF8);
            uint32_t y = spt_rd32(record, 0x14268) + (uint32_t)(i - first) * h + 1;
            spt_wr32(row, 0x20C, x);
            spt_wr32(row, 0x210, y);
            spt_wr32(row, 0x214, x + spt_rd32(record, 0xF4));
            spt_wr32(row, 0x218, y + h - 1);
        }
        result = (uint32_t)(uintptr_t)record + 4u * (uint32_t)i;
    }
    return result;
}

/* 0x44B964. Shift both ends together, preserving the page size.
 * An invalid target must not leave the game spinning at 0x44B987. */
int32_t ow_listbox_scroll_to(uint8_t *record, int32_t index)
{
    int32_t count = spt_s32(record, 0xE0);
    spt_wr32(record, 0xB8, 1);
    if (count > spt_s32(record, 0xFC) && index >= 0 && index < count) {
        int32_t first = spt_s32(record, 0xE4), last = spt_s32(record, 0xE8);
        int32_t shift = index < first ? index - first : index > last ? index - last : 0;
        if (shift) {
            spt_wr32(record, 0xE4, (uint32_t)(first + shift));
            spt_wr32(record, 0xE8, (uint32_t)(last + shift));
        }
        (void)ow_listbox_layout(record);
    }
    return 0;
}

/* 0x44B920 and the all-disabled branch at 0x44B884 both scroll
 * before clearing the selection. The old index feeds the thumb. */
int32_t ow_listbox_deselect(uint8_t *record)
{
    int32_t old = spt_s32(record, 0xDC);
    if (old != -1) {
        spt_wr32(listbox_row(record, old), 0x204, 0);
        spt_wr32(record, 0xB8, 1);
    }
    (void)ow_listbox_scroll_to(record, 0);
    spt_wr32(record, 0xDC, 0xFFFFFFFFu);
    return 0;
}

static void listbox_highlight(uint8_t *record, int32_t index)
{
    uint8_t *row = listbox_row(record, index);
    spt_wr32(record, 0xDC, (uint32_t)index);
    if (spt_rd32(row, 0x204) <= 1)
        spt_wr32(row, 0x204, 3);
    listbox_thumb(record, index);
}

/* 0x44B844. Avoid the original table[-1] read at 0x44B85B
 * on no selection and after a full cycle of disabled rows. */
int32_t ow_listbox_previous(uint8_t *record)
{
    int32_t old = spt_s32(record, 0xDC), i = old;
    int32_t count = spt_s32(record, 0xE0);
    if (old < 0 || old >= count)
        return -1;
    while (spt_rd32(listbox_row(record, i), 0x204) == 4) {
        if (--i < 0)
            i = count - 1;
        if (i == old) {
            (void)ow_listbox_deselect(record);
            return -1;
        }
    }
    if (i != old)
        listbox_highlight(record, i);
    return i;
}

static uint64_t listbox_result(int32_t result, int32_t edx)
{
    return ((uint64_t)(uint32_t)edx << 32) | (uint32_t)result;
}

/* 0x44B70C. A disabled request still clears the other highlights
 * and runs the backward search from the old selection. */
uint64_t ow_listbox_select(uint8_t *record, int32_t index)
{
    int32_t first, last, old, i, count = spt_s32(record, 0xE0);
    spt_wr32(record, 0xB8, 1);
    if (index < 0 || index >= count)
        return listbox_result(-1, index);
    for (i = 0; i < count; ++i) {
        uint8_t *row = listbox_row(record, i);
        uint32_t state = spt_rd32(row, 0x204);
        if (state == 2 || state == 3)
            spt_wr32(row, 0x204, 0);
    }
    if (spt_rd32(listbox_row(record, index), 0x204) == 4) {
        (void)ow_listbox_previous(record);
        return listbox_result(-1, count);
    }
    (void)ow_listbox_scroll_to(record, index);
    first = spt_s32(record, 0xE4);
    last = spt_s32(record, 0xE8);
    if (index < first || index > last)
        return listbox_result(-1, index < first ? index : last);
    old = spt_s32(record, 0xDC);
    /* 0x44B7D7 compares with 2 but the following store is unconditional. */
    if (old >= first && old <= last)
        spt_wr32(listbox_row(record, old), 0x204, 0);
    listbox_highlight(record, index);
    return listbox_result(index, index);
}

/* listbox_add_item (0x44AB94) - see header. */
int32_t ow_listbox_add_item(uint8_t *record, const char *text,
                            const ow_textbox_text_ops *tops,
                            const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t cur = (int32_t)spt_rd32(record, 0xDC);
    int32_t slot = -1;
    int32_t i;
    int32_t count;
    spt_wr32(record, 0xB8, 1);
    if (cur != -1) {
        uint8_t *item = (uint8_t *)(uintptr_t)spt_rd32(
            record, 0x13FC8 + (size_t)cur * 4);
        spt_wr32(item, 0x204, 0);
    }
    if ((int32_t)spt_rd32(record, 0xE0) == 0x96) {
        spt_wr32(record, 0xB8, 1);
        if ((int32_t)spt_rd32(record, 0xE0) > 0) {
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)record;
            (void)ops->call_regs(0x4491E8, &a);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)record;
            (void)ops->call_regs(0x4493E0, &a);
        }
    }
    for (i = 0; i < 0x96; i++) {
        if ((int32_t)spt_rd32(record,
                              (size_t)i * 0x220 + 0x30C) == -1) {
            slot = i;
            break;
        }
    }
    if (slot <= -1)
        return -1;
    {
        uint8_t *item = record + 0x108 + (size_t)slot * 0x220;
        count = (int32_t)spt_rd32(record, 0xE0);
        spt_wr32(record, 0x13FC8 + (size_t)count * 4,
                 (uint32_t)(uintptr_t)item);
        spt_wr32(item, 0x204, 0);
        spt_wr32(record, 0xE0, (uint32_t)(count + 1));
    }
    {
        int32_t result = count;
        uint8_t *item;
        spt_wr32(record, 0xB8, 1);
        item = (uint8_t *)(uintptr_t)spt_rd32(
            record, 0x13FC8 + (size_t)result * 4);
        tops->assign(item, text);
        spt_wr32(record, 0xDC,
                 spt_rd32(record, 0xE0) - 1);
        if ((int32_t)spt_rd32(record, 0xDC) != -1) {
            uint8_t *prev = (uint8_t *)(uintptr_t)spt_rd32(
                record,
                0x13FC8 + spt_rd32(record, 0xDC) * 4);
            spt_wr32(prev, 0x204, 3);
        }
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)record;
        (void)ops->call_regs(0x4493E0, &a);
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)record;
        a.edx = (int32_t)spt_rd32(record, 0xE0) - 1;
        (void)ops->call_regs(0x44B70C, &a);
        return result;
    }
}

/* listbox_load_file (0x44B9FC) - see header. The
 * wrap loop mirrors the game's block layout
 * (classify at the top, measure below). */
int32_t ow_listbox_load_file(uint8_t *record, const char *path,
                             const ow_font_ops *font,
                             const ow_lbfile_ops *ops,
                             const ow_textbox_text_ops *tops,
                             const ow_sound_ops *sops)
{
    int32_t dc;
    const uint32_t *obj;
    int32_t keep = 0;
    int32_t size;
    char *data;
    char *end;
    char *cur;
    char *line;
    char *word_end;
    int32_t wrap = 1;
    int32_t inword = 0;
    ow_listbox_refresh(record, font);
    dc = font->font_begin();
    obj = (const uint32_t *)font->font_select(1);
    if (obj != NULL)
        keep = font->font_release(dc, (int32_t)obj[0]);
    size = ops->file_size(path);
    if (size == 0)
        return 0;
    data = (char *)ops->alloc(size + 2);
    end = data + ops->file_read(data, path);
    cur = data;
    line = data;
    word_end = data;
    while ((uintptr_t)cur < (uintptr_t)end) {
        uint8_t ch = (uint8_t)*cur;
        int32_t wh[5];
        inword = 1;
        if (ch == 0x0A) {
            const char *nxt = ops->str_next(cur);
            *cur = '\0';
            (void)ow_listbox_add_item(record, line, tops, sops);
            word_end = (char *)nxt;
            line = (char *)nxt;
            cur = (char *)nxt;
            wrap = 1;
            inword = 0;
        } else if (ch == 9 || ch == 0x0D) {
            word_end = cur;
            *cur = ' ';
        } else if (ch == 0x20) {
            word_end = cur;
        }
        (void)ops->measure(dc, line, wrap, wh);
        if (spt_s32(record, 0x10) - 5 > wh[0]) {
            if (inword != 0) {
                cur = (char *)ops->str_next(cur);
                wrap++;
            }
            continue;
        }
        if (word_end == line) {
            const char *pv = ops->str_prev(line, cur);
            const char *nxt = ops->str_next(pv);
            *(char *)pv = '\0';
            (void)ow_listbox_add_item(record, line, tops, sops);
            word_end = (char *)nxt;
            line = (char *)nxt;
            wrap = 1;
            cur = (char *)nxt;
        } else {
            const char *nxt = ops->str_next(word_end);
            *word_end = '\0';
            (void)ow_listbox_add_item(record, line, tops, sops);
            word_end = (char *)nxt;
            line = (char *)nxt;
            wrap = 1;
            cur = (char *)nxt;
        }
    }
    if (*line != *cur) {
        *cur = '\0';
        (void)ow_listbox_add_item(record, line, tops, sops);
    }
    if (obj != NULL)
        (void)font->font_release(dc, keep);
    font->font_end(dc);
    ops->free_mem(data);
    return 1;
}

/* main_menu_event_handler (0x4B6E9C), batch 140 -
 * see owhook.h. */
static int32_t mm_call(const ow_menu_ops *ops, uint32_t va,
                       int32_t eax, int32_t edx, int32_t ebx,
                       int32_t ecx, const int32_t *stack,
                       int n)
{
    ow_cb_args a;
    int i;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    for (i = 0; i < n && i < 5; i++)
        a.stack[i] = stack[i];
    return ops->call_regs(va, &a);
}

void ow_main_menu_event_handler(int32_t arg0,
                                const ow_menu_globals *g,
                                const ow_menu_ops *ops)
{
    uint32_t cmd = (uint32_t)arg0 & 0xFF;
    if (cmd < 0xC) {
        if (cmd >= 0xA)
            *g->flag_b0 = 1;
    } else if (cmd == 0xC) {
        (void)mm_call(ops, 0x4CD22C, 0, 0, 0, 0, NULL, 0);
        *g->sound_word = 0x7A;
        (void)mm_call(ops, 0x4AE6B4, 0, 0, 0, 0, NULL, 0);
        (void)mm_call(ops, 0x4CD22C, 0, 0, 0, 0, NULL, 0);
    } else if (cmd == 0x11) {
        char buf[0x1F4];
        int32_t st[4];
        int32_t r;
        st[0] = 1;
        st[1] = 0;
        (void)mm_call(ops, 0x4CE368,
                      (int32_t)(uintptr_t)buf, 0x1F3,
                      (int32_t)(uintptr_t)g->chm_name, 1,
                      st, 2);
        r = (int32_t)spt_rd32(g->window, 0); /* 0x50150C */
        st[0] = r;
        st[1] = (int32_t)(uintptr_t)buf;
        st[2] = 0xB;
        st[3] = 0;
        (void)mm_call(ops, 0x4CE8B6, r,
                      (int32_t)(uintptr_t)buf,
                      (int32_t)(uintptr_t)g->chm_name, 1,
                      st, 4);
    }
}

/* Batch 171: control_pictures_dtor (0x490A90), textbox_dtor (0x4A31D8),
 * listbox_scrollbar_setup (0x44A708), and listview_scrollbar_setup
 * (0x44DF2C). */

/* 0x490AA4 and 0x4A3205 reload both the slot and the vtable after
 * +8. The separate textbox picture passes the ownership word in EDX.
 * The four common slots pass the vtable address instead. */
static uint32_t spt_drop_picture(uint8_t *slot, uint32_t owner,
                                 int separate, const ow_control_dtor_ops *ops)
{
    uint32_t picture = spt_rd32(slot, 0);
    uint32_t vt, fn;
    uint64_t r;
    if (!picture || !owner)
        return picture;
    vt = spt_rd32((const uint8_t *)(uintptr_t)picture, 0x34);
    fn = spt_rd32((const uint8_t *)(uintptr_t)vt, 8);
    r = ops->call_pointer(fn, picture, separate ? owner : vt);
    picture = spt_rd32(slot, 0);
    if (picture) {
        vt = spt_rd32((const uint8_t *)(uintptr_t)picture, 0x34);
        fn = spt_rd32((const uint8_t *)(uintptr_t)vt, 0);
        r = ops->call_pointer(fn, picture, 2);
    }
    return (uint32_t)(r >> 32);
}

/* 0x490A90. A skipped last slot leaves its pointer in EDX. */
uint64_t ow_control_pictures_dtor(uint8_t *pictures,
                                  const ow_control_dtor_ops *ops)
{
    uint32_t edx = 0;
    size_t at;
    for (at = 0; at < 0x10; at += 4)
        edx = spt_drop_picture(pictures + at, spt_rd32(pictures, at + 0x10),
                               0, ops);
    return ((uint64_t)edx << 32) | (uint32_t)(uintptr_t)pictures;
}

/* 0x4A31D8. Array destruction takes priority over the scalar delete.
 * The outer return value is always the original record address. */
uint64_t ow_textbox_dtor(uint8_t *record, uint32_t flags,
                         uint32_t textbox_vtable, uint32_t array_type,
                         const ow_control_dtor_ops *ops)
{
    uint32_t base = (uint32_t)(uintptr_t)record;
    uint64_t r;
    if (flags & 4u) {
        r = ops->call_regs(0x4D91F8u, base, array_type);
        r = ops->call_regs(0x4D9218u, (uint32_t)r, (uint32_t)(r >> 32));
    } else {
        uint32_t owner = spt_rd32(record, 0x378);
        spt_wr32(record, 0xD8, textbox_vtable);
        if (owner)
            (void)spt_drop_picture(record + 0x374, owner, 1, ops);
        r = ow_control_pictures_dtor(record + 0x354, ops);
        if (flags & 2u)
            r = ops->call_regs(0x4D9220u, base, (uint32_t)(r >> 32));
    }
    return (r & ((uint64_t)0xFFFFFFFFu << 32)) | base;
}

static uint8_t *spt_scrollbar_child_setup(uint8_t *record,
                                          size_t child_off,
                                          size_t top_off,
                                          size_t right_off,
                                          const ow_spt_ctor_ops *ops)
{
    ow_cb_args a;
    uint8_t *child;
    uint32_t x, y, w, h;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)spt_rd32(record, child_off);
    a.edx = 1;
    (void)ops->call_regs(0x48AD24u, &a);

    child = (uint8_t *)(uintptr_t)spt_rd32(record, child_off);
    x = spt_rd32(record, right_off) - spt_rd32(child, 0x244);
    y = spt_rd32(record, top_off);
    spt_wr32(child, 8, x);
    spt_wr32(child, 0xC, y);

    child = (uint8_t *)(uintptr_t)spt_rd32(record, child_off);
    h = spt_rd32(record, 0x14);
    w = spt_rd32(child, 0x244);
    spt_wr32(child, 0x14, h);
    spt_wr32(child, 0x10, w);

    child = (uint8_t *)(uintptr_t)spt_rd32(record, child_off);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)child;
    a.edx = (int32_t)x;
    a.ebx = (int32_t)y;
    a.ecx = (int32_t)spt_rd32(child, 0x244);
    a.stack[0] = (int32_t)spt_rd32(record, 0x14);
    (void)ops->call_regs(0x490DB0u, &a);

    child = (uint8_t *)(uintptr_t)spt_rd32(record, child_off);
    spt_wr32(child, 0, spt_rd32(record, 0));

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)spt_rd32(record, child_off);
    (void)ops->call_regs(0x48AB40u, &a);

    child = (uint8_t *)(uintptr_t)spt_rd32(record, child_off);
    spt_wr32(child, 0x230, 1u);
    return child;
}

/* listbox_scrollbar_setup (0x44A708). */
uint8_t *ow_listbox_scrollbar_setup(uint8_t *record,
                                    const ow_spt_ctor_ops *ops)
{
    return spt_scrollbar_child_setup(record, 0x142A8u, 0x14224u, 0x14228u, ops);
}

/* listview_scrollbar_setup (0x44DF2C). */
uint8_t *ow_listview_scrollbar_setup(uint8_t *record,
                                     const ow_spt_ctor_ops *ops)
{
    return spt_scrollbar_child_setup(record, 0xC4464u, 0xC43F0u, 0xC43F4u, ops);
}
