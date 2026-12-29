/* OpenOutwars Stage 2: Full Interactive Front-End Shell & Menu UI.
 *
 * Renders crisply via ow_renderer 2D overlay (translucent screen-space backdrop
 * quads + RGB565 beveled military-tactical panels & vga8x8.fnt bitmap text,
 * with built-in 8x8 ASCII fallback glyphs before retail assets are mounted).
 *
 * Front-end screens with keyboard, mouse, and gamepad control:
 *   0  FIRST_RUN_ASSETS  (Folder / ISO / ZIP / GOG Setup .exe picker & auto-detect)
 *   1  MAIN_MENU         (shelldb/MAIN.SPT aware)
 *   2  CAMPAIGN          (26 outwars.cmp missions + profile slots)
 *   3  LOADOUT           (5 marine suits + gender + 5 weapon slots)
 *   4  BRIEFING          (scrollable mission briefing .txt)
 *   5  IN_GAME           (ESC -> Pause, N -> Scoreboard, T -> talk to everybody, Y -> to the team)
 *   6  PAUSE             (Resume / Visual Mode / Options / Restart / Main Menu / Quit)
 *   7  DEBRIEF           (Victory/Failure + Next Mission progression)
 *   8  SKIRMISH          (ia01, and the network missions for one)
 *   9  MP_BROWSER        (network games: the rooms that there are, ow_room_menu.h)
 *  10  OPTIONS           (Visual Mode, Resolution/FOV, Audio, Asset Reconfigure)
 *  11  CONTROLS          (how fast the mouse is, what W, A, S and D do, HUD style)
 *  12  ENLIST            (new pilot and slot replacement)
 *  13  CINEMATIC         (timed title cards and campaign movie cues)
 *  14  MP_ROOM           (the waiting room, and what else ow_room_menu.h shows)
 */

#include "standalone/ow_shell.h"

#include "platform/ow_dik_map.h"
#include "standalone/ow_campaign.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_cinema.h"
#include "standalone/ow_game.h"
#include "standalone/ow_game_net.h"
#include "standalone/ow_room_menu.h"
#include "standalone/ow_spt_runtime.h"
#include "standalone/ow_updater.h"
#include "vfs/ow_asset_setup.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OW_SH_MAX_BUTTONS     64u
#define OW_SH_MAX_SKIRMISH    48u
#define OW_SH_BRIEF_CAP       8192u

/* ---------------------------------------------------------------------------
 * Canonical Retail Campaign & Skirmish Fallback Catalogs
 * --------------------------------------------------------------------------- */

typedef struct ow_sh_mission_meta {
    const char *stem;
    const char *world;
    int32_t     tech;
    int32_t     wingmen;
    int32_t     disc;
} ow_sh_mission_meta;

static const ow_sh_mission_meta k_campaign_catalog[27] = {
    { "mik01",  "Mikhal (Training)",   0, 0, 1 },
    { "oasis1", "Oasis 1",             1, 0, 1 },
    { "oasis2", "Oasis 2",             1, 0, 1 },
    { "oasis3", "Oasis 3",             1, 0, 1 },
    { "oasis4", "Oasis 4",             1, 1, 1 },
    { "oasis5", "Oasis 5",             1, 1, 1 },
    { "oasis6", "Oasis 6",             1, 1, 1 },
    { "oasis7", "Oasis 7",             1, 0, 1 },
    { "anub01", "Anubis 1",            2, 1, 1 },
    { "anub02", "Anubis 2",            2, 2, 1 },
    { "anub03", "Anubis 3",            2, 1, 1 },
    { "anub04", "Anubis 4",            2, 1, 1 },
    { "anub05", "Anubis 5",            2, 0, 1 },
    { "rag01",  "Ragnarok 1",          3, 0, 2 },
    { "rag02",  "Ragnarok 2",          3, 1, 2 },
    { "rag03",  "Ragnarok 3",          3, 2, 2 },
    { "rag04",  "Ragnarok 4",          3, 0, 2 },
    { "rag05",  "Ragnarok 5",          3, 1, 2 },
    { "rag06",  "Ragnarok 6",          3, 0, 2 },
    { "jug01",  "Juggernaut 1",        4, 0, 2 },
    { "jug02",  "Juggernaut 2",        4, 1, 2 },
    { "jug03",  "Juggernaut 3",        4, 1, 2 },
    { "dead01", "Deadworld 1",         4, 0, 2 },
    { "dead02", "Deadworld 2",         4, 0, 2 },
    { "dead03", "Deadworld 3",         4, 0, 2 },
    { "dead04", "Deadworld 4 (Queen)", 4, 0, 2 },
    { "ia01",   "Instant Action",      4, 0, 1 }
};

const char *ow_shell_mission_label(const char *stem)
{
    size_t i;
    if (!stem || !stem[0]) return NULL;
    for (i = 0; i < sizeof k_campaign_catalog / sizeof k_campaign_catalog[0]; ++i) {
        if (ow_vfs_stricmp(stem, k_campaign_catalog[i].stem) == 0)
            return k_campaign_catalog[i].world;
    }
    return NULL;
}

static const char *const k_default_mp_maps[12] = {
    "mikhal1m", "oasis1m", "oasis6m",
    "anub1m", "anub2m", "anub3m",
    "rag2m", "rag3m", "rag4m",
    "dead1m", "dead2m", "ia01"
};

/* Fallback labels for weapon IDs 0..19, shown only when owres.dll is not
 * loaded; with it, ow_shell_weapon_name shows the game's own names. These are
 * OpenOutwars' labels (see ow_weapons_table.c), never the game's text. */
static const char *const k_weapon_names[20] = {
    "Weapon 0", "Weapon 1", "Weapon 2", "Weapon 3",
    "Weapon 4", "Weapon 5", "Weapon 6", "Weapon 7",
    "Mine B", "Weapon 9", "Weapon 10", "Weapon 11",
    "Anti-Jump", "Weapon 13", "Designator", "Flare",
    "Weapon 16", "Plasma Cannon", "Weapon 18", "Outball"
};

static const char *const k_res_labels[3] = {
    "640x480 (4:3 Classic)",
    "1280x720 (Hor+ Wide)",
    "1920x1080 (Hor+ Full HD)"
};

static const int32_t k_res_dims[3][2] = {
    { 640, 480 }, { 1280, 720 }, { 1920, 1080 }
};

/* ---------------------------------------------------------------------------
 * Compact Built-In 8x8 ASCII Fallback Bitmap Font (LSB-first, 0x20..0x5F + digits)
 * Used cleanly on FIRST_RUN_ASSETS before vga8x8.fnt is mounted!
 * --------------------------------------------------------------------------- */

static void sh_fallback_glyph(unsigned char ch, uint8_t out_rows[8])
{
    /* Minimal crisp 5x7 uppercase/symbol strokes stored LSB-first */
    static const struct { unsigned char c; uint8_t r[7]; } k_glyphs[] = {
        { ' ', { 0x00,0x00,0x00,0x00,0x00,0x00,0x00 } },
        { '!', { 0x04,0x04,0x04,0x04,0x04,0x00,0x04 } },
        { '"', { 0x0A,0x0A,0x00,0x00,0x00,0x00,0x00 } },
        { '#', { 0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00 } },
        { '%', { 0x19,0x19,0x08,0x04,0x02,0x13,0x13 } },
        { '&', { 0x06,0x09,0x06,0x15,0x09,0x09,0x16 } },
        { '(', { 0x08,0x04,0x02,0x02,0x02,0x04,0x08 } },
        { ')', { 0x02,0x04,0x08,0x08,0x08,0x04,0x02 } },
        { '*', { 0x00,0x0A,0x04,0x1F,0x04,0x0A,0x00 } },
        { '+', { 0x00,0x04,0x04,0x1F,0x04,0x04,0x00 } },
        { ',', { 0x00,0x00,0x00,0x00,0x04,0x04,0x02 } },
        { '-', { 0x00,0x00,0x00,0x1F,0x00,0x00,0x00 } },
        { '.', { 0x00,0x00,0x00,0x00,0x00,0x06,0x06 } },
        { '/', { 0x10,0x10,0x08,0x04,0x02,0x01,0x01 } },
        { '0', { 0x0E,0x11,0x19,0x15,0x13,0x11,0x0E } },
        { '1', { 0x04,0x06,0x04,0x04,0x04,0x04,0x0E } },
        { '2', { 0x0E,0x11,0x10,0x0C,0x02,0x01,0x1F } },
        { '3', { 0x1F,0x08,0x04,0x0C,0x10,0x11,0x0E } },
        { '4', { 0x08,0x0C,0x0A,0x09,0x1F,0x08,0x08 } },
        { '5', { 0x1F,0x01,0x0F,0x10,0x10,0x11,0x0E } },
        { '6', { 0x0C,0x02,0x01,0x0F,0x11,0x11,0x0E } },
        { '7', { 0x1F,0x10,0x08,0x04,0x02,0x02,0x02 } },
        { '8', { 0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E } },
        { '9', { 0x0E,0x11,0x11,0x1E,0x10,0x08,0x06 } },
        { ':', { 0x00,0x06,0x06,0x00,0x06,0x06,0x00 } },
        { '<', { 0x08,0x04,0x02,0x01,0x02,0x04,0x08 } },
        { '=', { 0x00,0x00,0x1F,0x00,0x1F,0x00,0x00 } },
        { '>', { 0x02,0x04,0x08,0x10,0x08,0x04,0x02 } },
        { '?', { 0x0E,0x11,0x10,0x0C,0x04,0x00,0x04 } },
        { 'A', { 0x0E,0x11,0x11,0x1F,0x11,0x11,0x11 } },
        { 'B', { 0x0F,0x11,0x11,0x0F,0x11,0x11,0x0F } },
        { 'C', { 0x0E,0x11,0x01,0x01,0x01,0x11,0x0E } },
        { 'D', { 0x07,0x09,0x11,0x11,0x11,0x09,0x07 } },
        { 'E', { 0x1F,0x01,0x01,0x0F,0x01,0x01,0x1F } },
        { 'F', { 0x1F,0x01,0x01,0x0F,0x01,0x01,0x01 } },
        { 'G', { 0x0E,0x11,0x01,0x1D,0x11,0x11,0x1E } },
        { 'H', { 0x11,0x11,0x11,0x1F,0x11,0x11,0x11 } },
        { 'I', { 0x0E,0x04,0x04,0x04,0x04,0x04,0x0E } },
        { 'J', { 0x1C,0x08,0x08,0x08,0x08,0x09,0x06 } },
        { 'K', { 0x11,0x09,0x05,0x03,0x05,0x09,0x11 } },
        { 'L', { 0x01,0x01,0x01,0x01,0x01,0x01,0x1F } },
        { 'M', { 0x11,0x1B,0x15,0x15,0x11,0x11,0x11 } },
        { 'N', { 0x11,0x13,0x15,0x19,0x11,0x11,0x11 } },
        { 'O', { 0x0E,0x11,0x11,0x11,0x11,0x11,0x0E } },
        { 'P', { 0x0F,0x11,0x11,0x0F,0x01,0x01,0x01 } },
        { 'Q', { 0x0E,0x11,0x11,0x11,0x15,0x09,0x16 } },
        { 'R', { 0x0F,0x11,0x11,0x0F,0x05,0x09,0x11 } },
        { 'S', { 0x1E,0x01,0x01,0x0E,0x10,0x10,0x0F } },
        { 'T', { 0x1F,0x04,0x04,0x04,0x04,0x04,0x04 } },
        { 'U', { 0x11,0x11,0x11,0x11,0x11,0x11,0x0E } },
        { 'V', { 0x11,0x11,0x11,0x11,0x11,0x0A,0x04 } },
        { 'W', { 0x11,0x11,0x11,0x15,0x15,0x1B,0x11 } },
        { 'X', { 0x11,0x11,0x0A,0x04,0x0A,0x11,0x11 } },
        { 'Y', { 0x11,0x11,0x0A,0x04,0x04,0x04,0x04 } },
        { 'Z', { 0x1F,0x10,0x08,0x04,0x02,0x01,0x1F } },
        { '[', { 0x0E,0x02,0x02,0x02,0x02,0x02,0x0E } },
        { '\\',{ 0x01,0x01,0x02,0x04,0x08,0x10,0x10 } },
        { ']', { 0x0E,0x08,0x08,0x08,0x08,0x08,0x0E } },
        { '_', { 0x00,0x00,0x00,0x00,0x00,0x00,0x1F } },
        { '|', { 0x04,0x04,0x04,0x04,0x04,0x04,0x04 } }
    };
    unsigned char uc = (unsigned char)toupper(ch);
    size_t i;
    memset(out_rows, 0, 8u);
    for (i = 0u; i < sizeof(k_glyphs) / sizeof(k_glyphs[0]); i++) {
        if (k_glyphs[i].c == uc) {
            memcpy(out_rows, k_glyphs[i].r, 7u);
            return;
        }
    }
    if (ch > ' ') {
        out_rows[1] = 0x1Eu; out_rows[2] = 0x12u; out_rows[3] = 0x12u;
        out_rows[4] = 0x12u; out_rows[5] = 0x1Eu;
    }
}

/* ---------------------------------------------------------------------------
 * Shell State & Interactive Widget Hitbox Structs
 * --------------------------------------------------------------------------- */

typedef struct ow_sh_button {
    int32_t x, y, w, h;
    int32_t action_id;
    char    label[96];
} ow_sh_button;

typedef enum sh_sortie {
    SH_DIRECT, SH_CAMPAIGN, SH_EXERCISE, SH_ROOM
} sh_sortie;

struct ow_shell {
    int               active;
    ow_shell_screen   screen;
    ow_shell_screen   options_return_screen;
    int32_t           selected_idx;
    int32_t           item_count;

    /* Campaign & Loadout state */
    ow_cmp_campaign   campaign;
    int               has_cmp;
    char              save_directory[OW_PHASE3_PATH_CAP];
    ow_campaign_save  save;
    ow_campaign_save  kit;
    ow_campaign_save  defaults;
    int32_t           climate;
    int               mount, mate;
    ow_campaign_save  slots[OW_CMP_SAVE_SLOTS];
    int               slot_status[OW_CMP_SAVE_SLOTS]; /* 0 empty, 1 usable, -1 unreadable */
    uint32_t          slot;
    uint32_t          campaign_idx;
    sh_sortie         sortie;
    char              deployed[64];
    int               result_seen;
    ow_cinema         film;
    int               face_x, face_y, face_w, face_h;
    unsigned          cue_stage, cue_end, cue_slot;
    void            (*cue_resume)(ow_shell *, ow_game *);
    char              new_name[21];
    int               new_gender;
    int               name_selected;
    int               confirm_replace;
    int32_t           brief_scroll;
    char              brief_buf[OW_SH_BRIEF_CAP];
    char              report_buf[OW_SH_BRIEF_CAP];
    char              brief_loaded_stem[64];
    int               brief_loaded_kind;

    /* Skirmish & network games */
    uint32_t          skirmish_count;
    char              skirmish_maps[OW_SH_MAX_SKIRMISH][64];
    uint32_t          skirmish_idx;

    ow_room_menu      net;
    uint32_t          net_heard;      /* so many lines of the session's talk are among chat_lines */
    uint32_t          net_allowed;    /* what the room allows while he is in its armoury */

    /* Options & First-Run Asset Setup state */
    int32_t           res_preset;     /* 0=640x480, 1=1280x720, 2=1920x1080 */
    int32_t           audio_vol_pct;  /* 0..100 */
    int               typing_asset_path;
    char              asset_path_buf[OW_PHASE3_PATH_CAP];
    char              pending_picked_path[OW_PHASE3_PATH_CAP];
    int               has_pending_picked_path;
    char              status_msg[256];

    /* Cached non-blocking GitHub Release updater snapshot */
    ow_update_snapshot upd_snap;
    int                upd_enabled;

    /* In-game overlays (Chat & Scoreboard) */
    int               scoreboard_open;
    int               chat_open;
    int               chat_to_team;
    char              chat_draft[160];
    uint32_t          chat_count;
    ow_shell_chat_line chat_lines[OW_SHELL_MAX_CHAT_LINES];
    uint64_t          clock_ms;

    /* Pointer / clickable hitboxes populated during render */
    int32_t           mouse_x;
    int32_t           mouse_y;
    uint32_t          btn_count;
    ow_sh_button      buttons[OW_SH_MAX_BUTTONS];

    /* Classic-mode retail .SPT screen runtime + dynamic screen art cache */
    ow_spt_runtime    spt;
    int               spt_loaded_screen;
    const ow_vfs     *spt_loaded_vfs;
    int               spt_loadout_tab; /* SH_ARMOR, SH_WEAPONS or SH_TEAM */
    ow_pcx_image      brief_map_img;
    int               has_brief_map;
    char              brief_map_stem[64];
    ow_pcx_image      loadout_suit_img;
    int               has_loadout_suit;
    int32_t           loadout_suit_key;

    /* Reusable RGB565 2D overlay buffer */
    /* Enhanced panels share the UI canvas and cache just the current illustration. */
    ow_pcx_image      art;
    const ow_vfs     *art_vfs;
    char              art_key[128];
    uint16_t         *fb;
    int32_t           fb_w;
    int32_t           fb_h;
};

/* ---------------------------------------------------------------------------
 * Helpers
 * --------------------------------------------------------------------------- */

static const char *sh_screen_name(ow_shell_screen s)
{
    switch (s) {
    case OW_SHELL_FIRST_RUN_ASSETS: return "first_run_assets";
    case OW_SHELL_MAIN_MENU:        return "main_menu";
    case OW_SHELL_ENLIST:           return "new_game";
    case OW_SHELL_CINEMATIC:        return "cinematic";
    case OW_SHELL_CAMPAIGN:         return "campaign";
    case OW_SHELL_LOADOUT:          return "loadout";
    case OW_SHELL_BRIEFING:         return "briefing";
    case OW_SHELL_IN_GAME:          return "in_game";
    case OW_SHELL_PAUSE:            return "pause";
    case OW_SHELL_DEBRIEF:          return "debrief";
    case OW_SHELL_SKIRMISH:         return "skirmish";
    case OW_SHELL_MP_BROWSER:       return "mp_browser";
    case OW_SHELL_MP_ROOM:          return "mp_room";
    case OW_SHELL_OPTIONS:          return "options";
    case OW_SHELL_CONTROLS:         return "controls";
    default:                        return "unknown";
    }
}

static uint16_t sh_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t c = (uint16_t)(((uint16_t)(r >> 3) << 11u) |
                            ((uint16_t)(g >> 2) << 5u) |
                            ((uint16_t)(b >> 3)));
    return (c == 0u) ? 1u : c; /* preserve 0x0000 as transparent key */
}

static void sh_copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memcpy(dst, src, n);
    dst[n] = '\0';
}

static int sh_ends_with_ci(const char *s, const char *suf)
{
    size_t ls, lf;
    if (s == NULL || suf == NULL) return 0;
    ls = strlen(s);
    lf = strlen(suf);
    if (lf > ls) return 0;
    s += ls - lf;
    while (*suf != '\0') {
        if (tolower((unsigned char)*s++) != tolower((unsigned char)*suf++)) return 0;
    }
    return 1;
}

static int sh_enum_skirmish_cb(const ow_vfs_entry_view *entry, void *ctx)
{
    ow_shell *sh = (ow_shell *)ctx;
    const char *base, *dot;
    char stem[64];
    size_t len;
    uint32_t i;

    if (sh == NULL || entry == NULL || entry->rel_orig == NULL) return 0;
    if (!sh_ends_with_ci(entry->rel_orig, ".mis")) return 0;
    if (sh->skirmish_count >= OW_SH_MAX_SKIRMISH) return 0;

    base = strrchr(entry->rel_orig, '/');
    base = (base != NULL) ? (base + 1) : entry->rel_orig;
    dot  = strrchr(base, '.');
    len  = (dot != NULL) ? (size_t)(dot - base) : strlen(base);
    if (len == 0u || len >= sizeof(stem)) return 0;
    memcpy(stem, base, len);
    stem[len] = '\0';

    for (i = 0u; i < sh->skirmish_count; i++) {
        if (ow_vfs_stricmp(sh->skirmish_maps[i], stem) == 0) return 0;
    }
    sh_copy_str(sh->skirmish_maps[sh->skirmish_count++], sizeof(sh->skirmish_maps[0]), stem);
    return 0;
}

static void sh_refresh_catalogs(ow_shell *sh, ow_game *game)
{
    const ow_vfs *vfs = (game != NULL) ? ow_game_vfs(game) : NULL;
    uint32_t i;

    sh->has_cmp = 0;
    memset(&sh->campaign, 0, sizeof(sh->campaign));

    if (vfs && ow_cmp_load_vfs(vfs, "outwars.cmp", &sh->campaign) == 0)
        sh->has_cmp = 1;

    sh->skirmish_count = 0u;
    if (vfs != NULL) {
        if (ow_vfs_exists(vfs, "misn/ia01.mis") == 1)
            sh_copy_str(sh->skirmish_maps[sh->skirmish_count++], sizeof sh->skirmish_maps[0], "ia01");
        (void)ow_vfs_list_dir(vfs, "netmisn", sh_enum_skirmish_cb, sh);
    }
    if (sh->skirmish_count == 0u) {
        for (i = 0u; i < 12u; i++) {
            sh_copy_str(sh->skirmish_maps[sh->skirmish_count++],
                        sizeof(sh->skirmish_maps[0]), k_default_mp_maps[i]);
        }
    }
    if (sh->skirmish_idx >= sh->skirmish_count) sh->skirmish_idx = 0;
}

static const char *sh_campaign_stem(const ow_shell *sh, uint32_t idx)
{
    if (sh->has_cmp && idx < sh->campaign.count && sh->campaign.records[idx].mission_name[0] != '\0') {
        return sh->campaign.records[idx].mission_name;
    }
    if (idx < 27u) {
        return k_campaign_catalog[idx].stem;
    }
    return "mik01";
}

static uint32_t sh_campaign_count(const ow_shell *sh)
{
    return sh->has_cmp ? sh->campaign.count : 26u;
}

static void sh_load_briefing_text(ow_shell *sh, ow_game *game, const char *stem, int kind)
{
    const ow_vfs *vfs = (game != NULL) ? ow_game_vfs(game) : NULL;
    if (stem == NULL || stem[0] == '\0') stem = "mik01";
    if (ow_vfs_stricmp(sh->brief_loaded_stem, stem) == 0 && sh->brief_loaded_kind == kind &&
        sh->brief_buf[0] != '\0') {
        return;
    }
    sh_copy_str(sh->brief_loaded_stem, sizeof(sh->brief_loaded_stem), stem);
    sh->brief_loaded_kind = kind;
    sh->brief_scroll      = 0;
    sh->brief_buf[0]      = '\0';

    sh->report_buf[0] = 0;
    if (vfs) {
        int result = kind == OW_BRIEF_DEBRIEF || kind == OW_BRIEF_FAIL;
        if (ow_campaign_load_briefing(vfs, stem, kind, sh->brief_buf, sizeof sh->brief_buf) != 0 &&
            !result)
            (void)ow_briefing_load_vfs(vfs, stem, sh->brief_buf, sizeof sh->brief_buf);
        if (result) {
            int report = kind == OW_BRIEF_DEBRIEF ? OW_BRIEF_WON_OBJECTIVES : OW_BRIEF_LOST_OBJECTIVES;
            (void)ow_campaign_load_briefing(vfs, stem, report, sh->report_buf, sizeof sh->report_buf);
            if (!strcmp(sh->brief_buf, sh->report_buf)) sh->report_buf[0] = 0;
            if (!*sh->brief_buf)
                sh_copy_str(sh->brief_buf, sizeof sh->brief_buf,
                            kind == OW_BRIEF_DEBRIEF ? "Mission accomplished." : "Mission failed.");
            return;
        }
    }
    if (sh->brief_buf[0] == '\0') {
        snprintf(sh->brief_buf, sizeof(sh->brief_buf),
                 "TACTICAL BRIEFING: %s\n\n"
                 "Deploy with your selected Marine battlesuit and weapon loadout.\n"
                 "Follow nav waypoints on your top-right tactical radar, engage\n"
                 "hostile Skulls forces, and complete primary mission objectives.",
                 stem);
    }
}

