#include "platform/ow_rebind.h"
#include "platform/ow_dik_map.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_action_names[OW_ACT_COUNT] = {
    "move_forward",
    "move_backward",
    "turn_left",
    "turn_right",
    "strafe_left",
    "strafe_right",
    "look_up",
    "look_down",
    "jumpjet",
    "glider",
    "fire_primary",
    "fire_heavy_l",
    "fire_heavy_r",
    "deploy_mine_l",
    "deploy_mine_r",
    "next_weapon",
    "prev_weapon",
    "zoom",
    "target_next",
    "target_prev",
    "target_nearest",
    "radar_toggle",
    "squad_follow",
    "squad_attack",
    "squad_defend",
    "squad_hold",
    "crouch_brake",
    "use_action",
    "pause",
    "screenshot",
    "menu",
    "chat"
};

static const char *const k_mouse_btn_names[5] = {
    "LEFT", "RIGHT", "MIDDLE", "X1", "X2"
};

static const char *const k_mouse_axis_names[6] = {
    "X_POS", "X_NEG", "Y_POS", "Y_NEG", "WHEEL_UP", "WHEEL_DOWN"
};

static const char *const k_pad_btn_names[OW_PAD_BTN_COUNT] = {
    "SOUTH", "EAST", "WEST", "NORTH",
    "LB", "RB", "BACK", "START", "GUIDE",
    "LSTICK", "RSTICK", "LT", "RT",
    "MISC1", "PADDLE1", "PADDLE2", "PADDLE3", "PADDLE4", "TOUCHPAD"
};

static const char *const k_pad_axis_names[12] = {
    "LX_POS", "LX_NEG", "LY_POS", "LY_NEG",
    "RX_POS", "RX_NEG", "RY_POS", "RY_NEG",
    "LT_POS", "LT_NEG", "RT_POS", "RT_NEG"
};

static const char *const k_pov_names[4] = {
    "UP", "RIGHT", "DOWN", "LEFT"
};

static int ci_eq(const char *a, const char *b)
{
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + ('a' - 'A'));
        if (ca != cb) return 0;
    }
    return *a == '\0' && *b == '\0';
}

static ow_input_binding make_bind(ow_bind_device dev, uint16_t code)
{
    ow_input_binding b;
    b.device = (uint8_t)dev;
    b.pad0 = 0;
    b.code = code;
    return b;
}

