#include "platform/ow_dik_map.h"

#include <SDL3/SDL_scancode.h>
#include <stddef.h>

typedef struct ow_dik_entry {
    int     sdl_scancode;
    uint8_t dik_code;
} ow_dik_entry;

/* Canonical SDL_Scancode <-> DIK_* (0x01..0xED) map.
 * Covers every key used by Outwars gameplay, UI, 33 cheat sequences (0x5279F4),
 * Pause/PrintScreen/F10 (0x4F3870), numpad, navigation, modifiers, and media. */
static const ow_dik_entry k_dik_table[] = {
    { SDL_SCANCODE_ESCAPE,         OW_DIK_ESCAPE },
    { SDL_SCANCODE_1,              OW_DIK_1 },
    { SDL_SCANCODE_2,              OW_DIK_2 },
    { SDL_SCANCODE_3,              OW_DIK_3 },
    { SDL_SCANCODE_4,              OW_DIK_4 },
    { SDL_SCANCODE_5,              OW_DIK_5 },
    { SDL_SCANCODE_6,              OW_DIK_6 },
    { SDL_SCANCODE_7,              OW_DIK_7 },
    { SDL_SCANCODE_8,              OW_DIK_8 },
    { SDL_SCANCODE_9,              OW_DIK_9 },
    { SDL_SCANCODE_0,              OW_DIK_0 },
    { SDL_SCANCODE_MINUS,          OW_DIK_MINUS },
    { SDL_SCANCODE_EQUALS,         OW_DIK_EQUALS },
    { SDL_SCANCODE_BACKSPACE,      OW_DIK_BACK },
    { SDL_SCANCODE_TAB,            OW_DIK_TAB },
    { SDL_SCANCODE_Q,              OW_DIK_Q },
    { SDL_SCANCODE_W,              OW_DIK_W },
    { SDL_SCANCODE_E,              OW_DIK_E },
    { SDL_SCANCODE_R,              OW_DIK_R },
    { SDL_SCANCODE_T,              OW_DIK_T },
    { SDL_SCANCODE_Y,              OW_DIK_Y },
    { SDL_SCANCODE_U,              OW_DIK_U },
    { SDL_SCANCODE_I,              OW_DIK_I },
    { SDL_SCANCODE_O,              OW_DIK_O },
    { SDL_SCANCODE_P,              OW_DIK_P },
    { SDL_SCANCODE_LEFTBRACKET,    OW_DIK_LBRACKET },
    { SDL_SCANCODE_RIGHTBRACKET,   OW_DIK_RBRACKET },
    { SDL_SCANCODE_RETURN,         OW_DIK_RETURN },
    { SDL_SCANCODE_LCTRL,          OW_DIK_LCONTROL },
    { SDL_SCANCODE_A,              OW_DIK_A },
    { SDL_SCANCODE_S,              OW_DIK_S },
    { SDL_SCANCODE_D,              OW_DIK_D },
    { SDL_SCANCODE_F,              OW_DIK_F },
    { SDL_SCANCODE_G,              OW_DIK_G },
    { SDL_SCANCODE_H,              OW_DIK_H },
    { SDL_SCANCODE_J,              OW_DIK_J },
    { SDL_SCANCODE_K,              OW_DIK_K },
    { SDL_SCANCODE_L,              OW_DIK_L },
    { SDL_SCANCODE_SEMICOLON,      OW_DIK_SEMICOLON },
    { SDL_SCANCODE_APOSTROPHE,     OW_DIK_APOSTROPHE },
    { SDL_SCANCODE_GRAVE,          OW_DIK_GRAVE },
    { SDL_SCANCODE_LSHIFT,         OW_DIK_LSHIFT },
    { SDL_SCANCODE_BACKSLASH,      OW_DIK_BACKSLASH },
    { SDL_SCANCODE_Z,              OW_DIK_Z },
    { SDL_SCANCODE_X,              OW_DIK_X },
    { SDL_SCANCODE_C,              OW_DIK_C },
    { SDL_SCANCODE_V,              OW_DIK_V },
    { SDL_SCANCODE_B,              OW_DIK_B },
    { SDL_SCANCODE_N,              OW_DIK_N },
    { SDL_SCANCODE_M,              OW_DIK_M },
    { SDL_SCANCODE_COMMA,          OW_DIK_COMMA },
    { SDL_SCANCODE_PERIOD,         OW_DIK_PERIOD },
    { SDL_SCANCODE_SLASH,          OW_DIK_SLASH },
    { SDL_SCANCODE_RSHIFT,         OW_DIK_RSHIFT },
    { SDL_SCANCODE_KP_MULTIPLY,    OW_DIK_MULTIPLY },
    { SDL_SCANCODE_LALT,           OW_DIK_LMENU },
    { SDL_SCANCODE_SPACE,          OW_DIK_SPACE },
    { SDL_SCANCODE_CAPSLOCK,       OW_DIK_CAPITAL },
    { SDL_SCANCODE_F1,             OW_DIK_F1 },
    { SDL_SCANCODE_F2,             OW_DIK_F2 },
    { SDL_SCANCODE_F3,             OW_DIK_F3 },
    { SDL_SCANCODE_F4,             OW_DIK_F4 },
    { SDL_SCANCODE_F5,             OW_DIK_F5 },
    { SDL_SCANCODE_F6,             OW_DIK_F6 },
    { SDL_SCANCODE_F7,             OW_DIK_F7 },
    { SDL_SCANCODE_F8,             OW_DIK_F8 },
    { SDL_SCANCODE_F9,             OW_DIK_F9 },
    { SDL_SCANCODE_F10,            OW_DIK_F10 },
    { SDL_SCANCODE_NUMLOCKCLEAR,   OW_DIK_NUMLOCK },
    { SDL_SCANCODE_SCROLLLOCK,     OW_DIK_SCROLL },
    { SDL_SCANCODE_KP_7,           OW_DIK_NUMPAD7 },
    { SDL_SCANCODE_KP_8,           OW_DIK_NUMPAD8 },
    { SDL_SCANCODE_KP_9,           OW_DIK_NUMPAD9 },
    { SDL_SCANCODE_KP_MINUS,       OW_DIK_SUBTRACT },
    { SDL_SCANCODE_KP_4,           OW_DIK_NUMPAD4 },
    { SDL_SCANCODE_KP_5,           OW_DIK_NUMPAD5 },
    { SDL_SCANCODE_KP_6,           OW_DIK_NUMPAD6 },
    { SDL_SCANCODE_KP_PLUS,        OW_DIK_ADD },
    { SDL_SCANCODE_KP_1,           OW_DIK_NUMPAD1 },
    { SDL_SCANCODE_KP_2,           OW_DIK_NUMPAD2 },
    { SDL_SCANCODE_KP_3,           OW_DIK_NUMPAD3 },
    { SDL_SCANCODE_KP_0,           OW_DIK_NUMPAD0 },
    { SDL_SCANCODE_KP_PERIOD,      OW_DIK_DECIMAL },
    { SDL_SCANCODE_NONUSBACKSLASH, OW_DIK_OEM_102 },
    { SDL_SCANCODE_F11,            OW_DIK_F11 },
    { SDL_SCANCODE_F12,            OW_DIK_F12 },
    { SDL_SCANCODE_F13,            OW_DIK_F13 },
    { SDL_SCANCODE_F14,            OW_DIK_F14 },
    { SDL_SCANCODE_F15,            OW_DIK_F15 },
    { SDL_SCANCODE_INTERNATIONAL2, OW_DIK_KANA },
    { SDL_SCANCODE_INTERNATIONAL1, OW_DIK_ABNT_C1 },
    { SDL_SCANCODE_INTERNATIONAL4, OW_DIK_CONVERT },
    { SDL_SCANCODE_INTERNATIONAL5, OW_DIK_NOCONVERT },
    { SDL_SCANCODE_INTERNATIONAL3, OW_DIK_YEN },
    { SDL_SCANCODE_KP_EQUALS,      OW_DIK_NUMPADEQUALS },
    { SDL_SCANCODE_MEDIA_PREVIOUS_TRACK, OW_DIK_PREVTRACK },
    { SDL_SCANCODE_KP_AT,          OW_DIK_AT },
    { SDL_SCANCODE_KP_COLON,       OW_DIK_COLON },
    { SDL_SCANCODE_STOP,           OW_DIK_STOP },
    { SDL_SCANCODE_MEDIA_NEXT_TRACK, OW_DIK_NEXTTRACK },
    { SDL_SCANCODE_KP_ENTER,       OW_DIK_NUMPADENTER },
    { SDL_SCANCODE_RCTRL,          OW_DIK_RCONTROL },
    { SDL_SCANCODE_MUTE,           OW_DIK_MUTE },
    { SDL_SCANCODE_MEDIA_PLAY_PAUSE, OW_DIK_PLAYPAUSE },
    { SDL_SCANCODE_MEDIA_STOP,     OW_DIK_MEDIASTOP },
    { SDL_SCANCODE_VOLUMEDOWN,     OW_DIK_VOLUMEDOWN },
    { SDL_SCANCODE_VOLUMEUP,       OW_DIK_VOLUMEUP },
    { SDL_SCANCODE_AC_HOME,        OW_DIK_WEBHOME },
    { SDL_SCANCODE_KP_COMMA,       OW_DIK_NUMPADCOMMA },
    { SDL_SCANCODE_KP_DIVIDE,      OW_DIK_DIVIDE },
    { SDL_SCANCODE_PRINTSCREEN,    OW_DIK_SYSRQ },
    { SDL_SCANCODE_RALT,           OW_DIK_RMENU },
    { SDL_SCANCODE_PAUSE,          OW_DIK_PAUSE },
    { SDL_SCANCODE_HOME,           OW_DIK_HOME },
    { SDL_SCANCODE_UP,             OW_DIK_UP },
    { SDL_SCANCODE_PAGEUP,         OW_DIK_PRIOR },
    { SDL_SCANCODE_LEFT,           OW_DIK_LEFT },
    { SDL_SCANCODE_RIGHT,          OW_DIK_RIGHT },
    { SDL_SCANCODE_END,            OW_DIK_END },
    { SDL_SCANCODE_DOWN,           OW_DIK_DOWN },
    { SDL_SCANCODE_PAGEDOWN,       OW_DIK_NEXT },
    { SDL_SCANCODE_INSERT,         OW_DIK_INSERT },
    { SDL_SCANCODE_DELETE,         OW_DIK_DELETE },
    { SDL_SCANCODE_LGUI,           OW_DIK_LWIN },
    { SDL_SCANCODE_RGUI,           OW_DIK_RWIN },
    { SDL_SCANCODE_APPLICATION,    OW_DIK_APPS },
    { SDL_SCANCODE_POWER,          OW_DIK_POWER },
    { SDL_SCANCODE_SLEEP,          OW_DIK_SLEEP },
    { SDL_SCANCODE_WAKE,           OW_DIK_WAKE },
    { SDL_SCANCODE_AC_SEARCH,      OW_DIK_WEBSEARCH },
    { SDL_SCANCODE_AC_BOOKMARKS,   OW_DIK_WEBFAVORITES },
    { SDL_SCANCODE_AC_REFRESH,     OW_DIK_WEBREFRESH },
    { SDL_SCANCODE_AC_STOP,        OW_DIK_WEBSTOP },
    { SDL_SCANCODE_AC_FORWARD,     OW_DIK_WEBFORWARD },
    { SDL_SCANCODE_AC_BACK,        OW_DIK_WEBBACK },
    { SDL_SCANCODE_MEDIA_SELECT,   OW_DIK_MEDIASELECT }
};