static void sh_picker_callback(const char *selected_path, void *ctx)
{
    ow_shell *sh = (ow_shell *)ctx;
    if (sh == NULL || selected_path == NULL || selected_path[0] == '\0') return;
    sh_copy_str(sh->pending_picked_path, sizeof(sh->pending_picked_path), selected_path);
    sh->has_pending_picked_path = 1;
}

/* Where the game is, a folder or an image, for the next time. The rest stays as it is. */
static void sh_persist_source(const char *dir, const char *iso)
{
    ow_asset_config acfg;
    ow_asset_config_defaults(&acfg);
    (void)ow_asset_config_load(&acfg);
    sh_copy_str(acfg.game_dir, sizeof(acfg.game_dir), dir);
    sh_copy_str(acfg.game_iso, sizeof(acfg.game_iso), iso);
    (void)ow_asset_config_save(&acfg);
}

static int sh_apply_asset_source(ow_shell *sh, ow_game *game, const char *path)
{
    ow_asset_source_kind kind;

    if (sh == NULL || game == NULL || path == NULL || path[0] == '\0') {
        return -1;
    }
    kind = ow_asset_detect_source(path);
    if (kind == OW_ASSET_SRC_ISO) {
        if (ow_game_mount_iso(game, path, NULL) == 0) {
            sh_persist_source("", path);
            sh_refresh_catalogs(sh, game);
            snprintf(sh->status_msg, sizeof(sh->status_msg), "Mounted ISO image: %s", path);
            ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
            return 0;
        }
    } else if (kind == OW_ASSET_SRC_ZIP || kind == OW_ASSET_SRC_INNO_GOG) {
        ow_asset_import_result res;
        memset(&res, 0, sizeof(res));
        if (ow_asset_import(path, NULL, NULL, NULL, &res) == OW_ASSET_OK && res.dest_dir[0] != '\0') {
            if (ow_game_mount_dir(game, res.dest_dir, NULL) == 0) {
                sh_persist_source(res.dest_dir, "");
                sh_refresh_catalogs(sh, game);
                snprintf(sh->status_msg, sizeof(sh->status_msg), "Imported %u files -> %.200s",
                         (unsigned)res.files_imported, res.dest_dir);
                ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
                return 0;
            }
        }
        snprintf(sh->status_msg, sizeof(sh->status_msg), "%.250s",
                 res.message[0] ? res.message : "Import failed (check archive or install innoextract).");
        return -1;
    }

    if (ow_game_mount_dir(game, path, NULL) == 0) {
        sh_persist_source(path, "");
        sh_refresh_catalogs(sh, game);
        snprintf(sh->status_msg, sizeof(sh->status_msg), "Mounted Outwars folder: %s", path);
        ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        return 0;
    }

    snprintf(sh->status_msg, sizeof(sh->status_msg),
             "Could not mount '%s' (select Outwars folder, .iso, .zip, or GOG setup .exe).", path);
    return -1;
}

/* Solo profiles use an independent file per slot. Filenames never come
 * from the text entered by the player. Keep the deployed mission separate
 * from the next checkpoint, including while the debrief is open. */
static int sh_slot_path(const ow_shell *sh, uint32_t slot, char *path, size_t cap)
{
    char stem[32];
    if (slot >= OW_CMP_SAVE_SLOTS) return -1;
    snprintf(stem, sizeof stem, "campaign-%u", (unsigned)slot + 1u);
    if (*sh->save_directory) {
        int n = snprintf(path, cap, "%s/%s.json", sh->save_directory, stem);
        return n < 0 || (size_t)n >= cap ? -1 : 0;
    }
    return ow_campaign_default_save_path(stem, path, cap);
}

static int sh_profile_complete(const ow_shell *sh, const ow_campaign_save *profile)
{
    uint32_t count = sh->campaign.count;
    return count && count <= 32 && (profile->completed_mask & (1u << (count - 1))) != 0;
}

static int sh_read_slot(ow_shell *sh, uint32_t slot)
{
    char path[OW_PHASE3_PATH_CAP];
    ow_campaign_save *p = &sh->slots[slot];
    uint32_t mask;
    if (sh_slot_path(sh, slot, path, sizeof path) != 0) return -1;
    if (ow_campaign_save_load(path, p) != 0) {
        FILE *fp = fopen(path, "rb");
        if (!fp && errno == ENOENT) return 0;
        if (fp) fclose(fp);
        return -1;
    }
    if (p->current_mission >= sh->campaign.count || p->current_mission >= 32) return -1;
    /* All preceding missions must be complete. Only a finished campaign
     * also has its current (last) bit set. */
    mask = (1u << p->current_mission) - 1u;
    if (p->current_mission + 1 == sh->campaign.count && sh_profile_complete(sh, p))
        mask |= 1u << p->current_mission;
    return p->completed_mask == mask ? 1 : -1;
}

static void sh_select_slot(ow_shell *sh, uint32_t slot)
{
    sh->slot = slot;
    sh->campaign_idx = sh->slot_status[slot] > 0 ? sh->slots[slot].current_mission : 0;
    sh->status_msg[0] = 0;
}

static void sh_open_solo(ow_shell *sh, ow_game *game)
{
    sh_refresh_catalogs(sh, game);
    sh->sortie = SH_DIRECT;
    for (uint32_t i = 0; i < OW_CMP_SAVE_SLOTS; i++)
        sh->slot_status[i] = sh_read_slot(sh, i);
    if (sh->slot_status[sh->slot] <= 0) {
        for (uint32_t i = 0; i < OW_CMP_SAVE_SLOTS; ++i) {
            if (sh->slot_status[i] > 0) {
                sh->slot = i;
                break;
            }
        }
    }
    sh_select_slot(sh, sh->slot);
    ow_shell_set_screen(sh, OW_SHELL_CAMPAIGN);
}

static void sh_cycle_slot(ow_shell *sh, int dir)
{
    sh_select_slot(sh, (sh->slot + (dir < 0 ? OW_CMP_SAVE_SLOTS - 1u : 1u)) % OW_CMP_SAVE_SLOTS);
}

static int sh_checkpoint(ow_shell *sh)
{
    char path[OW_PHASE3_PATH_CAP];
    if (sh->sortie != SH_CAMPAIGN) return -1;
    if (sh_slot_path(sh, sh->slot, path, sizeof path) != 0 ||
        ow_campaign_save_write(path, &sh->save) != 0) {
        snprintf(sh->status_msg, sizeof sh->status_msg, "Could not save slot %u. Check the save folder.",
                 (unsigned)sh->slot + 1u);
        return -1;
    }
    sh->slots[sh->slot] = sh->save;
    sh->slot_status[sh->slot] = 1;
    snprintf(sh->status_msg, sizeof sh->status_msg, "%sSaved in slot %u",
             sh_profile_complete(sh, &sh->save) ? "Campaign complete. " : "",
             (unsigned)sh->slot + 1u);
    return 0;
}

static const ow_cmp_record *sh_record(const ow_shell *sh)
{
    return sh->sortie == SH_CAMPAIGN && sh->campaign_idx < sh->campaign.count
           ? &sh->campaign.records[sh->campaign_idx] : NULL;
}

static const char *sh_solo_stem(const ow_shell *sh)
{
    return sh->sortie == SH_EXERCISE ? "ia01" : sh_campaign_stem(sh, sh->campaign_idx);
}

static ow_cmp_armory sh_limits(const ow_shell *sh)
{
    ow_cmp_armory limits = ow_cmp_armory_limits(sh_record(sh));
    if (sh->sortie == SH_ROOM) {
        limits.top_suit = 4;
        limits.shoulders = 8;
        limits.mines = 3;
        limits.rifles = 4;
        limits.wingmen = 0;
    }
    return limits;
}

static int sh_loadout_available(const ow_shell *sh)
{
    const ow_cmp_record *record = sh_record(sh);
    return !record || record->params[2];
}

static int sh_default_kit(ow_game *game, const char *stem, ow_campaign_save *kit, int32_t *climate)
{
    char path[128];
    ow_mis_mission *mis = calloc(1, sizeof *mis);
    if (!mis) return -1;
    snprintf(path, sizeof path, "misn/%s.mis", stem);
    if (ow_mis_load_vfs(ow_game_vfs(game), path, mis) != 0 || mis->multiplayer) {
        free(mis);
        return -1;
    }
    if (climate) *climate = mis->climate;
    kit->suit_class = mis->suit;
    memcpy(kit->weapons, mis->weapons, sizeof kit->weapons);
    memcpy(kit->squadmates, mis->squadmates, sizeof kit->squadmates);
    free(mis);
    return 0;
}

static void sh_launch_mission(ow_shell *sh, ow_game *game, const char *stem)
{
    if (!sh || !game || !stem) return;
    if (ow_game_load_sortie(game, stem, 42u, &sh->kit) != 0) {
        snprintf(sh->status_msg, sizeof sh->status_msg, "Unable to load mission '%s' (check assets).", stem);
        return;
    }
    sh->result_seen = 0;
    sh->status_msg[0] = 0;
    if (stem != sh->deployed) sh_copy_str(sh->deployed, sizeof sh->deployed, stem);
    ow_shell_set_screen(sh, OW_SHELL_IN_GAME);
}

static void sh_retry(ow_shell *sh, ow_game *game)
{
    if (sh->sortie != SH_DIRECT && *sh->deployed) {
        sh_launch_mission(sh, game, sh->deployed);
    } else {
        /* A launch outside the menus can be an external file. There may be
         * no VFS path from which to reload it. */
        ow_game_restart(game, ow_game_sim_const(game)->seed);
        sh->result_seen = 0;
        ow_shell_set_screen(sh, OW_SHELL_IN_GAME);
    }
}

enum { SH_ARMOR, SH_WEAPONS, SH_TEAM };
enum { SH_SUIT, SH_DEFAULTS, SH_MOUNT, SH_MATE = SH_MOUNT + 5, SH_ACCEPT = SH_MATE + 2, SH_BACK };

static int sh_mounted(const ow_shell *sh, int mount)
{
    return ow_combat_mount_weapon(sh->kit.suit_class, mount, 0) >= 0;
}

static int sh_mount_choices(const ow_shell *sh, int mount)
{
    ow_cmp_armory limits = sh_limits(sh);
    return mount < 2 ? limits.shoulders : mount < 4 ? limits.mines : limits.rifles;
}

static int sh_next_choice(int value, int count, int dir)
{
    if (value < 0 || value >= count) return dir < 0 ? count - 1 : 0;
    return (value + (dir < 0 ? count - 1 : 1)) % count;
}

/* Whether the room lets him have it: a suit or the weapon of a mount, counted from 0 */
static int sh_may_have(const ow_shell *sh, int idx, int value)
{
    const int first = idx == SH_SUIT ? OW_ROOM_SUIT : idx < SH_MOUNT + 2 ? OW_ROOM_SHOULDERS
                    : idx < SH_MOUNT + 4 ? OW_ROOM_MINES : OW_ROOM_RIFLES;
    return sh->sortie != SH_ROOM || (sh->net_allowed >> (first + value) & 1u) != 0u;
}

static int sh_next_to_have(const ow_shell *sh, int idx, int value, int count, int dir)
{
    int next = value, tried;
    for (tried = 0; tried < count; ++tried) {
        next = sh_next_choice(next, count, dir);
        if (sh_may_have(sh, idx, next)) return next;
    }
    return value;
}

static int sh_kit_valid(const ow_shell *sh)
{
    ow_cmp_armory limits = sh_limits(sh);
    const ow_campaign_save *kit = &sh->kit;
    if (kit->suit_class < 1 || kit->suit_class > limits.top_suit) return 0;
    for (int i = 0; i < 5; ++i) {
        int idx = kit->weapons[i];
        if (idx != sh->defaults.weapons[i] && (idx < 0 || idx >= sh_mount_choices(sh, i))) return 0;
    }
    for (int i = 0; i < 3; ++i) {
        int mate = kit->squadmates[i];
        if (mate < -1 || mate > 8 || (i >= limits.wingmen && mate != -1)) return 0;
    }
    return 1;
}

static void sh_choose_mate(ow_shell *sh, int slot, int id)
{
    int32_t *mates = sh->kit.squadmates;
    int count = sh_limits(sh).wingmen;
    if (slot < 0 || slot >= count || id < -1 || id > 8) return;
    if (id != -1 && count == 2 && mates[1 - slot] == id) mates[1 - slot] = mates[slot];
    mates[slot] = id;
}

static void sh_armory_cycle(ow_shell *sh, int idx, int dir)
{
    ow_cmp_armory limits = sh_limits(sh);
    sh->status_msg[0] = 0;
    if (idx == SH_SUIT) {
        sh->kit.suit_class = 1 + sh_next_to_have(sh, idx, sh->kit.suit_class - 1, limits.top_suit, dir);
    } else if (idx == SH_DEFAULTS) {
        sh->kit = sh->defaults;
    } else if (idx >= SH_MOUNT && idx < SH_MATE) {
        int slot = idx - SH_MOUNT;
        int value = sh->kit.weapons[slot];
        if (sh_mounted(sh, slot))
            sh->kit.weapons[slot] = sh_next_to_have(sh, idx, value, sh_mount_choices(sh, slot), dir);
    } else if (sh->sortie == SH_ROOM && idx == SH_MATE) {
        sh->kit.gender = !sh->kit.gender; /* nobody comes along, but one can be somebody else */
    } else if (idx >= SH_MATE && idx < SH_MATE + limits.wingmen) {
        int slot = idx - SH_MATE;
        int id = sh->kit.squadmates[slot];
        sh_choose_mate(sh, slot, sh_next_choice(id + 1, 10, dir) - 1);
    }
}

static void sh_open_armory(ow_shell *sh)
{
    if (sh->sortie == SH_DIRECT) {
        ow_campaign_save_defaults(&sh->defaults, "Pilot");
        sh->kit = sh->defaults;
        sh->climate = 0;
    }
    sh->spt_loadout_tab = SH_ARMOR;
    sh->mount = 4;
    sh->mate = 0;
    sh->status_msg[0] = 0;
    ow_shell_set_screen(sh, OW_SHELL_LOADOUT);
    sh->selected_idx = SH_ACCEPT;
}

static void sh_wears(ow_campaign_save *kit, uint32_t looks)
{
    kit->suit_class = OW_PEER_LOOKS_SUIT(looks);
    kit->gender = OW_PEER_LOOKS_WOMAN(looks);
    for (int i = 0; i < 5; ++i) kit->weapons[i] = OW_PEER_LOOKS_WEAPON(looks, i);
}

static void sh_open_room_armory(ow_shell *sh, ow_game *game)
{
    const ow_room *room = ow_net_session_room(ow_game_net_session(game));
    uint32_t looks;
    if (!room) return;
    looks = room->seat[room->own].looks;
    sh->sortie = SH_ROOM;
    sh->net_allowed = room->allowed;
    ow_campaign_save_defaults(&sh->kit, room->seat[room->own].name);
    sh->defaults = sh->kit;
    sh_wears(&sh->kit, looks);
    sh_wears(&sh->defaults, ow_room_fit(OW_ROOM_LOOKS | (looks & 0x10u), room->allowed));
    sh->climate = 0;
    sh_open_armory(sh);
}

static void sh_wear_kit(const ow_shell *sh, ow_game *game)
{
    uint32_t looks = (uint32_t)(sh->kit.suit_class - 1) | (uint32_t)(sh->kit.gender != 0) << 4;
    for (int i = 0; i < 5; ++i) looks |= (uint32_t)(sh->kit.weapons[i] & 31) << (5 + 5 * i);
    ow_game_net_wear(game, looks);
}

/* 0x4B6DA8 scans all three slots at each stage. A title follows the
 * movies at its stage. Advance the cursor before showing the picture so
 * a skip and a natural end always take the same path. */
static void sh_next_cue(ow_shell *sh, ow_game *game)
{
    const ow_cmp_record *record = sh_record(sh);
    const ow_vfs *vfs = game ? ow_game_vfs(game) : NULL;
    void (*resume)(ow_shell *, ow_game *);
    ow_cinema_close(&sh->film);
    while (record && sh->cue_stage <= sh->cue_end) {
        unsigned stage = sh->cue_stage;
        const char *name = NULL;
        int card = 0;
        if (sh->cue_slot < OW_CMP_MOVIE_SLOTS) {
            uint32_t slot = sh->cue_slot++;
            if ((unsigned)ow_cmp_movie_stage(record, slot) == stage)
                name = record->movies[slot];
        } else {
            sh->cue_slot = 0;
            sh->cue_stage++;
            card = 1;
            if (stage == OW_CMP_BEFORE_WORLD) name = record->world_pcx;
            if (stage == OW_CMP_BEFORE_MISSION) name = record->mission_pcx;
        }
        if (name && *name && ow_cinema_open(&sh->film, vfs, name, stage, card)) {
            ow_shell_set_screen(sh, OW_SHELL_CINEMATIC);
            return;
        }
    }
    resume = sh->cue_resume;
    sh->cue_resume = NULL;
    if (resume) resume(sh, game);
    /* Missing media are optional. A failed mission load must also leave
     * the player with a working menu and the load error. */
    if (sh->screen == OW_SHELL_CINEMATIC && !sh->film.view.frame) {
        char error[sizeof sh->status_msg];
        sh_copy_str(error, sizeof error, sh->status_msg);
        sh_open_solo(sh, game);
        sh_copy_str(sh->status_msg, sizeof sh->status_msg, error);
    }
}

static void sh_play_cues(ow_shell *sh, ow_game *game, unsigned first, unsigned last,
                         void (*resume)(ow_shell *, ow_game *))
{
    sh->cue_stage = first;
    sh->cue_end = last;
    sh->cue_slot = 0;
    sh->cue_resume = resume;
    sh_next_cue(sh, game);
}

static void sh_portrait(ow_shell *sh, ow_game *game)
{
    char filename[80];
    const ow_vfs *vfs = game ? ow_game_vfs(game) : NULL;
    int won = sh->screen == OW_SHELL_DEBRIEF;
    if (!vfs || (sh->sortie != SH_CAMPAIGN && sh->sortie != SH_EXERCISE) ||
        (won && sh->brief_loaded_kind != OW_BRIEF_DEBRIEF)) return;
    /* The two SPTs default to a stand-in. Override control 700 when the
     * mission clip exists. 0x4C11BE suppresses the portrait after a loss. */
    snprintf(filename, sizeof filename, "%.63s%c.avi", sh_solo_stem(sh), won ? 'd' : 'b');
    if (!ow_cinema_open(&sh->film, vfs, filename, 0, 0))
        (void)ow_cinema_open(&sh->film, vfs, won ? "standind.avi" : "standinb.avi", 0, 0);
}

static void sh_deploy(ow_shell *sh, ow_game *game)
{
    sh_launch_mission(sh, game, sh_solo_stem(sh));
}

static void sh_before_play(ow_shell *sh, ow_game *game)
{
    /* 0x4C2857: move the second marine up if the first slot is vacant. */
    if (sh->kit.squadmates[0] < 0 && sh->kit.squadmates[1] >= 0) {
        sh->kit.squadmates[0] = sh->kit.squadmates[1];
        sh->kit.squadmates[1] = -1;
    }
    if (sh->sortie == SH_CAMPAIGN && (sh->save.suit_class != sh->kit.suit_class ||
        sh->save.gender != sh->kit.gender ||
        memcmp(sh->save.weapons, sh->kit.weapons, sizeof sh->kit.weapons) ||
        memcmp(sh->save.squadmates, sh->kit.squadmates, sizeof sh->kit.squadmates))) {
        ow_campaign_save old = sh->save;
        sh->save = sh->kit;
        sh->save.custom_loadout = 1;
        if (sh_checkpoint(sh) != 0) {
            sh->save = old;
            return;
        }
    }
    sh_play_cues(sh, game, OW_CMP_BEFORE_PLAY, OW_CMP_BEFORE_PLAY, sh_deploy);
}

static void sh_offer_armory(ow_shell *sh, ow_game *game)
{
    if (sh_loadout_available(sh)) sh_open_armory(sh);
    else sh_before_play(sh, game);
}

static void sh_after_brief(ow_shell *sh, ow_game *game)
{
    sh_play_cues(sh, game, OW_CMP_AFTER_BRIEF, OW_CMP_AFTER_BRIEF, sh_offer_armory);
}

static void sh_brief_or_play(ow_shell *sh, ow_game *game)
{
    const ow_cmp_record *record = sh_record(sh);
    if (record && !record->params[0]) {
        sh_after_brief(sh, game);
    } else {
        sh_load_briefing_text(sh, game, sh_solo_stem(sh), OW_BRIEF_MISSION);
        ow_shell_set_screen(sh, OW_SHELL_BRIEFING);
        sh_portrait(sh, game);
    }
}

static void sh_begin_campaign_mission(ow_shell *sh, ow_game *game)
{
    sh->sortie = SH_CAMPAIGN;
    sh->campaign_idx = sh->save.current_mission;
    sh->defaults = sh->save;
    if (sh_default_kit(game, sh_solo_stem(sh), &sh->defaults, &sh->climate) != 0) {
        sh_copy_str(sh->status_msg, sizeof sh->status_msg, "Cannot load mission equipment.");
        return;
    }
    sh->kit = sh->save;
    if (!sh_loadout_available(sh) || !sh->save.custom_loadout || !sh_kit_valid(sh))
        sh->kit = sh->defaults;
    sh->status_msg[0] = 0;
    sh_play_cues(sh, game, OW_CMP_BEFORE_WORLD, OW_CMP_BEFORE_BRIEF, sh_brief_or_play);
}

static void sh_resume(ow_shell *sh, ow_game *game)
{
    if (sh->slot_status[sh->slot] != 1) {
        sh_copy_str(sh->status_msg, sizeof sh->status_msg, sh->slot_status[sh->slot] < 0
            ? "Unable to read this save." : "Empty slot. Select New Game.");
        return;
    }
    sh->save = sh->slots[sh->slot];
    sh_begin_campaign_mission(sh, game);
}

static void sh_new_game(ow_shell *sh)
{
    if (!sh->has_cmp) {
        sh_copy_str(sh->status_msg, sizeof sh->status_msg, "The campaign file is missing or invalid.");
        return;
    }
    sh->confirm_replace = 0;
    sh->name_selected = 1;
    sh->new_gender = 0;
    sh_copy_str(sh->new_name, sizeof sh->new_name, "Pilot");
    sh->status_msg[0] = 0;
    ow_shell_set_screen(sh, OW_SHELL_ENLIST);
}

static void sh_enlist(ow_shell *sh, ow_game *game)
{
    if (!*sh->new_name) {
        sh_copy_str(sh->status_msg, sizeof sh->status_msg, "Please enter a pilot name.");
        return;
    }
    if (!sh->confirm_replace && sh->slot_status[sh->slot] != 0) {
        sh->confirm_replace = 1;
        snprintf(sh->status_msg, sizeof sh->status_msg, "Replace slot %u? Confirm again to replace it.",
                 (unsigned)sh->slot + 1u);
        return;
    }
    ow_campaign_save_defaults(&sh->save, sh->new_name);
    sh->save.gender = sh->new_gender;
    if (sh_default_kit(game, sh_campaign_stem(sh, 0), &sh->save, NULL) != 0) {
        sh_copy_str(sh->status_msg, sizeof sh->status_msg, "Unable to read the first mission.");
        return;
    }
    sh->sortie = SH_CAMPAIGN;
    if (sh_checkpoint(sh) != 0) return;
    sh_begin_campaign_mission(sh, game);
}

static void sh_net_wish(ow_shell *sh, ow_game *game, ow_room_menu_wish wish);

static void sh_start_skirmish(ow_shell *sh, ow_game *game)
{
    const char *stem;
    if (!sh->skirmish_count) return;
    stem = sh->skirmish_maps[sh->skirmish_idx];
    if (ow_vfs_stricmp(stem, "ia01") != 0) { /* a network mission: a waiting room for nobody else */
        ow_room_menu_open(&sh->net, game);
        if (ow_game_net_alone(game, stem) != 0) {
            snprintf(sh->status_msg, sizeof sh->status_msg, "Unable to load mission '%s' (check assets).", stem);
            return;
        }
        sh_net_wish(sh, game, ow_room_menu_step(&sh->net, game));
        return;
    }
    ow_campaign_save_defaults(&sh->kit, sh->save.profile_name);
    sh->kit.gender = sh->save.gender;
    if (sh_default_kit(game, stem, &sh->kit, &sh->climate) != 0) {
        sh_copy_str(sh->status_msg, sizeof sh->status_msg, "Unable to read the exercise.");
        return;
    }
    sh->defaults = sh->kit;
    sh->sortie = SH_EXERCISE;
    sh_brief_or_play(sh, game);
}