void ow_rebind_init_defaults(ow_rebind_table *table)
{
    if (!table) {
        return;
    }
    memset(table, 0, sizeof(*table));

    /* Primary: modern WASD + mouse; Secondary: classic Outwars / Gamepad */
    table->slots[OW_ACT_MOVE_FORWARD][0]  = make_bind(OW_BIND_KEY, OW_DIK_W);
    table->slots[OW_ACT_MOVE_FORWARD][1]  = make_bind(OW_BIND_GAMEPAD_AXIS, 3u); /* LY_NEG (up) */

    table->slots[OW_ACT_MOVE_BACKWARD][0] = make_bind(OW_BIND_KEY, OW_DIK_S);
    table->slots[OW_ACT_MOVE_BACKWARD][1] = make_bind(OW_BIND_GAMEPAD_AXIS, 2u); /* LY_POS (down) */

    table->slots[OW_ACT_TURN_LEFT][0]     = make_bind(OW_BIND_MOUSE_AXIS, OW_MOUSE_AXIS_X_NEG);
    table->slots[OW_ACT_TURN_LEFT][1]     = make_bind(OW_BIND_GAMEPAD_AXIS, 5u); /* RX_NEG */

    table->slots[OW_ACT_TURN_RIGHT][0]    = make_bind(OW_BIND_MOUSE_AXIS, OW_MOUSE_AXIS_X_POS);
    table->slots[OW_ACT_TURN_RIGHT][1]    = make_bind(OW_BIND_GAMEPAD_AXIS, 4u); /* RX_POS */

    table->slots[OW_ACT_STRAFE_LEFT][0]   = make_bind(OW_BIND_KEY, OW_DIK_A);
    table->slots[OW_ACT_STRAFE_LEFT][1]   = make_bind(OW_BIND_GAMEPAD_AXIS, 1u); /* LX_NEG */

    table->slots[OW_ACT_STRAFE_RIGHT][0]  = make_bind(OW_BIND_KEY, OW_DIK_D);
    table->slots[OW_ACT_STRAFE_RIGHT][1]  = make_bind(OW_BIND_GAMEPAD_AXIS, 0u); /* LX_POS */

    table->slots[OW_ACT_LOOK_UP][0]       = make_bind(OW_BIND_MOUSE_AXIS, OW_MOUSE_AXIS_Y_NEG);
    table->slots[OW_ACT_LOOK_UP][1]       = make_bind(OW_BIND_GAMEPAD_AXIS, 7u); /* RY_NEG */

    table->slots[OW_ACT_LOOK_DOWN][0]     = make_bind(OW_BIND_MOUSE_AXIS, OW_MOUSE_AXIS_Y_POS);
    table->slots[OW_ACT_LOOK_DOWN][1]     = make_bind(OW_BIND_GAMEPAD_AXIS, 6u); /* RY_POS */

    table->slots[OW_ACT_JUMPJET][0]       = make_bind(OW_BIND_KEY, OW_DIK_SPACE);
    table->slots[OW_ACT_JUMPJET][1]       = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_SOUTH);

    table->slots[OW_ACT_GLIDER][0]        = make_bind(OW_BIND_KEY, OW_DIK_G);
    table->slots[OW_ACT_GLIDER][1]        = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_EAST);

    table->slots[OW_ACT_FIRE_PRIMARY][0]  = make_bind(OW_BIND_MOUSE_BTN, 0u);
    table->slots[OW_ACT_FIRE_PRIMARY][1]  = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_RT_DIGITAL);

    table->slots[OW_ACT_FIRE_HEAVY_L][0]  = make_bind(OW_BIND_MOUSE_BTN, 1u);
    table->slots[OW_ACT_FIRE_HEAVY_L][1]  = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_LT_DIGITAL);

    table->slots[OW_ACT_FIRE_HEAVY_R][0]  = make_bind(OW_BIND_KEY, OW_DIK_Q);
    table->slots[OW_ACT_FIRE_HEAVY_R][1]  = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_RB);

    table->slots[OW_ACT_DEPLOY_MINE_L][0] = make_bind(OW_BIND_KEY, OW_DIK_E);
    table->slots[OW_ACT_DEPLOY_MINE_L][1] = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_LB);

    table->slots[OW_ACT_DEPLOY_MINE_R][0] = make_bind(OW_BIND_KEY, OW_DIK_R);
    table->slots[OW_ACT_DEPLOY_MINE_R][1] = make_bind(OW_BIND_NONE, 0u);

    table->slots[OW_ACT_NEXT_WEAPON][0]   = make_bind(OW_BIND_MOUSE_AXIS, OW_MOUSE_AXIS_WHEEL_UP);
    table->slots[OW_ACT_NEXT_WEAPON][1]   = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_NORTH);

    table->slots[OW_ACT_PREV_WEAPON][0]   = make_bind(OW_BIND_MOUSE_AXIS, OW_MOUSE_AXIS_WHEEL_DOWN);
    table->slots[OW_ACT_PREV_WEAPON][1]   = make_bind(OW_BIND_NONE, 0u);

    table->slots[OW_ACT_ZOOM][0]          = make_bind(OW_BIND_KEY, OW_DIK_Z);
    table->slots[OW_ACT_ZOOM][1]          = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_RSTICK);

    table->slots[OW_ACT_TARGET_NEXT][0]   = make_bind(OW_BIND_KEY, OW_DIK_TAB);
    table->slots[OW_ACT_TARGET_NEXT][1]   = make_bind(OW_BIND_GAMEPAD_POV, OW_POV_RIGHT);

    table->slots[OW_ACT_TARGET_PREV][0]   = make_bind(OW_BIND_KEY, OW_DIK_BACK);
    table->slots[OW_ACT_TARGET_PREV][1]   = make_bind(OW_BIND_GAMEPAD_POV, OW_POV_LEFT);

    table->slots[OW_ACT_TARGET_NEAREST][0]= make_bind(OW_BIND_KEY, OW_DIK_T);
    table->slots[OW_ACT_TARGET_NEAREST][1]= make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_WEST);

    table->slots[OW_ACT_RADAR_TOGGLE][0]  = make_bind(OW_BIND_KEY, OW_DIK_M);
    table->slots[OW_ACT_RADAR_TOGGLE][1]  = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_BACK);

    table->slots[OW_ACT_SQUAD_FOLLOW][0]  = make_bind(OW_BIND_KEY, OW_DIK_F1);
    table->slots[OW_ACT_SQUAD_FOLLOW][1]  = make_bind(OW_BIND_GAMEPAD_POV, OW_POV_UP);

    table->slots[OW_ACT_SQUAD_ATTACK][0]  = make_bind(OW_BIND_KEY, OW_DIK_F2);
    table->slots[OW_ACT_SQUAD_ATTACK][1]  = make_bind(OW_BIND_NONE, 0u);

    table->slots[OW_ACT_SQUAD_DEFEND][0]  = make_bind(OW_BIND_KEY, OW_DIK_F3);
    table->slots[OW_ACT_SQUAD_DEFEND][1]  = make_bind(OW_BIND_NONE, 0u);

    table->slots[OW_ACT_SQUAD_HOLD][0]    = make_bind(OW_BIND_KEY, OW_DIK_F4);
    table->slots[OW_ACT_SQUAD_HOLD][1]    = make_bind(OW_BIND_GAMEPAD_POV, OW_POV_DOWN);

    table->slots[OW_ACT_CROUCH_BRAKE][0]  = make_bind(OW_BIND_KEY, OW_DIK_LCONTROL);
    table->slots[OW_ACT_CROUCH_BRAKE][1]  = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_LSTICK);

    table->slots[OW_ACT_USE_ACTION][0]    = make_bind(OW_BIND_KEY, OW_DIK_F);
    table->slots[OW_ACT_USE_ACTION][1]    = make_bind(OW_BIND_NONE, 0u);

    table->slots[OW_ACT_PAUSE][0]         = make_bind(OW_BIND_KEY, OW_DIK_PAUSE);
    table->slots[OW_ACT_PAUSE][1]         = make_bind(OW_BIND_KEY, OW_DIK_P);

    table->slots[OW_ACT_SCREENSHOT][0]    = make_bind(OW_BIND_KEY, OW_DIK_SYSRQ);
    table->slots[OW_ACT_SCREENSHOT][1]    = make_bind(OW_BIND_KEY, OW_DIK_F12);

    table->slots[OW_ACT_MENU][0]          = make_bind(OW_BIND_KEY, OW_DIK_ESCAPE);
    table->slots[OW_ACT_MENU][1]          = make_bind(OW_BIND_GAMEPAD_BTN, OW_PAD_BTN_START);

    table->slots[OW_ACT_CHAT][0]          = make_bind(OW_BIND_KEY, OW_DIK_RETURN);
    table->slots[OW_ACT_CHAT][1]          = make_bind(OW_BIND_NONE, 0u);
}

