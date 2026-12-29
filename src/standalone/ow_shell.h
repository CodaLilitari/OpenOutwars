#ifndef OW_SHELL_H
#define OW_SHELL_H

/* OpenOutwars Stage 2 Frozen Contract: Front-End Shell UI & Tactical HUD.
 *
 * Owner of implementation: `parity-render-shell` worker
 *   - src/standalone/ow_shell.c
 *   - src/standalone/ow_hud.c
 *   - web/shell_hud_audio.js
 *   - cmake/Stage2_RenderShell.cmake (defines OW_STAGE2_HAVE_RENDER_SHELL=1)
 *
 * Covers:
 *   - Full .SPT-driven front-end screens (FIRST_RUN_ASSETS, MAIN_MENU, CAMPAIGN,
 *     LOADOUT, BRIEFING, IN_GAME, PAUSE, DEBRIEF, SKIRMISH, MP_BROWSER, OPTIONS)
 *   - Tactical HUD (0x43F878 radar/minimap, 6 weapon slots, jetpack/glider gauges,
 *     armor/HP bars, target lock brackets, mission objectives, MP chat overlay)
 */

#include "renderer/ow_renderer.h"
#include "standalone/ow_campaign.h"
#include "standalone/ow_sim.h"
#include "vfs/ow_pe_rsrc.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_game;
struct ow_audio_ctx;

#define OW_SHELL_MAX_CHAT_LINES 16u

typedef enum ow_shell_screen {
    OW_SHELL_FIRST_RUN_ASSETS = 0,
    OW_SHELL_MAIN_MENU        = 1,
    OW_SHELL_CAMPAIGN         = 2,
    OW_SHELL_LOADOUT          = 3,
    OW_SHELL_BRIEFING         = 4,
    OW_SHELL_IN_GAME          = 5,
    OW_SHELL_PAUSE            = 6,
    OW_SHELL_DEBRIEF          = 7,
    OW_SHELL_SKIRMISH         = 8,
    OW_SHELL_MP_BROWSER       = 9,
    OW_SHELL_OPTIONS          = 10,
    OW_SHELL_CONTROLS         = 11,
    OW_SHELL_ENLIST           = 12,
    OW_SHELL_CINEMATIC        = 13,
    OW_SHELL_MP_ROOM          = 14 /* ow_room_menu.h */
} ow_shell_screen;

typedef enum ow_shell_event_type {
    OW_SHELL_EVT_NONE        = 0,
    OW_SHELL_EVT_KEY_DOWN    = 1,
    OW_SHELL_EVT_KEY_UP      = 2,
    OW_SHELL_EVT_TEXT_INPUT  = 3,
    OW_SHELL_EVT_MOUSE_MOVE  = 4,
    OW_SHELL_EVT_MOUSE_DOWN  = 5,
    OW_SHELL_EVT_MOUSE_UP    = 6,
    OW_SHELL_EVT_MOUSE_WHEEL = 7,
    OW_SHELL_EVT_GAMEPAD_BTN = 8
} ow_shell_event_type;

typedef struct ow_shell_event {
    uint32_t type;     /* ow_shell_event_type */
    uint8_t  dik_code; /* OW_DIK_* scancode for key events */
    char     ch;       /* ASCII char for text input */
    int32_t  x;        /* cursor X in framebuffer pixels */
    int32_t  y;        /* cursor Y in framebuffer pixels */
    int32_t  button;   /* mouse button (0=L,1=R,2=M) or gamepad btn index */
    int32_t  wheel_y;
} ow_shell_event;

/* Who hears a line */
typedef enum ow_shell_chat_kind {
    OW_CHAT_ALL = 0,
    OW_CHAT_SYSTEM = 1, /* nobody has said it: something has happened in the room */
    OW_CHAT_TEAM = 2
} ow_shell_chat_kind;

typedef struct ow_shell_chat_line {
    char     sender[64];
    char     text[192];
    uint64_t timestamp_ms;
    uint32_t age_ms; /* how long ago that was */
    int32_t  kind;   /* ow_shell_chat_kind */
} ow_shell_chat_line;

typedef struct ow_shell ow_shell;
typedef struct ow_hud   ow_hud;

/* HUD layout style:
 *   AUTO     - Classic visual modes draw the original Outwars HUD; Enhanced draws modern HUD.
 *   CLASSIC  - Always draw the original Outwars HUD (DPC 6000/6010/6020 sprites & layout).
 *   ENHANCED - Always draw the modern tactical HUD overlay. */
typedef enum ow_hud_style {
    OW_HUD_STYLE_AUTO     = 0,
    OW_HUD_STYLE_CLASSIC  = 1,
    OW_HUD_STYLE_ENHANCED = 2
} ow_hud_style;

/* ---------------------------------------------------------------------------
 * Front-End Shell Lifecycle & Event Dispatch (src/standalone/ow_shell.c)
 * --------------------------------------------------------------------------- */

int             ow_shell_init(ow_shell **out_shell, struct ow_game *game);
void            ow_shell_shutdown(ow_shell *shell);

/* Returns 1 if Stage 2 Shell UI is active & managing menus/pause, 0 in stub/headless mode. */
int             ow_shell_is_active(const ow_shell *shell);

