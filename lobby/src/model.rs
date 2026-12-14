use serde::{Deserialize, Serialize};

/// Outwars retail (`0x526734`) and trial (`0x5274C0`) DirectPlay application GUID.
pub const OW_OUTWARS_APP_GUID: &str = "{AC660000-8AF9-11D0-A8BC-00A0C9008A48}";
const OW_OUTWARS_APP_GUID_BARE: &str = "AC660000-8AF9-11D0-A8BC-00A0C9008A48";

pub const OW_NET_MAX_PEERS: u32 = 8;
pub const OW_NET_PEER_HOST: u32 = 1;
pub const OW_NET_DEFAULT_LAN_PORT: u16 = 27915;
pub const OW_NET_DEFAULT_SIGNAL_PORT: u16 = 27916;
pub const OW_NET_DEFAULT_LOBBY_PORT: u16 = 27920;
pub const OW_NET_MAX_MIS_BYTES: usize = 256 * 1024;
pub const OW_SIGNAL_MAX_SDP_LEN: usize = 16 * 1024;
pub const OW_SIGNAL_MAX_CANDIDATES: usize = 32;
pub const OW_MAX_CHAT_HISTORY: usize = 200;
pub const OW_MAX_CHAT_LEN: usize = 512;
pub const OW_MAX_PENDING_OFFERS_PER_GAME: usize = 16;

/// Classic Outwars multiplayer game varieties (`docs/multiplayer.md:24`).
pub const OW_GAME_MODES: &[&str] = &[
    "Free For All",
    "Team War",
    "Capture the Flag",
    "Assassin",
    "Smear the Cyborg",
];

/// Original 11 shipped network arenas listed in `outwars.mml` (`docs/multiplayer.md:9`).
pub const OW_CLASSIC_NET_MISSIONS: &[&str] = &[
    "anub1m.mis",
    "anub2m.mis",
    "anub3m.mis",
    "dead1m.mis",
    "dead2m.mis",
    "mikhal1m.mis",
    "oasis1m.mis",
    "oasis6m.mis",
    "rag2m.mis",
    "rag3m.mis",
    "rag4m.mis",
];

#[derive(Debug, Clone, Copy)]
pub struct RoomSeed {
    pub id: &'static str,
    pub name: &'static str,
    pub topic: &'static str,
    pub default_mode: &'static str,
}

/// Built-in Zone-style staging rooms for **Outwars Dropzone**.
pub const DEFAULT_ROOMS: &[RoomSeed] = &[
    RoomSeed {
        id: "drop-bay-alpha",
        name: "Drop Bay Alpha",
        topic: "Main orbital staging hangar — all modes, desktop & browser troopers welcome.",
        default_mode: "Free For All",
    },
    RoomSeed {
        id: "free-for-all",
        name: "Free For All",
        topic: "Every jump-trooper for themselves across the 11 worlds.",
        default_mode: "Free For All",
    },
    RoomSeed {
        id: "team-war",
        name: "Team War",
        topic: "Coordinated squad vs. squad engagements and voice-call tactics.",
        default_mode: "Team War",
    },
    RoomSeed {
        id: "capture-the-flag",
        name: "Capture the Flag",
        topic: "Breach enemy perimeters and fly the beacon home.",
        default_mode: "Capture the Flag",
    },
    RoomSeed {
        id: "custom-missions",
        name: "Custom Missions",
        topic: "Fan-made v1.8/v1.9 .MIS arenas with verified SHA-256 downloads.",
        default_mode: "Free For All",
    },
];

/// Validate Outwars application GUID (braces optional, ASCII case-insensitive).
pub fn is_valid_outwars_guid(raw: &str) -> bool {
    let trimmed = raw.trim();
    let inner = if trimmed.starts_with('{') && trimmed.ends_with('}') && trimmed.len() >= 2 {
        &trimmed[1..trimmed.len() - 1]
    } else {
        trimmed
    };
    inner.eq_ignore_ascii_case(OW_OUTWARS_APP_GUID_BARE)
}