int ow_rebind_set(ow_rebind_table *table, uint32_t action_id, uint32_t slot_idx,
                  ow_input_binding binding)
{
    if (!table || action_id >= (uint32_t)OW_ACT_COUNT || slot_idx >= OW_REBIND_SLOTS) {
        return -1;
    }
    table->slots[action_id][slot_idx] = binding;
    return 0;
}

int ow_rebind_clear(ow_rebind_table *table, uint32_t action_id, uint32_t slot_idx)
{
    return ow_rebind_set(table, action_id, slot_idx, make_bind(OW_BIND_NONE, 0u));
}

ow_input_binding ow_rebind_get(const ow_rebind_table *table, uint32_t action_id,
                               uint32_t slot_idx)
{
    if (!table || action_id >= (uint32_t)OW_ACT_COUNT || slot_idx >= OW_REBIND_SLOTS) {
        return make_bind(OW_BIND_NONE, 0u);
    }
    return table->slots[action_id][slot_idx];
}

const char *ow_rebind_action_name(uint32_t action_id)
{
    if (action_id >= (uint32_t)OW_ACT_COUNT) {
        return NULL;
    }
    return k_action_names[action_id];
}

int ow_rebind_action_from_name(const char *name)
{
    uint32_t i;
    if (!name || !*name) {
        return -1;
    }
    for (i = 0; i < (uint32_t)OW_ACT_COUNT; ++i) {
        if (ci_eq(name, k_action_names[i])) {
            return (int)i;
        }
    }
    return -1;
}

