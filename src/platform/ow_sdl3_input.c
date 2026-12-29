#include "platform/ow_input.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct ow_input_ctx {
    int               sdl_initialized;
    int               quit_requested;
    uint8_t           dik_state[256];
    ow_special_keys   special;

    /* Ring buffer of buffered DIK press/release events */
    ow_p3_dik_event   event_queue[OW_INPUT_EVENT_QUEUE_CAP];
    uint32_t          ev_head;
    uint32_t          ev_count;

    /* Raw relative mouse accumulator (sub-pixel remainder preserved) */
    double            mouse_acc_x;
    double            mouse_acc_y;
    double            mouse_acc_wheel; /* fine wheels send parts of a notch */
    uint32_t          mouse_buttons;   /* bits 0..4: L, R, M, X1, X2 */

    /* What somebody has written, while that is wanted */
    char              text[128];
    size_t            text_size;
    int               writes;

    /* What has gone down since somebody has read it last. A click may be over before that. */
    uint32_t          buttons_pressed;
    uint8_t           dik_pressed[256];

    /* Gamepad state (live SDL_Gamepad or synthetic override) */
    SDL_Gamepad      *gamepad;
    SDL_JoystickID    gamepad_id;
    ow_gamepad_config pad_cfg;
    int               has_synthetic_pad;
    ow_gamepad_raw    synthetic_pad;
    ow_p3_gamepad_state pad_state;

    /* Runtime logical bindings */
    ow_rebind_table   bindings;
};

void ow_gamepad_config_defaults(ow_gamepad_config *cfg)
{
    if (!cfg) {
        return;
    }
    cfg->stick_deadzone    = 0.15f;
    cfg->stick_saturation  = 0.95f;
    cfg->response_curve    = 1.6f;
    cfg->trigger_threshold = 0.08f;
    cfg->invert_right_y    = 0;
}

