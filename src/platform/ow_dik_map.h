#ifndef OW_DIK_MAP_H
#define OW_DIK_MAP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* DirectInput keyboard scancode constants (DIK_*, 0x01..0xED).
 * Matches Microsoft DirectInput / Outwars outwars.exe scancode values
 * including the 33 cheat sequences at 0x5279F4 and extended keys. */
enum {
    OW_DIK_NONE          = 0x00u,
    OW_DIK_ESCAPE        = 0x01u,
    OW_DIK_1             = 0x02u,
    OW_DIK_2             = 0x03u,
    OW_DIK_3             = 0x04u,
    OW_DIK_4             = 0x05u,
    OW_DIK_5             = 0x06u,
    OW_DIK_6             = 0x07u,
    OW_DIK_7             = 0x08u,
    OW_DIK_8             = 0x09u,
    OW_DIK_9             = 0x0Au,
    OW_DIK_0             = 0x0Bu,
    OW_DIK_MINUS         = 0x0Cu,
    OW_DIK_EQUALS        = 0x0Du,
    OW_DIK_BACK          = 0x0Eu,
    OW_DIK_TAB           = 0x0Fu,
    OW_DIK_Q             = 0x10u,
    OW_DIK_W             = 0x11u,
    OW_DIK_E             = 0x12u,
    OW_DIK_R             = 0x13u,
    OW_DIK_T             = 0x14u,
    OW_DIK_Y             = 0x15u,
    OW_DIK_U             = 0x16u,
    OW_DIK_I             = 0x17u,
    OW_DIK_O             = 0x18u,
    OW_DIK_P             = 0x19u,
    OW_DIK_LBRACKET      = 0x1Au,
    OW_DIK_RBRACKET      = 0x1Bu,
    OW_DIK_RETURN        = 0x1Cu,
    OW_DIK_LCONTROL      = 0x1Du,
    OW_DIK_A             = 0x1Eu,
    OW_DIK_S             = 0x1Fu,
    OW_DIK_D             = 0x20u,
    OW_DIK_F             = 0x21u,
    OW_DIK_G             = 0x22u,
    OW_DIK_H             = 0x23u,
    OW_DIK_J             = 0x24u,
    OW_DIK_K             = 0x25u,
    OW_DIK_L             = 0x26u,
    OW_DIK_SEMICOLON     = 0x27u,
    OW_DIK_APOSTROPHE    = 0x28u,
    OW_DIK_GRAVE         = 0x29u,
    OW_DIK_LSHIFT        = 0x2Au,
    OW_DIK_BACKSLASH     = 0x2Bu,
    OW_DIK_Z             = 0x2Cu,
    OW_DIK_X             = 0x2Du,
    OW_DIK_C             = 0x2Eu,
    OW_DIK_V             = 0x2Fu,
    OW_DIK_B             = 0x30u,
    OW_DIK_N             = 0x31u,
    OW_DIK_M             = 0x32u,
    OW_DIK_COMMA         = 0x33u,
    OW_DIK_PERIOD        = 0x34u,
    OW_DIK_SLASH         = 0x35u,
    OW_DIK_RSHIFT        = 0x36u,
    OW_DIK_MULTIPLY      = 0x37u,
    OW_DIK_LMENU         = 0x38u,
    OW_DIK_SPACE         = 0x39u,
    OW_DIK_CAPITAL       = 0x3Au,
    OW_DIK_F1            = 0x3Bu,
    OW_DIK_F2            = 0x3Cu,
    OW_DIK_F3            = 0x3Du,
    OW_DIK_F4            = 0x3Eu,
    OW_DIK_F5            = 0x3Fu,
    OW_DIK_F6            = 0x40u,
    OW_DIK_F7            = 0x41u,
    OW_DIK_F8            = 0x42u,
    OW_DIK_F9            = 0x43u,
    OW_DIK_F10           = 0x44u,
    OW_DIK_NUMLOCK       = 0x45u,
    OW_DIK_SCROLL        = 0x46u,
    OW_DIK_NUMPAD7       = 0x47u,
    OW_DIK_NUMPAD8       = 0x48u,
    OW_DIK_NUMPAD9       = 0x49u,
    OW_DIK_SUBTRACT      = 0x4Au,
    OW_DIK_NUMPAD4       = 0x4Bu,
    OW_DIK_NUMPAD5       = 0x4Cu,
    OW_DIK_NUMPAD6       = 0x4Du,
    OW_DIK_ADD           = 0x4Eu,
    OW_DIK_NUMPAD1       = 0x4Fu,
    OW_DIK_NUMPAD2       = 0x50u,
    OW_DIK_NUMPAD3       = 0x51u,
    OW_DIK_NUMPAD0       = 0x52u,
    OW_DIK_DECIMAL       = 0x53u,
    OW_DIK_OUTWARS_PRTSC = 0x54u, /* Scan injected by 0x4F3870 on VK_SNAPSHOT */
    OW_DIK_OEM_102       = 0x56u,
    OW_DIK_F11           = 0x57u,
    OW_DIK_F12           = 0x58u,
    OW_DIK_F13           = 0x64u,
    OW_DIK_F14           = 0x65u,
    OW_DIK_F15           = 0x66u,
    OW_DIK_KANA          = 0x70u,
    OW_DIK_ABNT_C1       = 0x73u,
    OW_DIK_CONVERT       = 0x79u,
    OW_DIK_NOCONVERT     = 0x7Bu,
    OW_DIK_YEN           = 0x7Du,
    OW_DIK_ABNT_C2       = 0x7Eu,
    OW_DIK_NUMPADEQUALS  = 0x8Du,
    OW_DIK_PREVTRACK     = 0x90u,
    OW_DIK_AT            = 0x91u,
    OW_DIK_COLON         = 0x92u,
    OW_DIK_UNDERLINE     = 0x93u,
    OW_DIK_KANJI         = 0x94u,
    OW_DIK_STOP          = 0x95u,
    OW_DIK_AX            = 0x96u,
    OW_DIK_UNLABELED     = 0x97u,
    OW_DIK_NEXTTRACK     = 0x99u,
    OW_DIK_NUMPADENTER   = 0x9Cu,
    OW_DIK_RCONTROL      = 0x9Du,
    OW_DIK_MUTE          = 0xA0u,
    OW_DIK_CALCULATOR    = 0xA1u,
    OW_DIK_PLAYPAUSE     = 0xA2u,
    OW_DIK_MEDIASTOP     = 0xA4u,
    OW_DIK_VOLUMEDOWN    = 0xAEu,
    OW_DIK_VOLUMEUP      = 0xB0u,
    OW_DIK_WEBHOME       = 0xB2u,
    OW_DIK_NUMPADCOMMA   = 0xB3u,
    OW_DIK_DIVIDE        = 0xB5u,
    OW_DIK_SYSRQ         = 0xB7u,
    OW_DIK_RMENU         = 0xB8u,
    OW_DIK_PAUSE         = 0xC5u,
    OW_DIK_HOME          = 0xC7u,
    OW_DIK_UP            = 0xC8u,
    OW_DIK_PRIOR         = 0xC9u,
    OW_DIK_LEFT          = 0xCBu,
    OW_DIK_RIGHT         = 0xCDu,
    OW_DIK_END           = 0xCFu,
    OW_DIK_DOWN          = 0xD0u,
    OW_DIK_NEXT          = 0xD1u,
    OW_DIK_INSERT        = 0xD2u,
    OW_DIK_DELETE        = 0xD3u,
    OW_DIK_LWIN          = 0xDBu,
    OW_DIK_RWIN          = 0xDCu,
    OW_DIK_APPS          = 0xDDu,
    OW_DIK_POWER         = 0xDEu,
    OW_DIK_SLEEP         = 0xDFu,
    OW_DIK_WAKE          = 0xE3u,
    OW_DIK_WEBSEARCH     = 0xE5u,
    OW_DIK_WEBFAVORITES  = 0xE6u,
    OW_DIK_WEBREFRESH    = 0xE7u,
    OW_DIK_WEBSTOP       = 0xE8u,
    OW_DIK_WEBFORWARD    = 0xE9u,
    OW_DIK_WEBBACK       = 0xEAu,
    OW_DIK_MYCOMPUTER    = 0xEBu,
    OW_DIK_MAIL          = 0xECu,
    OW_DIK_MEDIASELECT   = 0xEDu
};

/* Convert an SDL_Scancode (int to keep this header SDL-free) to DIK (0x01..0xED).
 * Returns OW_DIK_NONE (0) if unmapped. */
uint8_t ow_sdl_scancode_to_dik(int sdl_scancode);

/* Convert a DirectInput scancode (0x01..0xED) back to an SDL_Scancode value.
 * Returns 0 (SDL_SCANCODE_UNKNOWN) if unmapped. */
int ow_dik_to_sdl_scancode(uint8_t dik_code);

/* Convert a printable US-QWERTY ASCII character ('A'-'Z', 'a'-'z', '0'-'9',
 * ' ', punctuation) to its corresponding DIK code, or OW_DIK_NONE if unmapped. */
uint8_t ow_ascii_to_dik(char ch);

/* Human-readable canonical key name (e.g. "W", "SPACE", "LSHIFT", "F10")
 * and case-insensitive reverse parser for INI rebinding files. */
const char *ow_dik_name(uint8_t dik_code);
uint8_t ow_dik_from_name(const char *name);

#ifdef __cplusplus
}
#endif

#endif /* OW_DIK_MAP_H */