uint8_t ow_sdl_scancode_to_dik(int sdl_scancode)
{
    size_t i;
    if (sdl_scancode <= 0) {
        return OW_DIK_NONE;
    }
    if (sdl_scancode == SDL_SCANCODE_NONUSHASH) {
        return OW_DIK_BACKSLASH;
    }
    if (sdl_scancode == SDL_SCANCODE_SYSREQ) {
        return OW_DIK_SYSRQ;
    }
    for (i = 0; i < sizeof(k_dik_table) / sizeof(k_dik_table[0]); ++i) {
        if (k_dik_table[i].sdl_scancode == sdl_scancode) {
            return k_dik_table[i].dik_code;
        }
    }
    return OW_DIK_NONE;
}

int ow_dik_to_sdl_scancode(uint8_t dik_code)
{
    size_t i;
    if (dik_code == OW_DIK_NONE) {
        return SDL_SCANCODE_UNKNOWN;
    }
    if (dik_code == OW_DIK_OUTWARS_PRTSC) {
        return SDL_SCANCODE_PRINTSCREEN;
    }
    for (i = 0; i < sizeof(k_dik_table) / sizeof(k_dik_table[0]); ++i) {
        if (k_dik_table[i].dik_code == dik_code) {
            return k_dik_table[i].sdl_scancode;
        }
    }
    return SDL_SCANCODE_UNKNOWN;
}