static float clampf_unit(float v)
{
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static float normalize_s16_axis(int16_t raw)
{
    if (raw < 0) {
        float v = (float)raw / 32768.0f;
        return (v < -1.0f) ? -1.0f : v;
    }
    return (float)raw / 32767.0f;
}

static uint8_t float_to_u8(float mag)
{
    float c = clampf_unit(mag);
    int v = (int)lroundf(c * 255.0f);
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return (uint8_t)v;
}

static void eval_stick_radial(int16_t raw_x, int16_t raw_y,
                              const ow_gamepad_config *cfg,
                              int invert_y,
                              uint8_t out_half_axes[4])
{
    float x = normalize_s16_axis(raw_x);
    float y = normalize_s16_axis(raw_y);
    float dz = cfg->stick_deadzone;
    float sat = cfg->stick_saturation;
    float curve = cfg->response_curve;
    float r;

    if (invert_y) {
        y = -y;
    }
    if (dz < 0.0f) dz = 0.0f;
    if (dz > 0.9f) dz = 0.9f;
    if (sat <= dz + 0.01f) sat = 1.0f;
    if (sat > 1.0f) sat = 1.0f;
    if (curve < 1.0f) curve = 1.0f;

    r = sqrtf(x * x + y * y);
    if (r <= dz || r < 1e-6f) {
        out_half_axes[0] = 0u;
        out_half_axes[1] = 0u;
        out_half_axes[2] = 0u;
        out_half_axes[3] = 0u;
        return;
    }

    {
        float norm = clampf_unit((r - dz) / (sat - dz));
        float curved = powf(norm, curve);
        float sx = (x / r) * curved;
        float sy = (y / r) * curved;

        /* Outwars half-axis ordering: +X, -X, +Y, -Y */
        out_half_axes[0] = (sx > 0.0f) ? float_to_u8(sx) : 0u;
        out_half_axes[1] = (sx < 0.0f) ? float_to_u8(-sx) : 0u;
        out_half_axes[2] = (sy > 0.0f) ? float_to_u8(sy) : 0u;
        out_half_axes[3] = (sy < 0.0f) ? float_to_u8(-sy) : 0u;
    }
}

static uint8_t eval_trigger(int16_t raw, const ow_gamepad_config *cfg)
{
    float v = (raw <= 0) ? 0.0f : ((float)raw / 32767.0f);
    float th = cfg->trigger_threshold;
    if (th < 0.0f) th = 0.0f;
    if (th > 0.9f) th = 0.9f;
    if (v <= th) {
        return 0u;
    }
    return float_to_u8((v - th) / (1.0f - th));
}

static int32_t eval_dpad_pov(uint8_t up, uint8_t down, uint8_t left, uint8_t right)
{
    int dy = (down ? 1 : 0) - (up ? 1 : 0);
    int dx = (right ? 1 : 0) - (left ? 1 : 0);
    if (dx == 0 && dy == 0) return -1;
    if (dx == 0 && dy < 0)  return 0;
    if (dx > 0 && dy < 0)   return 4500;
    if (dx > 0 && dy == 0)  return 9000;
    if (dx > 0 && dy > 0)   return 13500;
    if (dx == 0 && dy > 0)  return 18000;
    if (dx < 0 && dy > 0)   return 22500;
    if (dx < 0 && dy == 0)  return 27000;
    return 31500; /* dx < 0 && dy < 0 */
}

void ow_input_eval_gamepad_raw(const ow_gamepad_raw *raw,
                               const ow_gamepad_config *cfg,
                               ow_p3_gamepad_state *out_state)
{
    ow_gamepad_config defaults;
    const ow_gamepad_config *c;
    uint8_t lt, rt;

    if (!out_state) {
        return;
    }
    memset(out_state, 0, sizeof(*out_state));
    out_state->pov_angle = -1;

    if (!raw || !raw->connected) {
        return;
    }
    if (cfg) {
        c = cfg;
    } else {
        ow_gamepad_config_defaults(&defaults);
        c = &defaults;
    }

    out_state->connected = 1u;
    eval_stick_radial(raw->left_x, raw->left_y, c, 0, &out_state->half_axes[0]);
    eval_stick_radial(raw->right_x, raw->right_y, c, c->invert_right_y, &out_state->half_axes[4]);

    lt = eval_trigger(raw->left_trigger, c);
    rt = eval_trigger(raw->right_trigger, c);
    out_state->half_axes[8]  = lt;
    out_state->half_axes[9]  = 0u;
    out_state->half_axes[10] = rt;
    out_state->half_axes[11] = 0u;

    out_state->buttons = raw->buttons_mask;
    if (lt > 0u) {
        out_state->buttons |= (1u << OW_PAD_BTN_LT_DIGITAL);
    }
    if (rt > 0u) {
        out_state->buttons |= (1u << OW_PAD_BTN_RT_DIGITAL);
    }

    out_state->pov_angle = eval_dpad_pov(raw->dpad_up, raw->dpad_down,
                                         raw->dpad_left, raw->dpad_right);
}

static void enqueue_dik_event(ow_input_ctx *ctx, uint8_t dik, int pressed, uint32_t ts)
{
    uint32_t tail;
    if (dik == OW_DIK_NONE) {
        return;
    }
    if (ctx->ev_count >= OW_INPUT_EVENT_QUEUE_CAP) {
        /* Drop oldest event to keep most recent inputs */
        ctx->ev_head = (ctx->ev_head + 1u) % OW_INPUT_EVENT_QUEUE_CAP;
        ctx->ev_count--;
    }
    tail = (ctx->ev_head + ctx->ev_count) % OW_INPUT_EVENT_QUEUE_CAP;
    ctx->event_queue[tail].dik_code  = (uint32_t)dik;
    ctx->event_queue[tail].pressed   = pressed ? 0x80u : 0x00u;
    ctx->event_queue[tail].timestamp = ts;
    ctx->ev_count++;
}

static void record_key_transition(ow_input_ctx *ctx, int sdl_scancode,
                                  int pressed, uint32_t ts)
{
    uint8_t dik = ow_sdl_scancode_to_dik(sdl_scancode);

    if (sdl_scancode == SDL_SCANCODE_PAUSE) {
        ctx->special.pause_down = pressed ? 1u : 0u;
    } else if (sdl_scancode == SDL_SCANCODE_PRINTSCREEN ||
               sdl_scancode == SDL_SCANCODE_SYSREQ) {
        ctx->special.prtsc_down = pressed ? 1u : 0u;
        /* Outwars 0x4F3870 mirrors PrintScreen at scan 0x54 as well as DIK_SYSRQ */
        ctx->dik_state[OW_DIK_OUTWARS_PRTSC] = pressed ? 0x80u : 0x00u;
    } else if (sdl_scancode == SDL_SCANCODE_F10) {
        ctx->special.f10_down = pressed ? 1u : 0u;
    }

    if (dik != OW_DIK_NONE) {
        ctx->dik_state[dik] = pressed ? 0x80u : 0x00u;
        if (pressed) ctx->dik_pressed[dik] = 0x80u;
        enqueue_dik_event(ctx, dik, pressed, ts);
    }
}

static void try_open_first_gamepad(ow_input_ctx *ctx)
{
    int count = 0;
    SDL_JoystickID *ids;

    if (!ctx->sdl_initialized || ctx->gamepad) {
        return;
    }
    ids = SDL_GetGamepads(&count);
    if (!ids) {
        return;
    }
    if (count > 0) {
        SDL_Gamepad *gp = SDL_OpenGamepad(ids[0]);
        if (gp) {
            ctx->gamepad = gp;
            ctx->gamepad_id = ids[0];
        }
    }
    SDL_free(ids);
}

static void sample_sdl_gamepad(ow_input_ctx *ctx, ow_gamepad_raw *out_raw)
{
    SDL_Gamepad *gp = ctx->gamepad;
    uint32_t mask = 0u;

    memset(out_raw, 0, sizeof(*out_raw));
    if (!gp || !SDL_GamepadConnected(gp)) {
        return;
    }

    out_raw->connected     = 1;
    out_raw->left_x        = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTX);
    out_raw->left_y        = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTY);
    out_raw->right_x       = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHTX);
    out_raw->right_y       = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHTY);
    out_raw->left_trigger  = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    out_raw->right_trigger = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);

    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_SOUTH))          mask |= (1u << OW_PAD_BTN_SOUTH);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_EAST))           mask |= (1u << OW_PAD_BTN_EAST);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_WEST))           mask |= (1u << OW_PAD_BTN_WEST);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_NORTH))          mask |= (1u << OW_PAD_BTN_NORTH);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER))  mask |= (1u << OW_PAD_BTN_LB);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) mask |= (1u << OW_PAD_BTN_RB);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_BACK))           mask |= (1u << OW_PAD_BTN_BACK);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_START))          mask |= (1u << OW_PAD_BTN_START);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_GUIDE))          mask |= (1u << OW_PAD_BTN_GUIDE);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_LEFT_STICK))     mask |= (1u << OW_PAD_BTN_LSTICK);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_RIGHT_STICK))    mask |= (1u << OW_PAD_BTN_RSTICK);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_MISC1))          mask |= (1u << OW_PAD_BTN_MISC1);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1))  mask |= (1u << OW_PAD_BTN_PADDLE1);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1))   mask |= (1u << OW_PAD_BTN_PADDLE2);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2))  mask |= (1u << OW_PAD_BTN_PADDLE3);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2))   mask |= (1u << OW_PAD_BTN_PADDLE4);
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_TOUCHPAD))       mask |= (1u << OW_PAD_BTN_TOUCHPAD);

    out_raw->buttons_mask = mask;
    out_raw->dpad_up    = SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_UP) ? 1u : 0u;
    out_raw->dpad_down  = SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_DOWN) ? 1u : 0u;
    out_raw->dpad_left  = SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_LEFT) ? 1u : 0u;
    out_raw->dpad_right = SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) ? 1u : 0u;
}