static void sh_record_result(ow_shell *sh, ow_game *game, const ow_sim *sim)
{
    uint32_t idx = sh->campaign_idx;
    const ow_cmp_record *rec = sh_record(sh);
    sh->result_seen = 1;
    if (!rec || sim->mission_result != OW_MISSION_VICTORY ||
        ow_vfs_stricmp(rec->mission_name, sim->mission_name) != 0 ||
        sh->save.current_mission != idx || sh_profile_complete(sh, &sh->save)) return;
    if (ow_campaign_advance_on_victory(&sh->save, &sh->campaign, idx, sim->player.combat.score) < 0)
        return;
    sh->save.total_kills += (uint32_t)sim->player.combat.kills;
    sh->save.total_playtime_s += (uint32_t)(sim->sim_time_us / 1000000u);
    if (sh->save.current_mission != idx) {
        /* Keep the victory even when the next mission is missing. On resume
         * only a kit edited for that mission can override its defaults. */
        (void)sh_default_kit(game, sh_campaign_stem(sh, sh->save.current_mission), &sh->save, NULL);
    }
    (void)sh_checkpoint(sh);
}

static void sh_next_sortie(ow_shell *sh, ow_game *game)
{
    const ow_sim *sim = ow_game_sim_const(game);
    if (sim && sim->loaded && sim->mission_result != OW_MISSION_VICTORY) {
        /* Normal loss path at 0x4C1444. The first campaign mission
         * returns to Solo. Later ones re-enter the briefing, not the
         * world/mission titles. F2 takes the direct retry path instead. */
        if (sh->sortie == SH_CAMPAIGN && sh->campaign_idx == 0) sh_open_solo(sh, game);
        else if (sh->sortie == SH_CAMPAIGN || sh->sortie == SH_EXERCISE)
            sh_brief_or_play(sh, game);
        else sh_retry(sh, game);
    } else if (sh->sortie == SH_CAMPAIGN && sh->campaign_idx + 1 < sh->campaign.count) {
        sh_begin_campaign_mission(sh, game);
    } else {
        if (sh->sortie == SH_CAMPAIGN && !sh->status_msg[0])
            sh_copy_str(sh->status_msg, sizeof sh->status_msg, "Campaign complete.");
        ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
    }
}

static void sh_after_debrief(ow_shell *sh, ow_game *game)
{
    const ow_sim *sim = ow_game_sim_const(game);
    unsigned stage = sim && sim->mission_result == OW_MISSION_VICTORY
                   ? OW_CMP_AFTER_WIN : OW_CMP_AFTER_LOSS;
    sh_play_cues(sh, game, stage, stage, sh_next_sortie);
}

static void sh_show_result(ow_shell *sh, ow_game *game)
{
    const ow_sim *sim = ow_game_sim_const(game);
    const ow_cmp_record *record = sh_record(sh);
    if (record && !record->params[1]) {
        /* 0x4C1274 skips the debrief and its trailing cues. */
        sh_next_sortie(sh, game);
    } else {
        int kind = sim->mission_result == OW_MISSION_VICTORY ? OW_BRIEF_DEBRIEF : OW_BRIEF_FAIL;
        sh_load_briefing_text(sh, game, sim->mission_name, kind);
        ow_shell_set_screen(sh, OW_SHELL_DEBRIEF);
        sh_portrait(sh, game);
    }
}

static void sh_save_progress(ow_shell *sh)
{
    if (sh->sortie == SH_CAMPAIGN) (void)sh_checkpoint(sh);
    else sh_copy_str(sh->status_msg, sizeof sh->status_msg, "Only campaign missions use save slots.");
}

static void sh_push_ui_click_sfx(ow_game *game)
{
    ow_sim *sim = (game != NULL) ? ow_game_sim(game) : NULL;
    if (sim != NULL) ow_sound(sim, 0x7A, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL); /* 0x4B6EBD */
}

/* ---------------------------------------------------------------------------
 * Network games (ow_room_menu.h)
 * --------------------------------------------------------------------------- */

/* The original's screen for them stands in front of ours in the classic modes. */
static void sh_open_rooms(ow_shell *sh, ow_game *game, ow_shell_screen screen)
{
    ow_room_menu_open(&sh->net, game);
    ow_shell_set_screen(sh, screen);
}

static void sh_net_wish(ow_shell *sh, ow_game *game, ow_room_menu_wish wish)
{
    switch (wish) {
    case OW_ROOM_MENU_OUT:
        ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        break;
    case OW_ROOM_MENU_SOLO:
        ow_shell_set_screen(sh, OW_SHELL_SKIRMISH);
        break;
    case OW_ROOM_MENU_ARMS:
        sh_open_room_armory(sh, game);
        break;
    case OW_ROOM_MENU_ENTERS:
        ow_shell_set_screen(sh, sh->net.place == OW_ROOM_MENU_GAMES ? OW_SHELL_MP_BROWSER : OW_SHELL_MP_ROOM);
        break;
    case OW_ROOM_MENU_PLAYS:
        sh->sortie = SH_ROOM;
        sh->result_seen = 0;
        sh->deployed[0] = 0;
        ow_shell_set_screen(sh, OW_SHELL_IN_GAME);
        break;
    default:
        break;
    }
}

static int sh_net_plays(ow_game *game)
{
    return game != NULL && ow_net_session_state(ow_game_net_session(game)) == OW_ROOM_PLAYING;
}

/* and somebody else can be there, who does not wait for him */
static int sh_net_goes_on(ow_game *game)
{
    const ow_room *room = sh_net_plays(game) ? ow_net_session_room(ow_game_net_session(game)) : NULL;
    return room != NULL && !ow_room_is_for_one(room);
}

/* What the others say is shown in the game, too. */
static void sh_hear(ow_shell *sh, ow_game *game)
{
    const ow_net_session *s = ow_game_net_session(game);
    const uint32_t last = ow_net_session_chat_count(s);
    if (sh->net_heard > last) sh->net_heard = 0u; /* another room */
    while (sh->net_heard < last) {
        const ow_net_chat_line *l = ow_net_session_chat(s, ++sh->net_heard);
        if (l != NULL) ow_shell_push_chat(sh, l->name, l->text, l->slot < 0 ? OW_CHAT_SYSTEM : l->team ? OW_CHAT_TEAM : OW_CHAT_ALL);
    }
}

/* ---------------------------------------------------------------------------
 * Screen Action Execution
 * --------------------------------------------------------------------------- */

static int sh_upd_banner_visible(const ow_shell *sh)
{
    if (sh == NULL) return 0;
    switch (sh->upd_snap.state) {
    case OW_UPD_STATE_AVAILABLE:
    case OW_UPD_STATE_DOWNLOADING:
    case OW_UPD_STATE_VERIFYING:
    case OW_UPD_STATE_INSTALLING:
    case OW_UPD_STATE_INSTALLED_RESTART:
    case OW_UPD_STATE_MANUAL_REQUIRED:
    case OW_UPD_STATE_ERROR:
        return 1;
    default:
        return 0;
    }
}

static void sh_persist_update_enabled(int enabled)
{
    ow_asset_config acfg;
    ow_asset_config_defaults(&acfg);
    (void)ow_asset_config_load(&acfg);
    acfg.update_check_enabled = enabled ? 1 : 0;
    (void)ow_asset_config_save(&acfg);
}

static void sh_change_controls(ow_game *game, const ow_game_controls *to)
{
    ow_asset_config acfg;
    ow_game_set_controls(game, to);
    ow_asset_config_defaults(&acfg);
    (void)ow_asset_config_load(&acfg);
    acfg.mouse_x     = to->mouse_x;
    acfg.mouse_y     = to->mouse_y;
    acfg.letters_aim = to->letters_aim;
    (void)ow_asset_config_save(&acfg);
}

static int32_t sh_screen_item_count(const ow_shell *sh)
{
    switch (sh->screen) {
    case OW_SHELL_FIRST_RUN_ASSETS: return 6;
    case OW_SHELL_MAIN_MENU:
        if (sh->upd_snap.state == OW_UPD_STATE_AVAILABLE) return 9;
        if (sh->upd_snap.state == OW_UPD_STATE_ERROR)     return 8;
        if (sh->upd_snap.state == OW_UPD_STATE_INSTALLED_RESTART ||
            sh->upd_snap.state == OW_UPD_STATE_MANUAL_REQUIRED) return 7;
        return 6;
    case OW_SHELL_ENLIST:           return 4;
    case OW_SHELL_CAMPAIGN:         return 5;
    case OW_SHELL_LOADOUT:          return SH_BACK + 1;
    case OW_SHELL_BRIEFING:         return 3;
    case OW_SHELL_PAUSE:            return 6;
    case OW_SHELL_DEBRIEF:          return 3;
    case OW_SHELL_SKIRMISH:         return 3;
    case OW_SHELL_OPTIONS:          return 10;
    case OW_SHELL_CONTROLS:         return 5;
    case OW_SHELL_IN_GAME:
    default:                        return 0;
    }
}

static void sh_execute_item(ow_shell *sh, ow_game *game, int32_t idx, int dir)
{
    sh_push_ui_click_sfx(game);

    switch (sh->screen) {
    case OW_SHELL_FIRST_RUN_ASSETS:
        if (idx == 0) {
            if (ow_asset_show_open_folder_dialog(NULL, NULL, sh_picker_callback, sh) != OW_ASSET_OK) {
                snprintf(sh->status_msg, sizeof(sh->status_msg),
                         "Folder dialog unavailable in this build — use Auto-Detect or type path.");
            }
        } else if (idx == 1) {
            if (ow_asset_show_open_file_dialog(NULL, NULL, sh_picker_callback, sh) != OW_ASSET_OK) {
                snprintf(sh->status_msg, sizeof(sh->status_msg),
                         "File dialog unavailable — pass --game-iso / --import-assets or type path.");
            }
        } else if (idx == 2) {
            char found[OW_PHASE3_PATH_CAP];
            ow_asset_validation val;
            memset(found, 0, sizeof(found));
            memset(&val, 0, sizeof(val));
            if (ow_asset_autodetect(found, sizeof(found), &val) == OW_ASSET_OK && found[0] != '\0') {
                (void)sh_apply_asset_source(sh, game, found);
            } else {
                snprintf(sh->status_msg, sizeof(sh->status_msg),
                         "No retail Outwars install auto-detected. Pick folder, .iso, .zip, or GOG .exe.");
            }
        } else if (idx == 3) {
            if (sh->typing_asset_path && sh->asset_path_buf[0] != '\0') {
                sh->typing_asset_path = 0;
                (void)sh_apply_asset_source(sh, game, sh->asset_path_buf);
            } else {
                sh->typing_asset_path = !sh->typing_asset_path;
                snprintf(sh->status_msg, sizeof(sh->status_msg),
                         sh->typing_asset_path ? "Type path and press Enter to mount/import." : "Cancelled path input.");
            }
        } else if (idx == 4) {
            ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        } else if (idx == 5 && game != NULL) {
            ow_game_request_quit(game);
        }
        break;

    case OW_SHELL_MAIN_MENU:
        if (idx == 0) {
            sh_open_solo(sh, game);
        } else if (idx == 1) {
            sh_refresh_catalogs(sh, game);
            ow_shell_set_screen(sh, OW_SHELL_SKIRMISH);
        } else if (idx == 2) {
            sh_open_rooms(sh, game, OW_SHELL_MP_BROWSER);
        } else if (idx == 3) {
            sh_open_armory(sh);
        } else if (idx == 4) {
            sh->options_return_screen = OW_SHELL_MAIN_MENU;
            ow_shell_set_screen(sh, OW_SHELL_OPTIONS);
        } else if (idx == 5 && game != NULL) {
            ow_game_request_quit(game);
        } else if (idx == 6 && game != NULL) {
            ow_updater *u = ow_game_updater(game);
            if (u != NULL) {
                if ((sh->upd_snap.state == OW_UPD_STATE_AVAILABLE ||
                     sh->upd_snap.state == OW_UPD_STATE_ERROR) && !ow_updater_can_install()) {
                    /* No release key in this build: send the player to the release page. */
                    const char *url = sh->upd_snap.release.html_url;
                    if (url[0] != '\0' && ow_updater_validate_url(url) == OW_UPDATE_OK &&
                        ow_asset_open_url(url) == OW_ASSET_OK) {
                        snprintf(sh->status_msg, sizeof(sh->status_msg),
                                 "Opened the %s release page in your browser.",
                                 sh->upd_snap.release.tag_name);
                    } else {
                        snprintf(sh->status_msg, sizeof(sh->status_msg), "Download it from %.200s",
                                 url[0] != '\0' ? url
                                                : "github.com/CodaLilitari/OpenOutwars/releases");
                    }
                } else if (sh->upd_snap.state == OW_UPD_STATE_AVAILABLE ||
                           sh->upd_snap.state == OW_UPD_STATE_ERROR) {
                    if (ow_updater_start_install(u) == OW_UPDATE_OK) {
                        snprintf(sh->status_msg, sizeof(sh->status_msg),
                                 "Downloading & verifying OpenOutwars %s (signature, SHA-256)...",
                                 sh->upd_snap.release.tag_name);
                    } else {
                        snprintf(sh->status_msg, sizeof(sh->status_msg),
                                 "Unable to start update download right now.");
                    }
                } else if (sh->upd_snap.state == OW_UPD_STATE_INSTALLED_RESTART ||
                           sh->upd_snap.state == OW_UPD_STATE_MANUAL_REQUIRED) {
                    ow_updater_dismiss(u);
                }
            }
        } else if (idx == 7 && game != NULL) {
            ow_updater *u = ow_game_updater(game);
            if (u != NULL) {
                ow_updater_dismiss(u);
                snprintf(sh->status_msg, sizeof(sh->status_msg),
                         "Update reminder dismissed for this session.");
            }
        } else if (idx == 8 && game != NULL) {
            ow_updater *u = ow_game_updater(game);
            sh->upd_enabled = 0;
            sh_persist_update_enabled(0);
            if (u != NULL) {
                ow_updater_set_enabled(u, 0);
            }
            snprintf(sh->status_msg, sizeof(sh->status_msg),
                     "Automatic update checks disabled (saved to config.ini).");
        }
        break;

    case OW_SHELL_CAMPAIGN:
        if (idx == 0) sh_resume(sh, game);
        else if (idx == 1) sh_new_game(sh);
        else if (idx == 2) sh_open_armory(sh);
        else if (idx == 3) sh_cycle_slot(sh, dir);
        else if (idx == 4) ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        break;

    case OW_SHELL_ENLIST:
        if (idx == 0) sh_enlist(sh, game);
        else if (idx == 1 || idx == 2) {
            sh->confirm_replace = 0;
            sh->status_msg[0] = 0;
            if (idx == 1) sh->new_gender ^= 1;
            else sh->name_selected = 1;
            sh->selected_idx = 0;
        }
        else if (idx == 3) sh_open_solo(sh, game);
        break;

    case OW_SHELL_LOADOUT:
        if (idx == SH_ACCEPT || idx == SH_BACK) {
            if (sh->sortie == SH_ROOM) {
                if (idx == SH_ACCEPT) sh_wear_kit(sh, game);
                ow_shell_set_screen(sh, OW_SHELL_MP_ROOM);
            } else if (sh->sortie == SH_DIRECT) ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
            else if (idx == SH_ACCEPT) sh_before_play(sh, game);
            else sh_brief_or_play(sh, game);
        } else sh_armory_cycle(sh, idx, dir);
        break;

    case OW_SHELL_BRIEFING:
        if (idx == 0) sh_after_brief(sh, game);
        else if (idx == 1) {
            int kind = sh->brief_loaded_kind == OW_BRIEF_MISSION ? OW_BRIEF_ACCEPT : OW_BRIEF_MISSION;
            sh_load_briefing_text(sh, game, sh_solo_stem(sh), kind);
        } else if (idx == 2) {
            if (sh->sortie == SH_EXERCISE) ow_shell_set_screen(sh, OW_SHELL_SKIRMISH);
            else sh_open_solo(sh, game);
        }
        break;

    case OW_SHELL_PAUSE:
        if (idx == 0) {
            ow_shell_set_screen(sh, OW_SHELL_IN_GAME);
        } else if (idx == 1 && game != NULL) {
            int32_t m = (ow_game_get_visual_mode(game) + (dir >= 0 ? 1 : 2)) % 3;
            (void)ow_game_set_visual_mode(game, m, 0, 0);
        } else if (idx == 2) {
            sh->options_return_screen = OW_SHELL_PAUSE;
            ow_shell_set_screen(sh, OW_SHELL_OPTIONS);
        } else if ((idx == 3 || idx == 4) && sh_net_plays(game)) {
            /* He goes back to the room, or out of it. The next step brings him there. */
            if (idx == 3) ow_net_session_back(ow_game_net_session(game));
            else ow_game_net_disconnect(game);
        } else if (idx == 3 && game != NULL) {
            sh_retry(sh, game);
        } else if (idx == 4) {
            ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        } else if (idx == 5 && game != NULL) {
            ow_game_request_quit(game);
        }
        break;

    case OW_SHELL_DEBRIEF:
        if (idx == 0 && game) sh_after_debrief(sh, game);
        else if (idx == 1) {
            if (sh->sortie == SH_CAMPAIGN) sh_save_progress(sh);
            else sh_retry(sh, game);
        }
        else if (idx == 2) ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        break;

    case OW_SHELL_SKIRMISH:
        if (idx == 0 && sh->skirmish_count > 0u) {
            sh->skirmish_idx = (sh->skirmish_idx + (uint32_t)(dir >= 0 ? 1 : (int)sh->skirmish_count - 1)) %
                               sh->skirmish_count;
        } else if (idx == 1) {
            sh_start_skirmish(sh, game);
        } else if (idx == 2) {
            ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        }
        break;

    case OW_SHELL_OPTIONS:
        if (idx == 0 && game != NULL) {
            int32_t m = (ow_game_get_visual_mode(game) + (dir >= 0 ? 1 : 2)) % 3;
            (void)ow_game_set_visual_mode(game, m, 0, 0);
        } else if (idx == 1 && game != NULL) {
            int32_t hs = (ow_game_get_hud_style(game) + (dir >= 0 ? 1 : 2)) % 3;
            ow_game_set_hud_style(game, hs);
        } else if (idx == 2 && game != NULL) {
            sh->res_preset = (sh->res_preset + (dir >= 0 ? 1 : 2)) % 3;
            (void)ow_game_set_visual_mode(game, ow_game_get_visual_mode(game),
                                          k_res_dims[sh->res_preset][0],
                                          k_res_dims[sh->res_preset][1]);
        } else if (idx == 3 && game != NULL) {
            ow_game_set_audio_muted(game, !ow_game_is_audio_muted(game));
        } else if (idx == 4) {
            sh->audio_vol_pct += (dir >= 0) ? 10 : -10;
            if (sh->audio_vol_pct > 100) sh->audio_vol_pct = 100;
            if (sh->audio_vol_pct < 0)   sh->audio_vol_pct = 0;
            ow_game_set_volume(game, sh->audio_vol_pct);
        } else if (idx == 5) {
            ow_shell_set_screen(sh, OW_SHELL_FIRST_RUN_ASSETS);
        } else if (idx == 6) {
            ow_updater *u = (game != NULL) ? ow_game_updater(game) : NULL;
            sh->upd_enabled = sh->upd_enabled ? 0 : 1;
            sh_persist_update_enabled(sh->upd_enabled);
            if (u != NULL) {
                ow_updater_set_enabled(u, sh->upd_enabled);
            }
            snprintf(sh->status_msg, sizeof(sh->status_msg),
                     sh->upd_enabled ? "Automatic update checks enabled (saved)."
                                     : "Automatic update checks disabled (saved).");
        } else if (idx == 7 && game != NULL) {
#if defined(__ANDROID__)
            snprintf(sh->status_msg, sizeof(sh->status_msg),
                     "Use the Android Update toolbar button to check GitHub Releases.");
#elif defined(__EMSCRIPTEN__)
            snprintf(sh->status_msg, sizeof(sh->status_msg),
                     "Web builds check GitHub Releases via the top page banner.");
#else
            ow_updater *u = ow_game_updater(game);
            if (u != NULL && ow_updater_start_check(u) == OW_UPDATE_OK) {
                snprintf(sh->status_msg, sizeof(sh->status_msg),
                         "Checking GitHub Releases for OpenOutwars updates...");
            } else {
                snprintf(sh->status_msg, sizeof(sh->status_msg),
                         "Update check unavailable in offline/headless mode.");
            }
#endif
        } else if (idx == 8) {
            ow_shell_set_screen(sh, OW_SHELL_CONTROLS);
        } else if (idx == 9) {
            ow_shell_set_screen(sh, sh->options_return_screen);
        }
        break;

    case OW_SHELL_CONTROLS:
        if (idx == 3 && game != NULL) {
            ow_game_set_hud_style(game, (ow_game_get_hud_style(game) + (dir >= 0 ? 1 : 2)) % 3);
        } else if (idx == 4) {
            ow_shell_set_screen(sh, OW_SHELL_OPTIONS);
        } else if (game != NULL) {
            ow_game_controls c;
            ow_game_get_controls(game, &c);
            if (idx == 0) c.mouse_x = 1 + (c.mouse_x - 1 + (dir >= 0 ? 1 : 9)) % 10;
            if (idx == 1) c.mouse_y = 1 + (c.mouse_y - 1 + (dir >= 0 ? 1 : 9)) % 10;
            if (idx == 2) c.letters_aim = !c.letters_aim;
            sh_change_controls(game, &c);
        }
        break;

    case OW_SHELL_IN_GAME:
    default:
        break;
    }
}

/* ---------------------------------------------------------------------------
 * 2D Overlay Drawing Primitives (Translucent Quads + RGB565 Panels & Text)
 * --------------------------------------------------------------------------- */

static void sh_draw_quad_alpha(ow_renderer *ren, float x, float y, float w, float h,
                               const uint8_t rgba[4])
{
    static const uint32_t idx[6] = { 0,1,2, 0,2,3 };
    ow_gpu_vertex v[4];
    ow_draw_state st;
    int i;

    memset(v, 0, sizeof(v));
    v[0].x = x;     v[0].y = y;
    v[1].x = x + w; v[1].y = y;
    v[2].x = x + w; v[2].y = y + h;
    v[3].x = x;     v[3].y = y + h;
    for (i = 0; i < 4; i++) {
        v[i].z = 0.0f;
        v[i].w = 1.0f;
        memcpy(v[i].rgba, rgba, 4u);
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot    = -1;
    st.blend_mode      = OW_BLEND_SEMI_TRANS;
    st.fog_enabled     = 0u;
    st.is_screen_space = 1u;
    st.primitive       = OW_PRIM_TRIANGLES;
    st.depth_test      = 0u;
    st.depth_write     = 0u;
    (void)ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st);
}

static void sh_fb_rect(uint16_t *fb, int32_t fw, int32_t fh,
                       int32_t x, int32_t y, int32_t w, int32_t h, uint16_t col)
{
    int32_t yy, xx;
    int32_t x0 = (x < 0) ? 0 : x;
    int32_t y0 = (y < 0) ? 0 : y;
    int32_t x1 = (x + w > fw) ? fw : (x + w);
    int32_t y1 = (y + h > fh) ? fh : (y + h);
    for (yy = y0; yy < y1; yy++) {
        uint16_t *row = fb + (size_t)yy * (size_t)fw;
        for (xx = x0; xx < x1; xx++) {
            row[xx] = col;
        }
    }
}

static void sh_fb_bevel(uint16_t *fb, int32_t fw, int32_t fh,
                        int32_t x, int32_t y, int32_t w, int32_t h,
                        uint16_t fill, uint16_t hi, uint16_t lo)
{
    if (fill != 0u) {
        sh_fb_rect(fb, fw, fh, x + 1, y + 1, w - 2, h - 2, fill);
    }
    sh_fb_rect(fb, fw, fh, x, y, w, 1, hi);
    sh_fb_rect(fb, fw, fh, x, y, 1, h, hi);
    sh_fb_rect(fb, fw, fh, x, y + h - 1, w, 1, lo);
    sh_fb_rect(fb, fw, fh, x + w - 1, y, 1, h, lo);
}

