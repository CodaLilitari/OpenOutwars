#!/usr/bin/env python3
"""Read .SPT shell scripts the way the game does, and report what it would build.

    python tools/spt_tool.py path/to/MAIN.SPT [more.spt ...]   summary per file
    python tools/spt_tool.py --json path/to/MAIN.SPT           the screen as JSON
    python tools/spt_tool.py --check path/to/*.SPT             warnings; exit 1 if any

This mirrors spt_parse_file (0x498EB4) and its attribute parsers as mapped in
docs/data-files.md (.SPT shell scripts): the same tokenizer (spt_read_token,
0x493508), the same keyword dispatch, and the same failure modes, so a script
that parses cleanly here builds the same screen in the game:

  * tokens: whitespace is skipped; `;` comments run to the newline; "quoted"
    strings keep their spaces (quotes stripped); words are [A-Za-z_]
    followed by [A-Za-z0-9_.]; numbers and #refs are an optional #, + or -
    then digits; any other character (a comma, say) is consumed as an empty
    token. A token's terminator is pushed back (ungetc), which is how the
    list parsers peek for a comma with a raw fgetc: a comma only continues a
    list when it directly follows the previous item.
  * a control body ends at END, at end of file, or at the first attribute
    keyword none of its parsers handle; that keyword token is lost and the
    rest of the body is reparsed at top level (where most of it is ignored).
    --check reports every such early end.
  * TEXTURE_FILE, SET, FIELD and BACKGROUND_COLOR are handled nowhere;
    HSCROLLBAR/VSCROLLBAR read no id and no body; SELECTED in a BUTTON reads
    no picture list. The tool does not copy the original's two infinite
    loops (a `;` comment or a quote that runs into EOF): it stops at EOF.

Standard library only. Read-only; --json writes only to stdout.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

KEYWORDS = {
    0: "DB", 1: "TEXTURE_FILE", 2: "IMAGE_FILE", 3: "BACKGROUND", 4: "CONTROLS",
    5: "LABEL", 6: "BUTTON", 7: "TOGGLE", 8: "SLIDER", 9: "TEXTBOX",
    10: "TEXTDISPLAY", 11: "LISTBOX", 12: "LISTVIEW", 13: "SCROLLBAR",
    14: "HSCROLLBAR", 15: "VSCROLLBAR", 16: "MOVIE", 17: "ANIMATION",
    18: "OBJECT3D", 20: "CONTAINER", 21: "LOCATION", 22: "DIMENSIONS",
    23: "HEADING", 24: "GROUP", 25: "TEXT_AREA", 26: "TEXT_MODE",
    27: "BORDER_SIZE", 28: "STRING", 29: "TEXT_FILE", 30: "PICTURE",
    31: "SELECTED", 32: "FOCUS_PICTURE", 33: "SLIDE", 34: "LU_PICTURE",
    35: "RD_PICTURE", 36: "DRAWORDER", 37: "FOCUS_RECTANGLE", 38: "FOCUS_AREA",
    39: "BEVEL_UP_COLOR", 40: "BEVEL_DN_COLOR", 41: "BEVEL_SIZE",
    42: "ORIENTATION", 43: "BG_COLOR_NORMAL", 44: "BG_COLOR_HILIGHT",
    45: "BG_COLOR_FOCUS", 46: "BG_COLOR_DISABLED", 47: "TEXT_COLOR",
    48: "HILIGHT_COLOR", 49: "FOCUS_COLOR", 50: "DISABLE_COLOR",
    51: "TEXT_BG_COLOR", 52: "SELECT_COLOR", 53: "CURSOR_COLOR",
    54: "CENTERED", 55: "TRANSPARENT", 56: "MIN_MAX", 57: "START",
    58: "SLIDER_MIN", 59: "SLIDER_MAX", 60: "ARROW_DIMENSIONS",
    61: "SLIDE_DIMENSIONS", 62: "SLIDER_TYPE", 63: "HOTSPOT",
    64: "HOTSPOTRECT", 65: "RIGHT", 66: "LEFT", 67: "ABOVE", 68: "BELOW",
    69: "NEXT", 70: "PREV", 71: "SET", 72: "FIELD", 73: "BACKGROUND_COLOR",
    74: "INVISIBLE", 75: "DISABLED", 76: "TRANSROT", 77: "MOVETO",
    78: "PLAYMOVIE", 79: "RUNANIMATION", 80: "INACTIVE", 81: "DURATION",
    82: "LOOP", 83: "PLAYONCE", 84: "DELTAS", 85: "ENDSCRIPT", 86: "END",
}
KW_ID = {v: k for k, v in KEYWORDS.items()}
KW_ID["SELECT3D"] = 18  # shares OBJECT3D's id in g_sptKeywords

WS = " \t\n\r\v\f"
WORD_START = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_"
WORD_CHARS = WORD_START + "0123456789."
DIGITS = "0123456789"


class Tokenizer:
    """spt_read_token (0x493508) over fgetc/ungetc (0x4CDFEC/0x4CE02C)."""

    def __init__(self, text: str):
        self.data = text
        self.pos = 0

    def _getc(self):
        if self.pos >= len(self.data):
            return None
        c = self.data[self.pos]
        self.pos += 1
        return c

    def _ungetc(self):
        self.pos -= 1

    def peek_raw(self):
        """The parsers' comma peek: one raw fgetc, pushed back."""
        c = self._getc()
        if c is not None:
            self._ungetc()
        return c

    def eat_comma(self) -> bool:
        if self.peek_raw() == ",":
            self.read_token()  # consumes the comma as an empty token
            return True
        return False

    def read_token(self):
        while True:
            c = self._getc()
            if c is None:
                return None
            if c not in WS:
                break
        if c == ";":
            while True:
                c = self._getc()
                if c is None:
                    return None  # the game loops forever here; we stop
                if c == "\n":
                    break
            return self.read_token()
        if c == '"':
            out = []
            while True:
                c = self._getc()
                if c is None or c == '"':
                    break  # EOF: the game would keep storing EOF bytes
                out.append(c)
            return "".join(out)
        if c in WORD_START:
            out = [c]
            while True:
                c = self._getc()
                if c is None or c not in WORD_CHARS:
                    break
                out.append(c)
            if c is not None:
                self._ungetc()
            return "".join(out)
        if c in DIGITS or c in "+-#":
            out = [c]
            while True:
                c = self._getc()
                if c is None or c not in DIGITS:
                    break
                out.append(c)
            if c is not None:
                self._ungetc()
            return "".join(out)
        return ""  # any other character: consumed, empty token