int ow_input_create(ow_input_ctx **out_ctx, int init_sdl_subsystems)
{
    ow_input_ctx *ctx;

    if (!out_ctx) {
        return -1;
    }
    *out_ctx = NULL;

    ctx = (ow_input_ctx *)calloc(1u, sizeof(*ctx));
    if (!ctx) {
        return -1;
    }
    ow_gamepad_config_defaults(&ctx->pad_cfg);
    ow_rebind_init_defaults(&ctx->bindings);
    ctx->pad_state.pov_angle = -1;

    /* Disable OS pointer acceleration scaling for raw relative mouse motion. */
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "0");

    if (init_sdl_subsystems) {
        if (!SDL_InitSubSystem(SDL_INIT_EVENTS)) {
            free(ctx);
            return -1;
        }
        /* Gamepad subsystem is optional (headless containers may lack udev/HID). */
        (void)SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        ctx->sdl_initialized = 1;
        try_open_first_gamepad(ctx);
    }

    *out_ctx = ctx;
    return 0;
}

void ow_input_destroy(ow_input_ctx *ctx)
{
    if (!ctx) {
        return;
    }
    if (ctx->gamepad) {
        SDL_CloseGamepad(ctx->gamepad);
        ctx->gamepad = NULL;
    }
    if (ctx->sdl_initialized) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        SDL_QuitSubSystem(SDL_INIT_EVENTS);
        ctx->sdl_initialized = 0;
    }
    free(ctx);
}