static void sh_fb_char(const uint8_t *font, uint16_t *fb, int32_t fw, int32_t fh,
                       int32_t x, int32_t y, unsigned char ch, uint16_t col)
{
    uint8_t fallback[8];
    const uint8_t *glyph;
    int r, c;

    if (font != NULL) {
        glyph = font + (size_t)ch * 8u;
    } else {
        sh_fallback_glyph(ch, fallback);
        glyph = fallback;
    }
    for (r = 0; r < 8; r++) {
        int32_t py = y + r;
        uint8_t bits = glyph[r];
        if (py < 0 || py >= fh || bits == 0u) continue;
        for (c = 0; c < 8; c++) {
            if ((bits & (uint8_t)(1u << c)) != 0u) {
                int32_t px = x + c;
                if (px >= 0 && px < fw) {
                    fb[(size_t)py * (size_t)fw + (size_t)px] = col;
                }
            }
        }
    }
}

static void sh_fb_text(const uint8_t *font, uint16_t *fb, int32_t fw, int32_t fh,
                       int32_t x, int32_t y, const char *s, uint16_t col, int32_t max_chars)
{
    int32_t cx = x;
    int32_t n = 0;
    if (s == NULL || max_chars <= 0) return;
    while (*s != '\0' && n < max_chars) {
        sh_fb_char(font, fb, fw, fh, cx, y, (unsigned char)*s, col);
        cx += 8;
        s++;
        n++;
    }
}

static void sh_button_bounds(ow_shell *sh, int32_t x, int32_t y, int32_t w, int32_t h,
                             int32_t action_id, const char *label)
{
    if (sh->btn_count < OW_SH_MAX_BUTTONS) {
        ow_sh_button *b = &sh->buttons[sh->btn_count++];
        b->x = x; b->y = y; b->w = w; b->h = h;
        b->action_id = action_id;
        sh_copy_str(b->label, sizeof(b->label), label);
    }
}

static void sh_add_button(ow_shell *sh, const uint8_t *font,
                          int32_t x, int32_t y, int32_t w, int32_t h,
                          int32_t action_id, const char *label)
{
    int sel = (sh->selected_idx == action_id);
    uint16_t bg  = sel ? sh_rgb565(26, 68, 52)   : sh_rgb565(14, 24, 30);
    uint16_t hi  = sel ? sh_rgb565(112, 255, 168) : sh_rgb565(56, 98, 92);
    uint16_t lo  = sel ? sh_rgb565(42, 130, 88)   : sh_rgb565(18, 36, 40);
    uint16_t txt = sel ? sh_rgb565(255, 242, 140) : sh_rgb565(188, 242, 212);

    sh_button_bounds(sh, x, y, w, h, action_id, label);

    sh_fb_bevel(sh->fb, sh->fb_w, sh->fb_h, x, y, w, h, bg, hi, lo);
    if (sel) {
        sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x + 8, y + (h - 8) / 2, ">", sh_rgb565(255, 224, 96), 1);
    }
    sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x + 22, y + (h - 8) / 2,
               label, txt, (w - 28) / 8);
}

/* ---------------------------------------------------------------------------
 * Public Lifecycle & API
 * --------------------------------------------------------------------------- */

static int sh_item_is_selector(ow_shell_screen screen, int32_t idx)
{
    switch (screen) {
    case OW_SHELL_CAMPAIGN: return idx == 3;
    case OW_SHELL_ENLIST: return idx == 1;
    case OW_SHELL_LOADOUT:
        return idx == SH_SUIT || (idx >= SH_MOUNT && idx < SH_ACCEPT);
    case OW_SHELL_PAUSE:
        return (idx == 1);
    case OW_SHELL_SKIRMISH:
        return (idx == 0 || idx == 1);
    case OW_SHELL_OPTIONS:
        return ((idx >= 0 && idx <= 4) || idx == 6);
    case OW_SHELL_CONTROLS:
        return (idx >= 0 && idx <= 3);
    default:
        return 0;
    }
}

/* ---------------------------------------------------------------------------
 * Classic-Mode Retail .SPT Menu Integration (shelldb/<screen>.spt + .ff)
 * --------------------------------------------------------------------------- */

static const uint32_t k_sh_weap_res_ids[20] = {
    1301u, 120u, 101u, 102u, 122u, 100u, 110u, 111u, 111u, 112u,
    104u,  106u, 107u, 105u, 197u, 197u, 121u, 123u, 103u, 25u
};

const char *ow_shell_weapon_name(const struct ow_game *game, int wid)
{
    if (wid >= 0 && wid < 20) {
        if (game != NULL) {
            const char *rs = ow_game_get_res_string(game, k_sh_weap_res_ids[wid]);
            if (rs != NULL && rs[0] != '\0') {
                return rs;
            }
        }
        return k_weapon_names[wid];
    }
    return ow_shell_weapon_name(game, 0); /* out of range: slot 0's name, as before */
}

static const char *const SH_GENDERS[2] = {"Man", "Woman"};

static const char *const k_mount_names[5] = {
    "R Shoulder", "L Shoulder", "R Hip", "L Hip", "Rifle"
};

const char *ow_shell_suit_name(const struct ow_game *game, int suit)
{
    const char *name;
    const ow_suit_spec *spec = ow_suit_get(suit);
    if (!spec) return "-";
    name = game ? ow_game_get_res_string(game, 10u + (unsigned)suit) : NULL;
    return name && *name ? name : spec->name;
}

static const char *sh_weapon_at(const ow_shell *sh, const ow_game *game, int mount, int index)
{
    int id = ow_combat_mount_weapon(sh->kit.suit_class, mount, index);
    return id < 0 ? "-" : ow_shell_weapon_name(game, id);
}

static const char *sh_mate_name(const ow_game *game, int id)
{
    const char *name;
    if (id < 0 || id >= 9) return "None";
    name = game ? ow_game_get_res_string(game, 200u + (unsigned)id) : NULL;
    if (name && *name) return name;
    static const char *const fallback[] = {
        "Marine 1", "Marine 2", "Marine 3", "Marine 4", "Marine 5",
        "Marine 6", "Marine 7", "Marine 8", "Marine 9"
    };
    return fallback[id];
}

static int sh_is_classic_visual_mode(const ow_game *game)
{
    if (game == NULL) return 0;
    return (ow_game_get_visual_mode(game) != OW_VMODE_ENHANCED) ? 1 : 0;
}

static int sh_screen_spt_paths(const ow_shell *sh, ow_shell_screen scr,
                               const char **out_spt, const char **out_ff)
{
    switch (scr) {
    case OW_SHELL_MAIN_MENU:
        *out_spt = "shelldb/MAIN.SPT";
        *out_ff  = "shelldb/main.ff";
        return 1;
    case OW_SHELL_CAMPAIGN:
        *out_spt = "shelldb/solo.spt";
        *out_ff  = "shelldb/solo.ff";
        return 1;
    case OW_SHELL_SKIRMISH:
        *out_spt = "shelldb/IACTION.SPT";
        *out_ff  = "shelldb/iaction.ff";
        return 1;
    case OW_SHELL_MP_BROWSER:
        *out_spt = "shelldb/netmain.txt";
        *out_ff  = "shelldb/netmain.ff";
        return 1;
    case OW_SHELL_LOADOUT:
        if (sh && sh->spt_loadout_tab == SH_TEAM) {
            *out_spt = "shelldb/team.spt";
            *out_ff  = "shelldb/team.ff";
        } else if (sh && sh->spt_loadout_tab == SH_WEAPONS) {
            *out_spt = "shelldb/weapons.spt";
            *out_ff  = "shelldb/weapons.ff";
        } else {
            *out_spt = "shelldb/armor.spt";
            *out_ff  = "shelldb/armor.ff";
        }
        return 1;
    case OW_SHELL_BRIEFING:
        *out_spt = "shelldb/BRIEFING.SPT";
        *out_ff  = "shelldb/briefing.ff";
        return 1;
    case OW_SHELL_DEBRIEF:
        *out_spt = "shelldb/dbriefng.spt";
        *out_ff  = "shelldb/dbriefng.ff";
        return 1;
    case OW_SHELL_OPTIONS:
        *out_spt = "shelldb/OPTIONS.SPT";
        *out_ff  = "shelldb/options.ff";
        return 1;
    default:
        *out_spt = NULL;
        *out_ff  = NULL;
        return 0;
    }
}

/* Retail weapons.spt starts with three overlapping invisible lists.
 * Activate only the list for the chosen hardpoint. */
static int sh_armory_list(const ow_shell *sh)
{
    return sh->spt_loadout_tab == SH_WEAPONS ? 200 + sh->mount / 2 : 200;
}

static int sh_armory_row_height(const ow_shell *sh)
{
    return sh->spt_loadout_tab == SH_ARMOR ? 20 : sh->spt_loadout_tab == SH_TEAM ? 12 : 14;
}

static void sh_enable_armory_controls(ow_shell *sh)
{
    int mates = sh_limits(sh).wingmen;
    for (uint32_t i = 0; i < sh->spt.screen.control_count; ++i) {
        ow_spt_control *c = &sh->spt.screen.controls[i];
        if (sh->spt_loadout_tab == SH_WEAPONS) {
            if (c->id >= 200 && c->id <= 202) c->invisible = c->id != sh_armory_list(sh);
            if (c->id >= 100 && c->id <= 104) c->disabled = !sh_mounted(sh, c->id - 100);
        } else if (sh->spt_loadout_tab == SH_TEAM) {
            if (c->id >= 101 && c->id <= 102) c->disabled = c->id - 100 > mates;
            if (c->id == 200) c->disabled = !mates && sh->sortie != SH_ROOM;
        }
    }
}

static void sh_pick_equipment(ow_shell *sh, int y480)
{
    const ow_spt_control *lb = ow_spt_runtime_find_control(&sh->spt, sh_armory_list(sh));
    int row;
    if (!lb || y480 < lb->y || y480 >= lb->y + lb->h) return;
    row = (y480 - lb->y) / sh_armory_row_height(sh);
    if (sh->spt_loadout_tab == SH_ARMOR) {
        if (row < sh_limits(sh).top_suit && sh_may_have(sh, SH_SUIT, row)) {
            sh->kit.suit_class = 1 + row;
            if (!sh_mounted(sh, sh->mount)) sh->mount = 4;
        }
    } else if (sh->spt_loadout_tab == SH_WEAPONS) {
        if (row < sh_mount_choices(sh, sh->mount) && sh_mounted(sh, sh->mount) &&
            sh_may_have(sh, SH_MOUNT + sh->mount, row))
            sh->kit.weapons[sh->mount] = row;
    } else if (sh->sortie == SH_ROOM) {
        if (row < 2) sh->kit.gender = row;
    } else sh_choose_mate(sh, sh->mate, row - 1);
    sh->status_msg[0] = 0;
}

static void sh_armory_action(ow_shell *sh, ow_game *game, int id, int dir)
{
    if (id >= 1 && id <= 3) {
        sh->spt_loadout_tab = id == 1 ? SH_WEAPONS : id == 2 ? SH_ARMOR : SH_TEAM;
        if (!sh_mounted(sh, sh->mount)) sh->mount = 4;
        sh->spt_loaded_screen = -1;
        sh->status_msg[0] = 0;
    } else if (id == 4) {
        sh_armory_cycle(sh, SH_DEFAULTS, dir);
        sh->mount = 4;
        sh_enable_armory_controls(sh);
        sh_copy_str(sh->status_msg, sizeof sh->status_msg, "Mission defaults restored.");
    } else if (id == 301) {
        sh_execute_item(sh, game, SH_ACCEPT, dir);
    } else if (id == sh_armory_list(sh)) {
        int idx = sh->spt_loadout_tab == SH_ARMOR ? SH_SUIT :
                  sh->spt_loadout_tab == SH_TEAM ? SH_MATE + sh->mate : SH_MOUNT + sh->mount;
        sh_armory_cycle(sh, idx, dir);
    } else if (sh->spt_loadout_tab == SH_WEAPONS && id >= 100 && id <= 104) {
        if (sh_mounted(sh, id - 100)) sh->mount = id - 100;
        sh_enable_armory_controls(sh);
        sh->spt.focus_id = sh_armory_list(sh);
    } else if (sh->spt_loadout_tab == SH_TEAM && id >= 101 && id <= 102) {
        sh->mate = id - 101;
        sh->spt.focus_id = 200;
    }
}

static int sh_sync_spt_screen(ow_shell *sh, ow_game *game)
{
    const ow_vfs *vfs = (game != NULL) ? ow_game_vfs(game) : NULL;
    const char *spt_path = NULL;
    const char *ff_path = NULL;

    if (sh == NULL || vfs == NULL || !sh_is_classic_visual_mode(game) ||
        !sh_screen_spt_paths(sh, sh->screen, &spt_path, &ff_path)) {
        if (sh != NULL && sh->spt.loaded) {
            ow_spt_runtime_free(&sh->spt);
            sh->spt_loaded_screen = -1;
            sh->spt_loaded_vfs    = NULL;
        }
        return 0;
    }

    if (sh->spt.loaded &&
        sh->spt_loaded_screen == (int)sh->screen &&
        sh->spt_loaded_vfs == vfs &&
        ow_vfs_stricmp(sh->spt.script_path, spt_path) == 0) {
        return 1;
    }

    if (ow_spt_runtime_load(&sh->spt, vfs, spt_path, ff_path) == 0 &&
        (sh->spt.has_bg || sh->spt.screen.control_count > 0u)) {
        sh->spt_loaded_screen = (int)sh->screen;
        sh->spt_loaded_vfs    = vfs;
        if (sh->screen == OW_SHELL_LOADOUT) sh_enable_armory_controls(sh);
        if (sh->screen == OW_SHELL_LOADOUT &&
            ow_spt_runtime_is_focusable(ow_spt_runtime_find_control(&sh->spt, 301)))
            sh->spt.focus_id = 301; /* The accept button. Control 4 is the dial. */
        return 1;
    }

    ow_spt_runtime_free(&sh->spt);
    sh->spt_loaded_screen = -1;
    sh->spt_loaded_vfs    = NULL;
    return 0;
}

static int sh_spt_toggle_query(int32_t ctrl_id, void *ctx)
{
    const ow_shell *sh = (const ow_shell *)ctx;
    if (sh == NULL) return 0;
    if (sh->screen == OW_SHELL_BRIEFING) {
        if (ctrl_id == 10) return sh->brief_loaded_kind == OW_BRIEF_MISSION;
        if (ctrl_id == 11) return sh->brief_loaded_kind == OW_BRIEF_ACCEPT;
    }
    if (sh->screen == OW_SHELL_LOADOUT) {
        if (ctrl_id == 1) return sh->spt_loadout_tab == SH_WEAPONS;
        if (ctrl_id == 2) return sh->spt_loadout_tab == SH_ARMOR;
        if (ctrl_id == 3) return sh->spt_loadout_tab == SH_TEAM;
        if (ctrl_id >= 100 && ctrl_id <= 104 && sh->spt_loadout_tab == SH_WEAPONS)
            return ctrl_id == 100 + sh->mount;
    }
    return 0;
}

static void sh_execute_spt_control(ow_shell *sh, ow_game *game, int32_t ctrl_id, int dir)
{
    sh_push_ui_click_sfx(game);

    switch (sh->screen) {
    case OW_SHELL_MAIN_MENU:
        if (ctrl_id == 100) {
            sh_open_solo(sh, game);
        } else if (ctrl_id == 101) {
            sh_refresh_catalogs(sh, game);
            ow_shell_set_screen(sh, OW_SHELL_SKIRMISH);
        } else if (ctrl_id == 102) {
            sh_open_rooms(sh, game, OW_SHELL_MP_BROWSER);
        } else if (ctrl_id == 103) {
            sh->options_return_screen = OW_SHELL_MAIN_MENU;
            ow_shell_set_screen(sh, OW_SHELL_OPTIONS);
        } else if (ctrl_id == 301 && game != NULL) {
            ow_game_request_quit(game);
        }
        break;

    case OW_SHELL_CAMPAIGN:
        if (ctrl_id == 100) sh_resume(sh, game);
        else if (ctrl_id == 101) sh_new_game(sh);
        else if (ctrl_id == 102) ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        else if (ctrl_id == 200) sh_cycle_slot(sh, dir);
        break;

    case OW_SHELL_SKIRMISH:
        if (ctrl_id == 100) {
            sh_start_skirmish(sh, game);
        } else if (ctrl_id == 101) {
            ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        } else if (ctrl_id == 200 && sh->skirmish_count > 0u) {
            sh->skirmish_idx = (sh->skirmish_idx + (uint32_t)(dir >= 0 ? 1 : (int)sh->skirmish_count - 1)) %
                               sh->skirmish_count;
            snprintf(sh->status_msg, sizeof(sh->status_msg),
                     "Instant Action: %s", sh->skirmish_maps[sh->skirmish_idx]);
        }
        break;

    case OW_SHELL_MP_BROWSER:
        /* Its two buttons lead to our page, where the name, the lobby and an address are, too. */
        if (ctrl_id == 180 || ctrl_id == 181) {
            sh_open_rooms(sh, game, OW_SHELL_MP_ROOM);
            sh->net.focus = ctrl_id == 180 ? OW_ROOM_MENU_OPEN : OW_ROOM_MENU_LOOK;
        } else if (ctrl_id == 182) {
            ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        }
        break;

    case OW_SHELL_LOADOUT:
        sh_armory_action(sh, game, ctrl_id, dir);
        break;

    case OW_SHELL_BRIEFING:
        if (ctrl_id == 100 || ctrl_id == 2001) sh_after_brief(sh, game);
        else if (ctrl_id == 101 || ctrl_id == 2002) sh_execute_item(sh, game, 2, dir);
        else if (ctrl_id == 10 || ctrl_id == 11) {
            sh_load_briefing_text(sh, game, sh_solo_stem(sh),
                                  ctrl_id == 10 ? OW_BRIEF_MISSION : OW_BRIEF_ACCEPT);
        } else if (ctrl_id == 610) {
            sh->brief_scroll += (dir >= 0) ? 2 : -2;
            if (sh->brief_scroll < 0) sh->brief_scroll = 0;
        }
        break;

    case OW_SHELL_DEBRIEF:
        if (ctrl_id == 100) {
            sh_execute_item(sh, game, 0, dir);
        } else if (ctrl_id == 101) {
            sh_save_progress(sh);
        } else if (ctrl_id == 610 || ctrl_id == 612) {
            sh->brief_scroll += (dir >= 0) ? 2 : -2;
            if (sh->brief_scroll < 0) sh->brief_scroll = 0;
        }
        break;

    case OW_SHELL_OPTIONS:
        if (ctrl_id == 100 && game != NULL) {
            int32_t m = (ow_game_get_visual_mode(game) + (dir >= 0 ? 1 : 2)) % 3;
            (void)ow_game_set_visual_mode(game, m, 0, 0);
            snprintf(sh->status_msg, sizeof(sh->status_msg),
                     "Visual Mode: %s", ow_visual_mode_name(m));
        } else if (ctrl_id == 101 && game != NULL) {
            ow_game_set_audio_muted(game, !ow_game_is_audio_muted(game));
            snprintf(sh->status_msg, sizeof(sh->status_msg),
                     "Audio: %s", ow_game_is_audio_muted(game) ? "MUTED" : "ENABLED");
        } else if (ctrl_id == 102) {
            ow_shell_set_screen(sh, OW_SHELL_CONTROLS);
        } else if (ctrl_id == 103) {
            ow_shell_set_screen(sh, OW_SHELL_FIRST_RUN_ASSETS);
        } else if (ctrl_id == 300) {
            ow_shell_set_screen(sh, sh->options_return_screen);
        }
        break;

    default:
        break;
    }

    (void)sh_sync_spt_screen(sh, game);
}

/* Word wrap both presentations identically. The caller owns the text.
 * Consume at least one byte per line even for very narrow windows. */
static const char *sh_next_row(const char *p, size_t cols, char row[256])
{
    const char *end, *space = NULL;
    size_t len;
    if (cols > 255) cols = 255;
    while (*p == ' ' || *p == '\t') ++p;
    end = p;
    while (*end && *end != '\n' && *end != '\r' && (size_t)(end - p) < cols) {
        if (*end == ' ' || *end == '\t') space = end;
        ++end;
    }
    if (*end && *end != ' ' && *end != '\t' && *end != '\n' && *end != '\r' && space)
        end = space;
    len = (size_t)(end - p);
    for (size_t i = 0; i < len; ++i) row[i] = p[i] == '\t' ? ' ' : p[i];
    row[len] = 0;
    while (*end == ' ' || *end == '\t') ++end;
    if (*end == '\r') ++end;
    if (*end == '\n') ++end;
    return end;
}

static int sh_draw_text_box(const ow_shell *sh, const uint8_t *font, const char *text,
                            int x, int y, int w, int h, int scroll, uint16_t color)
{
    const char *p = text;
    char line[256];
    int cols = w / 8, rows = h / 10, count = 0;
    if (!text || cols < 1 || rows < 1) return 0;
    while (*p) {
        p = sh_next_row(p, (size_t)cols, line);
        ++count;
    }
    if (scroll > count - rows) scroll = count - rows;
    if (scroll < 0) scroll = 0;
    p = text;
    for (int i = 0; i < scroll + rows && *p; ++i) {
        p = sh_next_row(p, (size_t)cols, line);
        if (i >= scroll)
            sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x, y + (i - scroll) * 10,
                       line, color, cols);
    }
    return scroll;
}

static int sh_render_spt_listbox_text(const ow_shell *sh, const uint8_t *font,
                                      const ow_spt_control *lb, const char *text,
                                      int scroll, uint16_t color)
{
    if (!lb) return 0;
    return sh_draw_text_box(sh, font, text,
                            lb->x * sh->fb_w / 640 + 4, lb->y * sh->fb_h / 480 + 4,
                            lb->w * sh->fb_w / 640 - 10, lb->h * sh->fb_h / 480 - 8,
                            scroll, color);
}

static void sh_result_text(const ow_shell *sh, const ow_sim *sim, char *buf, size_t size)
{
    snprintf(buf, size, "%s\n%s    %lus\nKills %d    Score %d\n\n%s",
             sim->mission_result == OW_MISSION_VICTORY ? "MISSION ACCOMPLISHED" : "MISSION FAILED",
             sim->mission_name, (unsigned long)(sim->sim_time_us / 1000000u),
             (int)sim->player.combat.kills, (int)sim->player.combat.score, sh->report_buf);
}

static void sh_armory_text(const ow_shell *sh, const uint8_t *font, int x, int y, int w,
                           uint16_t color, const char *text)
{
    sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x * sh->fb_w / 640, y * sh->fb_h / 480,
               text, color, (w * sh->fb_w / 640) / 8);
}

static void sh_armory_highlight(ow_shell *sh, int x, int y, int w, int h, uint16_t color)
{
    sh_fb_bevel(sh->fb, sh->fb_w, sh->fb_h, x * sh->fb_w / 640, y * sh->fb_h / 480,
                w * sh->fb_w / 640, h * sh->fb_h / 480, 0, color, color);
}

static int sh_suit_picture_id(const ow_shell *sh)
{
    /* Both retail scripts identify the image by suit, gender and climate.
     * Its position and filename differ between the two screens. */
    return 1000 + 100 * sh->kit.suit_class + (sh->kit.gender ? 20 : 10) +
           (sh->climate >= 0 && sh->climate < 3 ? sh->climate : 0) + 1;
}

static void sh_armory_model(ow_shell *sh, const ow_game *game)
{
    int id = sh_suit_picture_id(sh);
    int key = id + 10000 * sh->spt_loadout_tab;
    const ow_spt_control *label = ow_spt_runtime_find_control(&sh->spt, id);
    if (!label || !*label->pic_file || !game) return;
    if (sh->loadout_suit_key != key) {
        ow_pcx_free(&sh->loadout_suit_img);
        sh->loadout_suit_key = key;
        sh->has_loadout_suit = ow_pcx_load_shell(ow_game_vfs(game), sh->spt.screen_ff,
                                                label->pic_file, &sh->loadout_suit_img) == 0;
    }
    if (sh->has_loadout_suit)
        ow_spt_blit_pcx_scaled(sh->fb, sh->fb_w, sh->fb_h, &sh->loadout_suit_img,
                               label->x, label->y, 0, 0, 1);
}

