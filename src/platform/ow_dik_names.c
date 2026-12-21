/* The keyboard's names, apart from ow_dik_map.c so that they build without
 * SDL: openoutwars-mcp and --json-control take key names in every build. */
#include "platform/ow_dik_map.h"

#include <stddef.h>

typedef struct ow_dik_name_entry {
    uint8_t     dik_code;
    const char *name;
} ow_dik_name_entry;

static const ow_dik_name_entry k_dik_names[] = {
    { OW_DIK_ESCAPE,       "ESCAPE" },
    { OW_DIK_1,            "1" },
    { OW_DIK_2,            "2" },
    { OW_DIK_3,            "3" },
    { OW_DIK_4,            "4" },
    { OW_DIK_5,            "5" },
    { OW_DIK_6,            "6" },
    { OW_DIK_7,            "7" },
    { OW_DIK_8,            "8" },
    { OW_DIK_9,            "9" },
    { OW_DIK_0,            "0" },
    { OW_DIK_MINUS,        "MINUS" },
    { OW_DIK_EQUALS,       "EQUALS" },
    { OW_DIK_BACK,         "BACKSPACE" },
    { OW_DIK_TAB,          "TAB" },
    { OW_DIK_Q,            "Q" },
    { OW_DIK_W,            "W" },
    { OW_DIK_E,            "E" },
    { OW_DIK_R,            "R" },
    { OW_DIK_T,            "T" },
    { OW_DIK_Y,            "Y" },
    { OW_DIK_U,            "U" },
    { OW_DIK_I,            "I" },
    { OW_DIK_O,            "O" },
    { OW_DIK_P,            "P" },
    { OW_DIK_LBRACKET,     "LBRACKET" },
    { OW_DIK_RBRACKET,     "RBRACKET" },
    { OW_DIK_RETURN,       "RETURN" },
    { OW_DIK_LCONTROL,     "LCTRL" },
    { OW_DIK_A,            "A" },
    { OW_DIK_S,            "S" },
    { OW_DIK_D,            "D" },
    { OW_DIK_F,            "F" },
    { OW_DIK_G,            "G" },
    { OW_DIK_H,            "H" },
    { OW_DIK_J,            "J" },
    { OW_DIK_K,            "K" },
    { OW_DIK_L,            "L" },
    { OW_DIK_SEMICOLON,    "SEMICOLON" },
    { OW_DIK_APOSTROPHE,   "APOSTROPHE" },
    { OW_DIK_GRAVE,        "GRAVE" },
    { OW_DIK_LSHIFT,       "LSHIFT" },
    { OW_DIK_BACKSLASH,    "BACKSLASH" },
    { OW_DIK_Z,            "Z" },
    { OW_DIK_X,            "X" },
    { OW_DIK_C,            "C" },
    { OW_DIK_V,            "V" },
    { OW_DIK_B,            "B" },
    { OW_DIK_N,            "N" },
    { OW_DIK_M,            "M" },
    { OW_DIK_COMMA,        "COMMA" },
    { OW_DIK_PERIOD,       "PERIOD" },
    { OW_DIK_SLASH,        "SLASH" },
    { OW_DIK_RSHIFT,       "RSHIFT" },
    { OW_DIK_MULTIPLY,     "KP_MULTIPLY" },
    { OW_DIK_LMENU,        "LALT" },
    { OW_DIK_SPACE,        "SPACE" },
    { OW_DIK_CAPITAL,      "CAPSLOCK" },
    { OW_DIK_F1,           "F1" },
    { OW_DIK_F2,           "F2" },
    { OW_DIK_F3,           "F3" },
    { OW_DIK_F4,           "F4" },
    { OW_DIK_F5,           "F5" },
    { OW_DIK_F6,           "F6" },
    { OW_DIK_F7,           "F7" },
    { OW_DIK_F8,           "F8" },
    { OW_DIK_F9,           "F9" },
    { OW_DIK_F10,          "F10" },
    { OW_DIK_NUMLOCK,      "NUMLOCK" },
    { OW_DIK_SCROLL,       "SCROLLLOCK" },
    { OW_DIK_NUMPAD7,      "NUMPAD7" },
    { OW_DIK_NUMPAD8,      "NUMPAD8" },
    { OW_DIK_NUMPAD9,      "NUMPAD9" },
    { OW_DIK_SUBTRACT,     "KP_MINUS" },
    { OW_DIK_NUMPAD4,      "NUMPAD4" },
    { OW_DIK_NUMPAD5,      "NUMPAD5" },
    { OW_DIK_NUMPAD6,      "NUMPAD6" },
    { OW_DIK_ADD,          "KP_PLUS" },
    { OW_DIK_NUMPAD1,      "NUMPAD1" },
    { OW_DIK_NUMPAD2,      "NUMPAD2" },
    { OW_DIK_NUMPAD3,      "NUMPAD3" },
    { OW_DIK_NUMPAD0,      "NUMPAD0" },
    { OW_DIK_DECIMAL,      "KP_DECIMAL" },
    { OW_DIK_OEM_102,      "OEM_102" },
    { OW_DIK_F11,          "F11" },
    { OW_DIK_F12,          "F12" },
    { OW_DIK_F13,          "F13" },
    { OW_DIK_F14,          "F14" },
    { OW_DIK_F15,          "F15" },
    { OW_DIK_KANA,         "KANA" },
    { OW_DIK_ABNT_C1,      "ABNT_C1" },
    { OW_DIK_CONVERT,      "CONVERT" },
    { OW_DIK_NOCONVERT,    "NOCONVERT" },
    { OW_DIK_YEN,          "YEN" },
    { OW_DIK_NUMPADEQUALS, "KP_EQUALS" },
    { OW_DIK_PREVTRACK,    "PREVTRACK" },
    { OW_DIK_AT,           "AT" },
    { OW_DIK_COLON,        "COLON" },
    { OW_DIK_STOP,         "STOP" },
    { OW_DIK_NEXTTRACK,    "NEXTTRACK" },
    { OW_DIK_NUMPADENTER,  "KP_ENTER" },
    { OW_DIK_RCONTROL,     "RCTRL" },
    { OW_DIK_MUTE,         "MUTE" },
    { OW_DIK_PLAYPAUSE,    "PLAYPAUSE" },
    { OW_DIK_MEDIASTOP,    "MEDIASTOP" },
    { OW_DIK_VOLUMEDOWN,   "VOLUMEDOWN" },
    { OW_DIK_VOLUMEUP,     "VOLUMEUP" },
    { OW_DIK_WEBHOME,      "WEBHOME" },
    { OW_DIK_NUMPADCOMMA,  "KP_COMMA" },
    { OW_DIK_DIVIDE,       "KP_DIVIDE" },
    { OW_DIK_SYSRQ,        "PRINTSCREEN" },
    { OW_DIK_RMENU,        "RALT" },
    { OW_DIK_PAUSE,        "PAUSE" },
    { OW_DIK_HOME,         "HOME" },
    { OW_DIK_UP,           "UP" },
    { OW_DIK_PRIOR,        "PAGEUP" },
    { OW_DIK_LEFT,         "LEFT" },
    { OW_DIK_RIGHT,        "RIGHT" },
    { OW_DIK_END,          "END" },
    { OW_DIK_DOWN,         "DOWN" },
    { OW_DIK_NEXT,         "PAGEDOWN" },
    { OW_DIK_INSERT,       "INSERT" },
    { OW_DIK_DELETE,       "DELETE" },
    { OW_DIK_LWIN,         "LWIN" },
    { OW_DIK_RWIN,         "RWIN" },
    { OW_DIK_APPS,         "APPS" },
    { OW_DIK_POWER,        "POWER" },
    { OW_DIK_SLEEP,        "SLEEP" },
    { OW_DIK_WAKE,         "WAKE" },
    { OW_DIK_WEBSEARCH,    "WEBSEARCH" },
    { OW_DIK_WEBFAVORITES, "WEBFAVORITES" },
    { OW_DIK_WEBREFRESH,   "WEBREFRESH" },
    { OW_DIK_WEBSTOP,      "WEBSTOP" },
    { OW_DIK_WEBFORWARD,   "WEBFORWARD" },
    { OW_DIK_WEBBACK,      "WEBBACK" },
    { OW_DIK_MEDIASELECT,  "MEDIASELECT" }
};

