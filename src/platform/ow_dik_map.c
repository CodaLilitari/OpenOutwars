#include "platform/ow_dik_map.h"

#include <SDL3/SDL_scancode.h>
#include <stddef.h>
#include <string.h>

typedef struct ow_dik_entry {
    int         sdl_scancode;
    uint8_t     dik_code;
    const char *name;
} ow_dik_entry;

/* Canonical SDL_Scancode <-> DIK_* (0x01..0xED) map.
 * Covers every key used by Outwars gameplay, UI, 33 cheat sequences (0x5279F4),
 * Pause/PrintScreen/F10 (0x4F3870), numpad, navigation, modifiers, and media. */
static const ow_dik_entry k_dik_table[] = {
    { SDL_SCANCODE_ESCAPE,         OW_DIK_ESCAPE,        "ESCAPE"       },
    { SDL_SCANCODE_1,              OW_DIK_1,             "1"            },
    { SDL_SCANCODE_2,              OW_DIK_2,             "2"            },
    { SDL_SCANCODE_3,              OW_DIK_3,             "3"            },
    { SDL_SCANCODE_4,              OW_DIK_4,             "4"            },
    { SDL_SCANCODE_5,              OW_DIK_5,             "5"            },
    { SDL_SCANCODE_6,              OW_DIK_6,             "6"            },
    { SDL_SCANCODE_7,              OW_DIK_7,             "7"            },
    { SDL_SCANCODE_8,              OW_DIK_8,             "8"            },
    { SDL_SCANCODE_9,              OW_DIK_9,             "9"            },
    { SDL_SCANCODE_0,              OW_DIK_0,             "0"            },
    { SDL_SCANCODE_MINUS,          OW_DIK_MINUS,         "MINUS"        },
    { SDL_SCANCODE_EQUALS,         OW_DIK_EQUALS,        "EQUALS"       },
    { SDL_SCANCODE_BACKSPACE,      OW_DIK_BACK,          "BACKSPACE"    },
    { SDL_SCANCODE_TAB,            OW_DIK_TAB,           "TAB"          },
    { SDL_SCANCODE_Q,              OW_DIK_Q,             "Q"            },
    { SDL_SCANCODE_W,              OW_DIK_W,             "W"            },
    { SDL_SCANCODE_E,              OW_DIK_E,             "E"            },
    { SDL_SCANCODE_R,              OW_DIK_R,             "R"            },
    { SDL_SCANCODE_T,              OW_DIK_T,             "T"            },
    { SDL_SCANCODE_Y,              OW_DIK_Y,             "Y"            },
    { SDL_SCANCODE_U,              OW_DIK_U,             "U"            },
    { SDL_SCANCODE_I,              OW_DIK_I,             "I"            },
    { SDL_SCANCODE_O,              OW_DIK_O,             "O"            },
    { SDL_SCANCODE_P,              OW_DIK_P,             "P"            },
    { SDL_SCANCODE_LEFTBRACKET,    OW_DIK_LBRACKET,      "LBRACKET"     },
    { SDL_SCANCODE_RIGHTBRACKET,   OW_DIK_RBRACKET,      "RBRACKET"     },
    { SDL_SCANCODE_RETURN,         OW_DIK_RETURN,        "RETURN"       },
    { SDL_SCANCODE_LCTRL,          OW_DIK_LCONTROL,      "LCTRL"        },
    { SDL_SCANCODE_A,              OW_DIK_A,             "A"            },
    { SDL_SCANCODE_S,              OW_DIK_S,             "S"            },
    { SDL_SCANCODE_D,              OW_DIK_D,             "D"            },
    { SDL_SCANCODE_F,              OW_DIK_F,             "F"            },
    { SDL_SCANCODE_G,              OW_DIK_G,             "G"            },
    { SDL_SCANCODE_H,              OW_DIK_H,             "H"            },
    { SDL_SCANCODE_J,              OW_DIK_J,             "J"            },
    { SDL_SCANCODE_K,              OW_DIK_K,             "K"            },
    { SDL_SCANCODE_L,              OW_DIK_L,             "L"            },
    { SDL_SCANCODE_SEMICOLON,      OW_DIK_SEMICOLON,     "SEMICOLON"    },
    { SDL_SCANCODE_APOSTROPHE,     OW_DIK_APOSTROPHE,    "APOSTROPHE"   },
    { SDL_SCANCODE_GRAVE,          OW_DIK_GRAVE,         "GRAVE"        },
    { SDL_SCANCODE_LSHIFT,         OW_DIK_LSHIFT,        "LSHIFT"       },
    { SDL_SCANCODE_BACKSLASH,      OW_DIK_BACKSLASH,     "BACKSLASH"    },
    { SDL_SCANCODE_Z,              OW_DIK_Z,             "Z"            },
    { SDL_SCANCODE_X,              OW_DIK_X,             "X"            },
    { SDL_SCANCODE_C,              OW_DIK_C,             "C"            },
    { SDL_SCANCODE_V,              OW_DIK_V,             "V"            },
    { SDL_SCANCODE_B,              OW_DIK_B,             "B"            },
    { SDL_SCANCODE_N,              OW_DIK_N,             "N"            },
    { SDL_SCANCODE_M,              OW_DIK_M,             "M"            },
    { SDL_SCANCODE_COMMA,          OW_DIK_COMMA,         "COMMA"        },
    { SDL_SCANCODE_PERIOD,         OW_DIK_PERIOD,        "PERIOD"       },
    { SDL_SCANCODE_SLASH,          OW_DIK_SLASH,         "SLASH"        },
    { SDL_SCANCODE_RSHIFT,         OW_DIK_RSHIFT,        "RSHIFT"       },
    { SDL_SCANCODE_KP_MULTIPLY,    OW_DIK_MULTIPLY,      "KP_MULTIPLY"  },
    { SDL_SCANCODE_LALT,           OW_DIK_LMENU,         "LALT"         },
    { SDL_SCANCODE_SPACE,          OW_DIK_SPACE,         "SPACE"        },
    { SDL_SCANCODE_CAPSLOCK,       OW_DIK_CAPITAL,       "CAPSLOCK"     },
    { SDL_SCANCODE_F1,             OW_DIK_F1,            "F1"           },
    { SDL_SCANCODE_F2,             OW_DIK_F2,            "F2"           },
    { SDL_SCANCODE_F3,             OW_DIK_F3,            "F3"           },
    { SDL_SCANCODE_F4,             OW_DIK_F4,            "F4"           },
    { SDL_SCANCODE_F5,             OW_DIK_F5,            "F5"           },
    { SDL_SCANCODE_F6,             OW_DIK_F6,            "F6"           },
    { SDL_SCANCODE_F7,             OW_DIK_F7,            "F7"           },
    { SDL_SCANCODE_F8,             OW_DIK_F8,            "F8"           },
    { SDL_SCANCODE_F9,             OW_DIK_F9,            "F9"           },
    { SDL_SCANCODE_F10,            OW_DIK_F10,           "F10"          },
    { SDL_SCANCODE_NUMLOCKCLEAR,   OW_DIK_NUMLOCK,       "NUMLOCK"      },
    { SDL_SCANCODE_SCROLLLOCK,     OW_DIK_SCROLL,        "SCROLLLOCK"   },
    { SDL_SCANCODE_KP_7,           OW_DIK_NUMPAD7,       "NUMPAD7"      },
    { SDL_SCANCODE_KP_8,           OW_DIK_NUMPAD8,       "NUMPAD8"      },
    { SDL_SCANCODE_KP_9,           OW_DIK_NUMPAD9,       "NUMPAD9"      },
    { SDL_SCANCODE_KP_MINUS,       OW_DIK_SUBTRACT,      "KP_MINUS"     },
    { SDL_SCANCODE_KP_4,           OW_DIK_NUMPAD4,       "NUMPAD4"      },
    { SDL_SCANCODE_KP_5,           OW_DIK_NUMPAD5,       "NUMPAD5"      },
    { SDL_SCANCODE_KP_6,           OW_DIK_NUMPAD6,       "NUMPAD6"      },
    { SDL_SCANCODE_KP_PLUS,        OW_DIK_ADD,           "KP_PLUS"      },
    { SDL_SCANCODE_KP_1,           OW_DIK_NUMPAD1,       "NUMPAD1"      },
    { SDL_SCANCODE_KP_2,           OW_DIK_NUMPAD2,       "NUMPAD2"      },
    { SDL_SCANCODE_KP_3,           OW_DIK_NUMPAD3,       "NUMPAD3"      },
    { SDL_SCANCODE_KP_0,           OW_DIK_NUMPAD0,       "NUMPAD0"      },
    { SDL_SCANCODE_KP_PERIOD,      OW_DIK_DECIMAL,       "KP_DECIMAL"   },
    { SDL_SCANCODE_NONUSBACKSLASH, OW_DIK_OEM_102,       "OEM_102"      },
    { SDL_SCANCODE_F11,            OW_DIK_F11,           "F11"          },
    { SDL_SCANCODE_F12,            OW_DIK_F12,           "F12"          },
    { SDL_SCANCODE_F13,            OW_DIK_F13,           "F13"          },
    { SDL_SCANCODE_F14,            OW_DIK_F14,           "F14"          },
    { SDL_SCANCODE_F15,            OW_DIK_F15,           "F15"          },
    { SDL_SCANCODE_INTERNATIONAL2, OW_DIK_KANA,          "KANA"         },
    { SDL_SCANCODE_INTERNATIONAL1, OW_DIK_ABNT_C1,       "ABNT_C1"      },
    { SDL_SCANCODE_INTERNATIONAL4, OW_DIK_CONVERT,       "CONVERT"      },
    { SDL_SCANCODE_INTERNATIONAL5, OW_DIK_NOCONVERT,     "NOCONVERT"    },
    { SDL_SCANCODE_INTERNATIONAL3, OW_DIK_YEN,           "YEN"          },
    { SDL_SCANCODE_KP_EQUALS,      OW_DIK_NUMPADEQUALS,  "KP_EQUALS"    },
    { SDL_SCANCODE_MEDIA_PREVIOUS_TRACK, OW_DIK_PREVTRACK, "PREVTRACK"  },
    { SDL_SCANCODE_KP_AT,          OW_DIK_AT,            "AT"           },
    { SDL_SCANCODE_KP_COLON,       OW_DIK_COLON,         "COLON"        },
    { SDL_SCANCODE_STOP,           OW_DIK_STOP,          "STOP"         },
    { SDL_SCANCODE_MEDIA_NEXT_TRACK, OW_DIK_NEXTTRACK,   "NEXTTRACK"    },
    { SDL_SCANCODE_KP_ENTER,       OW_DIK_NUMPADENTER,   "KP_ENTER"     },
    { SDL_SCANCODE_RCTRL,          OW_DIK_RCONTROL,      "RCTRL"        },
    { SDL_SCANCODE_MUTE,           OW_DIK_MUTE,          "MUTE"         },
    { SDL_SCANCODE_MEDIA_PLAY_PAUSE, OW_DIK_PLAYPAUSE,   "PLAYPAUSE"    },
    { SDL_SCANCODE_MEDIA_STOP,     OW_DIK_MEDIASTOP,     "MEDIASTOP"    },
    { SDL_SCANCODE_VOLUMEDOWN,     OW_DIK_VOLUMEDOWN,    "VOLUMEDOWN"   },
    { SDL_SCANCODE_VOLUMEUP,       OW_DIK_VOLUMEUP,      "VOLUMEUP"     },
    { SDL_SCANCODE_AC_HOME,        OW_DIK_WEBHOME,       "WEBHOME"      },
    { SDL_SCANCODE_KP_COMMA,       OW_DIK_NUMPADCOMMA,   "KP_COMMA"     },
    { SDL_SCANCODE_KP_DIVIDE,      OW_DIK_DIVIDE,        "KP_DIVIDE"    },
    { SDL_SCANCODE_PRINTSCREEN,    OW_DIK_SYSRQ,         "PRINTSCREEN"  },
    { SDL_SCANCODE_RALT,           OW_DIK_RMENU,         "RALT"         },
    { SDL_SCANCODE_PAUSE,          OW_DIK_PAUSE,         "PAUSE"        },
    { SDL_SCANCODE_HOME,           OW_DIK_HOME,          "HOME"         },
    { SDL_SCANCODE_UP,             OW_DIK_UP,            "UP"           },
    { SDL_SCANCODE_PAGEUP,         OW_DIK_PRIOR,         "PAGEUP"       },
    { SDL_SCANCODE_LEFT,           OW_DIK_LEFT,          "LEFT"         },
    { SDL_SCANCODE_RIGHT,          OW_DIK_RIGHT,         "RIGHT"        },
    { SDL_SCANCODE_END,            OW_DIK_END,           "END"          },
    { SDL_SCANCODE_DOWN,           OW_DIK_DOWN,          "DOWN"         },
    { SDL_SCANCODE_PAGEDOWN,       OW_DIK_NEXT,          "PAGEDOWN"     },
    { SDL_SCANCODE_INSERT,         OW_DIK_INSERT,        "INSERT"       },
    { SDL_SCANCODE_DELETE,         OW_DIK_DELETE,        "DELETE"       },
    { SDL_SCANCODE_LGUI,           OW_DIK_LWIN,          "LWIN"         },
    { SDL_SCANCODE_RGUI,           OW_DIK_RWIN,          "RWIN"         },
    { SDL_SCANCODE_APPLICATION,    OW_DIK_APPS,          "APPS"         },
    { SDL_SCANCODE_POWER,          OW_DIK_POWER,         "POWER"        },
    { SDL_SCANCODE_SLEEP,          OW_DIK_SLEEP,         "SLEEP"        },
    { SDL_SCANCODE_WAKE,           OW_DIK_WAKE,          "WAKE"         },
    { SDL_SCANCODE_AC_SEARCH,      OW_DIK_WEBSEARCH,     "WEBSEARCH"    },
    { SDL_SCANCODE_AC_BOOKMARKS,   OW_DIK_WEBFAVORITES,  "WEBFAVORITES" },
    { SDL_SCANCODE_AC_REFRESH,     OW_DIK_WEBREFRESH,    "WEBREFRESH"   },
    { SDL_SCANCODE_AC_STOP,        OW_DIK_WEBSTOP,       "WEBSTOP"      },
    { SDL_SCANCODE_AC_FORWARD,     OW_DIK_WEBFORWARD,    "WEBFORWARD"   },
    { SDL_SCANCODE_AC_BACK,        OW_DIK_WEBBACK,       "WEBBACK"      },
    { SDL_SCANCODE_MEDIA_SELECT,   OW_DIK_MEDIASELECT,   "MEDIASELECT"  }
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
    for (i = 0; i < sizeof(k_dik_table) / sizeof(k_dik_table[0]); ++i) {
        if (k_dik_table[i].dik_code == dik_code) {
            return k_dik_table[i].name;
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

    for (i = 0; i < sizeof(k_dik_table) / sizeof(k_dik_table[0]); ++i) {
        if (ascii_ci_eq(name, k_dik_table[i].name)) {
            return k_dik_table[i].dik_code;
        }
    }
    return OW_DIK_NONE;
}