static void sh_render_armory(ow_shell *sh, const ow_game *game, const uint8_t *font)
{
    const ow_spt_control *lb = ow_spt_runtime_find_control(&sh->spt, sh_armory_list(sh));
    ow_cmp_armory limits = sh_limits(sh);
    const int suit = sh->kit.suit_class;
    const int height = sh_armory_row_height(sh);
    const uint16_t text = sh_rgb565(222, 240, 228), bright = sh_rgb565(255, 228, 88);
    const uint16_t muted = sh_rgb565(134, 195, 224);
    const int tab = sh->spt_loadout_tab;
    int rows, current;
    char line[120];
    if (!lb) return;
    if (tab != SH_TEAM) sh_armory_model(sh, game);
    if (tab == SH_ARMOR) {
        const ow_suit_spec *spec = ow_suit_get(suit);
        rows = limits.top_suit;
        current = suit - 1;
        if (spec) {
            sh_armory_text(sh, font, 440, 222, 151, bright, spec->name);
            snprintf(line, sizeof line, "Armor     %d", spec->max_armor);
            sh_armory_text(sh, font, 440, 244, 151, text, line);
            snprintf(line, sizeof line, "Fuel      %d", spec->max_fuel);
            sh_armory_text(sh, font, 440, 260, 151, text, line);
            snprintf(line, sizeof line, "Run speed %d", spec->run_speed);
            sh_armory_text(sh, font, 440, 276, 151, text, line);
            snprintf(line, sizeof line, "Shoulders %d", sh_mounted(sh, 0) + sh_mounted(sh, 1));
            sh_armory_text(sh, font, 440, 292, 151, text, line);
            snprintf(line, sizeof line, "Hips      %d", sh_mounted(sh, 2) + sh_mounted(sh, 3));
            sh_armory_text(sh, font, 440, 308, 151, text, line);
        }
    } else if (tab == SH_WEAPONS) {
        rows = sh_mount_choices(sh, sh->mount);
        current = sh->kit.weapons[sh->mount];
        for (int i = 0; i < 5; ++i) {
            int bay = i == 4 ? 2 : i + 3;
            const ow_spt_control *part = ow_spt_runtime_find_control(&sh->spt, 100 + i);
            uint16_t ink = i == sh->mount ? bright : text;
            if (!sh_mounted(sh, i)) continue;
            if (part && (i == sh->mount || part->id == sh->spt.focus_id))
                sh_armory_highlight(sh, part->hx, part->hy, part->hw, part->hh, ink);
            snprintf(line, sizeof line, "Bay %d  %s", bay, k_mount_names[i]);
            sh_armory_text(sh, font, 440, 242 + i * 36, 155, i == sh->mount ? bright : muted, line);
            sh_armory_text(sh, font, 440, 254 + i * 36, 155, ink,
                           sh_weapon_at(sh, game, i, sh->kit.weapons[i]));
        }
    } else {
        rows = sh->sortie == SH_ROOM ? 2 : limits.wingmen ? 10 : 0;
        current = sh->sortie == SH_ROOM ? sh->kit.gender != 0 : sh->kit.squadmates[sh->mate] + 1;
        sh_armory_text(sh, font, 271, 68, 140, bright, "FIRE TEAM");
        snprintf(line, sizeof line, "Wingmen  %d", limits.wingmen);
        sh_armory_text(sh, font, 271, 93, 140, text, line);
        sh_armory_text(sh, font, 271, 111, 140, text, ow_shell_suit_name(game, suit));
        if (limits.wingmen) {
            sh_armory_text(sh, font, 271, 202, 310, muted, "Select a slot, then a marine.");
        } else {
            sh_armory_text(sh, font, 271, 202, 310, muted, sh->sortie == SH_ROOM ? "Network game" : "Solo deployment");
        }
        snprintf(line, sizeof line, "Pilot    %.20s", sh->kit.profile_name);
        sh_armory_text(sh, font, 280, 272, 305, text, line);
        for (int i = 0; i < limits.wingmen; ++i) {
            const ow_spt_control *slot = ow_spt_runtime_find_control(&sh->spt, 101 + i);
            int sel = sh->mate == i;
            if (!slot) continue;
            if (sel || sh->spt.focus_id == slot->id)
                sh_armory_highlight(sh, slot->hx, slot->hy, slot->hw, slot->hh, sel ? bright : text);
            snprintf(line, sizeof line, "Wing %d   %s", i + 1, sh_mate_name(game, sh->kit.squadmates[i]));
            sh_armory_text(sh, font, slot->hx + 11, slot->hy + 10, 305, sel ? bright : text, line);
        }
    }
    if (sh->spt.focus_id == lb->id && rows)
        sh_armory_highlight(sh, lb->x - 2, lb->y - 2, lb->w + 4, rows * height + 4, muted);
    for (int row = 0; row < rows; ++row) {
        const char *name = tab == SH_ARMOR ? ow_shell_suit_name(game, row + 1)
                         : tab == SH_TEAM && sh->sortie == SH_ROOM ? SH_GENDERS[row]
                         : tab == SH_TEAM ? sh_mate_name(game, row - 1)
                         : sh_weapon_at(sh, game, sh->mount, row);
        int y = lb->y + row * height;
        if (row == current) {
            sh_fb_rect(sh->fb, sh->fb_w, sh->fb_h, lb->x * sh->fb_w / 640, y * sh->fb_h / 480,
                       lb->w * sh->fb_w / 640, height * sh->fb_h / 480, sh_rgb565(22, 60, 48));
        }
        sh_armory_text(sh, font, lb->x + 3, y + (height - 8) / 2, lb->w - 4,
                       row == current ? bright : tab == SH_TEAM || sh_may_have(sh, tab == SH_ARMOR ? SH_SUIT : SH_MOUNT + sh->mount, row)
                       ? text : sh_rgb565(98, 112, 108), name);
    }
    if (!*sh->status_msg)
        sh_armory_text(sh, font, 256, 462, 368, muted, "R  Reset kit     Esc  Back");
}

static void sh_render_spt_overlays(ow_shell *sh, ow_game *game, const uint8_t *font)
{
    const ow_vfs *vfs = (game != NULL) ? ow_game_vfs(game) : NULL;
    uint16_t c_txt  = sh_rgb565(220, 240, 224);
    uint16_t c_hi   = sh_rgb565(255, 228, 88);
    uint16_t c_sub  = sh_rgb565(132, 212, 240);
    uint16_t c_sel  = sh_rgb565(28, 72, 48);
    char line[160];

    if (sh->screen == OW_SHELL_CAMPAIGN) {
        const ow_spt_control *lb = ow_spt_runtime_find_control(&sh->spt, 200);
        if (lb != NULL) {
            int32_t bx = (lb->x * sh->fb_w) / 640;
            int32_t by = (lb->y * sh->fb_h) / 480;
            int32_t bw = lb->w * sh->fb_w / 640;
            int32_t bh = lb->h * sh->fb_h / 480;
            for (uint32_t i = 0; i < OW_CMP_SAVE_SLOTS; ++i) {
                int top = by + i * bh / OW_CMP_SAVE_SLOTS;
                int rh = bh / OW_CMP_SAVE_SLOTS;
                const ow_campaign_save *slot = &sh->slots[i];
                int selected = sh->slot == i;
                int full = sh->slot_status[i] == 1;
                if (selected) sh_fb_rect(sh->fb, sh->fb_w, sh->fb_h, bx, top, bw, rh - 1, c_sel);
                snprintf(line, sizeof line, "%u  %.20s", (unsigned)i + 1u, full ? slot->profile_name :
                         sh->slot_status[i] ? "Unreadable" : "Empty");
                sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, bx + 4, top + 3, line,
                           selected ? c_hi : c_txt, (bw - 8) / 8);
                if (full && rh >= 20) {
                    if (sh_profile_complete(sh, slot)) sh_copy_str(line, sizeof line, "Complete");
                    else snprintf(line, sizeof line, "%02u  %s", (unsigned)slot->current_mission + 1u,
                                  sh_campaign_stem(sh, slot->current_mission));
                    sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, bx + 12, top + rh - 11, line,
                               c_sub, (bw - 16) / 8);
                }
            }
        }
    } else if (sh->screen == OW_SHELL_SKIRMISH) {
        const ow_spt_control *lb = ow_spt_runtime_find_control(&sh->spt, 200);
        if (lb != NULL) {
            int32_t bx = (lb->x * sh->fb_w) / 640;
            int32_t by = (lb->y * sh->fb_h) / 480;
            int32_t bw = ((lb->w > 24 ? lb->w - 24 : 120) * sh->fb_w) / 640;
            int32_t bh = ((lb->h > 0 ? lb->h : 190) * sh->fb_h) / 480;
            int32_t max_rows = (bh > 12) ? ((bh - 8) / 12) : 1;
            uint32_t start = 0u, row;
            if (sh->skirmish_idx >= (uint32_t)max_rows) {
                start = sh->skirmish_idx - (uint32_t)max_rows + 1u;
            }
            for (row = 0u; row < (uint32_t)max_rows && start + row < sh->skirmish_count; row++) {
                uint32_t idx = start + row;
                int sel = (idx == sh->skirmish_idx);
                if (sel) {
                    sh_fb_rect(sh->fb, sh->fb_w, sh->fb_h, bx + 2, by + 3 + (int32_t)row * 12,
                               bw - 4, 11, c_sel);
                }
                snprintf(line, sizeof(line), "%s%s", sel ? ">" : " ", sh->skirmish_maps[idx]);
                sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h,
                           bx + 4, by + 5 + (int32_t)row * 12, line, sel ? c_hi : c_txt, (bw - 8) / 8);
            }
        }
    } else if (sh->screen == OW_SHELL_BRIEFING) {
        const ow_spt_control *lb = ow_spt_runtime_find_control(&sh->spt, 610);
        const ow_spt_control *map_lbl = ow_spt_runtime_find_control(&sh->spt, 2);
        const char *stem = sh_solo_stem(sh);
        if (vfs != NULL && map_lbl != NULL) {
            if (!sh->has_brief_map || ow_vfs_stricmp(sh->brief_map_stem, stem) != 0) {
                char mpath[128];
                ow_pcx_free(&sh->brief_map_img);
                sh->has_brief_map = 0;
                sh_copy_str(sh->brief_map_stem, sizeof(sh->brief_map_stem), stem);
                snprintf(mpath, sizeof(mpath), "misn/%s.pcx", stem);
                if (ow_pcx_load_shell(vfs, sh->spt.screen_ff, mpath, &sh->brief_map_img) == 0 ||
                    ow_pcx_load_shell(vfs, sh->spt.screen_ff, "misn/nomap.pcx", &sh->brief_map_img) == 0) {
                    sh->has_brief_map = 1;
                }
            }
            if (sh->has_brief_map) {
                ow_spt_blit_pcx_scaled(sh->fb, sh->fb_w, sh->fb_h, &sh->brief_map_img,
                                       map_lbl->x, map_lbl->y, 0, 0, 1);
            }
        }
        if (ow_vfs_stricmp(sh->brief_loaded_stem, stem) ||
            (sh->brief_loaded_kind != OW_BRIEF_MISSION && sh->brief_loaded_kind != OW_BRIEF_ACCEPT))
            sh_load_briefing_text(sh, game, stem, OW_BRIEF_MISSION);
        if (lb != NULL) {
            uint16_t tcol = lb->has_text_rgb
                          ? sh_rgb565(lb->text_rgb[0], lb->text_rgb[1], lb->text_rgb[2])
                          : c_txt;
            sh->brief_scroll = sh_render_spt_listbox_text(sh, font, lb, sh->brief_buf,
                                                          sh->brief_scroll, tcol);
        }
    } else if (sh->screen == OW_SHELL_DEBRIEF) {
        const ow_spt_control *lb1 = ow_spt_runtime_find_control(&sh->spt, 610);
        const ow_spt_control *lb2 = ow_spt_runtime_find_control(&sh->spt, 612);
        const ow_sim *sim = (game != NULL) ? ow_game_sim_const(game) : NULL;
        int used = sh_render_spt_listbox_text(sh, font, lb1, sh->brief_buf, sh->brief_scroll, c_txt);
        if (sim && lb2) {
            char report[OW_SH_BRIEF_CAP + 192];
            int other;
            sh_result_text(sh, sim, report, sizeof report);
            other = sh_render_spt_listbox_text(sh, font, lb2, report, sh->brief_scroll, c_hi);
            if (other > used) used = other;
        }
        sh->brief_scroll = used;
    } else if (sh->screen == OW_SHELL_LOADOUT) {
        sh_render_armory(sh, game, font);
    } else if (sh->screen == OW_SHELL_OPTIONS && game != NULL) {
        int32_t tx = (230 * sh->fb_w) / 640;
        snprintf(line, sizeof(line), "VISUAL: %s", ow_visual_mode_name(ow_game_get_visual_mode(game)));
        sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, tx, (182 * sh->fb_h) / 480, line, c_hi, 36);
        snprintf(line, sizeof(line), "AUDIO:  %s (%d%%)",
                 ow_game_is_audio_muted(game) ? "MUTED" : "ON", (int)sh->audio_vol_pct);
        sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, tx, (248 * sh->fb_h) / 480, line, c_txt, 36);
        sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, tx, (316 * sh->fb_h) / 480, "CONTROLS & HUD...", c_sub, 36);
    } else if (sh->screen == OW_SHELL_MP_BROWSER) {
        const ow_spt_control *how = ow_spt_runtime_find_control(&sh->spt, 120);
        const ow_spt_control *who = ow_spt_runtime_find_control(&sh->spt, 121);
        const ow_game_net *net = ow_game_net_of(game);
        /* The original lists DirectPlay's ways to connect here. */
        if (how != NULL && net != NULL) {
            const int x = (how->x + 6) * sh->fb_w / 640, y = (how->y + 6) * sh->fb_h / 480, w = (how->w - 12) * sh->fb_w / 640 / 8;
            sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x, y, "This network, or by address", c_txt, w);
            if (net->lobby_url[0]) sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x, y + 14, net->lobby_url, c_txt, w);
        }
        if (who != NULL && net != NULL)
            sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, (who->x + 6) * sh->fb_w / 640, (who->y + 11) * sh->fb_h / 480,
                       net->callsign, c_txt, (who->w - 12) * sh->fb_w / 640 / 8);
        if (sh->net.told[0] && !sh->status_msg[0])
            sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, 8, sh->fb_h - 14, sh->net.told, c_hi, (sh->fb_w - 16) / 8);
    }

    if (sh->status_msg[0] != '\0') {
        int32_t sy = sh->fb_h - 14;
        if (sy > 0) {
            sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, 8, sy,
                       sh->status_msg, c_hi, (sh->fb_w - 16) / 8);
        }
    }
}

int ow_shell_init(ow_shell **out_shell, struct ow_game *game)
{
    ow_shell *sh;
    if (out_shell == NULL) return -1;
    *out_shell = NULL;

    sh = (ow_shell *)calloc(1u, sizeof(ow_shell));
    if (sh == NULL) return -1;

    ow_spt_runtime_init(&sh->spt);
    sh->spt_loaded_screen     = -1;
    sh->active                = 1;
    sh->screen                = (game == NULL || ow_game_vfs(game) == NULL)
                              ? OW_SHELL_FIRST_RUN_ASSETS : OW_SHELL_IN_GAME;
    sh->options_return_screen = OW_SHELL_MAIN_MENU;
    sh->audio_vol_pct         = 100;
    sh->brief_loaded_kind     = -1;
    sh->upd_enabled           = 1;
    {
        ow_asset_config acfg;
        ow_asset_config_defaults(&acfg);
        if (ow_asset_config_load(&acfg) == OW_ASSET_OK) {
            sh->upd_enabled = acfg.update_check_enabled ? 1 : 0;
        }
    }

    ow_campaign_save_defaults(&sh->save, "Pilot");
    sh->kit = sh->save;

    if (game != NULL) {
        sh_refresh_catalogs(sh, game);
    }

    *out_shell = sh;
    return 0;
}

void ow_shell_shutdown(ow_shell *shell)
{
    if (shell == NULL) return;
    ow_cinema_close(&shell->film);
    ow_spt_runtime_free(&shell->spt);
    ow_pcx_free(&shell->brief_map_img);
    ow_pcx_free(&shell->loadout_suit_img);
    ow_pcx_free(&shell->art);
    free(shell->fb);
    free(shell);
}

int ow_shell_is_active(const ow_shell *shell)
{
    return (shell != NULL && shell->active) ? 1 : 0;
}

ow_shell_screen ow_shell_get_screen(const ow_shell *shell)
{
    return (shell != NULL) ? shell->screen : OW_SHELL_IN_GAME;
}

int ow_shell_get_presentation(const ow_shell *shell, ow_shell_presentation *out)
{
    if (!out) return 0;
    if (!shell || !shell->film.view.frame) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    *out = shell->film.view;
    return 1;
}

void ow_shell_sync_audio(ow_shell *shell, struct ow_audio_ctx *audio)
{
    if (shell && shell->film.view.frame) ow_cinema_sound(&shell->film, audio);
}

int ow_shell_music(const ow_shell *shell)
{
    if (!ow_shell_is_active(shell)) return OW_MUSIC_NOT_YET;
    switch (shell->screen) {
    case OW_SHELL_IN_GAME:
    case OW_SHELL_PAUSE:      return OW_MUSIC_NOT_YET;
    case OW_SHELL_OPTIONS:    /* 0x4B8B47 */
    case OW_SHELL_CONTROLS:   return shell->options_return_screen == OW_SHELL_PAUSE ? OW_MUSIC_NOT_YET : OW_MUSIC_MENU;
    case OW_SHELL_ENLIST:
    case OW_SHELL_MAIN_MENU:  return OW_MUSIC_MENU;     /* 0x4B705D */
    case OW_SHELL_CAMPAIGN:   return OW_MUSIC_MENU;     /* solo.spt wants nothing itself, so the main menu's goes on */
    case OW_SHELL_SKIRMISH:   return OW_MUSIC_MENU;     /* 0x4B873D */
    case OW_SHELL_BRIEFING:   return OW_MUSIC_BRIEFING; /* 0x4BF61C */
    case OW_SHELL_DEBRIEF:    return OW_MUSIC_BRIEFING; /* 0x4C12BE */
    case OW_SHELL_LOADOUT:    return OW_MUSIC_SHIP;     /* 0x4C2E36, 0x4C3BA6 */
    case OW_SHELL_MP_ROOM:
    case OW_SHELL_MP_BROWSER: return OW_MUSIC_SHIP;     /* 0x46BA5C */
    default:                  return OW_MUSIC_SILENCE;
    }
}

int ow_shell_set_save_directory(ow_shell *shell, const char *directory)
{
    if (!shell || shell->screen != OW_SHELL_MAIN_MENU || !directory || !*directory ||
        strlen(directory) >= sizeof shell->save_directory) return -1;
    sh_copy_str(shell->save_directory, sizeof shell->save_directory, directory);
    return 0;
}

void ow_shell_set_screen(ow_shell *shell, ow_shell_screen screen)
{
    if (shell == NULL) return;
    if (screen != OW_SHELL_CINEMATIC) {
        ow_cinema_close(&shell->film);
        shell->cue_resume = NULL;
    }
    shell->screen            = screen;
    shell->btn_count         = 0u;
    if (screen == OW_SHELL_MAIN_MENU) {
        shell->sortie = SH_DIRECT;
        shell->deployed[0] = 0;
    }
    shell->selected_idx      = screen == OW_SHELL_SKIRMISH ? 1 : 0;
    shell->item_count        = sh_screen_item_count(shell);
    shell->typing_asset_path = 0;
    shell->spt_loaded_screen = -1;
    if (screen != OW_SHELL_IN_GAME) {
        shell->chat_open       = 0;
        shell->scoreboard_open = 0;
    }
}

int ow_shell_writes(const ow_shell *shell)
{
    if (!ow_shell_is_active(shell)) return 0;
    if (shell->screen == OW_SHELL_IN_GAME) return shell->chat_open ? 2 : 0;
    if (shell->screen == OW_SHELL_ENLIST) return shell->name_selected ? 2 : 1;
    if (shell->screen == OW_SHELL_MP_ROOM || shell->screen == OW_SHELL_MP_BROWSER) return shell->net.typing ? 2 : 0;
    return shell->typing_asset_path ? 2 : 0;
}

/* What he writes goes to the end of a text, and Backspace takes its last letter away. */
static int sh_write(char *text, size_t cap, const ow_shell_event *ev)
{
    const size_t n = strlen(text);
    if (ev->type == OW_SHELL_EVT_KEY_DOWN && ev->dik_code == OW_DIK_BACK) {
        if (n > 0u) text[n - 1u] = '\0';
        return 1;
    }
    if (ev->type != OW_SHELL_EVT_TEXT_INPUT) return 0;
    if (ev->ch >= ' ' && ev->ch <= '~' && n + 1u < cap) {
        text[n]      = ev->ch;
        text[n + 1u] = '\0';
    }
    return 1;
}

/* A key that writes something, which comes by itself */
static int sh_is_letter(uint8_t dik)
{
    return (dik >= OW_DIK_1 && dik <= OW_DIK_EQUALS) || (dik >= OW_DIK_Q && dik <= OW_DIK_RBRACKET) ||
           (dik >= OW_DIK_A && dik <= OW_DIK_GRAVE) || (dik >= OW_DIK_BACKSLASH && dik <= OW_DIK_SLASH) || dik == OW_DIK_SPACE;
}

static void sh_back(ow_shell *sh, ow_game *game)
{
    switch (sh->screen) {
    case OW_SHELL_ENLIST:     sh_open_solo(sh, game); return;
    case OW_SHELL_BRIEFING:   sh_execute_item(sh, game, 2, 1); return;
    case OW_SHELL_LOADOUT:    sh_execute_item(sh, game, SH_BACK, 1); return;
    case OW_SHELL_PAUSE:      ow_shell_set_screen(sh, OW_SHELL_IN_GAME); return;
    case OW_SHELL_OPTIONS:    ow_shell_set_screen(sh, sh->options_return_screen); return;
    case OW_SHELL_CONTROLS:   ow_shell_set_screen(sh, OW_SHELL_OPTIONS); return;
    case OW_SHELL_MAIN_MENU:
    case OW_SHELL_FIRST_RUN_ASSETS: return;
    default: ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU); return;
    }
}

/* Match the rows drawn in the two retail list boxes, also when scaled. */
static int sh_pick_row(ow_shell *sh, int x, int y, int fw, int fh)
{
    const ow_spt_control *lb = ow_spt_runtime_find_control(&sh->spt, 200);
    int top, height, row;
    if (!lb || lb->h <= 0 || x < 0 || y < 0) return 0;
    top = lb->y * fh / 480;
    height = lb->h * fh / 480;
    if (height <= 0 || y < top || y >= top + height) return 0;
    if (sh->screen == OW_SHELL_CAMPAIGN) {
        row = (y - top) * OW_CMP_SAVE_SLOTS / height;
        sh_select_slot(sh, (uint32_t)row);
    } else if (sh->screen == OW_SHELL_SKIRMISH) {
        int rows = height > 12 ? (height - 8) / 12 : 1;
        int first = sh->skirmish_idx >= (uint32_t)rows ? (int)sh->skirmish_idx - rows + 1 : 0;
        if (x >= (lb->x + lb->w - 24) * fw / 640) return 0;
        row = (y - top - 3) / 12;
        if (row >= rows || first + row >= (int)sh->skirmish_count) return 1;
        sh->skirmish_idx = (uint32_t)(first + row);
    } else return 0;
    sh->spt.focus_id = 100;
    sh->spt.pressed_id = -1;
    return 1;
}

static int sh_edit_pilot(ow_shell *sh, const ow_shell_event *ev)
{
    const int erase = ev->type == OW_SHELL_EVT_KEY_DOWN && ev->dik_code == OW_DIK_BACK;
    if (!erase && ev->type != OW_SHELL_EVT_TEXT_INPUT) return sh_is_letter(ev->dik_code);
    if (sh->name_selected) sh->new_name[0] = 0;
    sh->name_selected = sh->confirm_replace = 0;
    sh->status_msg[0] = 0;
    if (erase || sh->new_name[0] || ev->ch != ' ') (void)sh_write(sh->new_name, sizeof sh->new_name, ev);
    sh->selected_idx = 0;
    return 1;
}