int ow_rebind_format_binding(ow_input_binding b, char *out_buf, size_t out_cap)
{
    int n = 0;
    if (!out_buf || out_cap < 8u) {
        return -1;
    }
    switch ((ow_bind_device)b.device) {
    case OW_BIND_NONE:
        n = snprintf(out_buf, out_cap, "NONE");
        break;
    case OW_BIND_KEY: {
        const char *kname = ow_dik_name((uint8_t)b.code);
        if (kname) {
            n = snprintf(out_buf, out_cap, "KEY:%s", kname);
        } else {
            n = snprintf(out_buf, out_cap, "KEY:0x%02X", (unsigned)(b.code & 0xFFu));
        }
        break;
    }
    case OW_BIND_MOUSE_BTN:
        if (b.code < 5u) {
            n = snprintf(out_buf, out_cap, "MOUSE_BTN:%s", k_mouse_btn_names[b.code]);
        } else {
            return -1;
        }
        break;
    case OW_BIND_MOUSE_AXIS:
        if (b.code < 6u) {
            n = snprintf(out_buf, out_cap, "MOUSE_AXIS:%s", k_mouse_axis_names[b.code]);
        } else {
            return -1;
        }
        break;
    case OW_BIND_GAMEPAD_BTN:
        if (b.code < (uint16_t)OW_PAD_BTN_COUNT) {
            n = snprintf(out_buf, out_cap, "PAD_BTN:%s", k_pad_btn_names[b.code]);
        } else if (b.code < 32u) {
            n = snprintf(out_buf, out_cap, "PAD_BTN:%u", (unsigned)b.code);
        } else {
            return -1;
        }
        break;
    case OW_BIND_GAMEPAD_AXIS:
        if (b.code < 12u) {
            n = snprintf(out_buf, out_cap, "PAD_AXIS:%s", k_pad_axis_names[b.code]);
        } else {
            return -1;
        }
        break;
    case OW_BIND_GAMEPAD_POV:
        if (b.code < 4u) {
            n = snprintf(out_buf, out_cap, "PAD_POV:%s", k_pov_names[b.code]);
        } else {
            return -1;
        }
        break;
    default:
        return -1;
    }
    if (n < 0 || (size_t)n >= out_cap) {
        return -1;
    }
    return 0;
}

static void trim_inplace(char *s)
{
    char *start = s;
    size_t len;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1u);
    }
    len = strlen(s);
    while (len > 0u && isspace((unsigned char)s[len - 1u])) {
        s[--len] = '\0';
    }
}

