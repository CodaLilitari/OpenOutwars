#ifndef OW_INPUT_H
#define OW_INPUT_H

#include <stddef.h>
#include <stdint.h>

#include "phase3/ow_phase3_abi.h"
#include "platform/ow_dik_map.h"
#include "platform/ow_rebind.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OW_INPUT_EVENT_QUEUE_CAP 256u

/* Gamepad radial deadzone & response curve tuning. */
typedef struct ow_gamepad_config {
    float stick_deadzone;    /* Radial inner deadzone [0..0.9], default 0.15 */
    float stick_saturation;  /* Outer saturation radius (deadzone..1.0], default 0.95 */
    float response_curve;    /* Exponent >= 1.0 (1.0=linear, 1.6=precision), default 1.6 */
    float trigger_threshold; /* Trigger digital & deadzone threshold [0..0.9], default 0.08 */
    int   invert_right_y;    /* 0 = normal, 1 = inverted pitch */
} ow_gamepad_config;

/* Raw normalized/SDL-range gamepad sample (SDL_GamepadAxis values are int16_t). */
typedef struct ow_gamepad_raw {
    int32_t  connected;
    int16_t  left_x;          /* -32768..32767 */
    int16_t  left_y;          /* -32768..32767 */
    int16_t  right_x;         /* -32768..32767 */
    int16_t  right_y;         /* -32768..32767 */
    int16_t  left_trigger;    /* 0..32767 */
    int16_t  right_trigger;   /* 0..32767 */
    uint32_t buttons_mask;    /* Bitmask indexed by ow_pad_btn_bit */
    uint8_t  dpad_up;
    uint8_t  dpad_down;
    uint8_t  dpad_left;
    uint8_t  dpad_right;
} ow_gamepad_raw;

/* Special keys polled by Outwars 0x4F3870 (Pause, PrintScreen, F10). */
typedef struct ow_special_keys {
    uint8_t pause_down;
    uint8_t prtsc_down;
    uint8_t f10_down;
    uint8_t pad0;
} ow_special_keys;

typedef struct ow_input_ctx ow_input_ctx;

/* Default gamepad configuration. */
void ow_gamepad_config_defaults(ow_gamepad_config *cfg);

/* Pure deterministic radial deadzone + curve + POV evaluation:
 * maps raw gamepad sticks/triggers/buttons/D-pad -> Outwars 12 half-axes,
 * 32-bit buttons, and 8-way POV angle (-1 or 0..35999). */
void ow_input_eval_gamepad_raw(const ow_gamepad_raw *raw,
                               const ow_gamepad_config *cfg,
                               ow_p3_gamepad_state *out_state);

/* Lifecycle. init_sdl_subsystems=1 initializes SDL_INIT_EVENTS|SDL_INIT_GAMEPAD
 * and sets SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE="0". */
int  ow_input_create(ow_input_ctx **out_ctx, int init_sdl_subsystems);
void ow_input_destroy(ow_input_ctx *ctx);

/* The window that has the keys keeps the pointer, which then only tells how far it goes, or lets
 * it go again. Returns whether it is kept. When another window comes to the front SDL gives it
 * back, and takes it again afterwards. */
int  ow_input_hold_pointer(ow_input_ctx *ctx, int hold);

/* Where the pointer is in the window under it, and how large that is, both in pixels. Returns 0
 * when it is over none. */
int  ow_input_pointer_place(const ow_input_ctx *ctx, float place[2], int32_t size[2]);

/* Whether what somebody writes is wanted, as letters in his own layout: 0 no, 1 if it needs no keyboard on the screen
 * and 2 in any case. */
void ow_input_write(ow_input_ctx *ctx, int wanted);
/* What he has written since the last time, in ASCII. A Backspace that is held down is there as '\b', but for its first
 * one, which is only a key. Returns its length. */
size_t ow_input_read_text(ow_input_ctx *ctx, char *out, size_t cap);

/* Pump pending SDL3 keyboard/mouse/gamepad/quit events.
 * Returns 1 while running, 0 if SDL_EVENT_QUIT was received. */
int  ow_input_pump_events(ow_input_ctx *ctx);

/* Immediate 256-byte DIK state (0x80 down / 0x00 up, matching 0x4DCAA0). A key that has gone down
 * and up again since the last time counts as down once more. */
void ow_input_read_dik_state(ow_input_ctx *ctx, uint8_t out_keys[256]);

/* Special keys state matching Outwars 0x4F3870 (Pause, PrintScreen, F10). */
void ow_input_read_special_keys(const ow_input_ctx *ctx, ow_special_keys *out_special);

/* Drain buffered DIK press/release events (matching 0x4DCBEC + 0x4D939C).
 * Returns number of events written to out_events (up to max_events). */
uint32_t ow_input_read_dik_events(ow_input_ctx *ctx, ow_p3_dik_event *out_events,
                                  uint32_t max_events);

/* Read accumulated raw relative mouse motion + wheel + 5 buttons,
 * consuming the per-frame rel_x/rel_y/wheel_y deltas. The buttons are as the keys above. */
void ow_input_read_pointer(ow_input_ctx *ctx, ow_p3_pointer_state *out_ptr);

/* Peek current pointer state without consuming deltas (for action evaluation). */
void ow_input_peek_pointer(const ow_input_ctx *ctx, ow_p3_pointer_state *out_ptr);

/* Read current gamepad state (12 half-axes, buttons, POV). */
void ow_input_read_gamepad(ow_input_ctx *ctx, ow_p3_gamepad_state *out_pad);

/* Gamepad tuning. */
void ow_input_set_gamepad_config(ow_input_ctx *ctx, const ow_gamepad_config *cfg);
void ow_input_get_gamepad_config(const ow_input_ctx *ctx, ow_gamepad_config *out_cfg);

/* Runtime rebinding table access & file reload. */
ow_rebind_table *ow_input_bindings(ow_input_ctx *ctx);
int  ow_input_reload_bindings(ow_input_ctx *ctx, const char *config_path);
uint8_t ow_input_eval_action(const ow_input_ctx *ctx, uint32_t action_id);

/* Deterministic synthetic input injection (for tests, replays, and headless CI). */
void ow_input_inject_sdl_scancode(ow_input_ctx *ctx, int sdl_scancode,
                                  int pressed, uint32_t timestamp_ms);
void ow_input_inject_mouse_motion(ow_input_ctx *ctx, float rel_x, float rel_y);
void ow_input_inject_mouse_button(ow_input_ctx *ctx, uint32_t button_index_0_to_4,
                                  int pressed);
void ow_input_inject_mouse_wheel(ow_input_ctx *ctx, int32_t wheel_y);
void ow_input_inject_gamepad_raw(ow_input_ctx *ctx, const ow_gamepad_raw *raw);
void ow_input_clear_synthetic_gamepad(ow_input_ctx *ctx);

/* Populate the Phase 3 ABI input vtable backed by a singleton SDL3 input context. */
void ow_sdl3_input_fill_api(ow_p3_input_api *out_api);

#ifdef __cplusplus
}
#endif

#endif /* OW_INPUT_H */