/* Which of the buttons that have been drawn is under the pointer, or NULL */
static const ow_sh_button *sh_button_at(const ow_shell *sh, int32_t x, int32_t y)
{
    uint32_t i;
    for (i = 0u; i < sh->btn_count; i++) {
        const ow_sh_button *b = &sh->buttons[i];
        if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h) return b;
    }
    return NULL;
}

static int sh_room_event(ow_shell *sh, ow_game *game, const ow_shell_event *ev)
{
    static const uint8_t PAD[4] = {OW_DIK_RETURN, OW_DIK_ESCAPE, OW_DIK_UP, OW_DIK_DOWN};
    const ow_sh_button *b;
    switch (ev->type) {
    case OW_SHELL_EVT_MOUSE_MOVE:
    case OW_SHELL_EVT_MOUSE_DOWN:
        sh->mouse_x = ev->x;
        sh->mouse_y = ev->y;
        b = sh_button_at(sh, ev->x, ev->y);
        if (b == NULL) break;
        if (ev->type == OW_SHELL_EVT_MOUSE_MOVE) {
            if (!sh->net.typing) sh->net.focus = b->action_id;
        } else if (ev->button == 0) { /* at the left end is the arrow back */
            sh_push_ui_click_sfx(game);
            sh_net_wish(sh, game, ow_room_menu_press(&sh->net, game, b->action_id, ev->x < b->x + b->w / 4 ? -1 : 1));
        }
        break;
    case OW_SHELL_EVT_MOUSE_WHEEL:
        sh_net_wish(sh, game, ow_room_menu_key(&sh->net, game, ev->wheel_y > 0 ? OW_DIK_PRIOR : OW_DIK_NEXT));
        break;
    case OW_SHELL_EVT_TEXT_INPUT:
        ow_room_menu_write(&sh->net, ev->ch);
        break;
    case OW_SHELL_EVT_KEY_DOWN:
        if (ev->dik_code == OW_DIK_RETURN || ev->dik_code == OW_DIK_NUMPADENTER) sh_push_ui_click_sfx(game);
        sh_net_wish(sh, game, ow_room_menu_key(&sh->net, game, ev->dik_code));
        break;
    case OW_SHELL_EVT_GAMEPAD_BTN:
        if (ev->button >= 0 && ev->button < 4) sh_net_wish(sh, game, ow_room_menu_key(&sh->net, game, PAD[ev->button]));
        break;
    default: break;
    }
    return 1;
}

int ow_shell_handle_event(ow_shell *shell, struct ow_game *game,
                          const ow_shell_event *ev)
{
    int32_t cnt;

    if (shell == NULL || ev == NULL || !shell->active) {
        return 0;
    }

    /* Handle IN_GAME shell hotkeys, as in the original: ESC -> Pause, N -> Scoreboard, T and Y -> talk */
    if (shell->screen == OW_SHELL_IN_GAME) {
        if (shell->chat_open) {
            if (sh_write(shell->chat_draft, sizeof shell->chat_draft, ev)) return 1;
            if (ev->type != OW_SHELL_EVT_KEY_DOWN) return 0;
            if (ev->dik_code == OW_DIK_ESCAPE) shell->chat_open = 0;
            if (ev->dik_code == OW_DIK_RETURN || ev->dik_code == OW_DIK_NUMPADENTER) {
                /* In a network game he hears himself when the host has passed it on. */
                if (game == NULL || ow_net_session_say(ow_game_net_session(game), shell->chat_draft,
                                                       shell->chat_to_team) == OW_NET_ERR_STATE)
                    ow_shell_push_chat(shell, shell->save.profile_name, shell->chat_draft, 0);
                shell->chat_open = 0;
            }
            return 1;
        }
        if (ev->type != OW_SHELL_EVT_KEY_DOWN) return 0;
        if (ev->dik_code == OW_DIK_ESCAPE) {
            const ow_sim *sim = game ? ow_game_sim_const(game) : NULL;
            if (!sim || !sim->loaded || sim->ended == OW_MISSION_RUNNING)
                ow_shell_set_screen(shell, OW_SHELL_PAUSE);
            return 1;
        }
        if (ev->dik_code == OW_DIK_N) {
            shell->scoreboard_open = !shell->scoreboard_open;
            return 1;
        }
        if (ev->dik_code == OW_DIK_T || ev->dik_code == OW_DIK_Y) {
            shell->chat_open     = 1;
            shell->chat_to_team  = ev->dik_code == OW_DIK_Y;
            shell->chat_draft[0] = '\0';
            return 1;
        }
        return 0;
    }

    /* Non-gameplay menu screens consume all input */
    if (shell->screen == OW_SHELL_CINEMATIC) {
        if ((ev->type == OW_SHELL_EVT_KEY_DOWN &&
             (ev->dik_code == OW_DIK_ESCAPE || ev->dik_code == OW_DIK_SPACE ||
              ev->dik_code == OW_DIK_RETURN || ev->dik_code == OW_DIK_NUMPADENTER)) ||
            (ev->type == OW_SHELL_EVT_MOUSE_DOWN && ev->button == 0) ||
            (ev->type == OW_SHELL_EVT_GAMEPAD_BTN && (ev->button == 0 || ev->button == 1)))
            sh_next_cue(shell, game);
        return 1;
    }
    if (shell->screen == OW_SHELL_DEBRIEF && ev->type == OW_SHELL_EVT_KEY_DOWN &&
        ev->dik_code == OW_DIK_F2 &&
        (shell->sortie == SH_CAMPAIGN || shell->sortie == SH_EXERCISE)) {
        sh_play_cues(shell, game, OW_CMP_BEFORE_PLAY, OW_CMP_BEFORE_PLAY, sh_deploy);
        return 1;
    }
    if (shell->film.view.frame &&
        ((ev->type == OW_SHELL_EVT_KEY_DOWN && ev->dik_code == OW_DIK_R) ||
         (ev->type == OW_SHELL_EVT_MOUSE_DOWN && ev->button == 0 &&
          ev->x >= shell->face_x && ev->x < shell->face_x + shell->face_w &&
          ev->y >= shell->face_y && ev->y < shell->face_y + shell->face_h))) {
        sh_portrait(shell, game);
        return 1;
    }
    if (shell->screen == OW_SHELL_ENLIST &&
        (ev->type == OW_SHELL_EVT_KEY_DOWN || ev->type == OW_SHELL_EVT_TEXT_INPUT) &&
        sh_edit_pilot(shell, ev)) return 1;
    if (sh_sync_spt_screen(shell, game)) {
        int32_t fw = (shell->fb_w > 0) ? shell->fb_w : 640;
        int32_t fh = (shell->fb_h > 0) ? shell->fb_h : 480;

        if (ev->type == OW_SHELL_EVT_MOUSE_MOVE) {
            int32_t x640 = (ev->x * 640) / fw;
            int32_t y480 = (ev->y * 480) / fh;
            int32_t hid  = ow_spt_runtime_hit_test(&shell->spt, x640, y480);
            shell->mouse_x     = ev->x;
            shell->mouse_y     = ev->y;
            shell->spt.hover_id = hid;
            if (hid >= 0) {
                shell->spt.focus_id = hid;
            }
            return 1;
        }
        if (ev->type == OW_SHELL_EVT_MOUSE_DOWN && ev->button == 0) {
            int32_t x640 = (ev->x * 640) / fw;
            int32_t y480 = (ev->y * 480) / fh;
            int32_t hid  = ow_spt_runtime_hit_test(&shell->spt, x640, y480);
            shell->mouse_x = ev->x;
            shell->mouse_y = ev->y;
            if (hid >= 0) {
                shell->spt.focus_id   = hid;
                shell->spt.pressed_id = hid;
                if (shell->screen == OW_SHELL_LOADOUT && hid == sh_armory_list(shell)) {
                    sh_pick_equipment(shell, y480);
                    return 1;
                }
                if (hid == 200 && sh_pick_row(shell, ev->x, ev->y, fw, fh)) return 1;
                sh_execute_spt_control(shell, game, hid, 1);
            }
            return 1;
        }
        if (ev->type == OW_SHELL_EVT_MOUSE_UP) {
            shell->spt.pressed_id = -1;
            return 1;
        }
        if (ev->type == OW_SHELL_EVT_MOUSE_WHEEL) {
            if (shell->screen == OW_SHELL_CAMPAIGN) {
                sh_cycle_slot(shell, ev->wheel_y < 0 ? 1 : -1);
            } else if ((shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF)) {
                shell->brief_scroll -= ev->wheel_y * 2;
                if (shell->brief_scroll < 0) shell->brief_scroll = 0;
            } else {
                (void)ow_spt_runtime_move_focus(&shell->spt,
                                                ev->wheel_y < 0 ? OW_SPT_NAV_BELOW : OW_SPT_NAV_ABOVE);
            }
            return 1;
        }
        if (ev->type == OW_SHELL_EVT_GAMEPAD_BTN) {
            if (ev->button == 0 && shell->spt.focus_id >= 0) {
                sh_execute_spt_control(shell, game, shell->spt.focus_id, 1);
            } else if (ev->button == 1 && shell->screen != OW_SHELL_MAIN_MENU) {
                sh_back(shell, game);
                (void)sh_sync_spt_screen(shell, game);
            } else if (ev->button == 2) {
                (void)ow_spt_runtime_move_focus(&shell->spt, OW_SPT_NAV_ABOVE);
            } else if (ev->button == 3) {
                (void)ow_spt_runtime_move_focus(&shell->spt, OW_SPT_NAV_BELOW);
            }
            return 1;
        }
        if (ev->type == OW_SHELL_EVT_KEY_DOWN) {
            const ow_spt_control *fc = ow_spt_runtime_find_control(&shell->spt, shell->spt.focus_id);
            if (ev->dik_code == OW_DIK_ESCAPE) {
                sh_back(shell, game);
                (void)sh_sync_spt_screen(shell, game);
                return 1;
            }
            if (shell->screen == OW_SHELL_LOADOUT && ev->dik_code == OW_DIK_R) {
                sh_armory_action(shell, game, 4, 1);
                return 1;
            }
            if (shell->screen == OW_SHELL_CAMPAIGN &&
                (ev->dik_code == OW_DIK_LEFT || ev->dik_code == OW_DIK_RIGHT)) {
                sh_cycle_slot(shell, ev->dik_code == OW_DIK_LEFT ? -1 : 1);
                return 1;
            }
            if (ev->dik_code == OW_DIK_UP || ev->dik_code == OW_DIK_W) {
                (void)ow_spt_runtime_move_focus(&shell->spt, OW_SPT_NAV_ABOVE);
                return 1;
            }
            if (ev->dik_code == OW_DIK_DOWN || ev->dik_code == OW_DIK_S) {
                (void)ow_spt_runtime_move_focus(&shell->spt, OW_SPT_NAV_BELOW);
                return 1;
            }
            if (ev->dik_code == OW_DIK_TAB) {
                (void)ow_spt_runtime_move_focus(&shell->spt, OW_SPT_NAV_NEXT);
                return 1;
            }
            if (ev->dik_code == OW_DIK_LEFT || ev->dik_code == OW_DIK_A) {
                if (fc != NULL && fc->nav_left >= 0) {
                    (void)ow_spt_runtime_move_focus(&shell->spt, OW_SPT_NAV_LEFT);
                } else if (fc != NULL && strcmp(fc->kind, "LISTBOX") == 0) {
                    sh_execute_spt_control(shell, game, fc->id, -1);
                } else if ((shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF) && shell->brief_scroll > 0) {
                    shell->brief_scroll--;
                }
                return 1;
            }
            if (ev->dik_code == OW_DIK_RIGHT || ev->dik_code == OW_DIK_D) {
                if (fc != NULL && fc->nav_right >= 0) {
                    (void)ow_spt_runtime_move_focus(&shell->spt, OW_SPT_NAV_RIGHT);
                } else if (fc != NULL && strcmp(fc->kind, "LISTBOX") == 0) {
                    sh_execute_spt_control(shell, game, fc->id, 1);
                } else if ((shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF) && shell->brief_scroll < 512) {
                    shell->brief_scroll++;
                }
                return 1;
            }
            if (ev->dik_code == OW_DIK_PRIOR && shell->brief_scroll > 0) {
                shell->brief_scroll -= 3;
                if (shell->brief_scroll < 0) shell->brief_scroll = 0;
                return 1;
            }
            if (ev->dik_code == OW_DIK_NEXT && shell->brief_scroll < 512) {
                shell->brief_scroll += 3;
                return 1;
            }
            if (ev->dik_code == OW_DIK_RETURN || ev->dik_code == OW_DIK_NUMPADENTER ||
                ev->dik_code == OW_DIK_SPACE) {
                if (shell->spt.focus_id >= 0) {
                    sh_execute_spt_control(shell, game, shell->spt.focus_id, 1);
                }
                return 1;
            }
            if (ev->dik_code >= OW_DIK_1 && ev->dik_code <= OW_DIK_6) {
                int32_t target_ord = (int32_t)(ev->dik_code - OW_DIK_1);
                int32_t seen = 0;
                uint32_t ci;
                for (ci = 0u; ci < shell->spt.screen.control_count; ci++) {
                    const ow_spt_control *c = &shell->spt.screen.controls[ci];
                    if (ow_spt_runtime_is_focusable(c) &&
                        (strcmp(c->kind, "BUTTON") == 0 || strcmp(c->kind, "TOGGLE") == 0)) {
                        if (seen == target_ord) {
                            shell->spt.focus_id = c->id;
                            sh_execute_spt_control(shell, game, c->id, 1);
                            break;
                        }
                        seen++;
                    }
                }
                return 1;
            }
        }
        return 1;
    }

    if (shell->screen == OW_SHELL_MP_BROWSER || shell->screen == OW_SHELL_MP_ROOM) return sh_room_event(shell, game, ev);

    cnt = sh_screen_item_count(shell);
    shell->item_count = cnt;

    if (ev->type == OW_SHELL_EVT_MOUSE_MOVE) {
        uint32_t i;
        shell->mouse_x = ev->x;
        shell->mouse_y = ev->y;
        for (i = 0u; i < shell->btn_count; i++) {
            const ow_sh_button *b = &shell->buttons[i];
            if (ev->x >= b->x && ev->x < b->x + b->w &&
                ev->y >= b->y && ev->y < b->y + b->h) {
                shell->selected_idx = b->action_id;
                break;
            }
        }
        return 1;
    }

    if (ev->type == OW_SHELL_EVT_MOUSE_DOWN && ev->button == 0) {
        uint32_t i;
        shell->mouse_x = ev->x;
        shell->mouse_y = ev->y;
        for (i = 0u; i < shell->btn_count; i++) {
            const ow_sh_button *b = &shell->buttons[i];
            if (ev->x >= b->x && ev->x < b->x + b->w &&
                ev->y >= b->y && ev->y < b->y + b->h) {
                shell->selected_idx = b->action_id;
                sh_execute_item(shell, game, b->action_id, /* at the left end is an arrow back */
                                sh_item_is_selector(shell->screen, b->action_id) && ev->x < b->x + b->w / 4 ? -1 : 1);
                return 1;
            }
        }
        return 1;
    }

    if (ev->type == OW_SHELL_EVT_MOUSE_WHEEL) {
        if ((shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF)) {
            shell->brief_scroll -= ev->wheel_y * 2;
            if (shell->brief_scroll < 0) shell->brief_scroll = 0;
        } else if (cnt > 0) {
            shell->selected_idx = (shell->selected_idx + (ev->wheel_y < 0 ? 1 : cnt - 1)) % cnt;
        }
        return 1;
    }

    if (ev->type == OW_SHELL_EVT_GAMEPAD_BTN) {
        if (ev->button == 0) sh_execute_item(shell, game, shell->selected_idx, 1);
        else if (ev->button == 1) sh_back(shell, game);
        else if (ev->button == 2 && cnt > 0) shell->selected_idx = (shell->selected_idx + cnt - 1) % cnt;
        else if (ev->button == 3 && cnt > 0) shell->selected_idx = (shell->selected_idx + 1) % cnt;
        return 1;
    }

    if (shell->typing_asset_path && sh_write(shell->asset_path_buf, sizeof shell->asset_path_buf, ev)) return 1;

    if (ev->type == OW_SHELL_EVT_KEY_DOWN) {
        if (shell->typing_asset_path) {
            if (ev->dik_code == OW_DIK_ESCAPE) {
                shell->typing_asset_path = 0;
                return 1;
            }
            if (ev->dik_code == OW_DIK_RETURN || ev->dik_code == OW_DIK_NUMPADENTER) {
                shell->typing_asset_path = 0;
                if (shell->asset_path_buf[0] != '\0') {
                    (void)sh_apply_asset_source(shell, game, shell->asset_path_buf);
                }
                return 1;
            }
            return 1;
        }

        if (ev->dik_code == OW_DIK_ESCAPE) {
            sh_back(shell, game);
            return 1;
        }
        if (ev->dik_code == OW_DIK_UP || ev->dik_code == OW_DIK_W) {
            if (cnt > 0) {
                shell->selected_idx = (shell->selected_idx + cnt - 1) % cnt;
            }
            return 1;
        }
        if (ev->dik_code == OW_DIK_DOWN || ev->dik_code == OW_DIK_S) {
            if (cnt > 0) {
                shell->selected_idx = (shell->selected_idx + 1) % cnt;
            }
            return 1;
        }
        if (ev->dik_code == OW_DIK_PRIOR) {
            if ((shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF) && shell->brief_scroll > 0) {
                shell->brief_scroll -= 3;
                if (shell->brief_scroll < 0) shell->brief_scroll = 0;
            }
            return 1;
        }
        if (ev->dik_code == OW_DIK_NEXT) {
            if ((shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF) && shell->brief_scroll < 512) {
                shell->brief_scroll += 3;
            }
            return 1;
        }
        if (ev->dik_code == OW_DIK_LEFT || ev->dik_code == OW_DIK_A) {
            if (sh_item_is_selector(shell->screen, shell->selected_idx)) {
                sh_execute_item(shell, game, shell->selected_idx, -1);
            } else if ((shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF) && shell->brief_scroll > 0) {
                shell->brief_scroll--;
            }
            return 1;
        }
        if (ev->dik_code == OW_DIK_RIGHT || ev->dik_code == OW_DIK_D) {
            if (sh_item_is_selector(shell->screen, shell->selected_idx)) {
                sh_execute_item(shell, game, shell->selected_idx, 1);
            } else if ((shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF) && shell->brief_scroll < 512) {
                shell->brief_scroll++;
            }
            return 1;
        }
        if (ev->dik_code == OW_DIK_RETURN || ev->dik_code == OW_DIK_NUMPADENTER ||
            ev->dik_code == OW_DIK_SPACE) {
            sh_execute_item(shell, game, shell->selected_idx, 1);
            return 1;
        }
        if (ev->dik_code >= OW_DIK_1 && ev->dik_code <= OW_DIK_6) {
            int32_t num = (int32_t)(ev->dik_code - OW_DIK_1);
            if (num < cnt) {
                shell->selected_idx = num;
                sh_execute_item(shell, game, num, 1);
            }
            return 1;
        }
    }

    return 1;
}

int ow_shell_step(ow_shell *shell, struct ow_game *game, uint32_t dt_ms)
{
    if (shell == NULL) return 0;
    shell->clock_ms += (uint64_t)dt_ms;
    if (shell->film.view.frame) {
        int playing = ow_cinema_step(&shell->film, dt_ms);
        if (shell->screen == OW_SHELL_CINEMATIC) {
            if (playing <= 0) sh_next_cue(shell, game);
            return 0;
        }
        if (playing < 0) ow_cinema_close(&shell->film);
    }
    if (shell->screen != OW_SHELL_IN_GAME && sh_sync_spt_screen(shell, game)) {
        ow_spt_runtime_step(&shell->spt, dt_ms);
    }

    if (shell->has_pending_picked_path && game != NULL) {
        char path_copy[OW_PHASE3_PATH_CAP];
        sh_copy_str(path_copy, sizeof(path_copy), shell->pending_picked_path);
        shell->has_pending_picked_path = 0;
        (void)sh_apply_asset_source(shell, game, path_copy);
    }

    /* Non-blocking poll of background GitHub Release updater snapshot */
    if (game != NULL && ow_game_updater(game) != NULL) {
        ow_updater *u = ow_game_updater(game);
        ow_update_ui_state prev_st = shell->upd_snap.state;
        ow_updater_get_snapshot(u, &shell->upd_snap);
        shell->upd_enabled = ow_updater_is_enabled(u);
        if (shell->upd_snap.state != prev_st) {
            if (shell->upd_snap.state == OW_UPD_STATE_INSTALLED_RESTART ||
                shell->upd_snap.state == OW_UPD_STATE_MANUAL_REQUIRED ||
                shell->upd_snap.state == OW_UPD_STATE_ERROR) {
                sh_copy_str(shell->status_msg, sizeof(shell->status_msg), shell->upd_snap.status_text);
            }
            if (shell->screen == OW_SHELL_MAIN_MENU) {
                int32_t new_cnt = sh_screen_item_count(shell);
                shell->item_count = new_cnt;
                if (shell->selected_idx >= new_cnt && new_cnt > 0) {
                    shell->selected_idx = 0;
                }
            }
        }
    }

    if (game != NULL) {
        sh_net_wish(shell, game, ow_room_menu_step(&shell->net, game));
        sh_hear(shell, game);
    }

    /* A network game goes back to its room by itself. */
    if (shell->screen == OW_SHELL_IN_GAME && game != NULL && shell->sortie != SH_ROOM) {
        const ow_sim *sim = ow_game_sim_const(game);
        if (sim != NULL && sim->loaded && sim->ended != OW_MISSION_RUNNING) {
            const unsigned stage = sim->ended == OW_MISSION_VICTORY ? OW_CMP_WIN : OW_CMP_LOSS;
            if (!shell->result_seen) sh_record_result(shell, game, sim);
            sh_play_cues(shell, game, stage, stage, sh_show_result);
        }
    }
    return 0;
}

/* Keep the menu readable when the output gets larger. Integer scaling
 * preserves the original glyphs. Use a half step for 720p, where a
 * full doubling would leave fewer than 480 logical lines. */
static void sh_menu_size(int *w, int *h)
{
    int twice = *w / 320;
    if (twice > *h / 240) twice = *h / 240;
    if (twice >= 4) twice &= ~1;
    if (twice >= 2) {
        *w = (*w * 2 + twice / 2) / twice;
        *h = (*h * 2 + twice / 2) / twice;
    } else if (*w * 3 > *h * 4) {
        *w = (*w * 480 + *h / 2) / *h;
        *h = 480;
    } else {
        *h = (*h * 640 + *w / 2) / *w;
        *w = 640;
    }
    if (*w > 8192) *w = 8192;
    if (*h > 8192) *h = 8192;
}

/* The movie layer and pointer events use output pixels. Convert both
 * edges, so neighbouring controls share exactly the same boundary. */
static void sh_screen_rect(const ow_shell *sh, int fw, int fh, int *x, int *y, int *w, int *h)
{
    int right = ((*x + *w) * fw + sh->fb_w / 2) / sh->fb_w;
    int bottom = ((*y + *h) * fh + sh->fb_h / 2) / sh->fb_h;
    *x = (*x * fw + sh->fb_w / 2) / sh->fb_w;
    *y = (*y * fh + sh->fb_h / 2) / sh->fb_h;
    *w = right - *x;
    *h = bottom - *y;
}

/* The Enhanced menu uses the player's own background and suit portraits.
 * Load the PCX named by the script without replacing the active controls
 * or advancing the Classic menu animation. A missing image falls back to
 * the text layout. */