int ow_rebind_parse_binding(const char *text, ow_input_binding *out_b)
{
    char buf[128];
    char *colon;
    size_t i;

    if (!text || !out_b) {
        return -1;
    }
    if (strlen(text) >= sizeof(buf)) {
        return -1;
    }
    strcpy(buf, text);
    trim_inplace(buf);

    if (buf[0] == '\0' || ci_eq(buf, "NONE")) {
        *out_b = make_bind(OW_BIND_NONE, 0u);
        return 0;
    }

    colon = strchr(buf, ':');
    if (!colon) {
        /* Convenience fallback: bare key name */
        uint8_t dik = ow_dik_from_name(buf);
        if (dik != OW_DIK_NONE) {
            *out_b = make_bind(OW_BIND_KEY, dik);
            return 0;
        }
        return -1;
    }

    *colon = '\0';
    {
        char *dev = buf;
        char *val = colon + 1;
        trim_inplace(dev);
        trim_inplace(val);

        if (ci_eq(dev, "KEY")) {
            uint8_t dik = ow_dik_from_name(val);
            if (dik == OW_DIK_NONE && (val[0] == '0' && (val[1] == 'x' || val[1] == 'X'))) {
                char *endp = NULL;
                unsigned long raw = strtoul(val, &endp, 16);
                if (endp && *endp == '\0' && raw >= 1ul && raw <= 0xEDul) {
                    dik = (uint8_t)raw;
                }
            }
            if (dik == OW_DIK_NONE) {
                return -1;
            }
            *out_b = make_bind(OW_BIND_KEY, dik);
            return 0;
        }
        if (ci_eq(dev, "MOUSE_BTN")) {
            for (i = 0; i < 5u; ++i) {
                if (ci_eq(val, k_mouse_btn_names[i])) {
                    *out_b = make_bind(OW_BIND_MOUSE_BTN, (uint16_t)i);
                    return 0;
                }
            }
            return -1;
        }
        if (ci_eq(dev, "MOUSE_AXIS")) {
            for (i = 0; i < 6u; ++i) {
                if (ci_eq(val, k_mouse_axis_names[i])) {
                    *out_b = make_bind(OW_BIND_MOUSE_AXIS, (uint16_t)i);
                    return 0;
                }
            }
            return -1;
        }
        if (ci_eq(dev, "PAD_BTN")) {
            for (i = 0; i < (size_t)OW_PAD_BTN_COUNT; ++i) {
                if (ci_eq(val, k_pad_btn_names[i])) {
                    *out_b = make_bind(OW_BIND_GAMEPAD_BTN, (uint16_t)i);
                    return 0;
                }
            }
            {
                char *endp = NULL;
                unsigned long idx = strtoul(val, &endp, 10);
                if (endp && *endp == '\0' && idx < 32ul) {
                    *out_b = make_bind(OW_BIND_GAMEPAD_BTN, (uint16_t)idx);
                    return 0;
                }
            }
            return -1;
        }
        if (ci_eq(dev, "PAD_AXIS")) {
            for (i = 0; i < 12u; ++i) {
                if (ci_eq(val, k_pad_axis_names[i])) {
                    *out_b = make_bind(OW_BIND_GAMEPAD_AXIS, (uint16_t)i);
                    return 0;
                }
            }
            return -1;
        }
        if (ci_eq(dev, "PAD_POV")) {
            for (i = 0; i < 4u; ++i) {
                if (ci_eq(val, k_pov_names[i])) {
                    *out_b = make_bind(OW_BIND_GAMEPAD_POV, (uint16_t)i);
                    return 0;
                }
            }
            return -1;
        }
    }
    return -1;
}