static int ascii_ci_eq(const char *a, const char *b)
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

uint8_t ow_ascii_to_dik(char ch)
{
    unsigned char c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z') {
        c = (unsigned char)(c - ('a' - 'A'));
    }
    switch (c) {
    case 'A': return OW_DIK_A;
    case 'B': return OW_DIK_B;
    case 'C': return OW_DIK_C;
    case 'D': return OW_DIK_D;
    case 'E': return OW_DIK_E;
    case 'F': return OW_DIK_F;
    case 'G': return OW_DIK_G;
    case 'H': return OW_DIK_H;
    case 'I': return OW_DIK_I;
    case 'J': return OW_DIK_J;
    case 'K': return OW_DIK_K;
    case 'L': return OW_DIK_L;
    case 'M': return OW_DIK_M;
    case 'N': return OW_DIK_N;
    case 'O': return OW_DIK_O;
    case 'P': return OW_DIK_P;
    case 'Q': return OW_DIK_Q;
    case 'R': return OW_DIK_R;
    case 'S': return OW_DIK_S;
    case 'T': return OW_DIK_T;
    case 'U': return OW_DIK_U;
    case 'V': return OW_DIK_V;
    case 'W': return OW_DIK_W;
    case 'X': return OW_DIK_X;
    case 'Y': return OW_DIK_Y;
    case 'Z': return OW_DIK_Z;
    case '1': return OW_DIK_1;
    case '2': return OW_DIK_2;
    case '3': return OW_DIK_3;
    case '4': return OW_DIK_4;
    case '5': return OW_DIK_5;
    case '6': return OW_DIK_6;
    case '7': return OW_DIK_7;
    case '8': return OW_DIK_8;
    case '9': return OW_DIK_9;
    case '0': return OW_DIK_0;
    case ' ': return OW_DIK_SPACE;
    case '-': return OW_DIK_MINUS;
    case '=': return OW_DIK_EQUALS;
    case '[': return OW_DIK_LBRACKET;
    case ']': return OW_DIK_RBRACKET;
    case ';': return OW_DIK_SEMICOLON;
    case '\'': return OW_DIK_APOSTROPHE;
    case '`': return OW_DIK_GRAVE;
    case '\\': return OW_DIK_BACKSLASH;
    case ',': return OW_DIK_COMMA;
    case '.': return OW_DIK_PERIOD;
    case '/': return OW_DIK_SLASH;
    case '\t': return OW_DIK_TAB;
    case '\r':
    case '\n': return OW_DIK_RETURN;
    default: return OW_DIK_NONE;
    }
}

