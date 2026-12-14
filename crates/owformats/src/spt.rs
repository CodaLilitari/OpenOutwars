use std::collections::BTreeMap;

use serde::{Deserialize, Serialize};
use serde_json::{Value, json};

use crate::error::decode_latin1;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(untagged)]
pub enum SptPicture {
    Image { image: i32 },
    File { file: String },
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct SptControl {
    #[serde(rename = "type")]
    pub control_type: String,
    pub id: i32,
    pub attrs: BTreeMap<String, Value>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub scrollbar: Option<Box<SptControl>>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub children: Vec<SptControl>,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct SptAction {
    #[serde(rename = "type")]
    pub action_type: String,
    pub id: i32,
    pub target: i32,
    pub active: bool,
    pub attrs: BTreeMap<String, Value>,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct SptScreen {
    pub db: Option<String>,
    pub background: Option<String>,
    pub controls_flags: Vec<String>,
    pub images: Vec<String>,
    pub controls: Vec<SptControl>,
    pub actions: Vec<SptAction>,
    pub warnings: Vec<String>,
}

impl SptScreen {
    pub fn from_bytes(data: &[u8]) -> Self {
        let text = decode_latin1(data);
        parse_spt(&text)
    }
}

fn keyword_id(tok: &str) -> u8 {
    match tok {
        "DB" => 0,
        "TEXTURE_FILE" => 1,
        "IMAGE_FILE" => 2,
        "BACKGROUND" => 3,
        "CONTROLS" => 4,
        "LABEL" => 5,
        "BUTTON" => 6,
        "TOGGLE" => 7,
        "SLIDER" => 8,
        "TEXTBOX" => 9,
        "TEXTDISPLAY" => 10,
        "LISTBOX" => 11,
        "LISTVIEW" => 12,
        "SCROLLBAR" => 13,
        "HSCROLLBAR" => 14,
        "VSCROLLBAR" => 15,
        "MOVIE" => 16,
        "ANIMATION" => 17,
        "OBJECT3D" | "SELECT3D" => 18,
        "CONTAINER" => 20,
        "LOCATION" => 21,
        "DIMENSIONS" => 22,
        "HEADING" => 23,
        "GROUP" => 24,
        "TEXT_AREA" => 25,
        "TEXT_MODE" => 26,
        "BORDER_SIZE" => 27,
        "STRING" => 28,
        "TEXT_FILE" => 29,
        "PICTURE" => 30,
        "SELECTED" => 31,
        "FOCUS_PICTURE" => 32,
        "SLIDE" => 33,
        "LU_PICTURE" => 34,
        "RD_PICTURE" => 35,
        "DRAWORDER" => 36,
        "FOCUS_RECTANGLE" => 37,
        "FOCUS_AREA" => 38,
        "BEVEL_UP_COLOR" => 39,
        "BEVEL_DN_COLOR" => 40,
        "BEVEL_SIZE" => 41,
        "ORIENTATION" => 42,
        "BG_COLOR_NORMAL" => 43,
        "BG_COLOR_HILIGHT" => 44,
        "BG_COLOR_FOCUS" => 45,
        "BG_COLOR_DISABLED" => 46,
        "TEXT_COLOR" => 47,
        "HILIGHT_COLOR" => 48,
        "FOCUS_COLOR" => 49,
        "DISABLE_COLOR" => 50,
        "TEXT_BG_COLOR" => 51,
        "SELECT_COLOR" => 52,
        "CURSOR_COLOR" => 53,
        "CENTERED" => 54,
        "TRANSPARENT" => 55,
        "MIN_MAX" => 56,
        "START" => 57,
        "SLIDER_MIN" => 58,
        "SLIDER_MAX" => 59,
        "ARROW_DIMENSIONS" => 60,
        "SLIDE_DIMENSIONS" => 61,
        "SLIDER_TYPE" => 62,
        "HOTSPOT" => 63,
        "HOTSPOTRECT" => 64,
        "RIGHT" => 65,
        "LEFT" => 66,
        "ABOVE" => 67,
        "BELOW" => 68,
        "NEXT" => 69,
        "PREV" => 70,
        "SET" => 71,
        "FIELD" => 72,
        "BACKGROUND_COLOR" => 73,
        "INVISIBLE" => 74,
        "DISABLED" => 75,
        "TRANSROT" => 76,
        "MOVETO" => 77,
        "PLAYMOVIE" => 78,
        "RUNANIMATION" => 79,
        "INACTIVE" => 80,
        "DURATION" => 81,
        "LOOP" => 82,
        "PLAYONCE" => 83,
        "DELTAS" => 84,
        "ENDSCRIPT" => 85,
        "END" => 86,
        _ => 0xFF,
    }
}

fn keyword_name(id: u8) -> &'static str {
    match id {
        5 => "LABEL",
        6 => "BUTTON",
        7 => "TOGGLE",
        8 => "SLIDER",
        9 => "TEXTBOX",
        10 => "TEXTDISPLAY",
        11 => "LISTBOX",
        12 => "LISTVIEW",
        13 => "SCROLLBAR",
        14 => "HSCROLLBAR",
        15 => "VSCROLLBAR",
        16 => "MOVIE",
        17 => "ANIMATION",
        18 => "OBJECT3D",
        20 => "CONTAINER",
        30 => "PICTURE",
        33 => "SLIDE",
        34 => "LU_PICTURE",
        35 => "RD_PICTURE",
        39 => "BEVEL_UP_COLOR",
        40 => "BEVEL_DN_COLOR",
        65 => "RIGHT",
        66 => "LEFT",
        67 => "ABOVE",
        68 => "BELOW",
        69 => "NEXT",
        70 => "PREV",
        76 => "TRANSROT",
        77 => "MOVETO",
        78 => "PLAYMOVIE",
        79 => "RUNANIMATION",
        _ => "UNKNOWN",
    }
}

fn color_name(id: u8) -> Option<&'static str> {
    match id {
        43 => Some("bg_color_normal"),
        44 => Some("bg_color_hilight"),
        45 => Some("bg_color_focus"),
        46 => Some("bg_color_disabled"),
        47 => Some("text_color"),
        48 => Some("hilight_color"),
        49 => Some("focus_color"),
        50 => Some("disable_color"),
        51 => Some("text_bg_color"),
        52 => Some("select_color"),
        53 => Some("cursor_color"),
        _ => None,
    }
}

fn is_ws(c: char) -> bool {
    matches!(c, ' ' | '\t' | '\n' | '\r' | '\x0B' | '\x0C')
}

fn is_word_start(c: char) -> bool {
    c.is_ascii_alphabetic() || c == '_'
}

fn is_word_char(c: char) -> bool {
    is_word_start(c) || c.is_ascii_digit() || c == '.'
}

fn watcom_atoi(token: Option<&str>) -> i32 {
    let Some(mut s) = token else {
        return 0;
    };
    s = s.trim_start_matches(is_ws);
    let mut sign: i32 = 1;
    if let Some(rest) = s.strip_prefix('-') {
        sign = -1;
        s = rest;
    } else if let Some(rest) = s.strip_prefix('+') {
        s = rest;
    }
    let mut n: i32 = 0;
    for c in s.chars() {
        if !c.is_ascii_digit() {
            break;
        }
        n = n.wrapping_mul(10).wrapping_add((c as u8 - b'0') as i32);
    }
    sign.wrapping_mul(n)
}

struct Tokenizer {
    chars: Vec<char>,
    pos: usize,
}

impl Tokenizer {
    fn new(text: &str) -> Self {
        Self {
            chars: text.chars().collect(),
            pos: 0,
        }
    }