int ow_rebind_serialize_ini(const ow_rebind_table *table, char *out_buf,
                            size_t out_cap, size_t *out_written)
{
    size_t pos = 0;
    uint32_t i;
    int n;

    if (!table || !out_buf || out_cap == 0u) {
        return -1;
    }

    n = snprintf(out_buf + pos, out_cap - pos,
                 "; OpenOutwars Phase 3 Input Bindings\n[bindings]\n");
    if (n < 0 || (size_t)n >= out_cap - pos) {
        return -1;
    }
    pos += (size_t)n;

    for (i = 0; i < (uint32_t)OW_ACT_COUNT; ++i) {
        char pbuf[64];
        char sbuf[64];
        if (ow_rebind_format_binding(table->slots[i][0], pbuf, sizeof(pbuf)) != 0 ||
            ow_rebind_format_binding(table->slots[i][1], sbuf, sizeof(sbuf)) != 0) {
            return -1;
        }
        n = snprintf(out_buf + pos, out_cap - pos, "%s = %s, %s\n",
                     k_action_names[i], pbuf, sbuf);
        if (n < 0 || (size_t)n >= out_cap - pos) {
            return -1;
        }
        pos += (size_t)n;
    }

    if (out_written) {
        *out_written = pos;
    }
    return 0;
}

int ow_rebind_parse_ini(ow_rebind_table *table, const char *ini_text)
{
    const char *p;
    int in_bindings = 1; /* Allow flat key=value even without [bindings] header */

    if (!table || !ini_text) {
        return -1;
    }

    p = ini_text;
    while (*p) {
        char line[256];
        size_t len = 0;
        while (*p && *p != '\n' && *p != '\r') {
            if (len + 1u < sizeof(line)) {
                line[len++] = *p;
            }
            p++;
        }
        line[len] = '\0';
        while (*p == '\n' || *p == '\r') {
            p++;
        }

        /* Strip comments starting with ';' or '#' */
        {
            char *semi = strchr(line, ';');
            char *hash = strchr(line, '#');
            if (semi) *semi = '\0';
            if (hash) *hash = '\0';
        }
        trim_inplace(line);
        if (line[0] == '\0') {
            continue;
        }
        if (line[0] == '[') {
            char *end = strchr(line, ']');
            if (!end) {
                return -1;
            }
            *end = '\0';
            in_bindings = ci_eq(line + 1, "bindings");
            continue;
        }
        if (!in_bindings) {
            continue;
        }

        {
            char *eq = strchr(line, '=');
            char *key;
            char *val;
            char *comma;
            int act;
            ow_input_binding primary;
            ow_input_binding secondary;

            if (!eq) {
                return -1;
            }
            *eq = '\0';
            key = line;
            val = eq + 1;
            trim_inplace(key);
            trim_inplace(val);

            act = ow_rebind_action_from_name(key);
            if (act < 0) {
                /* Unknown key: ignore gracefully for forward compatibility */
                continue;
            }

            secondary = make_bind(OW_BIND_NONE, 0u);
            comma = strchr(val, ',');
            if (comma) {
                *comma = '\0';
                if (ow_rebind_parse_binding(val, &primary) != 0 ||
                    ow_rebind_parse_binding(comma + 1, &secondary) != 0) {
                    return -1;
                }
            } else {
                if (ow_rebind_parse_binding(val, &primary) != 0) {
                    return -1;
                }
            }
            table->slots[act][0] = primary;
            table->slots[act][1] = secondary;
        }
    }
    return 0;
}

int ow_rebind_save_ini(const ow_rebind_table *table, const char *path)
{
    char buf[8192];
    size_t written = 0;
    FILE *fp;

    if (!table || !path || !*path) {
        return -1;
    }
    if (ow_rebind_serialize_ini(table, buf, sizeof(buf), &written) != 0) {
        return -1;
    }
    fp = fopen(path, "wb");
    if (!fp) {
        return -1;
    }
    if (fwrite(buf, 1u, written, fp) != written) {
        fclose(fp);
        return -1;
    }
    if (fclose(fp) != 0) {
        return -1;
    }
    return 0;
}