int ow_input_hold_pointer(ow_input_ctx *ctx, int hold)
{
    SDL_Window *win;
    if (ctx == NULL || !ctx->sdl_initialized || (win = SDL_GetKeyboardFocus()) == NULL) return 0;
    if (SDL_GetWindowRelativeMouseMode(win) != (hold != 0) && SDL_SetWindowRelativeMouseMode(win, hold != 0)) {
        SDL_PumpEvents(); /* what it has gone until now is not meant for what comes */
        SDL_FlushEvent(SDL_EVENT_MOUSE_MOTION);
        ctx->mouse_acc_x = ctx->mouse_acc_y = 0.0;
    }
    return SDL_GetWindowRelativeMouseMode(win);
}

void ow_input_write(ow_input_ctx *ctx, int wanted)
{
    SDL_Window *win;
    if (ctx == NULL || !ctx->sdl_initialized) return;
    if (wanted == 1 && SDL_HasScreenKeyboardSupport()) wanted = 0;
    if ((wanted != 0) == ctx->writes || (win = SDL_GetKeyboardFocus()) == NULL) return;
    if (!(wanted ? SDL_StartTextInput(win) : SDL_StopTextInput(win))) return;
    ctx->writes    = wanted != 0;
    ctx->text_size = 0u;
}

static void record_text(ow_input_ctx *ctx, const char *text)
{
    for (; *text != '\0' && ctx->text_size < sizeof ctx->text; text++)
        if ((*text >= ' ' && *text <= '~') || *text == '\b') ctx->text[ctx->text_size++] = *text;
}

size_t ow_input_read_text(ow_input_ctx *ctx, char *out, size_t cap)
{
    size_t n;
    if (ctx == NULL || cap == 0u) return 0u;
    n = ctx->text_size < cap ? ctx->text_size : cap - 1u;
    memcpy(out, ctx->text, n);
    out[n]         = '\0';
    ctx->text_size = 0u;
    return n;
}

int ow_input_pointer_place(const ow_input_ctx *ctx, float place[2], int32_t size[2])
{
    SDL_Window *win;
    int points[2], pixels[2];
    if (ctx == NULL || !ctx->sdl_initialized || (win = SDL_GetMouseFocus()) == NULL ||
        !SDL_GetWindowSize(win, &points[0], &points[1]) || !SDL_GetWindowSizeInPixels(win, &pixels[0], &pixels[1]) ||
        points[0] <= 0 || points[1] <= 0)
        return 0;
    (void)SDL_GetMouseState(&place[0], &place[1]);
    place[0] = place[0] * (float)pixels[0] / (float)points[0];
    place[1] = place[1] * (float)pixels[1] / (float)points[1];
    size[0]  = pixels[0];
    size[1]  = pixels[1];
    return 1;
}

static void record_button(ow_input_ctx *ctx, uint32_t bit, int pressed)
{
    if (pressed) {
        ctx->mouse_buttons   |= bit;
        ctx->buttons_pressed |= bit;
    } else {
        ctx->mouse_buttons &= ~bit;
    }
}

