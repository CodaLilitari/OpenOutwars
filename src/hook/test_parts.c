/* Parity checks for the structure-part pool helpers over a fake
 * pool: stride/capacity, init field map, head linking, unit-list
 * registration (high-word count) and the part-table cap with its
 * sign-extended byte count. Exit code is failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-36s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    } else {
        printf("ok   %-36s\n", name);
    }
}

static void expect_p(const char *name, const void *got, const void *want)
{
    if (got != want) {
        printf("FAIL %-36s got %p want %p\n", name, got, want);
        failures++;
    } else {
        printf("ok   %-36s\n", name);
    }
}

static uint8_t pool[196 * 372];
static int32_t pool_count;
static int32_t tmpl[12];
static uint32_t list_global = 0x777;
static void *head;
static void *units[8];
static uint32_t unit_dword;
static void *ptable[40];
static uint8_t ptable_count;
static ow_part_state st;

static uint32_t get32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

int main(void)
{
    int i;
    void *p0, *p1;
    for (i = 0; i < 12; i++)
        tmpl[i] = 100 + i;
    memset(pool, 0xEE, sizeof pool);
    pool_count = 0;
    head = NULL;
    unit_dword = 0;
    ptable_count = 0;
    st.pool = pool;
    st.pool_count = &pool_count;
    st.part_template = tmpl;
    st.list_global = &list_global;
    st.state_slot_base = 0x1353964u;
    st.list_head = &head;
    st.unit_list = units;
    st.unit_count_dword = &unit_dword;
    st.part_table = ptable;
    st.part_table_count = &ptable_count;

    p0 = ow_part_alloc(&st);
    expect_p("alloc first at pool", p0, pool);
    expect_i("count after first", pool_count, 1);
    expect_i("init tmpl at 24", (int32_t)get32((uint8_t *)p0, 0x24), 100);
    expect_i("init tmpl at B4", (int32_t)get32((uint8_t *)p0, 0xB4), 100);
    expect_i("init tmpl B4+32", (int32_t)get32((uint8_t *)p0, 0xB4 + 32), 108);
    /* the template's last dword lands at +0xE0 and is then zeroed */
    expect_i("init tmpl tail zeroed", (int32_t)get32((uint8_t *)p0, 0xE0), 0);
    expect_i("init f10 one", (int32_t)get32((uint8_t *)p0, 0x10), 1);
    expect_i("init fC one", (int32_t)get32((uint8_t *)p0, 0xC), 1);
    expect_i("init f14 global", (int32_t)get32((uint8_t *)p0, 0x14), 0x777);
    expect_i("init f8 slot", (int32_t)get32((uint8_t *)p0, 8),
             (int32_t)0x1353964u);
    expect_i("init zero 48", (int32_t)get32((uint8_t *)p0, 0x48), 0);
    expect_i("init zero 160", (int32_t)get32((uint8_t *)p0, 0x160), 0);
    expect_i("init untouched 54", (int32_t)get32((uint8_t *)p0, 0x54),
             (int32_t)0xEEEEEEEEu);

    p1 = ow_part_alloc(&st);
    expect_p("alloc stride 372", p1, pool + 372);

    ow_part_link_head(&st, p0);
    ow_part_link_head(&st, p1);
    expect_p("head is newest", head, p1);
    {
        void *nxt;
        memcpy(&nxt, (uint8_t *)p1 + 0x164, 4);
        expect_p("link next old head", nxt, p0);
    }

    ow_part_set_node(p0, 0x1234);
    expect_i("set_node 160", (int32_t)get32((uint8_t *)p0, 0x160), 0x1234);
    ow_part_set_field_c(p0, 0x1AB);
    expect_i("field_c byte only", (int32_t)get32((uint8_t *)p0, 0xC), 0xAB);

    ow_part_register(&st, p0);
    ow_part_register(&st, p1);
    expect_p("unit 0", units[0], p0);
    expect_p("unit 1", units[1], p1);
    expect_i("unit count high word", (int32_t)(unit_dword >> 16), 2);
    expect_i("register clears fC", (int32_t)get32((uint8_t *)p0, 0xC), 0);

    {
        static const uint8_t node_a[4] = {0}, node_b[4] = {0};
        int k;
        for (k = 0; k < 33; k++)
            ow_part_table_add(&st, k & 1 ? node_a : node_b);
        expect_i("table count capped", ptable_count, 32);
        expect_p("table entry 0", ptable[0], node_b);
        expect_p("table entry 31", ptable[31], node_a);
    }

    /* capacity: 196 allocations then NULL */
    pool_count = 195;
    expect_i("alloc 196th ok", ow_part_alloc(&st) != NULL, 1);
    expect_i("alloc at cap null", ow_part_alloc(&st) == NULL, 1);
    expect_i("count frozen at cap", pool_count, 196);

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}