/// Validate and normalize a player callsign (1..=32 printable ASCII chars).
pub fn sanitize_callsign(raw: &str) -> Result<String, &'static str> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("callsign must not be empty");
    }
    if trimmed.len() > 32 {
        return Err("callsign exceeds 32 bytes");
    }
    if !trimmed
        .bytes()
        .all(|b| (0x20..=0x7E).contains(&b) && b != b'<' && b != b'>')
    {
        return Err("callsign contains invalid characters");
    }
    Ok(trimmed.to_string())
}

/// Validate and normalize a short label (session name, mission label, mode).
pub fn sanitize_short_field(raw: &str, max_len: usize, field: &'static str) -> Result<String, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err(format!("{field} must not be empty"));
    }
    if trimmed.len() > max_len {
        return Err(format!("{field} exceeds {max_len} bytes"));
    }
    if trimmed.bytes().any(|b| b < 0x20 || b == 0x7F) {
        return Err(format!("{field} contains control characters"));
    }
    Ok(trimmed.to_string())
}

/// Validate and normalize a chat message body.
pub fn sanitize_chat_text(raw: &str) -> Result<String, &'static str> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("message must not be empty");
    }
    if trimmed.len() > OW_MAX_CHAT_LEN {
        return Err("message exceeds 512 bytes");
    }
    if trimmed.chars().any(|c| c.is_control()) {
        return Err("message contains control characters");
    }
    Ok(trimmed.to_string())
}

/// Validate an optional direct-IP `http://` signalling URL supplied by a host.
/// Refuses syntax errors, `localhost`, and any non-public IP literal (including IPv4-mapped IPv6).
pub fn validate_direct_signal_url(raw: &str) -> Result<String, String> {
    let parsed = crate::http_proxy::parse_http_endpoint(raw)?;
    if crate::http_proxy::is_localhost_name(&parsed.host) {
        return Err("direct_signal_url cannot target localhost".to_string());
    }
    if let Ok(ip) = parsed.host.parse::<std::net::IpAddr>() {
        if crate::http_proxy::is_disallowed_direct_ip(ip) {
            return Err("direct_signal_url cannot target a non-public IP address".to_string());
        }
    }
    Ok(parsed.normalized_url())
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize, Default)]
#[serde(rename_all = "snake_case")]
pub enum SignalingMode {
    #[default]
    Relay,
    Direct,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize, Default)]