static uint32_t sdl_mouse_button_bit(uint8_t sdl_button)
{
    switch (sdl_button) {
    case SDL_BUTTON_LEFT:   return 1u << 0;
    case SDL_BUTTON_RIGHT:  return 1u << 1;
    case SDL_BUTTON_MIDDLE: return 1u << 2;
    case SDL_BUTTON_X1:     return 1u << 3;
    case SDL_BUTTON_X2:     return 1u << 4;
    default:                return 0u;
    }
}

int ow_input_pump_events(ow_input_ctx *ctx)
{
    SDL_Event ev;

    if (!ctx) {
        return 0;
    }
    if (!ctx->sdl_initialized) {
        return ctx->quit_requested ? 0 : 1;
    }

    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
        case SDL_EVENT_QUIT:
            ctx->quit_requested = 1;
            break;
        case SDL_EVENT_KEY_DOWN:
            if (!ev.key.repeat) {
                record_key_transition(ctx, (int)ev.key.scancode, 1,
                                      (uint32_t)(ev.key.timestamp / 1000000ull));
            } else if (ctx->writes && ev.key.scancode == SDL_SCANCODE_BACKSPACE) {
                record_text(ctx, "\b");
            }
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (ctx->writes) record_text(ctx, ev.text.text);
            break;
        case SDL_EVENT_KEY_UP:
            record_key_transition(ctx, (int)ev.key.scancode, 0,
                                  (uint32_t)(ev.key.timestamp / 1000000ull));
            break;
        case SDL_EVENT_MOUSE_MOTION:
            ctx->mouse_acc_x += (double)ev.motion.xrel;
            ctx->mouse_acc_y += (double)ev.motion.yrel;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            record_button(ctx, sdl_mouse_button_bit(ev.button.button), 1);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            record_button(ctx, sdl_mouse_button_bit(ev.button.button), 0);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            ctx->mouse_acc_wheel += (double)ev.wheel.y;
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!ctx->gamepad) {
                SDL_Gamepad *gp = SDL_OpenGamepad(ev.gdevice.which);
                if (gp) {
                    ctx->gamepad = gp;
                    ctx->gamepad_id = ev.gdevice.which;
                }
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (ctx->gamepad && ctx->gamepad_id == ev.gdevice.which) {
                SDL_CloseGamepad(ctx->gamepad);
                ctx->gamepad = NULL;
                ctx->gamepad_id = 0;
                try_open_first_gamepad(ctx);
            }
            break;
        default:
            break;
        }
    }

    if (!ctx->has_synthetic_pad) {
        ow_gamepad_raw raw;
        sample_sdl_gamepad(ctx, &raw);
        ow_input_eval_gamepad_raw(&raw, &ctx->pad_cfg, &ctx->pad_state);
    }

    return ctx->quit_requested ? 0 : 1;
}

void ow_input_read_dik_state(ow_input_ctx *ctx, uint8_t out_keys[256])
{
    uint32_t i;
    if (!out_keys) {
        return;
    }
    if (!ctx) {
        memset(out_keys, 0, 256u);
        return;
    }
    for (i = 0u; i < 256u; i++) out_keys[i] = ctx->dik_state[i] | ctx->dik_pressed[i];
    memset(ctx->dik_pressed, 0, sizeof(ctx->dik_pressed));
}

void ow_input_read_special_keys(const ow_input_ctx *ctx, ow_special_keys *out_special)
{
    if (!out_special) {
        return;
    }
    if (!ctx) {
        memset(out_special, 0, sizeof(*out_special));
        return;
    }
    *out_special = ctx->special;
}

uint32_t ow_input_read_dik_events(ow_input_ctx *ctx, ow_p3_dik_event *out_events,
                                  uint32_t max_events)
{
    uint32_t n = 0u;
    if (!ctx || !out_events || max_events == 0u) {
        return 0u;
    }
    while (n < max_events && ctx->ev_count > 0u) {
        out_events[n++] = ctx->event_queue[ctx->ev_head];
        ctx->ev_head = (ctx->ev_head + 1u) % OW_INPUT_EVENT_QUEUE_CAP;
        ctx->ev_count--;
    }
    return n;
}