static const ow_pcx_image *sh_menu_art(ow_shell *sh, const ow_game *game, int id)
{
    const ow_vfs *vfs = ow_game_vfs(game);
    const char *script = id ? "shelldb/armor.spt" : "shelldb/main.spt";
    const char *archive = id ? "shelldb/armor.ff" : "shelldb/main.ff";
    ow_ff_vfs_archive *ff = NULL;
    ow_spt_screen *spt;
    char key[128];
    if (!vfs) return NULL;
    snprintf(key, sizeof key, "%s/%d", script, id);
    if (sh->art_vfs != vfs || strcmp(sh->art_key, key) != 0) {
        spt = (ow_spt_screen *)calloc(1, sizeof *spt);
        if (!spt) return NULL;
        ow_pcx_free(&sh->art);
        sh->art_vfs = vfs;
        sh_copy_str(sh->art_key, sizeof sh->art_key, key);
        if (!ow_spt_load_vfs(vfs, script, spt)) {
            const char *path = id ? NULL : spt->background;
            for (uint32_t i = 0; id && i < spt->control_count; ++i) {
                if (spt->controls[i].id == id) {
                    path = spt->controls[i].pic_file;
                    break;
                }
            }
            if (path && *path) {
                (void)ow_ff_vfs_open(vfs, archive, &ff);
                (void)ow_pcx_load_shell(vfs, ff, path, &sh->art);
                if (ff) ow_ff_vfs_close(ff);
            }
        }
        free(spt);
    }
    return sh->art.rgb24 ? &sh->art : NULL;
}

/* Keep the 8x8 game font, including its fallback glyphs. */
static void sh_display_text(ow_shell *sh, const uint8_t *font, int x, int y,
                            const char *s, uint16_t colour, int scale)
{
    for (; *s; ++s, x += scale * 8) {
        uint16_t glyph[64] = {0};
        sh_fb_char(font, glyph, 8, 8, 0, 0, (unsigned char)*s, colour);
        for (int j = 0; j < 8; ++j)
            for (int i = 0; i < 8; ++i)
                if (glyph[j * 8 + i])
                    sh_fb_rect(sh->fb, sh->fb_w, sh->fb_h, x + scale * i, y + scale * j, scale, scale, colour);
    }
}

static int sh_hangar(ow_shell *sh, const ow_game *game, const uint8_t *font)
{
    static const char *const choices[] = {
        "SOLO CAMPAIGN", "SINGLE MISSION", "MULTIPLAYER", "ARMORY", "OPTIONS", "EXIT TO DESKTOP"
    };
    const ow_pcx_image *bg = sh_menu_art(sh, game, 0);
    const int w = sh->fb_w, h = sh->fb_h;
    const int width = w < 760 ? 294 : 346;
    const int left = w < 760 ? 24 : (w - width - 380) / 2 + 12;
    const int top = (h - 420) / 2;
    const int right = left + width;
    const int title_scale = width >= 320 ? 4 : 3;
    const uint16_t light = sh_rgb565(214, 240, 226), aqua = sh_rgb565(104, 232, 191);
    const uint16_t gold = sh_rgb565(255, 211, 107), quiet = sh_rgb565(146, 178, 182);
    uint16_t *fb = sh->fb;
    char line[96];
    if (!bg || bg->width != 640 || bg->height != 480 || w < 640 || h < 480) return 0;
    sh_fb_rect(fb, w, h, 0, 0, w, h, sh_rgb565(7, 16, 22));
    /* Only the hangar side of main2.pcx. The left strip contains baked
     * Classic buttons that would be misleading in this layout. */
    {
        int dh = h > 560 ? 560 : h, dw = 420 * dh / 480;
        int x0 = right + 24, y0 = (h - dh) / 2;
        if (x0 + dw > w) x0 = w - dw;
        if (x0 < right - 64) x0 = right - 64;
        for (int y = 0; y < dh; ++y) {
            const uint8_t *row = bg->rgb24 + (size_t)(y * 480 / dh) * 640 * 3u;
            for (int x = 0; x < dw && x0 + x < w; ++x) {
                const uint8_t *p = row + (220 + x * 420 / dw) * 3;
                int a = x < 80 ? x : 80;
                if (dw - x < a) a = dw - x;
                uint8_t r = (uint8_t)((p[0] * a + 7 * (80 - a)) / 80);
                uint8_t g = (uint8_t)((p[1] * a + 16 * (80 - a)) / 80);
                uint8_t b = (uint8_t)((p[2] * a + 22 * (80 - a)) / 80);
                uint16_t rgb = sh_rgb565(r, g, b);
                fb[(size_t)(y0 + y) * (size_t)w + (size_t)(x0 + x)] = rgb ? rgb : 1;
            }
        }
    }
    sh_display_text(sh, font, left, top + 8, "OPEN", aqua, title_scale);
    sh_display_text(sh, font, left + 32 * title_scale, top + 8, "OUTWARS", light, title_scale);
    sh_fb_rect(fb, w, h, left, top + 54, width, 1, sh_rgb565(40, 88, 81));
    sh_fb_rect(fb, w, h, left, top + 54, 38, 2, gold);
    snprintf(line, sizeof line, "CALLSIGN %.16s", sh->save.profile_name);
    sh_fb_text(font, fb, w, h, left, top + 70, line, quiet, 25);
    snprintf(line, sizeof line, "v%.10s", ow_updater_current_version());
    sh_fb_text(font, fb, w, h, right - (int)strlen(line) * 8, top + 70, line, quiet, 11);
    for (int i = 0; i < 6; ++i) {
        int y = top + 100 + i * 44;
        int active = i == sh->selected_idx;
        uint16_t fill = active ? sh_rgb565(27, 74, 65) : sh_rgb565(12, 28, 32);
        sh_button_bounds(sh, left, y, width, 38, i, choices[i]);
        sh_fb_rect(fb, w, h, left, y, width, 38, fill);
        sh_fb_rect(fb, w, h, left, y, active ? 4 : 1, 38, active ? gold : sh_rgb565(38, 80, 73));
        sh_display_text(sh, font, left + 20, y + 11, choices[i], active ? gold : light, 2);
        if (active) sh_display_text(sh, font, right - 30, y + 11, ">", gold, 2);
    }
    sh_fb_text(font, fb, w, h, left, top + 384, "ARROWS   Navigate     ENTER   Select", quiet, width / 8);
    if (sh->status_msg[0])
        sh_fb_text(font, fb, w, h, left, top + 408, sh->status_msg, gold, (w - left - 12) / 8);
    return 1;
}

static void sh_draw_rooms(ow_shell *sh, ow_game *game, const uint8_t *font, int left, int top, char foot[80])
{
    const uint16_t inks[] = {sh_rgb565(212, 238, 224), sh_rgb565(116, 255, 186), sh_rgb565(140, 200, 226), sh_rgb565(255, 214, 96),
                             sh_rgb565(120, 176, 255), sh_rgb565(255, 124, 108), sh_rgb565(104, 124, 122)};
    const uint16_t dark = sh_rgb565(8, 14, 18), edge = sh_rgb565(22, 54, 48), light = sh_rgb565(76, 188, 148);
    ow_menu_page *page = (ow_menu_page *)malloc(sizeof *page);
    int i;
    if (page == NULL) return;
    ow_room_menu_shows(&sh->net, game, page);
    sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, left + 14, top + 12, page->title, inks[OW_INK_TITLE], 72);
    for (i = 0; i < page->count; i++) {
        const ow_menu_item *it = &page->item[i];
        const int x = left + it->x, y = top + it->y, here = it->id != 0u && it->id == sh->net.focus;
        const uint16_t ink = here ? inks[OW_INK_WARN] : inks[it->ink];
        if (it->id != 0u) sh_button_bounds(sh, x, y, it->w, it->h, it->id, it->text);
        if (it->look == OW_MENU_BOX) {
            sh_fb_bevel(sh->fb, sh->fb_w, sh->fb_h, x, y, it->w, it->h, dark, edge, light);
        } else if (it->look == OW_MENU_BUTTON) {
            const int n = (int)strlen(it->text) * 8;
            sh_fb_bevel(sh->fb, sh->fb_w, sh->fb_h, x, y, it->w, it->h, here ? sh_rgb565(26, 68, 52) : sh_rgb565(14, 24, 30),
                        here ? light : sh_rgb565(56, 98, 92), edge);
            sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x + (it->w > n ? (it->w - n) / 2 : 2), y + (it->h - 8) / 2, it->text, ink,
                       (it->w - 4) / 8);
        } else {
            const int in = it->look == OW_MENU_ROW ? 4 : 0;
            if (it->id != 0u) /* the others are only to be read */
                sh_fb_rect(sh->fb, sh->fb_w, sh->fb_h, x, y, it->w, it->h - 1, here ? sh_rgb565(22, 60, 48) : sh_rgb565(17, 30, 36));
            sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x + in, y + (it->h - 8) / 2, it->text, ink, (it->w - 2 * in) / 8);
            if (here && it->turns) /* it goes both ways */
                sh_fb_text(font, sh->fb, sh->fb_w, sh->fb_h, x + it->w - 18, y + (it->h - 8) / 2, "<>", inks[OW_INK_TITLE], 2);
        }
    }
    sh_copy_str(foot, 80u, page->foot);
    free(page);
}

static int sh_present_menu(ow_shell *sh, ow_renderer *ren, int out_w, int out_h)
{
    if (sh->face_w) {
        sh_screen_rect(sh, out_w, out_h, &sh->face_x, &sh->face_y, &sh->face_w, &sh->face_h);
        ow_cinema_draw(&sh->film, ren, sh->face_x, sh->face_y, sh->face_w, sh->face_h);
    }
    for (uint32_t i = 0; i < sh->btn_count; ++i) {
        ow_sh_button *b = &sh->buttons[i];
        sh_screen_rect(sh, out_w, out_h, &b->x, &b->y, &b->w, &b->h);
    }
    ow_renderer_upload_2d_rgb565(ren, sh->fb, sh->fb_w, sh->fb_h, sh->fb_w * 2, 1);
    return 1;
}