    fn getc(&mut self) -> Option<char> {
        let c = self.chars.get(self.pos).copied()?;
        self.pos += 1;
        Some(c)
    }

    fn ungetc(&mut self) {
        self.pos = self.pos.saturating_sub(1);
    }

    fn peek_raw(&self) -> Option<char> {
        self.chars.get(self.pos).copied()
    }

    fn eat_comma(&mut self) -> bool {
        if self.peek_raw() == Some(',') {
            let _ = self.read_token();
            true
        } else {
            false
        }
    }

    fn read_token(&mut self) -> Option<String> {
        loop {
            let c = loop {
                let ch = self.getc()?;
                if !is_ws(ch) {
                    break ch;
                }
            };
            if c == ';' {
                loop {
                    let ch = self.getc()?;
                    if ch == '\n' {
                        break;
                    }
                }
                continue;
            }
            if c == '"' {
                let mut out = String::new();
                while let Some(ch) = self.getc() {
                    if ch == '"' {
                        break;
                    }
                    out.push(ch);
                }
                return Some(out);
            }
            if is_word_start(c) {
                let mut out = String::new();
                out.push(c);
                while let Some(ch) = self.getc() {
                    if !is_word_char(ch) {
                        self.ungetc();
                        break;
                    }
                    out.push(ch);
                }
                return Some(out);
            }
            if c.is_ascii_digit() || matches!(c, '+' | '-' | '#') {
                let mut out = String::new();
                out.push(c);
                while let Some(ch) = self.getc() {
                    if !ch.is_ascii_digit() {
                        self.ungetc();
                        break;
                    }
                    out.push(ch);
                }
                return Some(out);
            }
            return Some(String::new());
        }
    }
}

struct Parser {
    tk: Tokenizer,
    warnings: Vec<String>,
}

impl Parser {
    fn new(text: &str) -> Self {
        Self {
            tk: Tokenizer::new(text),
            warnings: Vec::new(),
        }
    }

