#ifndef OW_REBIND_H
#define OW_REBIND_H

#include <stddef.h>
#include <stdint.h>

#include "phase3/ow_phase3_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Logical Outwars actions (primary + secondary binding slots per action). */
typedef enum ow_action_id {
    OW_ACT_MOVE_FORWARD = 0,
    OW_ACT_MOVE_BACKWARD,
    OW_ACT_TURN_LEFT,
    OW_ACT_TURN_RIGHT,
    OW_ACT_STRAFE_LEFT,
    OW_ACT_STRAFE_RIGHT,
    OW_ACT_LOOK_UP,
    OW_ACT_LOOK_DOWN,
    OW_ACT_JUMPJET,
    OW_ACT_GLIDER,
    OW_ACT_FIRE_PRIMARY,
    OW_ACT_FIRE_HEAVY_L,
    OW_ACT_FIRE_HEAVY_R,
    OW_ACT_DEPLOY_MINE_L,
    OW_ACT_DEPLOY_MINE_R,
    OW_ACT_NEXT_WEAPON,
    OW_ACT_PREV_WEAPON,
    OW_ACT_ZOOM,
    OW_ACT_TARGET_NEXT,
    OW_ACT_TARGET_PREV,
    OW_ACT_TARGET_NEAREST,
    OW_ACT_RADAR_TOGGLE,
    OW_ACT_SQUAD_FOLLOW,
    OW_ACT_SQUAD_ATTACK,
    OW_ACT_SQUAD_DEFEND,
    OW_ACT_SQUAD_HOLD,
    OW_ACT_CROUCH_BRAKE,
    OW_ACT_USE_ACTION,
    OW_ACT_PAUSE,
    OW_ACT_SCREENSHOT,
    OW_ACT_MENU,
    OW_ACT_CHAT,
    OW_ACT_COUNT
} ow_action_id;

#define OW_REBIND_SLOTS 2u /* 0 = primary, 1 = secondary */

typedef enum ow_bind_device {
    OW_BIND_NONE = 0,
    OW_BIND_KEY,          /* code = DIK_* (0x01..0xED) */
    OW_BIND_MOUSE_BTN,    /* code = 0..4 (L, R, M, X1, X2) */
    OW_BIND_MOUSE_AXIS,   /* code = ow_mouse_axis_code */
    OW_BIND_GAMEPAD_BTN,  /* code = 0..31 (gamepad button bit index) */
    OW_BIND_GAMEPAD_AXIS, /* code = 0..11 (Outwars 12 half-axes) */
    OW_BIND_GAMEPAD_POV   /* code = 0..3 (UP, RIGHT, DOWN, LEFT) */
} ow_bind_device;

typedef enum ow_mouse_axis_code {
    OW_MOUSE_AXIS_X_POS = 0,
    OW_MOUSE_AXIS_X_NEG = 1,
    OW_MOUSE_AXIS_Y_POS = 2,
    OW_MOUSE_AXIS_Y_NEG = 3,
    OW_MOUSE_AXIS_WHEEL_UP = 4,
    OW_MOUSE_AXIS_WHEEL_DOWN = 5
} ow_mouse_axis_code;

typedef enum ow_pov_dir_code {
    OW_POV_UP    = 0,
    OW_POV_RIGHT = 1,
    OW_POV_DOWN  = 2,
    OW_POV_LEFT  = 3
} ow_pov_dir_code;

/* Canonical gamepad button bit indices inside ow_p3_gamepad_state.buttons. */
typedef enum ow_pad_btn_bit {
    OW_PAD_BTN_SOUTH = 0,
    OW_PAD_BTN_EAST,
    OW_PAD_BTN_WEST,
    OW_PAD_BTN_NORTH,
    OW_PAD_BTN_LB,
    OW_PAD_BTN_RB,
    OW_PAD_BTN_BACK,
    OW_PAD_BTN_START,
    OW_PAD_BTN_GUIDE,
    OW_PAD_BTN_LSTICK,
    OW_PAD_BTN_RSTICK,
    OW_PAD_BTN_LT_DIGITAL,
    OW_PAD_BTN_RT_DIGITAL,
    OW_PAD_BTN_MISC1,
    OW_PAD_BTN_PADDLE1,
    OW_PAD_BTN_PADDLE2,
    OW_PAD_BTN_PADDLE3,
    OW_PAD_BTN_PADDLE4,
    OW_PAD_BTN_TOUCHPAD,
    OW_PAD_BTN_COUNT
} ow_pad_btn_bit;

typedef struct ow_input_binding {
    uint8_t  device; /* ow_bind_device */
    uint8_t  pad0;
    uint16_t code;
} ow_input_binding;

typedef struct ow_rebind_table {
    ow_input_binding slots[OW_ACT_COUNT][OW_REBIND_SLOTS];
} ow_rebind_table;

/* Populate default Outwars Keyboard + Mouse + Gamepad bindings. */
void ow_rebind_init_defaults(ow_rebind_table *table);

/* Live runtime rebinding (slot_idx: 0=primary, 1=secondary). Returns 0 on OK, -1 on bad args. */
int ow_rebind_set(ow_rebind_table *table, uint32_t action_id, uint32_t slot_idx,
                  ow_input_binding binding);
int ow_rebind_clear(ow_rebind_table *table, uint32_t action_id, uint32_t slot_idx);
ow_input_binding ow_rebind_get(const ow_rebind_table *table, uint32_t action_id,
                               uint32_t slot_idx);

/* Canonical action names & reverse lookup (case-insensitive). */
const char *ow_rebind_action_name(uint32_t action_id);
int ow_rebind_action_from_name(const char *name); /* returns -1 if unknown */

/* Format/parse a single binding descriptor (e.g. "KEY:W", "MOUSE_BTN:LEFT",
 * "MOUSE_AXIS:X_POS", "PAD_BTN:SOUTH", "PAD_AXIS:LX_NEG", "PAD_POV:UP", "NONE"). */
int ow_rebind_format_binding(ow_input_binding b, char *out_buf, size_t out_cap);
int ow_rebind_parse_binding(const char *text, ow_input_binding *out_b);

/* Human-editable INI serialization / deserialization (in-memory & file).
 * Returns 0 on success, negative on error. */
int ow_rebind_serialize_ini(const ow_rebind_table *table, char *out_buf,
                            size_t out_cap, size_t *out_written);
int ow_rebind_parse_ini(ow_rebind_table *table, const char *ini_text);
int ow_rebind_save_ini(const ow_rebind_table *table, const char *path);
int ow_rebind_load_ini(ow_rebind_table *table, const char *path);

/* Evaluate a logical action across live immediate keyboard (256B DIK),
 * pointer state, and gamepad state. Returns 0..255 activation magnitude. */
uint8_t ow_rebind_eval_action(const ow_rebind_table *table, uint32_t action_id,
                              const uint8_t dik_state[256],
                              const ow_p3_pointer_state *ptr,
                              const ow_p3_gamepad_state *pad);

#ifdef __cplusplus
}
#endif

#endif /* OW_REBIND_H */