int ow_shell_render(ow_shell *shell, struct ow_game *game,
                    ow_renderer *ren, int fb_w, int fb_h)
{
    const uint8_t *font = NULL;
    int has_font = 0;
    int32_t px, py, pw, ph, row_y;
    const int out_w = fb_w, out_h = fb_h;
    const int enhanced = game && ow_game_get_visual_mode(game) == OW_VMODE_ENHANCED;
    uint16_t c_panel, c_hi, c_lo, c_title, c_sub, c_txt, c_warn;
    char line[192], foot[80] = "";
    uint8_t dim_rgba[4] = { 6u, 12u, 18u, 196u };

    if (shell == NULL || ren == NULL || fb_w <= 0 || fb_h <= 0 || fb_w > 8192 || fb_h > 8192) {
        return 0;
    }
    if (shell->screen == OW_SHELL_IN_GAME) {
        return 0;
    }

    if (game != NULL) {
        font = ow_game_font_8x8(game, &has_font);
        if (!has_font) font = NULL;
    }

    if (enhanced && shell->screen != OW_SHELL_CINEMATIC) sh_menu_size(&fb_w, &fb_h);
    if (shell->fb == NULL || shell->fb_w != fb_w || shell->fb_h != fb_h) {
        free(shell->fb);
        shell->fb = (uint16_t *)calloc((size_t)fb_w * (size_t)fb_h, sizeof(uint16_t));
        if (shell->fb == NULL) return 0;
        shell->fb_w = fb_w;
        shell->fb_h = fb_h;
    } else {
        memset(shell->fb, 0, (size_t)fb_w * (size_t)fb_h * sizeof(uint16_t));
    }
    shell->btn_count = 0u;
    shell->face_w = 0;

    if (shell->screen == OW_SHELL_CINEMATIC) {
        ow_renderer_upload_2d_rgb565(ren, shell->fb, fb_w, fb_h, fb_w * 2, 0);
        ow_cinema_draw(&shell->film, ren, 0, 0, fb_w, fb_h);
        return 1;
    }

    /* Classic visual modes drive menus from retail shelldb/<screen>.spt + .ff */
    if (sh_sync_spt_screen(shell, game)) {
        ow_spt_runtime_render(&shell->spt, shell->fb, fb_w, fb_h, sh_spt_toggle_query, shell);
        sh_render_spt_overlays(shell, game, font);
        if (shell->film.view.frame) {
            /* MOVIE 700 in briefing.spt and dbriefng.spt. */
            int brief = shell->screen == OW_SHELL_BRIEFING;
            shell->face_x = (brief ? 196 : 78) * fb_w / 640;
            shell->face_y = (brief ? 55 : 42) * fb_h / 480;
            shell->face_w = 96 * fb_w / 640;
            shell->face_h = 128 * fb_h / 480;
            ow_cinema_draw(&shell->film, ren, shell->face_x, shell->face_y, shell->face_w, shell->face_h);
        }
        ow_renderer_upload_2d_rgb565(ren, shell->fb, fb_w, fb_h, fb_w * 2, 0);
        return 1;
    }

    /* Translucent backdrop over live 3D scene (darker for menus, softer for pause) */
    if (shell->screen != OW_SHELL_PAUSE) {
        dim_rgba[3] = 235u;
    }
    sh_draw_quad_alpha(ren, 0.0f, 0.0f, (float)out_w, (float)out_h, dim_rgba);

    if (enhanced && shell->screen == OW_SHELL_MAIN_MENU && !sh_upd_banner_visible(shell) &&
        sh_hangar(shell, game, font))
        return sh_present_menu(shell, ren, out_w, out_h);

    c_panel = sh_rgb565(12, 20, 26);
    c_hi    = sh_rgb565(76, 188, 148);
    c_lo    = sh_rgb565(22, 54, 48);
    c_title = sh_rgb565(116, 255, 186);
    c_sub   = sh_rgb565(140, 210, 240);
    c_txt   = sh_rgb565(212, 238, 224);
    c_warn  = sh_rgb565(255, 214, 96);

    const ow_pcx_image *suit_art = NULL;
    pw = (fb_w >= 800) ? 620 : (fb_w - 40);
    if (enhanced && shell->screen == OW_SHELL_LOADOUT && fb_w >= 820) {
        suit_art = sh_menu_art(shell, game, sh_suit_picture_id(shell));
        if (suit_art && suit_art->width > 0 && suit_art->width <= 152 &&
            suit_art->height > 0 && suit_art->height <= 293) pw += 160;
        else suit_art = NULL;
    }
    ph = (fb_h >= 600 || (enhanced && fb_h >= 480)) ? 440 : (fb_h - 40);
    if (pw < 16) pw = fb_w;
    if (ph < 16) ph = fb_h;
    px = (fb_w - pw) / 2;
    py = (fb_h - ph) / 2;

    /* Main tactical dialog frame */
    sh_fb_bevel(shell->fb, fb_w, fb_h, px, py, pw, ph, c_panel, c_hi, c_lo);
    sh_fb_rect(shell->fb, fb_w, fb_h, px + 2, py + 2, pw - 4, 28, sh_rgb565(18, 42, 38));

    row_y = py + 44;
    if (shell->film.view.frame && pw >= 440 && ph >= 300) {
        shell->face_w = 96;
        shell->face_h = 128;
        shell->face_x = px + pw - shell->face_w - 24;
        shell->face_y = row_y + 8;
        sh_fb_bevel(shell->fb, fb_w, fb_h, shell->face_x - 3, shell->face_y - 3,
                    102, 134, c_panel, c_lo, c_hi);
        sh_fb_text(font, shell->fb, fb_w, fb_h, shell->face_x + 8, shell->face_y + 139,
                   "R   REPLAY", c_sub, 11);
    }
    int orders_w = pw - 48 - (shell->face_w ? shell->face_w + 18 : 0);

    switch (shell->screen) {
    case OW_SHELL_FIRST_RUN_ASSETS:
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12,
                   "OPENOUTWARS // FIRST-RUN RETAIL ASSET SETUP", c_title, (pw - 24) / 8);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 16, row_y,
                   "Zero bundled game data. Point to your own copy of Outwars:", c_txt, (pw - 32) / 8);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 16, row_y + 14,
                   "Supported: Installed Folder | Retail .ISO/.BIN | .ZIP | GOG Setup .EXE", c_sub, (pw - 32) / 8);
        row_y += 38;
        sh_add_button(shell, font, px + 24, row_y + 0,   pw - 48, 30, 0, "[1] SELECT INSTALLED OUTWARS FOLDER");
        sh_add_button(shell, font, px + 24, row_y + 38,  pw - 48, 30, 1, "[2] SELECT .ISO / .BIN / .ZIP / GOG SETUP .EXE");
        sh_add_button(shell, font, px + 24, row_y + 76,  pw - 48, 30, 2, "[3] AUTO-DETECT INSTALLED OUTWARS");
        snprintf(line, sizeof(line), "[4] IMPORT PATH: %.160s%s",
                 shell->asset_path_buf[0] ? shell->asset_path_buf : "<press Enter to type>",
                 shell->typing_asset_path ? "_" : "");
        sh_add_button(shell, font, px + 24, row_y + 114, pw - 48, 30, 3, line);
        sh_add_button(shell, font, px + 24, row_y + 152, pw - 48, 30, 4, "[5] CONTINUE TO MAIN MENU");
        sh_add_button(shell, font, px + 24, row_y + 190, pw - 48, 30, 5, "[6] QUIT");
        break;

    case OW_SHELL_MAIN_MENU: {
        int show_upd = sh_upd_banner_visible(shell);
        int32_t btn_h = show_upd ? 26 : 34;
        int32_t btn_step = show_upd ? 30 : 42;
        snprintf(line, sizeof(line), "OPENOUTWARS v%s // 64-BIT TACTICAL COMMAND",
                 ow_updater_current_version());
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12, line, c_title, (pw - 24) / 8);
        snprintf(line, sizeof(line), "CALLSIGN: %s  |  ASSETS: %s",
                 shell->save.profile_name,
                 (game != NULL && ow_game_game_dir(game)[0] != '\0') ? ow_game_game_dir(game) : "UNCONFIGURED");
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 16, row_y, line, c_sub, (pw - 32) / 8);
        row_y += show_upd ? 18 : 28;
        sh_add_button(shell, font, px + 40, row_y + btn_step * 0, pw - 80, btn_h, 0, "SOLO CAMPAIGN (26 MISSIONS)");
        sh_add_button(shell, font, px + 40, row_y + btn_step * 1, pw - 80, btn_h, 1, "SINGLE MISSION / SKIRMISH");
        sh_add_button(shell, font, px + 40, row_y + btn_step * 2, pw - 80, btn_h, 2, "MULTIPLAYER (OUTWARS DROPZONE)");
        sh_add_button(shell, font, px + 40, row_y + btn_step * 3, pw - 80, btn_h, 3, "ARMORY & BATTLESUIT LOADOUT");
        sh_add_button(shell, font, px + 40, row_y + btn_step * 4, pw - 80, btn_h, 4, "OPTIONS & ASSET SETUP");
        sh_add_button(shell, font, px + 40, row_y + btn_step * 5, pw - 80, btn_h, 5, "EXIT TO DESKTOP");

        if (show_upd) {
            int32_t by = row_y + btn_step * 6 + 6;
            int32_t bh = (py + ph - 26) - by;
            if (bh >= 44) {
                uint16_t b_fill = sh_rgb565(18, 34, 44);
                uint16_t b_hi   = (shell->upd_snap.state == OW_UPD_STATE_ERROR)
                                ? sh_rgb565(255, 112, 96) : sh_rgb565(104, 232, 176);
                sh_fb_bevel(shell->fb, fb_w, fb_h, px + 16, by, pw - 32, bh, b_fill, b_hi, c_lo);

                if (shell->upd_snap.state == OW_UPD_STATE_AVAILABLE) {
                    int32_t bw = (pw - 64) / 3;
                    int installable = ow_updater_can_install();
                    snprintf(line, sizeof(line),
                             installable ? "NEW RELEASE %s AVAILABLE (CURRENT v%s) - VERIFIED ON INSTALL"
                                         : "NEW RELEASE %s AVAILABLE (CURRENT v%s)",
                             shell->upd_snap.release.tag_name, ow_updater_current_version());
                    sh_fb_text(font, shell->fb, fb_w, fb_h, px + 24, by + 6, line, c_warn, (pw - 48) / 8);
                    sh_add_button(shell, font, px + 24, by + 20, bw, 24, 6,
                                  installable ? "DOWNLOAD & INSTALL" : "OPEN RELEASE PAGE");
                    sh_add_button(shell, font, px + 32 + bw, by + 20, bw, 24, 7, "LATER");
                    sh_add_button(shell, font, px + 40 + bw * 2, by + 20, bw, 24, 8, "DISABLE CHECKS");
                } else if (shell->upd_snap.state == OW_UPD_STATE_DOWNLOADING ||
                           shell->upd_snap.state == OW_UPD_STATE_VERIFYING ||
                           shell->upd_snap.state == OW_UPD_STATE_INSTALLING) {
                    sh_fb_text(font, shell->fb, fb_w, fb_h, px + 24, by + 8,
                               shell->upd_snap.status_text[0] ? shell->upd_snap.status_text : "UPDATING...",
                               c_title, (pw - 48) / 8);
                    if (shell->upd_snap.progress_total > 0u) {
                        int32_t bar_w = pw - 56;
                        int32_t fill_w = (int32_t)((shell->upd_snap.progress_done * (uint64_t)bar_w) /
                                                   shell->upd_snap.progress_total);
                        if (fill_w > bar_w) fill_w = bar_w;
                        sh_fb_bevel(shell->fb, fb_w, fb_h, px + 24, by + 24, bar_w, 12,
                                    sh_rgb565(8, 16, 20), c_lo, c_hi);
                        if (fill_w > 2) {
                            sh_fb_rect(shell->fb, fb_w, fb_h, px + 25, by + 25, fill_w - 2, 10, c_title);
                        }
                    }
                } else if (shell->upd_snap.state == OW_UPD_STATE_INSTALLED_RESTART ||
                           shell->upd_snap.state == OW_UPD_STATE_MANUAL_REQUIRED) {
                    sh_fb_text(font, shell->fb, fb_w, fb_h, px + 24, by + 6,
                               shell->upd_snap.status_text, c_title, (pw - 48) / 8);
                    sh_add_button(shell, font, px + 24, by + 20, 180, 24, 6, "DISMISS");
                } else if (shell->upd_snap.state == OW_UPD_STATE_ERROR) {
                    int32_t bw = (pw - 56) / 2;
                    sh_fb_text(font, shell->fb, fb_w, fb_h, px + 24, by + 6,
                               shell->upd_snap.status_text, sh_rgb565(255, 112, 96), (pw - 48) / 8);
                    sh_add_button(shell, font, px + 24, by + 20, bw, 24, 6,
                                  ow_updater_can_install() ? "RETRY UPDATE" : "OPEN RELEASE PAGE");
                    sh_add_button(shell, font, px + 32 + bw, by + 20, bw, 24, 7, "LATER");
                }
            }
        }
        break;
    }

    case OW_SHELL_CAMPAIGN: {
        const ow_campaign_save *profile = &shell->slots[shell->slot];
        int status = shell->slot_status[shell->slot];
        int finished = status > 0 && sh_profile_complete(shell, profile);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12,
                   "SOLO CAMPAIGN", c_title, (pw - 24) / 8);
        if (status > 0) {
            snprintf(line, sizeof line, "%s  %02u/%02u  %s",
                     finished ? "CAMPAIGN COMPLETE" : "NEXT MISSION",
                     (unsigned)profile->current_mission + 1u, (unsigned)sh_campaign_count(shell),
                     sh_campaign_stem(shell, profile->current_mission));
            sh_fb_text(font, shell->fb, fb_w, fb_h, px + 28, row_y, line, c_warn, (pw - 56) / 8);
            snprintf(line, sizeof line, "TECH %u     KILLS %u     TIME %u:%02u",
                     (unsigned)profile->unlocked_tech, (unsigned)profile->total_kills,
                     (unsigned)profile->total_playtime_s / 60, (unsigned)profile->total_playtime_s % 60);
        } else {
            sh_fb_text(font, shell->fb, fb_w, fb_h, px + 28, row_y,
                       status < 0 ? "UNREADABLE SAVE" : "EMPTY SLOT", c_warn, (pw - 56) / 8);
            sh_copy_str(line, sizeof line, "Choose another slot or start a new campaign.");
        }
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 28, row_y + 16, line, c_sub, (pw - 56) / 8);
        row_y += 42;
        sh_add_button(shell, font, px + 28, row_y, pw - 56, 32, 0, finished ? "REPLAY FINALE" : "RESUME GAME");
        sh_add_button(shell, font, px + 28, row_y + 40, pw - 56, 32, 1, "NEW GAME");
        sh_add_button(shell, font, px + 28, row_y + 80, pw - 56, 32, 2, "PREVIEW ARMORY");
        snprintf(line, sizeof line, "< SAVE SLOT %u / %u   %.20s >", (unsigned)shell->slot + 1u,
                 OW_CMP_SAVE_SLOTS, status > 0 ? profile->profile_name : status ? "UNREADABLE" : "EMPTY");
        sh_add_button(shell, font, px + 28, row_y + 120, pw - 56, 32, 3, line);
        sh_add_button(shell, font, px + 28, row_y + 160, pw - 56, 32, 4, "BACK TO MAIN MENU");
        break;
    }

    case OW_SHELL_ENLIST: {
        snprintf(line, sizeof line, "NEW CAMPAIGN    /    SLOT %u", (unsigned)shell->slot + 1u);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12, line, c_title, (pw - 24) / 8);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 28, row_y,
                   "Type a pilot name or keep the default.", c_sub, (pw - 56) / 8);
        if (shell->slot_status[shell->slot] != 0) {
            snprintf(line, sizeof line, "This will replace %.20s.",
                     shell->slot_status[shell->slot] < 0 ? "an unreadable record" : shell->slots[shell->slot].profile_name);
            sh_fb_text(font, shell->fb, fb_w, fb_h, px + 28, row_y + 16, line, c_warn, (pw - 56) / 8);
        }
        row_y += 42;
        sh_add_button(shell, font, px + 28, row_y, pw - 56, 32, 0,
                      shell->confirm_replace ? "CONFIRM REPLACEMENT" : "BEGIN CAMPAIGN");
        snprintf(line, sizeof line, "< MARINE   %s >", shell->new_gender ? "FEMALE" : "MALE");
        sh_add_button(shell, font, px + 28, row_y + 40, pw - 56, 32, 1, line);
        snprintf(line, sizeof line, "PILOT   %s%s%s", shell->name_selected ? "[" : "",
                 shell->new_name, shell->name_selected ? "]" : "_");
        sh_add_button(shell, font, px + 28, row_y + 80, pw - 56, 32, 2, line);
        sh_add_button(shell, font, px + 28, row_y + 120, pw - 56, 32, 3, "CANCEL");
        break;
    }

    case OW_SHELL_LOADOUT: {
        const int suit = shell->kit.suit_class;
        const ow_suit_spec *spec = ow_suit_get(suit);
        ow_cmp_armory limits = sh_limits(shell);
        int32_t step = ph >= 400 ? 33 : (ph - 78) / 10;
        int32_t lists = pw - (suit_art ? 160 : 0);
        if (step < 14) step = 14;
        if (suit_art) {
            const int left = px + pw - 170, top = row_y + (step * 9 - suit_art->height) / 2;
            const int x = left + (152 - suit_art->width) / 2;
            sh_fb_bevel(shell->fb, fb_w, fb_h, left, row_y, 152, step * 9 - 4,
                        sh_rgb565(8, 14, 18), c_lo, c_hi);
            for (int y = 0; y < suit_art->height; ++y) {
                const uint8_t *src = suit_art->rgb24 + (size_t)y * (size_t)suit_art->width * 3u;
                for (int i = 0; i < suit_art->width; ++i, src += 3) {
                    uint16_t rgb = sh_rgb565(src[0], src[1], src[2]);
                    if (rgb) shell->fb[(size_t)(top + y) * (size_t)fb_w + (size_t)(x + i)] = rgb;
                }
            }
        }
        snprintf(line, sizeof line, "ARMORY    /    %s    /    %s", ow_shell_suit_name(game, suit),
                 shell->sortie == SH_DIRECT ? "PREVIEW" : shell->sortie == SH_ROOM ? "NETWORK GAME" : sh_solo_stem(shell));
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12, line, c_title, (pw - 24) / 8);
        if (spec) snprintf(line, sizeof line, "< %s    Armor %d    Fuel %d    Speed %d >",
                           spec->name, spec->max_armor, spec->max_fuel, spec->run_speed);
        sh_add_button(shell, font, px + 20, row_y, lists - 40, step - 4, SH_SUIT, line);
        sh_add_button(shell, font, px + 20, row_y + step, lists - 40, step - 4, SH_DEFAULTS, "RESTORE DEFAULTS");
        for (int i = 0; i < 5; i++) {
            int id = SH_MOUNT + i;
            if (sh_mounted(shell, i))
                snprintf(line, sizeof line, "< %s    %s >", k_mount_names[i],
                         sh_weapon_at(shell, game, i, shell->kit.weapons[i]));
            else snprintf(line, sizeof line, "%s    No mount", k_mount_names[i]);
            sh_add_button(shell, font, px + 20, row_y + id * step, lists - 40, step - 4, id, line);
        }
        if (shell->sortie == SH_ROOM) {
            snprintf(line, sizeof line, "< Marine    %s >", SH_GENDERS[shell->kit.gender != 0]);
            sh_add_button(shell, font, px + 20, row_y + SH_MATE * step, lists - 40, step - 4, SH_MATE, line);
        }
        for (int i = 0; i < 2 && shell->sortie != SH_ROOM; i++) {
            int id = SH_MATE + i;
            if (i < limits.wingmen)
                snprintf(line, sizeof line, "< Wing %d    %s >", i + 1,
                         sh_mate_name(game, shell->kit.squadmates[i]));
            else snprintf(line, sizeof line, "Wing %d    Unavailable", i + 1);
            sh_add_button(shell, font, px + 20, row_y + id * step, lists - 40, step - 4, id, line);
        }
        sh_add_button(shell, font, px + 20, row_y + step * 9, (pw - 50) / 2, step - 4,
                      SH_ACCEPT, shell->sortie == SH_DIRECT || shell->sortie == SH_ROOM ? "DONE" : "DEPLOY");
        sh_add_button(shell, font, px + 30 + (pw - 50) / 2, row_y + step * 9, (pw - 50) / 2,
                      step - 4, SH_BACK, "BACK");
        break;
    }

    case OW_SHELL_BRIEFING: {
        int32_t box_h = ph > 128 ? ph - 128 : 0;
        int32_t button_w = (pw - 48) / 3;
        int overview = shell->brief_loaded_kind != OW_BRIEF_ACCEPT;
        snprintf(line, sizeof line, "BRIEFING    /    %s    /    PGUP  PGDN", sh_solo_stem(shell));
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12, line, c_title, (pw - 24) / 8);
        sh_fb_bevel(shell->fb, fb_w, fb_h, px + 16, row_y, orders_w + 16, box_h, sh_rgb565(8, 14, 18), c_lo, c_hi);
        shell->brief_scroll = sh_draw_text_box(shell, font, shell->brief_buf, px + 24, row_y + 8,
                                               orders_w, box_h - 16, shell->brief_scroll, c_txt);
        sh_add_button(shell, font, px + 16, py + ph - 58, button_w, 30, 0,
                      sh_loadout_available(shell) ? "ARMORY" : "DEPLOY");
        sh_add_button(shell, font, px + 24 + button_w, py + ph - 58, button_w, 30, 1,
                      overview ? "OBJECTIVES" : "OVERVIEW");
        sh_add_button(shell, font, px + 32 + 2 * button_w, py + ph - 58, button_w, 30, 2, "BACK");
        break;
    }

    case OW_SHELL_PAUSE: {
        const char *vm = (game != NULL) ? ow_visual_mode_name(ow_game_get_visual_mode(game)) : "classic_d3d";
        const int room = sh_net_plays(game), others = sh_net_goes_on(game);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12,
                   others ? "THE GAME GOES ON // PRESS ESC TO GO BACK" : "MISSION PAUSED // PRESS ESC TO RESUME", c_title, (pw - 24) / 8);
        sh_add_button(shell, font, px + 48, row_y + 0,   pw - 96, 34, 0, others ? "BACK TO THE GAME" : "RESUME MISSION");
        snprintf(line, sizeof(line), "< VISUAL MODE: %s >", vm);
        sh_add_button(shell, font, px + 48, row_y + 42,  pw - 96, 34, 1, line);
        sh_add_button(shell, font, px + 48, row_y + 84,  pw - 96, 34, 2, "OPTIONS");
        sh_add_button(shell, font, px + 48, row_y + 126, pw - 96, 34, 3, room ? "TO THE WAITING ROOM" : "RESTART MISSION");
        sh_add_button(shell, font, px + 48, row_y + 168, pw - 96, 34, 4,
                      others ? "LEAVE THE OTHERS" : room ? "LEAVE THE MISSION" : "ABORT TO MAIN MENU");
        sh_add_button(shell, font, px + 48, row_y + 210, pw - 96, 34, 5, "QUIT TO DESKTOP");
        break;
    }

    case OW_SHELL_DEBRIEF: {
        const ow_sim *sim = game ? ow_game_sim_const(game) : NULL;
        int won = sim && sim->mission_result == OW_MISSION_VICTORY;
        int campaign = shell->sortie == SH_CAMPAIGN;
        int32_t button_w = (pw - 48) / 3;
        char report[OW_SH_BRIEF_CAP + 192];
        char text[2 * OW_SH_BRIEF_CAP + 200];
        report[0] = 0;
        if (sim) sh_result_text(shell, sim, report, sizeof report);
        snprintf(text, sizeof text, "%s\n\n%s", shell->brief_buf, report);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12,
                   won ? "DEBRIEFING    /    VICTORY" : "DEBRIEFING    /    MISSION FAILED",
                   won ? c_title : sh_rgb565(255, 96, 88), (pw - 24) / 8);
        shell->brief_scroll = sh_draw_text_box(shell, font, text, px + 24, row_y,
                                               orders_w, ph - 108, shell->brief_scroll, c_txt);
        sh_add_button(shell, font, px + 16, py + ph - 58, button_w, 30, 0,
                      !won ? "RETRY MISSION" : campaign ? "CONTINUE" : "OK");
        sh_add_button(shell, font, px + 24 + button_w, py + ph - 58, button_w, 30, 1,
                      campaign ? "SAVE" : "PLAY AGAIN");
        sh_add_button(shell, font, px + 32 + 2 * button_w, py + ph - 58, button_w, 30, 2, "MAIN MENU");
        break;
    }

    case OW_SHELL_SKIRMISH: {
        const char *map = (shell->skirmish_count > 0u) ? shell->skirmish_maps[shell->skirmish_idx] : "mikhal1m";
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12,
                   "SINGLE MISSION / SKIRMISH", c_title, (pw - 24) / 8);
        snprintf(line, sizeof(line), "AVAILABLE MAPS  %u", (unsigned)shell->skirmish_count);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 16, row_y, line, c_sub, (pw - 32) / 8);
        row_y += 28;
        int exercise = ow_vfs_stricmp(map, "ia01") == 0;
        snprintf(line, sizeof(line), "< MAP (%u/%u): %s >",
                 (unsigned)(shell->skirmish_idx + 1u), (unsigned)shell->skirmish_count, exercise ? "IA01 - SINGLE MISSION" : map);
        sh_add_button(shell, font, px + 32, row_y + 0,   pw - 64, 34, 0, line);
        sh_add_button(shell, font, px + 32, row_y + 44,  pw - 64, 34, 1, exercise ? "MISSION BRIEFING" : "PLAY IT ALONE");
        sh_add_button(shell, font, px + 32, row_y + 88,  pw - 64, 34, 2, "BACK TO MAIN MENU");
        if (!exercise)
            sh_fb_text(font, shell->fb, fb_w, fb_h, px + 34, row_y + 136, "A mission for several. Nobody else can come.",
                       c_sub, (pw - 68) / 8);
        break;
    }

    case OW_SHELL_MP_BROWSER:
    case OW_SHELL_MP_ROOM:
        sh_draw_rooms(shell, game, font, px + (pw - OW_MENU_PAGE_W) / 2, py, foot);
        break;

    case OW_SHELL_OPTIONS: {
        const char *vm = (game != NULL) ? ow_visual_mode_name(ow_game_get_visual_mode(game)) : "classic_d3d";
        const char *hs = (game != NULL) ? ow_hud_style_name(ow_game_get_hud_style(game)) : "auto";
        const char *he = (game != NULL) ? ow_hud_style_name(ow_game_effective_hud_style(game)) : "classic";
        int muted = (game != NULL) ? ow_game_is_audio_muted(game) : 0;
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12,
                   "OPTIONS // VISUALS, HUD, AUDIO, ASSETS & UPDATES", c_title, (pw - 24) / 8);
        snprintf(line, sizeof(line), "< VISUAL MODE: %s (SW / D3D / ENHANCED) >", vm);
        sh_add_button(shell, font, px + 32, row_y + 0,   pw - 64, 25, 0, line);
        snprintf(line, sizeof(line), "< HUD STYLE: %s (EFFECTIVE: %s) >", hs, he);
        sh_add_button(shell, font, px + 32, row_y + 28,  pw - 64, 25, 1, line);
        snprintf(line, sizeof(line), "< RESOLUTION / FOV: %s >", k_res_labels[shell->res_preset % 3]);
        sh_add_button(shell, font, px + 32, row_y + 56,  pw - 64, 25, 2, line);
        snprintf(line, sizeof(line), "< AUDIO: %s >", muted ? "MUTED" : "ENABLED");
        sh_add_button(shell, font, px + 32, row_y + 84,  pw - 64, 25, 3, line);
        snprintf(line, sizeof(line), "< MASTER VOLUME: %d%% >", (int)shell->audio_vol_pct);
        sh_add_button(shell, font, px + 32, row_y + 112, pw - 64, 25, 4, line);
        sh_add_button(shell, font, px + 32, row_y + 140, pw - 64, 25, 5, "RECONFIGURE RETAIL ASSET PATH...");
        snprintf(line, sizeof(line), "< STARTUP UPDATE CHECKS: %s >", shell->upd_enabled ? "ENABLED" : "DISABLED");
        sh_add_button(shell, font, px + 32, row_y + 168, pw - 64, 25, 6, line);
        snprintf(line, sizeof(line), "CHECK FOR UPDATES NOW (v%s)", ow_updater_current_version());
        sh_add_button(shell, font, px + 32, row_y + 196, pw - 64, 25, 7, line);
        sh_add_button(shell, font, px + 32, row_y + 224, pw - 64, 25, 8, "CONTROLS...");
        sh_add_button(shell, font, px + 32, row_y + 252, pw - 64, 25, 9, "BACK");
        break;
    }

    case OW_SHELL_CONTROLS: {
        ow_game_controls c;
        ow_game_get_controls(game, &c);
        sh_fb_text(font, shell->fb, fb_w, fb_h, px + 14, py + 12, "CONTROLS & HUD", c_title, (pw - 24) / 8);
        snprintf(line, sizeof(line), "< MOUSE SIDEWAYS: %d OF 10 >", (int)c.mouse_x);
        sh_add_button(shell, font, px + 32, row_y + 0, pw - 64, 28, 0, line);
        snprintf(line, sizeof(line), "< MOUSE UP AND DOWN: %d OF 10 >", (int)c.mouse_y);
        sh_add_button(shell, font, px + 32, row_y + 34, pw - 64, 28, 1, line);
        snprintf(line, sizeof(line), "< W, A, S, D: %s >", c.letters_aim ? "AIM, AS IN THE ORIGINAL" : "WALK");
        sh_add_button(shell, font, px + 32, row_y + 68, pw - 64, 28, 2, line);
        snprintf(line, sizeof(line), "< HUD STYLE: %s (EFFECTIVE: %s) >",
                 ow_hud_style_name(game != NULL ? ow_game_get_hud_style(game) : OW_HUD_STYLE_AUTO),
                 ow_hud_style_name(game != NULL ? ow_game_effective_hud_style(game) : OW_HUD_STYLE_CLASSIC));
        sh_add_button(shell, font, px + 32, row_y + 102, pw - 64, 28, 3, line);
        sh_add_button(shell, font, px + 32, row_y + 136, pw - 64, 28, 4, "BACK");
        break;
    }

    case OW_SHELL_IN_GAME:
    default:
        break;
    }

    /* Footer status bar */
    sh_fb_rect(shell->fb, fb_w, fb_h, px + 2, py + ph - 22, pw - 4, 20, sh_rgb565(10, 26, 28));
    sh_fb_text(font, shell->fb, fb_w, fb_h, px + 10, py + ph - 16,
               foot[0] ? foot : shell->status_msg[0] ? shell->status_msg
               : "Arrows/Mouse: Navigate  |  Enter/Click: Select  |  Esc: Back",
               c_warn, (pw - 20) / 8);

    return sh_present_menu(shell, ren, out_w, out_h);
}

void ow_shell_push_chat(ow_shell *shell, const char *sender,
                        const char *text, int kind)
{
    ow_shell_chat_line line;
    if (shell == NULL || text == NULL || text[0] == '\0') return;
    memset(&line, 0, sizeof(line));
    sh_copy_str(line.sender, sizeof(line.sender),
                (sender != NULL && sender[0] != '\0') ? sender : (kind == OW_CHAT_SYSTEM ? "SYSTEM" : "Pilot"));
    sh_copy_str(line.text, sizeof(line.text), text);
    line.timestamp_ms = shell->clock_ms;
    line.kind         = kind;

    if (shell->chat_count < OW_SHELL_MAX_CHAT_LINES) {
        shell->chat_lines[shell->chat_count++] = line;
    } else {
        memmove(&shell->chat_lines[0], &shell->chat_lines[1],
                (OW_SHELL_MAX_CHAT_LINES - 1u) * sizeof(ow_shell_chat_line));
        shell->chat_lines[OW_SHELL_MAX_CHAT_LINES - 1u] = line;
    }
}

uint32_t ow_shell_get_chat(const ow_shell *shell, ow_shell_chat_line *out_lines,
                           uint32_t max_lines)
{
    uint32_t n;
    if (shell == NULL || out_lines == NULL || max_lines == 0u) return 0u;
    n = (shell->chat_count < max_lines) ? shell->chat_count : max_lines;
    if (n > 0u) {
        uint32_t start = shell->chat_count - n;
        memcpy(out_lines, &shell->chat_lines[start], (size_t)n * sizeof(ow_shell_chat_line));
        for (start = 0u; start < n; start++)
            out_lines[start].age_ms = (uint32_t)(shell->clock_ms - out_lines[start].timestamp_ms);
    }
    return n;
}

const char *ow_shell_draft(const ow_shell *shell, int *to_team)
{
    if (shell == NULL || !shell->chat_open) return NULL;
    if (to_team != NULL) *to_team = shell->chat_to_team;
    return shell->chat_draft;
}

int ow_shell_shows_points(const ow_shell *shell)
{
    return shell != NULL && shell->scoreboard_open;
}

const char *ow_text_row(const char *text, int columns, int *size)
{
    int n = 0, space = 0;
    while (*text == ' ') text++;
    while (text[n] != '\0' && n < columns) {
        if (text[n] == ' ') space = n;
        n++;
    }
    if (text[n] != '\0' && text[n] != ' ' && space > 0) n = space;
    *size = n;
    return text + n;
}

static void sh_json_escape(const char *src, char *dst, size_t cap)
{
    size_t o = 0u;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) { dst[0] = '\0'; return; }
    while (*src != '\0' && o + 2u < cap) {
        unsigned char c = (unsigned char)*src++;
        if (c == '"' || c == '\\') {
            dst[o++] = '\\';
            dst[o++] = (char)c;
        } else if (c >= 0x20u && c < 0x7Fu) {
            dst[o++] = (char)c;
        }
    }
    dst[o] = '\0';
}

int ow_shell_serialize_state_json(const ow_shell *shell, char *out_buf, size_t out_cap)
{
    char esc_status[256];
    char esc_draft[200];
    char esc_mission[132];
    char esc_spt[160];
    char detail[560] = "";
    const ow_campaign_save *profile;
    int spt_active;
    char esc_upd_ver[80];
    char esc_upd_msg[256];
    int n;

    if (out_buf == NULL || out_cap < 64u) return -1;
    if (shell == NULL) {
        n = snprintf(out_buf, out_cap, "{\"active\":false,\"screen\":\"in_game\"}");
        return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
    }

    sh_json_escape(shell->status_msg, esc_status, sizeof(esc_status));
    sh_json_escape(shell->chat_draft, esc_draft, sizeof(esc_draft));
    profile = shell->screen == OW_SHELL_CAMPAIGN ? &shell->slots[shell->slot]
              : shell->screen == OW_SHELL_LOADOUT ? &shell->kit : &shell->save;
    spt_active = shell->spt.loaded && shell->spt_loaded_screen == (int)shell->screen;
    if (shell->screen == OW_SHELL_CAMPAIGN) {
        snprintf(detail, sizeof detail, "\"save_slot\":%u,\"slot_status\":%d,",
                 (unsigned)shell->slot + 1u, shell->slot_status[shell->slot]);
    } else if (shell->screen == OW_SHELL_ENLIST) {
        char name[48];
        sh_json_escape(shell->new_name, name, sizeof name);
        snprintf(detail, sizeof detail, "\"pilot\":\"%s\",\"confirm_replace\":%s,",
                 name, shell->confirm_replace ? "true" : "false");
    } else if (shell->screen == OW_SHELL_BRIEFING || shell->screen == OW_SHELL_DEBRIEF) {
        snprintf(detail, sizeof detail, "\"brief_kind\":%d,\"brief_scroll\":%d,",
                 shell->brief_loaded_kind, shell->brief_scroll);
    }
    if (shell->sortie == SH_CAMPAIGN ||
        (shell->screen == OW_SHELL_CAMPAIGN && shell->slot_status[shell->slot] > 0)) {
        size_t nfields = strlen(detail);
        snprintf(detail + nfields, sizeof detail - nfields, "\"completed_mask\":%u,\"tech\":%u,",
                 (unsigned)profile->completed_mask, (unsigned)profile->unlocked_tech);
    }
    if (shell->film.view.frame) {
        const ow_shell_presentation *p = &shell->film.view;
        char name[200];
        size_t used = strlen(detail);
        sh_json_escape(p->name, name, sizeof name);
        snprintf(detail + used, sizeof detail - used,
                 "\"presentation\":\"%s\",\"stage\":%u,\"frame\":%u,\"frames\":%u,"
                 "\"elapsed_ms\":%llu,\"audio_started\":%s,\"finished\":%s,",
                 name, p->stage, p->frame, p->frames, (unsigned long long)p->elapsed_ms,
                 p->audio ? "true" : "false", p->finished ? "true" : "false");
    }
    sh_json_escape(sh_solo_stem(shell), esc_mission, sizeof esc_mission);
    sh_json_escape(spt_active ? shell->spt.script_path : "", esc_spt, sizeof(esc_spt));
    sh_json_escape(shell->upd_snap.release.tag_name, esc_upd_ver, sizeof(esc_upd_ver));
    sh_json_escape(shell->upd_snap.status_text, esc_upd_msg, sizeof(esc_upd_msg));

    n = snprintf(out_buf, out_cap,
                 "{\"active\":%s,\"screen\":\"%s\",\"screen_id\":%d,"
                 "\"selected_item\":%d,\"campaign_index\":%u,"
                 "\"campaign_mission\":\"%s\",\"suit_class\":%d,"
                 "%s"
                 "\"gender\":%d,\"audio_vol_pct\":%d,"
                 "\"scoreboard_open\":%s,\"chat_open\":%s,"
                 "\"chat_draft\":\"%s\",\"status\":\"%s\","
                 "\"spt_active\":%s,\"spt_script\":\"%s\",\"spt_focus_id\":%d,"
                 "\"update_state\":\"%s\",\"update_version\":\"%s\","
                 "\"update_message\":\"%s\"}",
                 shell->active ? "true" : "false",
                 sh_screen_name(shell->screen),
                 (int)shell->screen,
                 (int)shell->selected_idx,
                 (unsigned)shell->campaign_idx,
                 esc_mission,
                 (int)profile->suit_class,
                 detail,
                 shell->screen == OW_SHELL_ENLIST ? shell->new_gender : (int)profile->gender,
                 (int)shell->audio_vol_pct,
                 shell->scoreboard_open ? "true" : "false",
                 shell->chat_open ? "true" : "false",
                 esc_draft,
                 esc_status,
                 spt_active ? "true" : "false",
                 esc_spt,
                 spt_active ? (int)shell->spt.focus_id : -1,
                 ow_updater_ui_state_name(shell->upd_snap.state),
                 esc_upd_ver,
                 esc_upd_msg);
    return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
}
