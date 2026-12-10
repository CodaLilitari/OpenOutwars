/* The structure-part pool helpers, transcribed from the GOG exe:
 * part_alloc (0x4CC988, pool at 0xF90024 with count at 0xFA1CF4,
 * 196 records of 372 bytes, NULL at capacity), part_init
 * (0x4CC850: two copies of the 12-dword template at 0x52CED0 into
 * +0xB4 and +0x24, the long zero list, [0x10]=[0xC]=1,
 * +0x14 = [0xF90018], +8 = the render-state slot from 0x4EE354),
 * part_link_head (0x4CC83C, list head at 0xF90014 through +0x164),
 * part_set_node (0x4CC9D0, +0x160), part_register (0x435970: the
 * unit list at 0x64AC38 counted in the high word of 0x64AC34,
 * plus the 0x4CCA30 setter clearing +0xC), and part_table_add
 * (0x4843DC: g_structureParts at 0xA0387C counted by the byte at
 * 0xA038FC, cap 32). All globals arrive through ow_part_state. */
#include "owhook.h"
#include <string.h>

static void wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}

void ow_part_init(uint8_t *part, const int32_t *part_template,
                  uint32_t list_global, uint32_t state_slot)
{
    memcpy(part + 0xB4, part_template, 48);
    memcpy(part + 0x24, part_template, 48);
    memset(part + 0xE4, 0, 6);
    wr32(part, 0xEC, 0);
    wr32(part, 0xF0, 0);
    wr32(part, 0xF4, 0);
    wr32(part, 0x18, 0);
    wr32(part, 0x1C, 0);
    wr32(part, 0x20, 0);
    wr32(part, 0xD8, 0);
    wr32(part, 0xDC, 0);
    wr32(part, 0xE0, 0);
    wr32(part, 0x48, 0);
    wr32(part, 0x4C, 0);
    wr32(part, 0x50, 0);
    wr32(part, 0x78, 0);
    wr32(part, 0x7C, 0);
    wr32(part, 0x80, 0);
    wr32(part, 0xA8, 0);
    wr32(part, 0xAC, 0);
    wr32(part, 0xB0, 0);
    wr32(part, 0x160, 0);
    wr32(part, 0, 0);
    wr32(part, 4, 0);
    wr32(part, 0x10, 1);
    wr32(part, 0x15C, 0);
    wr32(part, 0xC, 1);
    wr32(part, 0x14, list_global);
    wr32(part, 0x164, 0);
    memset(part + 0x168, 0, 2);
    wr32(part, 8, state_slot);
}

void *ow_part_alloc(const ow_part_state *st)
{
    int32_t idx = *st->pool_count;
    uint8_t *part;
    if (idx >= 0xC4)
        return NULL;
    *st->pool_count = idx + 1;
    part = st->pool + (size_t)idx * 372;
    ow_part_init(part, st->part_template, *st->list_global,
                 st->state_slot_base);
    return part;
}

void ow_part_link_head(const ow_part_state *st, void *part)
{
    wr32((uint8_t *)part, 0x164, (uint32_t)(uintptr_t)*st->list_head);
    *st->list_head = part;
}

void ow_part_set_node(void *part, uint32_t node_addr)
{
    wr32((uint8_t *)part, 0x160, node_addr);
}

void ow_part_register(const ow_part_state *st, void *part)
{
    int32_t idx = (int32_t)(*st->unit_count_dword) >> 16;
    st->unit_list[idx] = part;
    wr32((uint8_t *)part, 0xC, 0);
    {
        uint16_t count;
        memcpy(&count, (const uint8_t *)st->unit_count_dword + 2, 2);
        count = (uint16_t)(count + 1);
        memcpy((uint8_t *)st->unit_count_dword + 2, &count, 2);
    }
}

void ow_part_set_field_c(void *part, uint32_t byte_value)
{
    wr32((uint8_t *)part, 0xC, byte_value & 0xFF);
}

void ow_part_table_add(const ow_part_state *st, const uint8_t *node)
{
    int32_t idx = (int8_t)*st->part_table_count;
    if (idx >= 0x20)
        return;
    st->part_table[idx] = (void *)node;
    *st->part_table_count = (uint8_t)(*st->part_table_count + 1);
}