    fn token(&mut self) -> Option<String> {
        self.tk.read_token()
    }

    fn keyword(&mut self) -> Option<(u8, String)> {
        let tok = self.token()?;
        Some((keyword_id(&tok), tok))
    }

    fn integer(&mut self) -> i32 {
        let tok = self.token();
        watcom_atoi(tok.as_deref())
    }

    fn integers(&mut self, n: usize) -> Vec<i32> {
        (0..n).map(|_| self.integer()).collect()
    }

    fn picture(&mut self) -> Value {
        let Some(tok) = self.token() else {
            return Value::Null;
        };
        if let Some(rest) = tok.strip_prefix('#') {
            json!({ "image": watcom_atoi(Some(rest)) })
        } else {
            json!({ "file": tok })
        }
    }

    fn picture_list(&mut self) -> Value {
        let mut pics = vec![self.picture()];
        while pics.len() < 4 && self.tk.eat_comma() {
            pics.push(self.picture());
        }
        Value::Array(pics)
    }

    fn focus_picture(&mut self) -> Value {
        let pic = self.picture();
        let xy = self.integers(2);
        json!({ "picture": pic, "x": xy[0], "y": xy[1] })
    }

    fn point_list(&mut self) -> Value {
        let mut pts = Vec::new();
        loop {
            let p = self.integers(2);
            pts.push(json!(p));
            if !self.tk.eat_comma() {
                return Value::Array(pts);
            }
        }
    }