#[serde(rename_all = "snake_case")]
pub enum GameStatus {
    #[default]
    Open,
    InProgress,
    Full,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct RoomSummary {
    pub id: String,
    pub name: String,
    pub topic: String,
    pub default_mode: String,
    pub player_count: usize,
    pub game_count: usize,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PlayerPresence {
    pub player_id: String,
    pub callsign: String,
    pub room_id: String,
    pub joined_at_ms: u64,
    pub last_seen_ms: u64,
    pub via_ws: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ChatMessage {
    pub seq: u64,
    pub room_id: String,
    pub sender: String,
    pub text: String,
    pub kind: String, // "chat" | "system" | "action"
    pub timestamp_ms: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CustomMissionMeta {
    pub name: String,
    pub size_bytes: usize,
    pub version: String, // "v1.8" | "v1.9"
    pub title: Option<String>,
    pub sha256: String,
    pub uploader: String,
    pub uploaded_at_ms: u64,
    pub url: String,
}

/// Public game table representation exposed in room lists and directory queries.
/// Never leaks the game password.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct GameListing {
    pub id: String,
    pub table_number: u32,
    pub room_id: String,
    pub guid: String,
    pub name: String,
    pub host_callsign: String,
    pub mission: String,
    pub mode: String,
    pub cur_players: u32,
    pub max_players: u32,
    pub flags: u32,
    pub has_password: bool,
    pub status: GameStatus,
    pub signaling_mode: SignalingMode,
    pub direct_signal_url: Option<String>,
    pub signal_url: String,
    pub join_uri: String,
    pub wasm_join_url: String,
    pub ice_servers: Vec<String>,
    pub custom_mission: Option<CustomMissionMeta>,
    pub lan_port: u16,
    pub created_at_ms: u64,
    pub last_seen_ms: u64,
    pub expires_at_ms: u64,
}

/// Response returned only to the host when creating a game (includes `host_token`).
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CreateGameResponse {
    pub game: GameListing,
    pub host_token: String,
    pub poll_offers_url: String,
    pub answer_url: String,
}

#[derive(Debug, Clone, Deserialize)]
pub struct CreateGameRequest {
    pub room_id: Option<String>,
    pub name: String,
    pub host_callsign: Option<String>,
    pub mission: String,
    pub mode: Option<String>,
    pub max_players: Option<u32>,
    pub cur_players: Option<u32>,
    pub flags: Option<u32>,
    pub password: Option<String>,
    pub ice_servers: Option<Vec<String>>,
    pub custom_mission: Option<String>,
    pub signaling_mode: Option<SignalingMode>,
    pub direct_signal_url: Option<String>,
    pub lan_port: Option<u16>,
    pub guid: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
pub struct UpdateGameRequest {
    pub name: Option<String>,
    pub mission: Option<String>,
    pub mode: Option<String>,
    pub cur_players: Option<u32>,
    pub max_players: Option<u32>,
    pub flags: Option<u32>,
    pub status: Option<GameStatus>,
    pub custom_mission: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
pub struct RoomJoinRequest {
    pub callsign: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct RoomJoinResponse {
    pub player: PlayerPresence,
    pub room: RoomSummary,
}

#[derive(Debug, Clone, Deserialize)]
pub struct PostChatRequest {
    pub callsign: String,
    pub text: String,
    pub kind: Option<String>,
}

/// Exact Phase 3 `GET /info` JSON schema (`ow_net_lan_signal.c:416-440`).
/// All Phase 3 required fields sit at top-level depth 1 so `json_find_value` parses them verbatim.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Phase3SessionInfo {
    pub guid: String,
    pub name: String,
    pub mission: String,
    pub cur_players: u32,
    pub max_players: u32,
    pub flags: u32,
    pub signal_port: u16,
    pub lan_port: u16,
    pub game_id: String,
    pub room_id: String,
    pub mode: String,
    pub has_password: bool,
    pub signaling_mode: SignalingMode,
    pub ice_servers: Vec<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub custom_mission_url: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub custom_mission_sha256: Option<String>,
}

/// Exact Phase 3 `POST /offer` request JSON (`ow_net_lan_signal.c:1772-1785`).
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Phase3OfferRequest {
    #[serde(default)]
    pub guid: String,
    #[serde(default)]
    pub callsign: String,
    #[serde(default)]
    pub password: String,
    #[serde(default)]
    pub sdp: String,
    #[serde(default)]
    pub candidates: Vec<String>,
    #[serde(default)]
    pub game_id: Option<String>,
}

/// Exact Phase 3 `POST /offer` response JSON (`ow_net_lan_signal.c:688-711`).
/// Top-level fields match `ow_lan_signal_http_post_offer` (`ow_net_lan_signal.c:1796-1808`).
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Phase3OfferResponse {
    pub peer_id: u32,
    pub host_peer_id: u32,
    pub guid: String,
    pub name: String,
    pub mission: String,
    pub cur_players: u32,
    pub max_players: u32,
    pub flags: u32,
    pub sdp: String,
    pub candidates: Vec<String>,
}

/// Pending offer returned to the game host via `GET /api/v1/games/{id}/poll-offers`.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PendingOfferDto {
    pub offer_id: String,
    pub game_id: String,
    pub guid: String,
    pub callsign: String,
    pub password: String,
    pub sdp: String,
    pub candidates: Vec<String>,
    pub created_at_ms: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PollOffersResponse {
    pub game_id: String,
    pub offers: Vec<PendingOfferDto>,
}

/// Host's SDP answer submission via `POST /api/v1/games/{id}/answer`.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct HostAnswerRequest {
    pub offer_id: String,
    /// `"ok"` (default), `"auth"` (-> 403), `"full"` (-> 503), `"rejected"` (-> 400)
    #[serde(default = "default_answer_status")]
    pub status: String,
    #[serde(default)]
    pub peer_id: u32,
    #[serde(default = "default_host_peer_id")]
    pub host_peer_id: u32,
    #[serde(default)]
    pub sdp: String,
    #[serde(default)]
    pub candidates: Vec<String>,
    pub cur_players: Option<u32>,
    pub error: Option<String>,
}

fn default_answer_status() -> String {
    "ok".to_string()
}

fn default_host_peer_id() -> u32 {
    OW_NET_PEER_HOST
}

/// Async offer status (when client passes `?mode=async` on `POST /api/v1/games/{id}/offer`).
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AsyncOfferStatus {
    pub offer_id: String,
    pub status: String, // "pending" | "answered" | "auth" | "full" | "rejected" | "expired"
    #[serde(skip_serializing_if = "Option::is_none")]
    pub answer: Option<Phase3OfferResponse>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub error: Option<String>,
}

/// Server-to-client WebSocket event envelope for live Zone room updates.
#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(tag = "event", rename_all = "snake_case")]
pub enum RoomWsEvent {
    Welcome {
        player: PlayerPresence,
        room: RoomSummary,
        players: Vec<PlayerPresence>,
        recent_chat: Vec<ChatMessage>,
        games: Vec<GameListing>,
        missions: Vec<CustomMissionMeta>,
    },
    Chat {
        message: ChatMessage,
    },
    PresenceJoin {
        player: PlayerPresence,
    },
    PresenceLeave {
        player_id: String,
        callsign: String,
        room_id: String,
    },
    GameCreated {
        game: GameListing,
    },
    GameUpdated {
        game: GameListing,
    },
    GameRemoved {
        game_id: String,
        room_id: String,
    },
    MissionUploaded {
        mission: CustomMissionMeta,
    },
    Error {
        message: String,
    },
    Pong {
        timestamp_ms: u64,
    },
}

/// Client-to-server WebSocket command envelope.
#[derive(Debug, Clone, Deserialize)]
#[serde(tag = "cmd", rename_all = "snake_case")]
pub enum RoomWsCommand {
    Chat { text: String },
    Action { text: String },
    Ping,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct HealthResponse {
    pub service: String,
    pub version: String,
    pub app_guid: String,
    pub rooms: usize,
    pub players_online: usize,
    pub active_games: usize,
    pub custom_missions: usize,
    pub uptime_secs: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LobbyPublicConfig {
    pub service: String,
    pub version: String,
    pub app_guid: String,
    pub default_ice_servers: Vec<String>,
    pub wasm_client_url: String,
    pub game_modes: Vec<String>,
    pub classic_missions: Vec<String>,
    pub max_mis_bytes: usize,
    pub max_players: u32,
    pub game_ttl_secs: u64,
    pub allow_direct_signaling: bool,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_outwars_guid_variants() {
        assert!(is_valid_outwars_guid(OW_OUTWARS_APP_GUID));
        assert!(is_valid_outwars_guid("{ac660000-8af9-11d0-a8bc-00a0c9008a48}"));
        assert!(is_valid_outwars_guid("AC660000-8AF9-11D0-A8BC-00A0C9008A48"));
        assert!(!is_valid_outwars_guid("{B413D940-C963-11D1-BA1D-00104B2C6C78}"));
        assert!(!is_valid_outwars_guid(""));
    }

    #[test]
    fn sanitizes_callsigns_and_direct_urls() {
        assert_eq!(sanitize_callsign("  Vespera  ").unwrap(), "Vespera");
        assert!(sanitize_callsign("").is_err());
        assert!(sanitize_callsign("<script>").is_err());
        assert!(sanitize_callsign("a\nb").is_err());
        assert_eq!(
            validate_direct_signal_url("http://93.184.216.34:27916/").unwrap(),
            "http://93.184.216.34:27916"
        );
        assert_eq!(
            validate_direct_signal_url("http://[2606:4700:4700::1111]:27916/").unwrap(),
            "http://[2606:4700:4700::1111]:27916"
        );
        assert!(validate_direct_signal_url("http://127.0.0.1:27916/").is_err());
        assert!(validate_direct_signal_url("http://[::1]:27916/").is_err());
        assert!(validate_direct_signal_url("http://[::ffff:127.0.0.1]:27916/").is_err());
        assert!(validate_direct_signal_url("http://10.0.0.1:27916/").is_err());
        assert!(validate_direct_signal_url("http://169.254.169.254/").is_err());
        assert!(validate_direct_signal_url("http://localhost:27916/").is_err());
        assert!(validate_direct_signal_url("file:///etc/passwd").is_err());
        assert!(validate_direct_signal_url("http://93.184.216.34/bad path").is_err());
        assert!(validate_direct_signal_url("http://93.184.216.34:notaport").is_err());
    }
}