void ow_input_peek_pointer(const ow_input_ctx *ctx, ow_p3_pointer_state *out_ptr)
{
    if (!out_ptr) {
        return;
    }
    if (!ctx) {
        memset(out_ptr, 0, sizeof(*out_ptr));
        return;
    }
    out_ptr->rel_x   = (int32_t)trunc(ctx->mouse_acc_x);
    out_ptr->rel_y   = (int32_t)trunc(ctx->mouse_acc_y);
    out_ptr->wheel_y = (int32_t)trunc(ctx->mouse_acc_wheel);
    out_ptr->buttons = ctx->mouse_buttons;
}

void ow_input_read_pointer(ow_input_ctx *ctx, ow_p3_pointer_state *out_ptr)
{
    int32_t dx, dy, wheel;
    if (!out_ptr) {
        return;
    }
    if (!ctx) {
        memset(out_ptr, 0, sizeof(*out_ptr));
        return;
    }
    dx = (int32_t)trunc(ctx->mouse_acc_x);
    dy = (int32_t)trunc(ctx->mouse_acc_y);
    wheel = (int32_t)trunc(ctx->mouse_acc_wheel);
    ctx->mouse_acc_x     -= (double)dx;
    ctx->mouse_acc_y     -= (double)dy;
    ctx->mouse_acc_wheel -= (double)wheel;

    out_ptr->rel_x   = dx;
    out_ptr->rel_y   = dy;
    out_ptr->wheel_y = wheel;
    out_ptr->buttons = ctx->mouse_buttons | ctx->buttons_pressed;
    ctx->buttons_pressed = 0u;
}

void ow_input_read_gamepad(ow_input_ctx *ctx, ow_p3_gamepad_state *out_pad)
{
    if (!out_pad) {
        return;
    }
    if (!ctx) {
        memset(out_pad, 0, sizeof(*out_pad));
        out_pad->pov_angle = -1;
        return;
    }
    if (ctx->has_synthetic_pad) {
        ow_input_eval_gamepad_raw(&ctx->synthetic_pad, &ctx->pad_cfg, &ctx->pad_state);
    } else if (ctx->sdl_initialized) {
        ow_gamepad_raw raw;
        sample_sdl_gamepad(ctx, &raw);
        ow_input_eval_gamepad_raw(&raw, &ctx->pad_cfg, &ctx->pad_state);
    }
    *out_pad = ctx->pad_state;
}

void ow_input_set_gamepad_config(ow_input_ctx *ctx, const ow_gamepad_config *cfg)
{
    if (!ctx || !cfg) {
        return;
    }
    ctx->pad_cfg = *cfg;
    if (ctx->has_synthetic_pad) {
        ow_input_eval_gamepad_raw(&ctx->synthetic_pad, &ctx->pad_cfg, &ctx->pad_state);
    }
}

void ow_input_get_gamepad_config(const ow_input_ctx *ctx, ow_gamepad_config *out_cfg)
{
    if (!ctx || !out_cfg) {
        return;
    }
    *out_cfg = ctx->pad_cfg;
}

ow_rebind_table *ow_input_bindings(ow_input_ctx *ctx)
{
    return ctx ? &ctx->bindings : NULL;
}

int ow_input_reload_bindings(ow_input_ctx *ctx, const char *config_path)
{
    if (!ctx) {
        return -1;
    }
    if (!config_path || !*config_path) {
        ow_rebind_init_defaults(&ctx->bindings);
        return 0;
    }
    return ow_rebind_load_ini(&ctx->bindings, config_path);
}

uint8_t ow_input_eval_action(const ow_input_ctx *ctx, uint32_t action_id)
{
    ow_p3_pointer_state ptr;
    if (!ctx) {
        return 0u;
    }
    ow_input_peek_pointer(ctx, &ptr);
    return ow_rebind_eval_action(&ctx->bindings, action_id,
                                 ctx->dik_state, &ptr, &ctx->pad_state);
}

