/* How much of the shipped campaign runs the original's own order rules.
 *
 * ow_ua_runs_rules says which orders a class carries out by the ported rules
 * (ow_hy_rules.c, ow_hy_ground_rules.c, ow_marine.c). On the others the tactical AI of ow_ai.c moves the squad.
 * This test reads the 27 single-player missions, asks about every order of
 * every squad except the player's own unit, prints the table by class and
 * pins the totals. When a rule is ported, raise them here and in
 * docs/roadmap.md in the same commit.
 *
 * Needs OW_TEST_GAME_DIR; without it the test skips. */
#include "standalone/ow_ai.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_unit_actors.h"
#include "standalone/ow_units_core.h"
#include "vfs/ow_vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The retail campaign (GOG 1.00). */
#define WANT_MISSIONS     27
#define WANT_SQUADS       411
#define WANT_SQUADS_FULL  355
#define WANT_ORDERS       611
#define WANT_ORDERS_RULES 540

#define MAX_CLASSES 64

typedef struct tally {
    int32_t type;
    int     squads, squads_full; /* squads; those whose every order runs the rules */
    int     orders, orders_rules;
} tally;

typedef struct coverage {
    const ow_vfs   *vfs;
    ow_mis_mission *mis;
    int             missions, failed;
    int             classes;
    tally           by_class[MAX_CLASSES];
} coverage;

static tally *tally_of(coverage *cv, int32_t type)
{
    int i;
    for (i = 0; i < cv->classes; i++)
        if (cv->by_class[i].type == type)
            return &cv->by_class[i];
    if (cv->classes == MAX_CLASSES)
        return NULL;
    cv->by_class[cv->classes].type = type;
    return &cv->by_class[cv->classes++];
}

static void count_mission(coverage *cv)
{
    uint32_t i, k;
    for (i = 0u; i < cv->mis->unit_count; i++) {
        const ow_mis_unit *u = &cv->mis->units[i];
        tally *t;
        int full = 1;
        if (u->flags & 0x20u) /* the player */
            continue;
        t = tally_of(cv, u->type_id);
        if (t == NULL) {
            cv->failed++;
            return;
        }
        /* a squad without orders stands as on Hold at its current position */
        for (k = 0u; k < (u->order_count ? u->order_count : 1u); k++) {
            uint8_t cmd = u->order_count ? u->orders[k].command : 5u;
            uint8_t tgt = u->order_count ? u->orders[k].target : 5u;
            /* Exit is the squad's own, the same for every class (0x412094) */
            int rules = cmd == OW_ORD_EXIT_DB || ow_ua_runs_rules(u->type_id, cmd, tgt);
            t->orders++;
            t->orders_rules += rules;
            full &= rules;
        }
        t->squads++;
        t->squads_full += full;
    }
}

static int each_file(const ow_vfs_entry_view *entry, void *ctx)
{
    coverage *cv = (coverage *)ctx;
    size_t n = strlen(entry->key_lower);
    if (n < 4u || strcmp(entry->key_lower + n - 4u, ".mis") != 0)
        return 0;
    if (ow_mis_load_vfs(cv->vfs, entry->key_lower, cv->mis) != 0) {
        fprintf(stderr, "FAIL: %s does not load\n", entry->key_lower);
        cv->failed++;
        return 0;
    }
    cv->missions++;
    count_mission(cv);
    return 0;
}

static int by_squads(const void *a, const void *b)
{
    const tally *x = (const tally *)a, *y = (const tally *)b;
    if (x->squads != y->squads)
        return y->squads - x->squads;
    return x->type - y->type;
}

static int want(const char *what, int have, int expected)
{
    if (have == expected)
        return 0;
    fprintf(stderr, "FAIL: %s: %d, want %d\n", what, have, expected);
    return 1;
}

int main(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    static coverage cv;
    ow_vfs *vfs = NULL;
    int i, squads = 0, full = 0, orders = 0, rules = 0, bad;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP rule coverage (OW_TEST_GAME_DIR unset)\n");
        return 0;
    }
    if (ow_vfs_mount(&vfs, game_dir, NULL) != OW_VFS_OK) {
        fprintf(stderr, "FAIL: %s does not mount\n", game_dir);
        return 1;
    }
    cv.vfs = vfs;
    cv.mis = (ow_mis_mission *)calloc(1u, sizeof(*cv.mis));
    if (cv.mis == NULL)
        return 1;
    ow_vfs_list_dir(vfs, "misn", each_file, &cv);

    qsort(cv.by_class, (size_t)cv.classes, sizeof(cv.by_class[0]), by_squads);
    printf("type  class                   squads  whole  orders  by the rules\n");
    for (i = 0; i < cv.classes; i++) {
        const tally *t = &cv.by_class[i];
        printf("%-5d %-22s %7d %6d %7d %13d\n", (int)t->type,
               ow_units_core_stats_get((uint16_t)t->type).name,
               t->squads, t->squads_full, t->orders, t->orders_rules);
        squads += t->squads;
        full   += t->squads_full;
        orders += t->orders;
        rules  += t->orders_rules;
    }
    printf("%-28s %7d %6d %7d %13d\n", "all", squads, full, orders, rules);

    bad  = cv.failed;
    bad += want("single-player missions", cv.missions, WANT_MISSIONS);
    bad += want("squads", squads, WANT_SQUADS);
    bad += want("squads that run the rules on every order", full, WANT_SQUADS_FULL);
    bad += want("orders", orders, WANT_ORDERS);
    bad += want("orders carried out by the rules", rules, WANT_ORDERS_RULES);
    free(cv.mis);
    ow_vfs_unmount(vfs);
    printf("rule coverage: %s\n", bad ? "FAILED" : "ok");
    return bad ? 1 : 0;
}