ow_shell_screen ow_shell_get_screen(const ow_shell *shell);

/* Read-only presentation state for the front end and automation. A zero
 * stage identifies an embedded portrait. Frames are one-based. */
typedef struct ow_shell_presentation {
    char     name[96];
    unsigned stage;
    unsigned frame, frames;
    uint64_t elapsed_ms;
    int      audio;
    int      finished;
} ow_shell_presentation;

int  ow_shell_get_presentation(const ow_shell *shell, ow_shell_presentation *out);
/* Short catalog label for the HUD. A mission file can have a paragraph for a title. */
const char *ow_shell_mission_label(const char *stem);

/* What the game calls a weapon (ow_weapon_id) and a suit, 1 to 5 */
const char *ow_shell_weapon_name(const struct ow_game *game, int weapon);
const char *ow_shell_suit_name(const struct ow_game *game, int suit);

/* Whether somebody can write into the menus now: 2 when he has gone to where that is, and 1 when he only may.
 * What he writes comes as OW_SHELL_EVT_TEXT_INPUT, and the keys for it do nothing else then. */
int             ow_shell_writes(const ow_shell *shell);

/* Start a new soundtrack once the mission voices have been silenced. */
void ow_shell_sync_audio(ow_shell *shell, struct ow_audio_ctx *audio);

/* Override the campaign profile directory from the main menu, before
 * entering Solo Campaign. Otherwise use the platform's user save folder. */
int             ow_shell_set_save_directory(ow_shell *shell, const char *directory);

/* The music that the screen wants (ow_music_of_menus), or OW_MUSIC_SILENCE. A mission
 * has its own, OW_MUSIC_NOT_YET, also while it waits behind the menu that one gets to
 * with Escape. */
int             ow_shell_music(const ow_shell *shell);
void            ow_shell_set_screen(ow_shell *shell, ow_shell_screen screen);

/* Returns 1 if the event was consumed by the Shell UI, 0 if it should fall through to sim. */
int             ow_shell_handle_event(ow_shell *shell, struct ow_game *game,
                                      const ow_shell_event *ev);

int             ow_shell_step(ow_shell *shell, struct ow_game *game, uint32_t dt_ms);

/* Render active front-end/pause/briefing/first-run screen into the 2D overlay.
 * Returns 1 if Stage 2 rendered the shell screen, 0 if stub. */
int             ow_shell_render(ow_shell *shell, struct ow_game *game,
                                ow_renderer *ren, int fb_w, int fb_h);

/* Push a chat or system notice line into the shell/HUD chat feed. */
void            ow_shell_push_chat(ow_shell *shell, const char *sender,
                                   const char *text, int kind);

/* Read recent chat lines (returns count copied, up to max_lines). */
uint32_t        ow_shell_get_chat(const ow_shell *shell, ow_shell_chat_line *out_lines,
                                  uint32_t max_lines);

/* What he is writing in the game just now, or NULL, and whether only his team is to hear it */
const char     *ow_shell_draft(const ow_shell *shell, int *to_team);
/* He wants to see the points of everybody (N). */
int             ow_shell_shows_points(const ow_shell *shell);
/* The next row of a text that is broken between its words. Returns where the rest begins. */
const char     *ow_text_row(const char *text, int columns, int *size);

/* Serialize shell screen, campaign selection, and options as JSON (for WASM UI bridge). */
int             ow_shell_serialize_state_json(const ow_shell *shell,
                                              char *out_buf, size_t out_cap);

/* ---------------------------------------------------------------------------
 * Tactical In-Game HUD (src/standalone/ow_hud.c)
 * --------------------------------------------------------------------------- */

int  ow_hud_init(ow_hud **out_hud, const ow_vfs *vfs);
void ow_hud_shutdown(ow_hud *hud);

/* Configure HUD style (auto / classic / enhanced), active visual mode, and
 * optional non-owning owres.dll string table for runtime weapon/status labels. */
void ow_hud_set_style(ow_hud *hud, int32_t hud_style);
int32_t ow_hud_get_style(const ow_hud *hud);
void ow_hud_set_visual_mode(ow_hud *hud, int32_t visual_mode);
int32_t ow_hud_effective_style(const ow_hud *hud);
void ow_hud_set_res_strings(ow_hud *hud, const ow_pe_string_table *tbl);
/* The camera of the picture under the display, which keeps a copy. Without one
 * it takes the player's. */
struct ow_camera;
void ow_hud_set_camera(ow_hud *hud, const struct ow_camera *cam);

/* Compose the 640 x 480 picture and panel in memory. Valid until the
 * next draw or shutdown. No graphics context or texture uploads needed. */
struct ow_classic;
const uint16_t *ow_hud_software(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                                const struct ow_classic *software, int hidden);

/* Render active HUD (Classic original Outwars HUD or Enhanced tactical HUD).
 * Returns 1 if Stage 2 rendered the HUD, 0 if stub (triggers Phase 4 fallback HUD). */
int  ow_hud_render(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                   ow_renderer *ren, int fb_w, int fb_h);

#ifdef __cplusplus
}
#endif

#endif /* OW_SHELL_H */