    fn common_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            21 => {
                ctl.attrs.insert("location".into(), json!(self.integers(2)));
            }
            22 => {
                ctl.attrs
                    .insert("dimensions".into(), json!(self.integers(2)));
            }
            37 => {
                ctl.attrs
                    .insert("focus_rectangle".into(), json!(self.integers(4)));
            }
            38 => {
                let pts = self.point_list();
                ctl.attrs.insert("focus_area".into(), pts);
                ctl.attrs.insert("right".into(), json!(self.integer()));
            }
            63 => {
                let pts = self.point_list();
                ctl.attrs.insert("hotspot".into(), pts);
            }
            64 => {
                ctl.attrs
                    .insert("hotspotrect".into(), json!(self.integers(4)));
            }
            65..=70 => {
                ctl.attrs
                    .insert(keyword_name(kid).to_ascii_lowercase(), json!(self.integer()));
            }
            74 => {
                ctl.attrs.insert("invisible".into(), json!(true));
            }
            75 => {
                ctl.attrs.insert("disabled".into(), json!(true));
            }
            _ => return false,
        }
        true
    }

    fn label_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            28 => {
                let s = self.token();
                ctl.attrs.insert("string".into(), json!(s));
                true
            }
            30 => {
                let pics = self.picture_list();
                ctl.attrs.insert("picture".into(), pics);
                true
            }
            _ => false,
        }
    }

    fn button_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            31 => true, // SELECTED: handled, picture list never read
            32 => {
                let fp = self.focus_picture();
                ctl.attrs.insert("focus_picture".into(), fp);
                true
            }
            _ => false,
        }
    }

    fn toggle_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            31 => {
                let pics = self.picture_list();
                ctl.attrs.insert("selected".into(), pics);
                true
            }
            32 => {
                let fp = self.focus_picture();
                ctl.attrs.insert("focus_picture".into(), fp);
                true
            }
            24 => {
                ctl.attrs.insert("group".into(), json!(self.integer()));
                true
            }
            _ => false,
        }
    }

    fn slider_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            30 | 33 => {
                let pics = self.picture_list();
                ctl.attrs
                    .insert(keyword_name(kid).to_ascii_lowercase(), pics);
                true
            }
            42 => {
                let tok = self.token();
                match tok.as_deref() {
                    Some("horizontal") => {
                        ctl.attrs.insert("orientation".into(), json!("horizontal"));
                        true
                    }
                    Some("vertical") => {
                        ctl.attrs.insert("orientation".into(), json!("vertical"));
                        true
                    }
                    _ => false,
                }
            }
            56 => {
                ctl.attrs.insert("min_max".into(), json!(self.integers(2)));
                true
            }
            58 => {
                ctl.attrs
                    .insert("slider_min".into(), json!(self.integers(2)));
                true
            }
            59 => {
                ctl.attrs
                    .insert("slider_max".into(), json!(self.integers(2)));
                true
            }
            _ => false,
        }
    }

    fn textbox_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            25 => {
                ctl.attrs
                    .insert("text_area".into(), json!(self.integers(4)));
                true
            }
            26 => {
                ctl.attrs.insert("text_mode".into(), json!(self.integer()));
                true
            }
            30 => {
                let pics = self.picture_list();
                ctl.attrs.insert("picture".into(), pics);
                true
            }
            32 => {
                let fp = self.focus_picture();
                ctl.attrs.insert("focus_picture".into(), fp);
                true
            }
            55 => {
                ctl.attrs.insert("transparent".into(), json!(true));
                true
            }
            _ => {
                if let Some(cname) = color_name(kid)
                    && kid != 51
                    && kid != 52
                {
                    ctl.attrs.insert(cname.into(), json!(self.integers(3)));
                    return true;
                }
                false
            }
        }
    }

    fn scrollbar_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            27 => {
                ctl.attrs
                    .insert("border_size".into(), json!(self.integer()));
                true
            }
            30 | 33 | 34 | 35 => {
                let pics = self.picture_list();
                ctl.attrs
                    .insert(keyword_name(kid).to_ascii_lowercase(), pics);
                true
            }
            32 => {
                let fp = self.focus_picture();
                ctl.attrs.insert("focus_picture".into(), fp);
                true
            }
            39 | 40 => {
                ctl.attrs.insert(
                    keyword_name(kid).to_ascii_lowercase(),
                    json!(self.integers(3)),
                );
                true
            }
            41 => {
                ctl.attrs.insert("bevel_size".into(), json!(self.integer()));
                true
            }
            42 => {
                ctl.attrs
                    .insert("orientation".into(), json!(self.integer()));
                true
            }
            56 => {
                ctl.attrs.insert("min_max".into(), json!(self.integers(2)));
                true
            }
            57 => {
                ctl.attrs.insert("start".into(), json!(self.integer()));
                true
            }
            60 => {
                ctl.attrs
                    .insert("arrow_dimensions".into(), json!(self.integers(2)));
                true
            }
            61 => {
                ctl.attrs
                    .insert("slide_dimensions".into(), json!(self.integers(2)));
                true
            }
            62 => {
                ctl.attrs
                    .insert("slider_type".into(), json!(self.integer()));
                true
            }
            _ => {
                if let Some(cname) = color_name(kid)
                    && kid != 47
                    && kid != 51
                {
                    ctl.attrs.insert(cname.into(), json!(self.integers(3)));
                    return true;
                }
                false
            }
        }
    }

    fn list_attrs(&mut self, ctl: &mut SptControl, kid: u8, with_string: bool) -> bool {
        match kid {
            25 => {
                ctl.attrs
                    .insert("text_area".into(), json!(self.integers(4)));
                true
            }
            26 => {
                ctl.attrs.insert("text_mode".into(), json!(self.integer()));
                true
            }
            28 if with_string => {
                let tok = self.token().unwrap_or_default();
                let entry = ctl
                    .attrs
                    .entry("string_items".into())
                    .or_insert_with(|| Value::Array(Vec::new()));
                if let Value::Array(arr) = entry {
                    for part in tok.split('~') {
                        arr.push(json!(part));
                    }
                }
                true
            }
            29 if with_string => {
                let s = self.token();
                ctl.attrs.insert("text_file".into(), json!(s));
                true
            }
            30 => {
                let pics = self.picture_list();
                ctl.attrs.insert("picture".into(), pics);
                true
            }
            32 => {
                let fp = self.focus_picture();
                ctl.attrs.insert("focus_picture".into(), fp);
                true
            }
            39 | 40 => {
                let _ = self.integers(3);
                ctl.attrs
                    .insert(keyword_name(kid).to_ascii_lowercase(), json!("discarded"));
                true
            }
            41 => {
                let _ = self.integer();
                ctl.attrs.insert("bevel_size".into(), json!("discarded"));
                true
            }
            55 => {
                ctl.attrs.insert("transparent".into(), json!(true));
                true
            }
            _ => {
                if let Some(cname) = color_name(kid)
                    && kid != 51
                {
                    ctl.attrs.insert(cname.into(), json!(self.integers(3)));
                    return true;
                }
                false
            }
        }
    }

    fn object3d_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            21 => {
                ctl.attrs
                    .insert("location3d".into(), json!(self.integers(3)));
                true
            }
            23 => {
                ctl.attrs.insert("heading".into(), json!(self.integers(3)));
                true
            }
            36 => {
                ctl.attrs.insert("draworder".into(), json!(self.integer()));
                true
            }
            _ => false,
        }
    }

    fn container_attrs(&mut self, ctl: &mut SptControl, kid: u8) -> bool {
        match kid {
            30 => {
                let pics = self.picture_list();
                ctl.attrs.insert("picture".into(), pics);
                true
            }
            55 => {
                ctl.attrs.insert("transparent".into(), json!(true));
                true
            }
            _ => {
                if let Some(cname) = color_name(kid)
                    && kid != 47
                    && kid != 51
                {
                    ctl.attrs.insert(cname.into(), json!(self.integers(3)));
                    return true;
                }
                false
            }
        }
    }

    fn new_control(&mut self, ctype: &str, read_id: bool) -> SptControl {
        SptControl {
            control_type: ctype.into(),
            id: if read_id { self.integer() } else { -1 },
            attrs: BTreeMap::new(),
            scrollbar: None,
            children: Vec::new(),
        }
    }

    fn control_body(&mut self, kid: u8) -> SptControl {
        let name = keyword_name(kid);
        if matches!(kid, 14 | 15) {
            return self.new_control(name, false);
        }
        if matches!(kid, 11 | 12) {
            let mut ctl = self.new_control(name, true);
            let with_string = kid == 11;
            while let Some((k2, t2)) = self.keyword() {
                if k2 == 86 {
                    break;
                }
                if k2 == 13 {
                    let mut sb = self.new_control("SCROLLBAR", true);
                    while let Some((ks, ts)) = self.keyword() {
                        if ks == 86 {
                            break;
                        }
                        if self.scrollbar_attrs(&mut sb, ks) || self.common_attrs(&mut sb, ks) {
                            continue;
                        }
                        self.warnings.push(format!(
                            "nested SCROLLBAR {}: {ts:?} (id {ks}) not handled; body ends early and the token is lost",
                            sb.id
                        ));
                        break;
                    }
                    ctl.scrollbar = Some(Box::new(sb));
                    continue;
                }
                if self.list_attrs(&mut ctl, k2, with_string) || self.common_attrs(&mut ctl, k2) {
                    continue;
                }
                self.warnings.push(format!(
                    "{name} {}: {t2:?} (id {k2}) not handled; body ends early and the token is lost",
                    ctl.id
                ));
                break;
            }
            return ctl;
        }
        if kid == 20 {
            let mut ctl = self.new_control(name, true);
            while let Some((k2, t2)) = self.keyword() {
                if k2 == 86 {
                    break;
                }
                if matches!(k2, 5 | 6 | 7 | 9 | 11 | 12 | 13) {
                    let child = self.control_body(k2);
                    ctl.children.push(child);
                    continue;
                }
                if self.container_attrs(&mut ctl, k2) || self.common_attrs(&mut ctl, k2) {
                    continue;
                }
                self.warnings.push(format!(
                    "CONTAINER {}: {t2:?} (id {k2}) not handled; body ends early and the token is lost",
                    ctl.id
                ));
                break;
            }
            return ctl;
        }

        let mut ctl = self.new_control(name, true);
        if kid == 16 {
            let f = self.token();
            ctl.attrs.insert("file".into(), json!(f));
        } else if kid == 17 {
            let f = self.token();
            ctl.attrs.insert("file".into(), json!(f));
            ctl.attrs.insert("frames".into(), json!(self.integer()));
        } else if kid == 18 {
            ctl.attrs.insert("model".into(), json!(self.integer()));
        }

        while let Some((k2, t2)) = self.keyword() {
            if k2 == 86 {
                break;
            }
            let handled = match kid {
                5 => self.label_attrs(&mut ctl, k2),
                6 => self.button_attrs(&mut ctl, k2) || self.label_attrs(&mut ctl, k2),
                7 => self.toggle_attrs(&mut ctl, k2) || self.label_attrs(&mut ctl, k2),
                8 => self.slider_attrs(&mut ctl, k2),
                9 => self.textbox_attrs(&mut ctl, k2),
                10 => match k2 {
                    28 => {
                        let s = self.token();
                        ctl.attrs.insert("string".into(), json!(s));
                        true
                    }
                    47 => {
                        ctl.attrs
                            .insert("text_color".into(), json!(self.integers(3)));
                        true
                    }
                    54 => {
                        ctl.attrs.insert("centered".into(), json!(true));
                        true
                    }
                    _ => false,
                },
                13 => self.scrollbar_attrs(&mut ctl, k2),
                16 | 17 => false,
                18 => self.object3d_attrs(&mut ctl, k2),
                _ => false,
            };
            if handled || self.common_attrs(&mut ctl, k2) {
                continue;
            }
            self.warnings.push(format!(
                "{name} {}: {t2:?} (id {k2}) not handled; body ends early and the token is lost",
                ctl.id
            ));
            break;
        }
        ctl
    }

    fn action_body(&mut self, kid: u8) -> SptAction {
        let mut act = SptAction {
            action_type: keyword_name(kid).into(),
            id: self.integer(),
            target: self.integer(),
            active: true,
            attrs: BTreeMap::new(),
        };
        if kid == 79 {
            act.attrs.insert("value".into(), json!(self.integer()));
        }
        while let Some((k2, t2)) = self.keyword() {
            if k2 == 86 {
                break;
            }
            if k2 == 80 {
                act.active = false;
            } else if kid == 76 && k2 == 81 {
                act.attrs.insert("duration".into(), json!(self.integer()));
            } else if kid == 76 && k2 == 84 {
                act.attrs.insert("deltas".into(), json!(self.integers(7)));
            } else if kid == 77 && k2 == 21 {
                act.attrs.insert("location".into(), json!(self.integers(7)));
            } else if kid == 79 && k2 == 21 {
                act.attrs.insert("location".into(), json!(self.integers(2)));
            } else if kid == 79 && k2 == 57 {
                act.attrs.insert("start".into(), json!(self.integer()));
            } else if kid == 79 && k2 == 82 {
                act.attrs.insert("loop".into(), json!(true));
            } else if kid == 79 && k2 == 83 {
                act.attrs.insert("loop".into(), json!(false));
            } else {
                self.warnings.push(format!(
                    "{} {}: {t2:?} (id {k2}) not handled; body ends early and the token is lost",
                    act.action_type, act.id
                ));
                break;
            }
        }
        act
    }

    fn parse(mut self) -> SptScreen {
        let mut scr = SptScreen {
            db: None,
            background: None,
            controls_flags: Vec::new(),
            images: Vec::new(),
            controls: Vec::new(),
            actions: Vec::new(),
            warnings: Vec::new(),
        };
        let flag_names = ["keyboard", "pad1", "pad2", "mouse", "joystick", "eyepoint"];

        while let Some((kid, tok)) = self.keyword() {
            if kid == 85 {
                break;
            }
            match kid {
                0 => scr.db = self.token(),
                1 => {} // TEXTURE_FILE: no argument consumed
                2 => {
                    if let Some(img) = self.token() {
                        scr.images.push(img);
                    }
                }
                3 => scr.background = self.token(),
                4 => loop {
                    let Some(name_tok) = self.token() else {
                        break;
                    };
                    for nm in flag_names {
                        if name_tok == nm && !scr.controls_flags.iter().any(|x| x == nm) {
                            scr.controls_flags.push(nm.into());
                        }
                    }
                    if !self.tk.eat_comma() {
                        break;
                    }
                },
                5..=20 if kid != 19 => {
                    scr.controls.push(self.control_body(kid));
                    if scr.controls.len() > 0x78 {
                        self.warnings
                            .push("more than 0x78 controls; the game drops the rest".into());
                    }
                }
                76..=79 => {
                    scr.actions.push(self.action_body(kid));
                    if scr.actions.len() > 0x20 {
                        self.warnings
                            .push("more than 0x20 actions; the game drops the rest".into());
                    }
                }
                0xFF if !tok.is_empty() => {
                    if tok.starts_with(is_word_start) && tok.to_ascii_uppercase() == tok {
                        self.warnings
                            .push(format!("top level: {tok:?} is not a keyword; ignored"));
                    }
                }
                _ => {}
            }
        }
        scr.warnings = self.warnings;
        scr
    }
}

pub fn parse_spt(text: &str) -> SptScreen {
    Parser::new(text).parse()
}