void ow_input_inject_sdl_scancode(ow_input_ctx *ctx, int sdl_scancode,
                                  int pressed, uint32_t timestamp_ms)
{
    if (!ctx) {
        return;
    }
    record_key_transition(ctx, sdl_scancode, pressed, timestamp_ms);
}

void ow_input_inject_mouse_motion(ow_input_ctx *ctx, float rel_x, float rel_y)
{
    if (!ctx) {
        return;
    }
    ctx->mouse_acc_x += (double)rel_x;
    ctx->mouse_acc_y += (double)rel_y;
}

void ow_input_inject_mouse_button(ow_input_ctx *ctx, uint32_t button_index_0_to_4,
                                  int pressed)
{
    if (!ctx || button_index_0_to_4 >= 5u) {
        return;
    }
    record_button(ctx, 1u << button_index_0_to_4, pressed);
}

void ow_input_inject_mouse_wheel(ow_input_ctx *ctx, int32_t wheel_y)
{
    if (!ctx) {
        return;
    }
    ctx->mouse_acc_wheel += (double)wheel_y;
}

void ow_input_inject_gamepad_raw(ow_input_ctx *ctx, const ow_gamepad_raw *raw)
{
    if (!ctx || !raw) {
        return;
    }
    ctx->has_synthetic_pad = 1;
    ctx->synthetic_pad = *raw;
    ow_input_eval_gamepad_raw(&ctx->synthetic_pad, &ctx->pad_cfg, &ctx->pad_state);
}

void ow_input_clear_synthetic_gamepad(ow_input_ctx *ctx)
{
    if (!ctx) {
        return;
    }
    ctx->has_synthetic_pad = 0;
    memset(&ctx->synthetic_pad, 0, sizeof(ctx->synthetic_pad));
    memset(&ctx->pad_state, 0, sizeof(ctx->pad_state));
    ctx->pad_state.pov_angle = -1;
}

/* ---------------------------------------------------------------------------
 * Phase 3 ABI singleton adapter (ow_p3_input_api)
 * --------------------------------------------------------------------------- */

static ow_input_ctx *g_p3_input = NULL;

static int32_t OW_P3_CALL p3_input_init(void)
{
    if (g_p3_input) {
        return 0;
    }
    return (ow_input_create(&g_p3_input, 1) == 0) ? 0 : -1;
}

static void OW_P3_CALL p3_input_shutdown(void)
{
    if (g_p3_input) {
        ow_input_destroy(g_p3_input);
        g_p3_input = NULL;
    }
}

static int32_t OW_P3_CALL p3_input_pump(void)
{
    return g_p3_input ? (int32_t)ow_input_pump_events(g_p3_input) : 1;
}

static void OW_P3_CALL p3_input_read_dik(uint8_t out_keys[256])
{
    ow_input_read_dik_state(g_p3_input, out_keys);
}

static uint32_t OW_P3_CALL p3_input_read_events(ow_p3_dik_event *out_events,
                                                uint32_t max_events)
{
    return ow_input_read_dik_events(g_p3_input, out_events, max_events);
}

static void OW_P3_CALL p3_input_read_pointer(ow_p3_pointer_state *out_ptr)
{
    ow_input_read_pointer(g_p3_input, out_ptr);
}

static void OW_P3_CALL p3_input_read_gamepad(ow_p3_gamepad_state *out_pad)
{
    ow_input_read_gamepad(g_p3_input, out_pad);
}

static int32_t OW_P3_CALL p3_input_reload_bindings(const char *config_path)
{
    return g_p3_input ? (int32_t)ow_input_reload_bindings(g_p3_input, config_path) : -1;
}

void ow_sdl3_input_fill_api(ow_p3_input_api *out_api)
{
    if (!out_api) {
        return;
    }
    out_api->init            = p3_input_init;
    out_api->shutdown        = p3_input_shutdown;
    out_api->pump_events     = p3_input_pump;
    out_api->read_dik_state  = p3_input_read_dik;
    out_api->read_dik_events = p3_input_read_events;
    out_api->read_pointer    = p3_input_read_pointer;
    out_api->read_gamepad    = p3_input_read_gamepad;
    out_api->reload_bindings = p3_input_reload_bindings;
}