def atoi(token):
    """Watcom atoi over an already-read token: leading int, else 0."""
    if token is None:
        return 0
    s = token.lstrip(WS)
    sign = 1
    if s[:1] in ("+", "-"):
        sign = -1 if s[0] == "-" else 1
        s = s[1:]
    n = 0
    for ch in s:
        if ch not in DIGITS:
            break
        n = n * 10 + (ord(ch) - 48)
    return sign * n


COLOR_IDS = {43: "bg_color_normal", 44: "bg_color_hilight", 45: "bg_color_focus",
             46: "bg_color_disabled", 47: "text_color", 48: "hilight_color",
             49: "focus_color", 50: "disable_color", 51: "text_bg_color",
             52: "select_color", 53: "cursor_color"}


class Parser:
    def __init__(self, text: str):
        self.tk = Tokenizer(text)
        self.warnings = []

    def warn(self, msg):
        self.warnings.append(msg)

    # ---- token helpers -------------------------------------------------
    def token(self):
        return self.tk.read_token()

    def keyword(self):
        tok = self.token()
        if tok is None:
            return None, None
        return KW_ID.get(tok, 0xFF), tok

    def integer(self):
        return atoi(self.token())

    def integers(self, n):
        return [self.integer() for _ in range(n)]

    def picture(self):
        tok = self.token()
        if tok is None:
            return None
        if tok.startswith("#"):
            return {"image": atoi(tok[1:])}
        return {"file": tok}

    def picture_list(self):
        """spt_parse_pictures (0x4936D8): up to four, comma-continued."""
        pics = [self.picture()]
        while len(pics) < 4 and self.tk.eat_comma():
            pics.append(self.picture())
        return pics

    def focus_picture(self):
        pic = self.picture()
        x, y = self.integers(2)
        return {"picture": pic, "x": x, "y": y}

    def point_list(self):
        pts = []
        while True:
            pts.append(self.integers(2))
            if not self.tk.eat_comma():
                return pts

    # ---- attribute parsers (DL = keyword id; True = handled) ------------
    def common_attrs(self, ctl, kid):
        a = ctl["attrs"]
        if kid == 21:
            a["location"] = self.integers(2)
        elif kid == 22:
            a["dimensions"] = self.integers(2)
        elif kid == 37:
            a["focus_rectangle"] = self.integers(4)
        elif kid == 38:
            a["focus_area"] = self.point_list()
            a["right"] = self.integer()  # falls into RIGHT (0x493DC3->0x493DC6)
        elif kid == 63:
            a["hotspot"] = self.point_list()
        elif kid == 64:
            a["hotspotrect"] = self.integers(4)
        elif kid in (65, 66, 67, 68, 69, 70):
            a[KEYWORDS[kid].lower()] = self.integer()
        elif kid == 74:
            a["invisible"] = True
        elif kid == 75:
            a["disabled"] = True
        else:
            return False
        return True

    def label_attrs(self, ctl, kid):
        if kid == 28:
            ctl["attrs"]["string"] = self.token()
        elif kid == 30:
            ctl["attrs"]["picture"] = self.picture_list()
        else:
            return False
        return True

    def button_attrs(self, ctl, kid):
        if kid == 31:
            return True  # SELECTED: handled, picture list never read
        if kid == 32:
            ctl["attrs"]["focus_picture"] = self.focus_picture()
            return True
        return False

    def toggle_attrs(self, ctl, kid):
        if kid == 31:
            ctl["attrs"]["selected"] = self.picture_list()
        elif kid == 32:
            ctl["attrs"]["focus_picture"] = self.focus_picture()
        elif kid == 24:
            ctl["attrs"]["group"] = self.integer()
        else:
            return False
        return True

    def slider_attrs(self, ctl, kid):
        a = ctl["attrs"]
        if kid in (30, 33):
            a[KEYWORDS[kid].lower()] = self.picture_list()
        elif kid == 42:
            tok = self.token()
            if tok == "horizontal":
                a["orientation"] = "horizontal"
            elif tok == "vertical":
                a["orientation"] = "vertical"
            else:
                return False  # token already consumed in the game too
        elif kid == 56:
            a["min_max"] = self.integers(2)
        elif kid == 58:
            a["slider_min"] = self.integers(2)
        elif kid == 59:
            a["slider_max"] = self.integers(2)
        else:
            return False
        return True

    def textbox_attrs(self, ctl, kid):
        a = ctl["attrs"]
        if kid == 25:
            a["text_area"] = self.integers(4)
        elif kid == 26:
            a["text_mode"] = self.integer()
        elif kid == 30:
            a["picture"] = self.picture_list()
        elif kid == 32:
            a["focus_picture"] = self.focus_picture()
        elif kid in COLOR_IDS and kid != 51 and kid != 52:
            a[COLOR_IDS[kid]] = self.integers(3)
        elif kid == 55:
            a["transparent"] = True
        else:
            return False
        return True

    def scrollbar_attrs(self, ctl, kid):
        a = ctl["attrs"]
        if kid == 27:
            a["border_size"] = self.integer()
        elif kid in (30, 33, 34, 35):
            a[KEYWORDS[kid].lower()] = self.picture_list()
        elif kid == 32:
            a["focus_picture"] = self.focus_picture()
        elif kid in (39, 40):
            a[KEYWORDS[kid].lower()] = self.integers(3)
        elif kid == 41:
            a["bevel_size"] = self.integer()
        elif kid == 42:
            a["orientation"] = self.integer()
        elif kid in COLOR_IDS and kid not in (47, 51):
            a[COLOR_IDS[kid]] = self.integers(3)
        elif kid == 56:
            a["min_max"] = self.integers(2)
        elif kid == 57:
            a["start"] = self.integer()
        elif kid == 60:
            a["arrow_dimensions"] = self.integers(2)
        elif kid == 61:
            a["slide_dimensions"] = self.integers(2)
        elif kid == 62:
            a["slider_type"] = self.integer()
        else:
            return False
        return True

    def _list_attrs(self, ctl, kid, with_string):
        a = ctl["attrs"]
        if kid == 25:
            a["text_area"] = self.integers(4)
        elif kid == 26:
            a["text_mode"] = self.integer()
        elif kid == 28 and with_string:
            tok = self.token() or ""
            a.setdefault("string_items", []).extend(tok.split("~"))
        elif kid == 29 and with_string:
            a["text_file"] = self.token()
        elif kid == 30:
            a["picture"] = self.picture_list()
        elif kid == 32:
            a["focus_picture"] = self.focus_picture()
        elif kid in (39, 40):
            self.integers(3)  # read and discarded by the game
            a[KEYWORDS[kid].lower()] = "discarded"
        elif kid == 41:
            self.integer()
            a["bevel_size"] = "discarded"
        elif kid in COLOR_IDS and kid != 51:
            a[COLOR_IDS[kid]] = self.integers(3)
        elif kid == 55:
            a["transparent"] = True
        else:
            return False
        return True

    def listbox_attrs(self, ctl, kid):
        return self._list_attrs(ctl, kid, with_string=True)

    def listview_attrs(self, ctl, kid):
        return self._list_attrs(ctl, kid, with_string=False)

    def object3d_attrs(self, ctl, kid):
        a = ctl["attrs"]
        if kid == 21:
            a["location3d"] = self.integers(3)
        elif kid == 23:
            a["heading"] = self.integers(3)
        elif kid == 36:
            a["draworder"] = self.integer()
        else:
            return False
        return True

    def container_attrs(self, ctl, kid):
        a = ctl["attrs"]
        if kid == 30:
            a["picture"] = self.picture_list()
        elif kid in COLOR_IDS and kid not in (47, 51):
            a[COLOR_IDS[kid]] = self.integers(3)
        elif kid == 55:
            a["transparent"] = True
        else:
            return False
        return True

    # ---- bodies ----------------------------------------------------------
    def attr_loop(self, ctl, parsers, label):
        """The shared body loop: END, EOF, or the first rejected keyword."""
        while True:
            kid, tok = self.keyword()
            if kid is None or kid == 86:
                return
            if any(fn(ctl, kid) for fn in parsers):
                continue
            if self.common_attrs(ctl, kid):
                continue
            self.warn(f"{label} {ctl.get('id')}: {tok!r} (id {kid}) not handled; "
                      f"body ends early and the token is lost")
            return

    def new_control(self, ctype, cid=True):
        ctl = {"type": ctype, "id": self.integer() if cid else -1, "attrs": {}}
        return ctl

    def control_body(self, kid, tok):
        name = KEYWORDS[kid]
        if kid in (14, 15):  # HSCROLLBAR/VSCROLLBAR: no id, no body
            return {"type": name, "id": -1, "attrs": {}}
        if kid in (11, 12):  # whole-body parsers with a nested scrollbar
            ctl = self.new_control(name)
            mine = self.listbox_attrs if kid == 11 else self.listview_attrs
            while True:
                k2, t2 = self.keyword()
                if k2 is None or k2 == 86:
                    break
                if k2 == 13:
                    sb = {"type": "SCROLLBAR", "id": self.integer(), "attrs": {}}
                    self.attr_loop(sb, [self.scrollbar_attrs], "nested SCROLLBAR")
                    ctl["scrollbar"] = sb
                    continue
                if mine(ctl, k2) or self.common_attrs(ctl, k2):
                    continue
                self.warn(f"{name} {ctl['id']}: {t2!r} (id {k2}) not handled; "
                          f"body ends early and the token is lost")
                break
            return ctl
        if kid == 20:  # CONTAINER
            ctl = self.new_control(name)
            ctl["children"] = []
            while True:
                k2, t2 = self.keyword()
                if k2 is None or k2 == 86:
                    break
                if k2 in (5, 6, 7, 9, 11, 12, 13):
                    ctl["children"].append(self.control_body(k2, t2))
                    continue
                if self.container_attrs(ctl, k2) or self.common_attrs(ctl, k2):
                    continue
                self.warn(f"CONTAINER {ctl['id']}: {t2!r} (id {k2}) not handled; "
                          f"body ends early and the token is lost")
                break
            return ctl
        ctl = self.new_control(name)
        if kid == 5:
            self.attr_loop(ctl, [self.label_attrs], name)
        elif kid == 6:
            self.attr_loop(ctl, [self.button_attrs, self.label_attrs], name)
        elif kid == 7:
            self.attr_loop(ctl, [self.toggle_attrs, self.label_attrs], name)
        elif kid == 8:
            self.attr_loop(ctl, [self.slider_attrs], name)
        elif kid == 9:
            self.attr_loop(ctl, [self.textbox_attrs], name)
        elif kid == 10:
            while True:
                k2, t2 = self.keyword()
                if k2 is None or k2 == 86:
                    break
                if k2 == 28:
                    ctl["attrs"]["string"] = self.token()
                elif k2 == 47:
                    ctl["attrs"]["text_color"] = self.integers(3)
                elif k2 == 54:
                    ctl["attrs"]["centered"] = True
                elif self.common_attrs(ctl, k2):
                    continue
                else:
                    self.warn(f"TEXTDISPLAY {ctl['id']}: {t2!r} (id {k2}) not "
                              f"handled; body ends early and the token is lost")
                    break
        elif kid == 13:
            self.attr_loop(ctl, [self.scrollbar_attrs], name)
        elif kid == 16:  # MOVIE: filename token right after the id
            ctl["attrs"]["file"] = self.token()
            self.attr_loop(ctl, [], name)
        elif kid == 17:  # ANIMATION: name, int, then common only
            ctl["attrs"]["file"] = self.token()
            ctl["attrs"]["frames"] = self.integer()
            self.attr_loop(ctl, [], name)
        elif kid == 18:  # OBJECT3D: second integer right after the id
            ctl["attrs"]["model"] = self.integer()
            self.attr_loop(ctl, [self.object3d_attrs], name)
        return ctl

    def action_body(self, kid):
        act = {"type": KEYWORDS[kid], "id": self.integer(),
               "target": self.integer(), "active": True, "attrs": {}}
        a = act["attrs"]
        if kid == 79:  # RUNANIMATION reads one more int up front
            a["value"] = self.integer()
        while True:
            k2, t2 = self.keyword()
            if k2 is None or k2 == 86:
                return act
            if k2 == 80:
                act["active"] = False
            elif kid == 76 and k2 == 81:
                a["duration"] = self.integer()
            elif kid == 76 and k2 == 84:
                a["deltas"] = self.integers(7)
            elif kid == 77 and k2 == 21:
                a["location"] = self.integers(7)
            elif kid == 79 and k2 == 21:
                a["location"] = self.integers(2)
            elif kid == 79 and k2 == 57:
                a["start"] = self.integer()
            elif kid == 79 and k2 == 82:
                a["loop"] = True
            elif kid == 79 and k2 == 83:
                a["loop"] = False
            else:
                self.warn(f"{act['type']} {act['id']}: {t2!r} (id {k2}) not "
                          f"handled; body ends early and the token is lost")
                return act

    # ---- top level (spt_parse_file) ---------------------------------------
    def parse(self):
        scr = {"db": None, "background": None, "controls_flags": [],
               "images": [], "controls": [], "actions": []}
        flag_names = {1: "keyboard", 2: "pad1", 4: "pad2",
                      8: "mouse", 16: "joystick", 32: "eyepoint"}
        while True:
            kid, tok = self.keyword()
            if kid is None or kid == 85:
                break
            if kid == 0:
                scr["db"] = self.token()
            elif kid == 1:
                pass  # TEXTURE_FILE: no argument is consumed
            elif kid == 2:
                scr["images"].append(self.token())
            elif kid == 3:
                scr["background"] = self.token()
            elif kid == 4:
                while True:
                    name_tok = self.token()
                    if name_tok is None:
                        break
                    for bit, nm in flag_names.items():
                        if name_tok == nm and nm not in scr["controls_flags"]:
                            scr["controls_flags"].append(nm)
                    if not self.tk.eat_comma():
                        break
            elif 5 <= kid <= 20:
                scr["controls"].append(self.control_body(kid, tok))
                if len(scr["controls"]) > 0x78:
                    self.warn("more than 0x78 controls; the game drops the rest")
            elif 76 <= kid <= 79:
                scr["actions"].append(self.action_body(kid))
                if len(scr["actions"]) > 0x20:
                    self.warn("more than 0x20 actions; the game drops the rest")
            elif kid == 0xFF and tok:
                # ignored by the game; only note plausible keywords
                if tok[0] in WORD_START and tok.upper() == tok:
                    self.warn(f"top level: {tok!r} is not a keyword; ignored")
            # every other id at top level is silently ignored by the game
        scr["warnings"] = self.warnings
        return scr


def parse_spt(text: str):
    return Parser(text).parse()


def summarize(path, scr):
    kinds = {}
    for c in scr["controls"]:
        kinds[c["type"]] = kinds.get(c["type"], 0) + 1
    kind_str = ", ".join(f"{k} {v}" for k, v in sorted(kinds.items()))
    print(f"== {path}")
    print(f"  background {scr['background']!r}, {len(scr['images'])} images, "
          f"controls flags {scr['controls_flags']}")
    print(f"  {len(scr['controls'])} controls ({kind_str}), "
          f"{len(scr['actions'])} actions")
    for w in scr["warnings"]:
        print(f"  warning: {w}")


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    opts = {a for a in argv[1:] if a.startswith("--")}
    if not args or opts - {"--json", "--check"}:
        print(__doc__)
        return 2
    rc = 0
    for p in args:
        text = Path(p).read_bytes().decode("latin-1")
        scr = parse_spt(text)
        if "--json" in opts:
            print(json.dumps(scr, indent=2))
        elif "--check" in opts:
            for w in scr["warnings"]:
                print(f"{p}: {w}")
            if scr["warnings"]:
                rc = 1
        else:
            summarize(p, scr)
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv))
