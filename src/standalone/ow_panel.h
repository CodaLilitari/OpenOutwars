/* OpenOutwars: the parts of the panel that affect the next update.
 *
 * The original collects markers as each player and actor moves. Its gauges,
 * target brackets and radar all use the game's random stream, even at zero
 * jitter. Prepare them once per update at the original resolution, including
 * in a replay with no renderer. Painting them never draws another number. */
#ifndef OW_PANEL_H
#define OW_PANEL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;

enum { OW_PANEL_MARKERS = 20, OW_PANEL_BARS = 5 };

typedef struct ow_panel_marker {
    int32_t pos[3], distance;
    int kind, friendly;
} ow_panel_marker;

typedef struct ow_panel_shape {
    int32_t kind, x, y, size;
    uint8_t rgb[3];
} ow_panel_shape;

typedef struct ow_panel_bar {
    int32_t value, maximum;
} ow_panel_bar;

typedef struct ow_panel {
    int32_t at[3];  /* where the HUD last saw the player (0x441520) */
    ow_panel_marker markers[OW_PANEL_MARKERS];
    int count, farthest, nearest;
    int32_t sweep, trail[4];
    uint32_t last_flash_ms;
    ow_panel_bar bars[OW_PANEL_BARS]; /* health, armour, two squadmates and fuel */
    ow_panel_shape shapes[2 * OW_PANEL_MARKERS + 1]; /* brackets, radar blips and cross */
    int shape_count, brackets;
} ow_panel;

void ow_panel_reset(ow_panel *panel);
void ow_panel_begin(ow_panel *panel);
void ow_panel_route(struct ow_sim *sim);
void ow_panel_target(ow_panel *panel, const int32_t pos[3]);
void ow_panel_actor(struct ow_sim *sim, const int32_t pos[3], int32_t signature, int32_t side);
void ow_panel_trail(struct ow_sim *sim, int32_t signature);
void ow_panel_finish(struct ow_sim *sim, const int32_t turned[9]);

#ifdef __cplusplus
}
#endif

#endif