int ow_rebind_load_ini(ow_rebind_table *table, const char *path)
{
    FILE *fp;
    long sz;
    char *buf;
    int rc;

    if (!table || !path || !*path) {
        return -1;
    }
    fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    sz = ftell(fp);
    if (sz < 0 || sz > 262144L) {
        fclose(fp);
        return -1;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(fp);
        return -1;
    }
    if (sz > 0 && fread(buf, 1u, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return -1;
    }
    buf[sz] = '\0';
    fclose(fp);

    rc = ow_rebind_parse_ini(table, buf);
    free(buf);
    return rc;
}

static uint8_t clamp_mag_i32(int32_t v)
{
    if (v <= 0) return 0u;
    if (v > 255) return 255u;
    return (uint8_t)v;
}

static uint8_t eval_single(ow_input_binding b,
                           const uint8_t dik_state[256],
                           const ow_p3_pointer_state *ptr,
                           const ow_p3_gamepad_state *pad)
{
    switch ((ow_bind_device)b.device) {
    case OW_BIND_NONE:
        return 0u;
    case OW_BIND_KEY:
        if (!dik_state || b.code == 0u || b.code >= 256u) {
            return 0u;
        }
        return (dik_state[b.code] & 0x80u) ? 255u : 0u;
    case OW_BIND_MOUSE_BTN:
        if (!ptr || b.code >= 5u) {
            return 0u;
        }
        return (ptr->buttons & (1u << b.code)) ? 255u : 0u;
    case OW_BIND_MOUSE_AXIS:
        if (!ptr) {
            return 0u;
        }
        switch ((ow_mouse_axis_code)b.code) {
        case OW_MOUSE_AXIS_X_POS:     return clamp_mag_i32(ptr->rel_x);
        case OW_MOUSE_AXIS_X_NEG:     return clamp_mag_i32(-ptr->rel_x);
        case OW_MOUSE_AXIS_Y_POS:     return clamp_mag_i32(ptr->rel_y);
        case OW_MOUSE_AXIS_Y_NEG:     return clamp_mag_i32(-ptr->rel_y);
        case OW_MOUSE_AXIS_WHEEL_UP:  return (ptr->wheel_y > 0) ? 255u : 0u;
        case OW_MOUSE_AXIS_WHEEL_DOWN:return (ptr->wheel_y < 0) ? 255u : 0u;
        default: return 0u;
        }
    case OW_BIND_GAMEPAD_BTN:
        if (!pad || !pad->connected || b.code >= 32u) {
            return 0u;
        }
        return (pad->buttons & (1u << b.code)) ? 255u : 0u;
    case OW_BIND_GAMEPAD_AXIS:
        if (!pad || !pad->connected || b.code >= 12u) {
            return 0u;
        }
        return pad->half_axes[b.code];
    case OW_BIND_GAMEPAD_POV:
        if (!pad || !pad->connected || pad->pov_angle < 0) {
            return 0u;
        }
        switch ((ow_pov_dir_code)b.code) {
        case OW_POV_UP:
            return (pad->pov_angle == 0 || pad->pov_angle == 4500 || pad->pov_angle == 31500) ? 255u : 0u;
        case OW_POV_RIGHT:
            return (pad->pov_angle == 4500 || pad->pov_angle == 9000 || pad->pov_angle == 13500) ? 255u : 0u;
        case OW_POV_DOWN:
            return (pad->pov_angle == 13500 || pad->pov_angle == 18000 || pad->pov_angle == 22500) ? 255u : 0u;
        case OW_POV_LEFT:
            return (pad->pov_angle == 22500 || pad->pov_angle == 27000 || pad->pov_angle == 31500) ? 255u : 0u;
        default:
            return 0u;
        }
    default:
        return 0u;
    }
}

uint8_t ow_rebind_eval_action(const ow_rebind_table *table, uint32_t action_id,
                              const uint8_t dik_state[256],
                              const ow_p3_pointer_state *ptr,
                              const ow_p3_gamepad_state *pad)
{
    uint8_t v0, v1;
    if (!table || action_id >= (uint32_t)OW_ACT_COUNT) {
        return 0u;
    }
    v0 = eval_single(table->slots[action_id][0], dik_state, ptr, pad);
    v1 = eval_single(table->slots[action_id][1], dik_state, ptr, pad);
    return (v0 >= v1) ? v0 : v1;
}