const char *ow_dik_name(uint8_t dik_code)
{
    size_t i;
    if (dik_code == OW_DIK_NONE) {
        return "NONE";
    }
    if (dik_code == OW_DIK_OUTWARS_PRTSC) {
        return "PRINTSCREEN";
    }
    for (i = 0; i < sizeof(k_dik_names) / sizeof(k_dik_names[0]); ++i) {
        if (k_dik_names[i].dik_code == dik_code) {
            return k_dik_names[i].name;
        }
    }
    return NULL;
}

uint8_t ow_dik_from_name(const char *name)
{
    size_t i;
    if (!name || !*name) {
        return OW_DIK_NONE;
    }
    if (ascii_ci_eq(name, "NONE")) {
        return OW_DIK_NONE;
    }
    /* Accept common aliases in human-edited INI files */
    if (ascii_ci_eq(name, "ESC"))      return OW_DIK_ESCAPE;
    if (ascii_ci_eq(name, "ENTER"))    return OW_DIK_RETURN;
    if (ascii_ci_eq(name, "BACK"))     return OW_DIK_BACK;
    if (ascii_ci_eq(name, "LCONTROL")) return OW_DIK_LCONTROL;
    if (ascii_ci_eq(name, "RCONTROL")) return OW_DIK_RCONTROL;
    if (ascii_ci_eq(name, "LMENU"))    return OW_DIK_LMENU;
    if (ascii_ci_eq(name, "RMENU"))    return OW_DIK_RMENU;
    if (ascii_ci_eq(name, "SYSRQ") || ascii_ci_eq(name, "PRTSC")) return OW_DIK_SYSRQ;
    if (ascii_ci_eq(name, "PRIOR"))    return OW_DIK_PRIOR;
    if (ascii_ci_eq(name, "NEXT"))     return OW_DIK_NEXT;

    for (i = 0; i < sizeof(k_dik_names) / sizeof(k_dik_names[0]); ++i) {
        if (ascii_ci_eq(name, k_dik_names[i].name)) {
            return k_dik_names[i].dik_code;
        }
    }
    return OW_DIK_NONE;
}
