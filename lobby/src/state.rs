use crate::http_proxy::{
    parse_http_endpoint, resolve_and_validate_direct_endpoint, OPAQUE_DIRECT_ERROR,
};
use crate::mission::{MissionError, MissionStore};
use crate::model::{
    is_valid_outwars_guid, sanitize_callsign, sanitize_chat_text, sanitize_short_field,
    AsyncOfferStatus, ChatMessage, CreateGameRequest, CreateGameResponse, CustomMissionMeta,
    GameListing, GameStatus, HealthResponse, HostAnswerRequest, LobbyPublicConfig, PendingOfferDto,
    Phase3OfferRequest, Phase3OfferResponse, Phase3SessionInfo, PlayerPresence, PollOffersResponse,
    RoomSummary, RoomWsEvent, SignalingMode, UpdateGameRequest, DEFAULT_ROOMS,
    OW_CLASSIC_NET_MISSIONS, OW_GAME_MODES, OW_MAX_CHAT_HISTORY, OW_MAX_PENDING_OFFERS_PER_GAME,
    OW_NET_DEFAULT_LAN_PORT, OW_NET_DEFAULT_LOBBY_PORT, OW_NET_MAX_PEERS, OW_NET_PEER_HOST,
    OW_OUTWARS_APP_GUID, OW_SIGNAL_MAX_CANDIDATES, OW_SIGNAL_MAX_SDP_LEN,
};
use sha2::{Digest, Sha256};
use std::collections::{HashMap, VecDeque};
use std::path::PathBuf;
use std::sync::atomic::{AtomicU32, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};
use tokio::sync::{broadcast, oneshot, Notify, RwLock};

#[derive(Debug, Clone)]
pub struct LobbyConfig {
    pub bind_addr: String,
    pub port: u16,
    pub public_base_url: Option<String>,
    pub wasm_client_url: String,
    pub default_ice_servers: Vec<String>,
    pub data_dir: Option<PathBuf>,
    pub game_ttl: Duration,
    pub player_ttl: Duration,
    pub offer_timeout: Duration,
    pub reject_stock_missions: bool,
    /// Enable `signaling_mode: "direct"` proxy tables. Defaults to `false` (off) so
    /// public/reverse-proxied lobbies use NAT-friendly `relay` mode exclusively unless
    /// an operator explicitly opts in.
    pub allow_direct_signaling: bool,
    /// Test-only escape hatch allowing loopback/private/link-local/unique-local direct
    /// proxy targets. Defaults strictly to `false` and is never exposed on the CLI or
    /// environment variables.
    pub allow_private_direct_targets: bool,
    pub max_games: usize,
    pub max_missions: usize,
    pub max_players_per_room: usize,
    pub max_pending_offers_per_game: usize,
    pub rate_limit_window: Duration,
    pub rate_limit_chat: usize,
    pub rate_limit_create_game: usize,
    pub rate_limit_upload_mission: usize,
    pub rate_limit_submit_offer: usize,
}

impl Default for LobbyConfig {
    fn default() -> Self {
        Self {
            bind_addr: "0.0.0.0".to_string(),
            port: OW_NET_DEFAULT_LOBBY_PORT,
            public_base_url: None,
            wasm_client_url: "/play/".to_string(),
            default_ice_servers: vec![
                "stun:stun.l.google.com:19302".to_string(),
                "stun:stun.cloudflare.com:3478".to_string(),
            ],
            data_dir: None,
            game_ttl: Duration::from_secs(60),
            player_ttl: Duration::from_secs(120),
            offer_timeout: Duration::from_millis(4500),
            reject_stock_missions: true,
            allow_direct_signaling: false,
            allow_private_direct_targets: false,
            max_games: 256,
            max_missions: 256,
            max_players_per_room: 256,
            max_pending_offers_per_game: OW_MAX_PENDING_OFFERS_PER_GAME,
            rate_limit_window: Duration::from_secs(10),
            rate_limit_chat: 30,
            rate_limit_create_game: 20,
            rate_limit_upload_mission: 20,
            rate_limit_submit_offer: 30,
        }
    }
}

#[derive(Debug, Clone)]
pub enum LobbyError {
    BadRequest(String),
    Unauthorized(String),
    Forbidden(String),
    NotFound(String),
    Conflict(String),
    PayloadTooLarge(String),
    TooManyRequests(String),
    BadGateway(String),
    ServiceUnavailable(String),
    GatewayTimeout(String),
    Internal(String),
}

impl LobbyError {
    pub fn from_mission_err(err: MissionError) -> Self {
        match err {
            MissionError::InvalidFilename(m) => Self::Forbidden(m.to_string()),
            MissionError::StockMissionForbidden(m) => Self::Forbidden(m.to_string()),
            MissionError::Conflict(existing) => Self::Conflict(format!(
                "mission '{existing}' already exists with different content"
            )),
            MissionError::Oversized(sz) => {
                Self::PayloadTooLarge(format!("mission exceeds 256 KB limit ({sz} bytes)"))
            }
            MissionError::InvalidMagic(m) => Self::BadRequest(m.to_string()),
            MissionError::Io(m) => {
                if m.contains("reached capacity") {
                    Self::ServiceUnavailable(m)
                } else {
                    Self::Internal(m)
                }
            }
        }
    }
}

#[derive(Debug, Clone)]
pub enum OfferResolution {
    Accepted(Phase3OfferResponse),
    AuthFailed,
    Full,
    Rejected(String),
    GameClosed,
}

struct PendingAnswerSlot {
    created_at_ms: u64,
    responder: Option<oneshot::Sender<OfferResolution>>,
    status: AsyncOfferStatus,
}

struct GameRecord {
    id: String,
    table_number: u32,
    room_id: String,
    guid: String,
    name: String,
    host_callsign: String,
    mission: String,
    mode: String,
    cur_players: u32,
    max_players: u32,
    flags: u32,
    password: String,
    status: GameStatus,
    signaling_mode: SignalingMode,
    direct_signal_url: Option<String>,
    ice_servers: Vec<String>,
    custom_mission_name: Option<String>,
    lan_port: u16,
    host_token: String,
    created_at_ms: u64,
    last_seen_ms: u64,
    offer_notify: Arc<Notify>,
    pending_offers: VecDeque<PendingOfferDto>,
    awaiting_answers: HashMap<String, PendingAnswerSlot>,
}

struct RoomRecord {
    id: String,
    name: String,
    topic: String,
    default_mode: String,
    players: HashMap<String, PlayerPresence>,
    chat: VecDeque<ChatMessage>,
    next_chat_seq: u64,
    events_tx: broadcast::Sender<RoomWsEvent>,
}

struct InnerState {
    rooms: HashMap<String, RoomRecord>,
    room_order: Vec<String>,
    games: HashMap<String, GameRecord>,
    missions: MissionStore,
    bound_port: u16,
}

pub struct LobbyState {
    config: LobbyConfig,
    started_at: Instant,
    secret_seed: [u8; 32],
    id_counter: AtomicU64,
    table_counter: AtomicU32,
    rate_buckets: Mutex<HashMap<(String, String), VecDeque<Instant>>>,
    inner: RwLock<InnerState>,
}

pub fn now_unix_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0)
}

fn generate_seed() -> [u8; 32] {
    let mut seed = [0u8; 32];
    if let Ok(mut f) = std::fs::File::open("/dev/urandom") {
        use std::io::Read as _;
        if f.read_exact(&mut seed).is_ok() {
            return seed;
        }
    }
    let mut hasher = Sha256::new();
    hasher.update(std::process::id().to_le_bytes());
    hasher.update(now_unix_ms().to_le_bytes());
    let digest = hasher.finalize();
    seed.copy_from_slice(&digest[..32]);
    seed
}

impl LobbyState {
    pub fn new(config: LobbyConfig) -> Result<Arc<Self>, MissionError> {
        let storage_dir = config.data_dir.as_ref().map(|d| d.join("missions"));
        let missions = MissionStore::new(storage_dir, config.reject_stock_missions)?;

        let mut rooms = HashMap::new();
        let mut room_order = Vec::with_capacity(DEFAULT_ROOMS.len());
        let boot_ms = now_unix_ms();

        for seed in DEFAULT_ROOMS {
            let (events_tx, _) = broadcast::channel(256);
            let mut chat = VecDeque::with_capacity(OW_MAX_CHAT_HISTORY);
            chat.push_back(ChatMessage {
                seq: 1,
                room_id: seed.id.to_string(),
                sender: "Dropzone".to_string(),
                text: format!("Welcome to {} — {}", seed.name, seed.topic),
                kind: "system".to_string(),
                timestamp_ms: boot_ms,
            });
            rooms.insert(
                seed.id.to_string(),
                RoomRecord {
                    id: seed.id.to_string(),
                    name: seed.name.to_string(),
                    topic: seed.topic.to_string(),
                    default_mode: seed.default_mode.to_string(),
                    players: HashMap::new(),
                    chat,
                    next_chat_seq: 2,
                    events_tx,
                },
            );
            room_order.push(seed.id.to_string());
        }

        let bound_port = config.port;
        Ok(Arc::new(Self {
            config,
            started_at: Instant::now(),
            secret_seed: generate_seed(),
            id_counter: AtomicU64::new(1),
            table_counter: AtomicU32::new(1),
            rate_buckets: Mutex::new(HashMap::new()),
            inner: RwLock::new(InnerState {
                rooms,
                room_order,
                games: HashMap::new(),
                missions,
                bound_port,
            }),
        }))
    }

    pub fn config(&self) -> &LobbyConfig {
        &self.config
    }

    pub fn check_rate_limit(
        &self,
        bucket: &str,
        client_key: &str,
        limit: usize,
    ) -> Result<(), LobbyError> {
        if limit == 0 {
            return Ok(());
        }
        let now = Instant::now();
        let window = self.config.rate_limit_window;
        let mut map = self
            .rate_buckets
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        if map.len() > 2048 {
            map.retain(|_, q| {
                while let Some(&front) = q.front() {
                    if now.duration_since(front) > window {
                        q.pop_front();
                    } else {
                        break;
                    }
                }
                !q.is_empty()
            });
        }
        let entry = map
            .entry((bucket.to_string(), client_key.to_string()))
            .or_default();
        while let Some(&front) = entry.front() {
            if now.duration_since(front) > window {
                entry.pop_front();
            } else {
                break;
            }
        }
        if entry.len() >= limit {
            return Err(LobbyError::TooManyRequests(format!(
                "rate limit exceeded for '{bucket}' ({limit} per {}s)",
                window.as_secs().max(1)
            )));
        }
        entry.push_back(now);
        Ok(())
    }

    pub async fn validate_ws_join(&self, room_id: &str, callsign: &str) -> Result<String, LobbyError> {
        let clean =
            sanitize_callsign(callsign).map_err(|e| LobbyError::BadRequest(e.to_string()))?;
        let guard = self.inner.read().await;
        let room = guard
            .rooms
            .get(room_id)
            .ok_or_else(|| LobbyError::NotFound(format!("unknown room '{room_id}'")))?;
        if room.players.len() >= self.config.max_players_per_room {
            return Err(LobbyError::ServiceUnavailable(format!(
                "room '{room_id}' is at player capacity ({})",
                self.config.max_players_per_room
            )));
        }
        Ok(clean)
    }

    pub async fn ensure_game_exists(&self, game_id: &str) -> Result<(), LobbyError> {
        let guard = self.inner.read().await;
        if guard.games.contains_key(game_id) {
            Ok(())
        } else {
            Err(LobbyError::NotFound(format!("game '{game_id}' not found")))
        }
    }

    pub async fn set_bound_port(&self, port: u16) {
        let mut guard = self.inner.write().await;
        guard.bound_port = port;
    }

    pub async fn bound_port(&self) -> u16 {
        self.inner.read().await.bound_port
    }

    fn next_token(&self, prefix: &str, bytes_len: usize) -> String {
        let seq = self.id_counter.fetch_add(1, Ordering::Relaxed);
        let mut hasher = Sha256::new();
        hasher.update(self.secret_seed);
        hasher.update(prefix.as_bytes());
        hasher.update(seq.to_le_bytes());
        hasher.update(self.started_at.elapsed().as_nanos().to_le_bytes());
        let digest = hasher.finalize();
        let mut hex = String::with_capacity(prefix.len() + 1 + bytes_len * 2);
        hex.push_str(prefix);
        hex.push('_');
        for &b in &digest[..bytes_len.min(32)] {
            use std::fmt::Write as _;
            let _ = write!(&mut hex, "{b:02x}");
        }
        hex
    }

    fn effective_public_base(&self, bound_port: u16, host_header: Option<&str>) -> String {
        if let Some(ref base) = self.config.public_base_url {
            return base.trim_end_matches('/').to_string();
        }
        if let Some(host) = host_header {
            let clean = host.trim();
            if !clean.is_empty() && !clean.bytes().any(|b| b <= 0x20 || b == b'/') {
                return format!("http://{clean}");
            }
        }
        format!("http://127.0.0.1:{bound_port}")
    }

    fn build_game_listing(
        &self,
        g: &GameRecord,
        missions: &MissionStore,
        bound_port: u16,
        host_header: Option<&str>,
    ) -> GameListing {
        let base = self.effective_public_base(bound_port, host_header);
        let signal_url = format!("{base}/api/v1/games/{}", g.id);
        let join_uri = format!("openoutwars://join?signal={signal_url}");
        let wasm_base = self.config.wasm_client_url.trim_end_matches('/');
        let wasm_join_url = format!("{wasm_base}/?lobby={base}&game={}", g.id);
        let custom_mission = g
            .custom_mission_name
            .as_deref()
            .and_then(|n| missions.get_meta(n))
            .or_else(|| missions.get_meta(&g.mission));
        let ttl_ms = self.config.game_ttl.as_millis() as u64;

        GameListing {
            id: g.id.clone(),
            table_number: g.table_number,
            room_id: g.room_id.clone(),
            guid: g.guid.clone(),
            name: g.name.clone(),
            host_callsign: g.host_callsign.clone(),
            mission: g.mission.clone(),
            mode: g.mode.clone(),
            cur_players: g.cur_players,
            max_players: g.max_players,
            flags: g.flags,
            has_password: !g.password.is_empty(),
            status: g.status,
            signaling_mode: g.signaling_mode,
            direct_signal_url: g.direct_signal_url.clone(),
            signal_url,
            join_uri,
            wasm_join_url,
            ice_servers: g.ice_servers.clone(),
            custom_mission,
            lan_port: g.lan_port,
            created_at_ms: g.created_at_ms,
            last_seen_ms: g.last_seen_ms,
            expires_at_ms: g.last_seen_ms.saturating_add(ttl_ms),
        }
    }

    fn build_phase3_info(
        &self,
        g: &GameRecord,
        missions: &MissionStore,
        bound_port: u16,
    ) -> Phase3SessionInfo {
        let custom_meta = g
            .custom_mission_name
            .as_deref()
            .and_then(|n| missions.get_meta(n))
            .or_else(|| missions.get_meta(&g.mission));
        Phase3SessionInfo {
            guid: g.guid.clone(),
            name: g.name.clone(),
            mission: g.mission.clone(),
            cur_players: g.cur_players,
            max_players: g.max_players,
            flags: g.flags,
            signal_port: bound_port,
            lan_port: g.lan_port,
            game_id: g.id.clone(),
            room_id: g.room_id.clone(),
            mode: g.mode.clone(),
            has_password: !g.password.is_empty(),
            signaling_mode: g.signaling_mode,
            ice_servers: g.ice_servers.clone(),
            custom_mission_url: custom_meta.as_ref().map(|m| m.url.clone()),
            custom_mission_sha256: custom_meta.map(|m| m.sha256),
        }
    }

    pub async fn health(&self) -> HealthResponse {
        let guard = self.inner.read().await;
        let players_online: usize = guard.rooms.values().map(|r| r.players.len()).sum();
        HealthResponse {
            service: "Outwars Dropzone".to_string(),
            version: env!("CARGO_PKG_VERSION").to_string(),
            app_guid: OW_OUTWARS_APP_GUID.to_string(),
            rooms: guard.rooms.len(),
            players_online,
            active_games: guard.games.len(),
            custom_missions: guard.missions.count(),
            uptime_secs: self.started_at.elapsed().as_secs(),
        }
    }

    pub fn public_config(&self) -> LobbyPublicConfig {
        LobbyPublicConfig {
            service: "Outwars Dropzone".to_string(),
            version: env!("CARGO_PKG_VERSION").to_string(),
            app_guid: OW_OUTWARS_APP_GUID.to_string(),
            default_ice_servers: self.config.default_ice_servers.clone(),
            wasm_client_url: self.config.wasm_client_url.clone(),
            game_modes: OW_GAME_MODES.iter().map(|s| (*s).to_string()).collect(),
            classic_missions: OW_CLASSIC_NET_MISSIONS
                .iter()
                .map(|s| (*s).to_string())
                .collect(),
            max_mis_bytes: crate::model::OW_NET_MAX_MIS_BYTES,
            max_players: OW_NET_MAX_PEERS,
            game_ttl_secs: self.config.game_ttl.as_secs(),
            allow_direct_signaling: self.config.allow_direct_signaling,
        }
    }

    /* -----------------------------------------------------------------------
     * Rooms, Presence & Chat
     * ----------------------------------------------------------------------- */

    pub async fn list_rooms(&self) -> Vec<RoomSummary> {
        let guard = self.inner.read().await;
        guard
            .room_order
            .iter()
            .filter_map(|id| guard.rooms.get(id))
            .map(|r| {
                let game_count = guard
                    .games
                    .values()
                    .filter(|g| g.room_id == r.id)
                    .count();
                RoomSummary {
                    id: r.id.clone(),
                    name: r.name.clone(),
                    topic: r.topic.clone(),
                    default_mode: r.default_mode.clone(),
                    player_count: r.players.len(),
                    game_count,
                }
            })
            .collect()
    }

    pub async fn join_room(
        &self,
        room_id: &str,
        callsign: &str,
        via_ws: bool,
    ) -> Result<(PlayerPresence, RoomSummary, broadcast::Receiver<RoomWsEvent>), LobbyError> {
        let clean_callsign =
            sanitize_callsign(callsign).map_err(|e| LobbyError::BadRequest(e.to_string()))?;
        let now = now_unix_ms();
        let player_id = self.next_token("plt", 8);

        let mut guard = self.inner.write().await;
        let game_count = guard
            .games
            .values()
            .filter(|g| g.room_id == room_id)
            .count();
        let room = guard
            .rooms
            .get_mut(room_id)
            .ok_or_else(|| LobbyError::NotFound(format!("unknown room '{room_id}'")))?;
        if room.players.len() >= self.config.max_players_per_room {
            return Err(LobbyError::ServiceUnavailable(format!(
                "room '{room_id}' is at player capacity ({})",
                self.config.max_players_per_room
            )));
        }

        let presence = PlayerPresence {
            player_id: player_id.clone(),
            callsign: clean_callsign,
            room_id: room.id.clone(),
            joined_at_ms: now,
            last_seen_ms: now,
            via_ws,
        };
        room.players.insert(player_id, presence.clone());
        let _ = room.events_tx.send(RoomWsEvent::PresenceJoin {
            player: presence.clone(),
        });
        let rx = room.events_tx.subscribe();

        let summary = RoomSummary {
            id: room.id.clone(),
            name: room.name.clone(),
            topic: room.topic.clone(),
            default_mode: room.default_mode.clone(),
            player_count: room.players.len(),
            game_count,
        };
        Ok((presence, summary, rx))
    }

    pub async fn leave_room(&self, room_id: &str, player_id: &str) -> Result<(), LobbyError> {
        let mut guard = self.inner.write().await;
        let room = guard
            .rooms
            .get_mut(room_id)
            .ok_or_else(|| LobbyError::NotFound(format!("unknown room '{room_id}'")))?;
        if room.players.len() >= self.config.max_players_per_room {
            return Err(LobbyError::ServiceUnavailable(format!(
                "room '{room_id}' is at player capacity ({})",
                self.config.max_players_per_room
            )));
        }
        if let Some(removed) = room.players.remove(player_id) {
            let _ = room.events_tx.send(RoomWsEvent::PresenceLeave {
                player_id: removed.player_id,
                callsign: removed.callsign,
                room_id: room.id.clone(),
            });
            Ok(())
        } else {
            Err(LobbyError::NotFound(format!(
                "player '{player_id}' not in room '{room_id}'"
            )))
        }
    }

    pub async fn heartbeat_player(&self, room_id: &str, player_id: &str) -> Result<(), LobbyError> {
        let now = now_unix_ms();
        let mut guard = self.inner.write().await;
        let room = guard
            .rooms
            .get_mut(room_id)
            .ok_or_else(|| LobbyError::NotFound(format!("unknown room '{room_id}'")))?;
        if room.players.len() >= self.config.max_players_per_room {
            return Err(LobbyError::ServiceUnavailable(format!(
                "room '{room_id}' is at player capacity ({})",
                self.config.max_players_per_room
            )));
        }
        let player = room
            .players
            .get_mut(player_id)
            .ok_or_else(|| LobbyError::NotFound("player session expired".to_string()))?;
        player.last_seen_ms = now;
        Ok(())
    }

    pub async fn room_snapshot(
        &self,
        room_id: &str,
        host_header: Option<&str>,
    ) -> Result<(RoomSummary, Vec<PlayerPresence>, Vec<ChatMessage>, Vec<GameListing>, Vec<CustomMissionMeta>), LobbyError> {
        let guard = self.inner.read().await;
        let room = guard
            .rooms
            .get(room_id)
            .ok_or_else(|| LobbyError::NotFound(format!("unknown room '{room_id}'")))?;
        let mut players: Vec<PlayerPresence> = room.players.values().cloned().collect();
        players.sort_by(|a, b| a.callsign.to_ascii_lowercase().cmp(&b.callsign.to_ascii_lowercase()));

        let recent_chat: Vec<ChatMessage> = room.chat.iter().cloned().collect();
        let mut games: Vec<GameListing> = guard
            .games
            .values()
            .filter(|g| g.room_id == room_id)
            .map(|g| self.build_game_listing(g, &guard.missions, guard.bound_port, host_header))
            .collect();
        games.sort_by_key(|g| g.table_number);

        let summary = RoomSummary {
            id: room.id.clone(),
            name: room.name.clone(),
            topic: room.topic.clone(),
            default_mode: room.default_mode.clone(),
            player_count: players.len(),
            game_count: games.len(),
        };
        let missions = guard.missions.list();
        Ok((summary, players, recent_chat, games, missions))
    }

    pub async fn list_room_players(&self, room_id: &str) -> Result<Vec<PlayerPresence>, LobbyError> {
        let guard = self.inner.read().await;
        let room = guard
            .rooms
            .get(room_id)
            .ok_or_else(|| LobbyError::NotFound(format!("unknown room '{room_id}'")))?;
        let mut players: Vec<PlayerPresence> = room.players.values().cloned().collect();
        players.sort_by(|a, b| a.callsign.to_ascii_lowercase().cmp(&b.callsign.to_ascii_lowercase()));
        Ok(players)
    }

    pub async fn post_chat(
        &self,
        room_id: &str,
        callsign: &str,
        text: &str,
        kind: &str,
    ) -> Result<ChatMessage, LobbyError> {
        let clean_sender =
            sanitize_callsign(callsign).map_err(|e| LobbyError::BadRequest(e.to_string()))?;
        let clean_text =
            sanitize_chat_text(text).map_err(|e| LobbyError::BadRequest(e.to_string()))?;
        let clean_kind = match kind {
            "chat" | "" => "chat",
            "action" => "action",
            _ => {
                return Err(LobbyError::BadRequest(
                    "invalid chat kind; only 'chat' and 'action' are permitted".to_string(),
                ));
            }
        };
        let now = now_unix_ms();

        let mut guard = self.inner.write().await;
        let room = guard
            .rooms
            .get_mut(room_id)
            .ok_or_else(|| LobbyError::NotFound(format!("unknown room '{room_id}'")))?;
        if room.players.len() >= self.config.max_players_per_room {
            return Err(LobbyError::ServiceUnavailable(format!(
                "room '{room_id}' is at player capacity ({})",
                self.config.max_players_per_room
            )));
        }

        for p in room.players.values_mut() {
            if p.callsign.eq_ignore_ascii_case(&clean_sender) {
                p.last_seen_ms = now;
            }
        }

        let seq = room.next_chat_seq;
        room.next_chat_seq += 1;
        let msg = ChatMessage {
            seq,
            room_id: room.id.clone(),
            sender: clean_sender,
            text: clean_text,
            kind: clean_kind.to_string(),
            timestamp_ms: now,
        };
        if room.chat.len() >= OW_MAX_CHAT_HISTORY {
            room.chat.pop_front();
        }
        room.chat.push_back(msg.clone());
        let _ = room.events_tx.send(RoomWsEvent::Chat {
            message: msg.clone(),
        });
        Ok(msg)
    }

    pub async fn poll_chat(
        &self,
        room_id: &str,
        since_seq: u64,
    ) -> Result<(Vec<ChatMessage>, u64), LobbyError> {
        let guard = self.inner.read().await;
        let room = guard
            .rooms
            .get(room_id)
            .ok_or_else(|| LobbyError::NotFound(format!("unknown room '{room_id}'")))?;
        let msgs: Vec<ChatMessage> = room
            .chat
            .iter()
            .filter(|m| m.seq > since_seq)
            .cloned()
            .collect();
        let latest = room.chat.back().map(|m| m.seq).unwrap_or(0);
        Ok((msgs, latest))
    }

    /* -----------------------------------------------------------------------
     * Game Tables / Session Directory
     * ----------------------------------------------------------------------- */

    pub async fn create_game(
        &self,
        req: CreateGameRequest,
        host_header: Option<&str>,
    ) -> Result<CreateGameResponse, LobbyError> {
        if let Some(ref g) = req.guid {
            if !g.is_empty() && !is_valid_outwars_guid(g) {
                return Err(LobbyError::BadRequest(format!(
                    "invalid Outwars app GUID; expected {OW_OUTWARS_APP_GUID}"
                )));
            }
        }

        let name = sanitize_short_field(&req.name, 63, "name")
            .map_err(LobbyError::BadRequest)?;
        let mission = sanitize_short_field(&req.mission, 63, "mission")
            .map_err(LobbyError::BadRequest)?;
        let host_callsign = match req.host_callsign.as_deref() {
            Some(c) if !c.trim().is_empty() => {
                sanitize_callsign(c).map_err(|e| LobbyError::BadRequest(e.to_string()))?
            }
            _ => "Host".to_string(),
        };
        let max_players = req.max_players.unwrap_or(4);
        if !(2..=OW_NET_MAX_PEERS).contains(&max_players) {
            return Err(LobbyError::BadRequest(format!(
                "max_players must be between 2 and {OW_NET_MAX_PEERS}"
            )));
        }
        let cur_players = req.cur_players.unwrap_or(1).clamp(1, max_players);
        let password = req.password.unwrap_or_default();
        if password.len() > 63 || password.bytes().any(|b| b < 0x20 || b == 0x7F) {
            return Err(LobbyError::BadRequest("invalid password format".to_string()));
        }

        let signaling_mode = req.signaling_mode.unwrap_or(SignalingMode::Relay);
        let validated_direct_url = match signaling_mode {
            SignalingMode::Direct => {
                if !self.config.allow_direct_signaling {
                    return Err(LobbyError::Forbidden(
                        "direct signaling mode is disabled on this lobby; use signaling_mode 'relay'"
                            .to_string(),
                    ));
                }
                let raw = req
                    .direct_signal_url
                    .as_deref()
                    .filter(|s| !s.trim().is_empty())
                    .ok_or_else(|| {
                        LobbyError::BadRequest(
                            "signaling_mode 'direct' requires direct_signal_url".to_string(),
                        )
                    })?;
                let ep = parse_http_endpoint(raw).map_err(LobbyError::BadRequest)?;
                let bound_port = self.bound_port().await;
                let resolve_timeout = self.config.offer_timeout.min(Duration::from_secs(3));
                let validated = tokio::time::timeout(
                    resolve_timeout,
                    resolve_and_validate_direct_endpoint(
                        &ep,
                        self.config.allow_private_direct_targets,
                        bound_port,
                        &self.config.bind_addr,
                    ),
                )
                .await
                .map_err(|_| {
                    LobbyError::BadRequest("timed out resolving direct_signal_url host".to_string())
                })?
                .map_err(LobbyError::BadRequest)?;
                Some(validated.endpoint)
            }
            SignalingMode::Relay => {
                if req
                    .direct_signal_url
                    .as_deref()
                    .is_some_and(|s| !s.trim().is_empty())
                {
                    return Err(LobbyError::BadRequest(
                        "direct_signal_url is only permitted when signaling_mode is 'direct'"
                            .to_string(),
                    ));
                }
                None
            }
        };

        let ice_servers = match req.ice_servers {
            Some(list) => list
                .into_iter()
                .map(|s| s.trim().to_string())
                .filter(|s| !s.is_empty() && s.len() <= 256)
                .take(8)
                .collect(),
            None => self.config.default_ice_servers.clone(),
        };

        let room_id = req
            .room_id
            .unwrap_or_else(|| "drop-bay-alpha".to_string());
        let now = now_unix_ms();
        let game_id = self.next_token("gm", 8);
        let host_token = self.next_token("ht", 16);
        let table_number = self.table_counter.fetch_add(1, Ordering::Relaxed);

        let mut guard = self.inner.write().await;
        if guard.games.len() >= self.config.max_games {
            return Err(LobbyError::ServiceUnavailable(format!(
                "lobby reached maximum active game tables ({})",
                self.config.max_games
            )));
        }
        let direct_signal_url = if let Some(ep) = validated_direct_url {
            if ep.port == guard.bound_port
                && (ep.is_loopback_or_unspecified()
                    || ep.host.eq_ignore_ascii_case(&self.config.bind_addr))
            {
                return Err(LobbyError::BadRequest(
                    "direct_signal_url cannot point back to this lobby server (self-proxy loop)"
                        .to_string(),
                ));
            }
            Some(ep.normalized_url())
        } else {
            None
        };
        if !guard.rooms.contains_key(&room_id) {
            return Err(LobbyError::NotFound(format!("unknown room '{room_id}'")));
        }

        let default_mode = guard.rooms[&room_id].default_mode.clone();
        let mode = match req.mode.as_deref() {
            Some(m) if !m.trim().is_empty() => {
                sanitize_short_field(m, 40, "mode").map_err(LobbyError::BadRequest)?
            }
            _ => default_mode,
        };

        let custom_mission_name = match req.custom_mission.as_deref() {
            Some(cm) if !cm.trim().is_empty() => {
                let cm_trim = cm.trim();
                if guard.missions.get_meta(cm_trim).is_none() {
                    return Err(LobbyError::BadRequest(format!(
                        "custom mission '{cm_trim}' is not uploaded to this lobby"
                    )));
                }
                Some(cm_trim.to_string())
            }
            _ => None,
        };

        let status = if cur_players >= max_players {
            GameStatus::Full
        } else {
            GameStatus::Open
        };

        let record = GameRecord {
            id: game_id.clone(),
            table_number,
            room_id: room_id.clone(),
            guid: OW_OUTWARS_APP_GUID.to_string(),
            name: name.clone(),
            host_callsign: host_callsign.clone(),
            mission: mission.clone(),
            mode: mode.clone(),
            cur_players,
            max_players,
            flags: req.flags.unwrap_or(0),
            password,
            status,
            signaling_mode,
            direct_signal_url,
            ice_servers,
            custom_mission_name,
            lan_port: req.lan_port.unwrap_or(OW_NET_DEFAULT_LAN_PORT),
            host_token: host_token.clone(),
            created_at_ms: now,
            last_seen_ms: now,
            offer_notify: Arc::new(Notify::new()),
            pending_offers: VecDeque::new(),
            awaiting_answers: HashMap::new(),
        };

        let listing = self.build_game_listing(&record, &guard.missions, guard.bound_port, host_header);
        guard.games.insert(game_id.clone(), record);

        if let Some(room) = guard.rooms.get_mut(&room_id) {
            let _ = room.events_tx.send(RoomWsEvent::GameCreated {
                game: listing.clone(),
            });
            let seq = room.next_chat_seq;
            room.next_chat_seq += 1;
            let notice = ChatMessage {
                seq,
                room_id: room.id.clone(),
                sender: "Dropzone".to_string(),
                text: format!(
                    "Table #{table_number} opened by {host_callsign}: \"{name}\" ({mode} on {mission}, {cur_players}/{max_players})"
                ),
                kind: "system".to_string(),
                timestamp_ms: now,
            };
            if room.chat.len() >= OW_MAX_CHAT_HISTORY {
                room.chat.pop_front();
            }
            room.chat.push_back(notice.clone());
            let _ = room.events_tx.send(RoomWsEvent::Chat { message: notice });
        }

        let base = self.effective_public_base(guard.bound_port, host_header);
        Ok(CreateGameResponse {
            poll_offers_url: format!("{base}/api/v1/games/{game_id}/poll-offers"),
            answer_url: format!("{base}/api/v1/games/{game_id}/answer"),
            game: listing,
            host_token,
        })
    }

    pub async fn list_games(
        &self,
        room_filter: Option<&str>,
        mode_filter: Option<&str>,
        mission_filter: Option<&str>,
        query: Option<&str>,
        open_only: bool,
        host_header: Option<&str>,
    ) -> Vec<GameListing> {
        let guard = self.inner.read().await;
        let q_lower = query.map(|q| q.trim().to_ascii_lowercase());
        let mut out: Vec<GameListing> = guard
            .games
            .values()
            .filter(|g| {
                if let Some(r) = room_filter {
                    if !r.is_empty() && g.room_id != r {
                        return false;
                    }
                }
                if let Some(m) = mode_filter {
                    if !m.is_empty() && !g.mode.eq_ignore_ascii_case(m) {
                        return false;
                    }
                }
                if let Some(ms) = mission_filter {
                    if !ms.is_empty() && !g.mission.eq_ignore_ascii_case(ms) {
                        return false;
                    }
                }
                if open_only && (g.status != GameStatus::Open || g.cur_players >= g.max_players) {
                    return false;
                }
                if let Some(ref q) = q_lower {
                    if !q.is_empty() {
                        let hay = format!(
                            "{} {} {} {}",
                            g.name, g.host_callsign, g.mission, g.mode
                        )
                        .to_ascii_lowercase();
                        if !hay.contains(q) {
                            return false;
                        }
                    }
                }
                true
            })
            .map(|g| self.build_game_listing(g, &guard.missions, guard.bound_port, host_header))
            .collect();
        out.sort_by_key(|g| g.table_number);
        out
    }

    pub async fn get_game(
        &self,
        game_id: &str,
        host_header: Option<&str>,
    ) -> Result<GameListing, LobbyError> {
        let guard = self.inner.read().await;
        let g = guard
            .games
            .get(game_id)
            .ok_or_else(|| LobbyError::NotFound(format!("game '{game_id}' not found")))?;
        Ok(self.build_game_listing(g, &guard.missions, guard.bound_port, host_header))
    }

    pub async fn update_game(
        &self,
        game_id: &str,
        host_token: &str,
        req: UpdateGameRequest,
        host_header: Option<&str>,
    ) -> Result<GameListing, LobbyError> {
        let now = now_unix_ms();
        let mut guard = self.inner.write().await;
        let bound_port = guard.bound_port;

        let (room_id, listing) = {
            let InnerState {
                games,
                missions,
                ..
            } = &mut *guard;
            let g = games
                .get_mut(game_id)
                .ok_or_else(|| LobbyError::NotFound(format!("game '{game_id}' not found")))?;
            if g.host_token != host_token {
                return Err(LobbyError::Unauthorized("invalid host token".to_string()));
            }
            if let Some(ref n) = req.name {
                g.name = sanitize_short_field(n, 63, "name").map_err(LobbyError::BadRequest)?;
            }
            if let Some(ref m) = req.mission {
                g.mission =
                    sanitize_short_field(m, 63, "mission").map_err(LobbyError::BadRequest)?;
                if req.custom_mission.is_none() {
                    g.custom_mission_name = missions.get_meta(&g.mission).map(|meta| meta.name);
                }
            }
            if let Some(ref cm) = req.custom_mission {
                let cm_trim = cm.trim();
                if cm_trim.is_empty() {
                    g.custom_mission_name = None;
                } else if let Some(meta) = missions.get_meta(cm_trim) {
                    g.custom_mission_name = Some(meta.name);
                } else {
                    return Err(LobbyError::BadRequest(format!(
                        "custom mission '{cm_trim}' is not uploaded to this lobby"
                    )));
                }
            }
            if let Some(ref md) = req.mode {
                g.mode = sanitize_short_field(md, 40, "mode").map_err(LobbyError::BadRequest)?;
            }
            if let Some(mp) = req.max_players {
                if !(2..=OW_NET_MAX_PEERS).contains(&mp) {
                    return Err(LobbyError::BadRequest(format!(
                        "max_players must be 2..={OW_NET_MAX_PEERS}"
                    )));
                }
                g.max_players = mp;
            }
            if let Some(cp) = req.cur_players {
                g.cur_players = cp.clamp(1, g.max_players);
            }
            if let Some(f) = req.flags {
                g.flags = f;
            }
            if let Some(st) = req.status {
                g.status = st;
            } else if g.cur_players >= g.max_players {
                g.status = GameStatus::Full;
            } else if g.status == GameStatus::Full {
                g.status = GameStatus::Open;
            }
            g.last_seen_ms = now;
            let rid = g.room_id.clone();
            let list = self.build_game_listing(g, missions, bound_port, host_header);
            (rid, list)
        };

        if let Some(room) = guard.rooms.get(&room_id) {
            let _ = room.events_tx.send(RoomWsEvent::GameUpdated {
                game: listing.clone(),
            });
        }
        Ok(listing)
    }

    pub async fn delete_game(&self, game_id: &str, host_token: &str) -> Result<(), LobbyError> {
        let mut guard = self.inner.write().await;
        let authorized = guard
            .games
            .get(game_id)
            .ok_or_else(|| LobbyError::NotFound(format!("game '{game_id}' not found")))?
            .host_token
            == host_token;
        if !authorized {
            return Err(LobbyError::Unauthorized("invalid host token".to_string()));
        }
        if let Some(mut removed) = guard.games.remove(game_id) {
            for (_, mut slot) in removed.awaiting_answers.drain() {
                if let Some(tx) = slot.responder.take() {
                    let _ = tx.send(OfferResolution::GameClosed);
                }
            }
            if let Some(room) = guard.rooms.get(&removed.room_id) {
                let _ = room.events_tx.send(RoomWsEvent::GameRemoved {
                    game_id: removed.id,
                    room_id: removed.room_id,
                });
            }
        }
        Ok(())
    }

    /* -----------------------------------------------------------------------
     * Phase 3 Drop-in Info & WebRTC SDP/ICE Signalling Relay
     * ----------------------------------------------------------------------- */

    fn pick_default_game_id(games: &HashMap<String, GameRecord>) -> Option<String> {
        // Prefer the newest open joinable game; fallback to newest active game.
        games
            .values()
            .filter(|g| g.status == GameStatus::Open && g.cur_players < g.max_players)
            .max_by_key(|g| (g.last_seen_ms, g.table_number))
            .or_else(|| {
                games
                    .values()
                    .max_by_key(|g| (g.last_seen_ms, g.table_number))
            })
            .map(|g| g.id.clone())
    }

    pub async fn get_phase3_info(
        &self,
        game_id: Option<&str>,
    ) -> Result<Phase3SessionInfo, LobbyError> {
        let guard = self.inner.read().await;
        let target_id = match game_id {
            Some(id) if !id.is_empty() => id.to_string(),
            _ => Self::pick_default_game_id(&guard.games)
                .ok_or_else(|| LobbyError::NotFound("no active game sessions".to_string()))?,
        };
        let g = guard
            .games
            .get(&target_id)
            .ok_or_else(|| LobbyError::NotFound(format!("game '{target_id}' not found")))?;
        Ok(self.build_phase3_info(g, &guard.missions, guard.bound_port))
    }

    pub async fn submit_offer(
        &self,
        game_id: Option<&str>,
        req: Phase3OfferRequest,
        async_mode: bool,
    ) -> Result<OfferSubmitResult, LobbyError> {
        if !is_valid_outwars_guid(&req.guid) {
            return Err(LobbyError::BadRequest(format!(
                "invalid Outwars app GUID; expected {OW_OUTWARS_APP_GUID}"
            )));
        }
        if req.sdp.trim().is_empty() || req.sdp.len() > OW_SIGNAL_MAX_SDP_LEN {
            return Err(LobbyError::BadRequest("invalid SDP payload".to_string()));
        }
        if req.candidates.len() > OW_SIGNAL_MAX_CANDIDATES {
            return Err(LobbyError::BadRequest("too many ICE candidates".to_string()));
        }

        struct DirectDispatch {
            url: String,
            bound_port: u16,
            guid: String,
            name: String,
            mission: String,
            cur_players: u32,
            max_players: u32,
            flags: u32,
        }

        let (resolved_game_id, direct_dispatch_opt, offer_id, rx_opt) = {
            let mut guard = self.inner.write().await;
            let bound_port = guard.bound_port;
            let target_id = match game_id.or(req.game_id.as_deref()) {
                Some(id) if !id.is_empty() => id.to_string(),
                _ => Self::pick_default_game_id(&guard.games)
                    .ok_or_else(|| LobbyError::NotFound("no active game sessions".to_string()))?,
            };
            let g = guard
                .games
                .get_mut(&target_id)
                .ok_or_else(|| LobbyError::NotFound(format!("game '{target_id}' not found")))?;

            if !g.password.is_empty() && g.password != req.password {
                return Err(LobbyError::Forbidden("auth".to_string()));
            }
            if g.cur_players >= g.max_players {
                return Err(LobbyError::ServiceUnavailable("full".to_string()));
            }

            if g.signaling_mode == SignalingMode::Direct {
                if !self.config.allow_direct_signaling {
                    return Err(LobbyError::Forbidden(
                        "direct signaling mode is disabled on this lobby".to_string(),
                    ));
                }
                let url = g.direct_signal_url.clone().ok_or_else(|| {
                    LobbyError::BadGateway(OPAQUE_DIRECT_ERROR.to_string())
                })?;
                let dispatch = DirectDispatch {
                    url,
                    bound_port,
                    guid: g.guid.clone(),
                    name: g.name.clone(),
                    mission: g.mission.clone(),
                    cur_players: g.cur_players,
                    max_players: g.max_players,
                    flags: g.flags,
                };
                (target_id, Some(dispatch), String::new(), None)
            } else {
                if g.pending_offers.len() >= self.config.max_pending_offers_per_game
                    || g.awaiting_answers.len() >= self.config.max_pending_offers_per_game * 2
                {
                    return Err(LobbyError::TooManyRequests(
                        "too many pending offers queued for this game".to_string(),
                    ));
                }
                let offer_id = self.next_token("off", 8);
                let now = now_unix_ms();
                let callsign = if req.callsign.trim().is_empty() {
                    "Guest".to_string()
                } else {
                    req.callsign.trim().chars().take(63).collect()
                };
                let pending = PendingOfferDto {
                    offer_id: offer_id.clone(),
                    game_id: target_id.clone(),
                    guid: OW_OUTWARS_APP_GUID.to_string(),
                    callsign,
                    password: req.password.clone(),
                    sdp: req.sdp.clone(),
                    candidates: req.candidates.clone(),
                    created_at_ms: now,
                };
                let (tx, rx) = oneshot::channel();
                g.pending_offers.push_back(pending);
                g.awaiting_answers.insert(
                    offer_id.clone(),
                    PendingAnswerSlot {
                        created_at_ms: now,
                        responder: if async_mode { None } else { Some(tx) },
                        status: AsyncOfferStatus {
                            offer_id: offer_id.clone(),
                            status: "pending".to_string(),
                            answer: None,
                            error: None,
                        },
                    },
                );
                g.offer_notify.notify_waiters();
                (
                    target_id,
                    None,
                    offer_id,
                    if async_mode { None } else { Some(rx) },
                )
            }
        };

        if let Some(dispatch) = direct_dispatch_opt {
            // Proxy exact Phase 3 JSON payload straight to the host's embedded ow_lan_signal_server,
            // re-resolving and validating the target SocketAddr, parsing strictly into
            // DirectOfferAnswer, and returning ONLY sanitized Phase3OfferResponse fields.
            let body = serde_json::to_vec(&serde_json::json!({
                "guid": OW_OUTWARS_APP_GUID,
                "callsign": req.callsign,
                "password": req.password,
                "sdp": req.sdp,
                "candidates": req.candidates,
            }))
            .map_err(|e| LobbyError::Internal(e.to_string()))?;
            let direct_ans = crate::http_proxy::forward_offer_post(
                &dispatch.url,
                &body,
                self.config.offer_timeout,
                self.config.allow_private_direct_targets,
                dispatch.bound_port,
                &self.config.bind_addr,
            )
            .await
            .map_err(|_| LobbyError::BadGateway(OPAQUE_DIRECT_ERROR.to_string()))?;

            let answer = Phase3OfferResponse {
                peer_id: direct_ans.peer_id,
                host_peer_id: match direct_ans.host_peer_id {
                    Some(id) if id != 0 => id,
                    _ => OW_NET_PEER_HOST,
                },
                guid: dispatch.guid,
                name: dispatch.name,
                mission: dispatch.mission,
                cur_players: direct_ans
                    .cur_players
                    .map(|cp| cp.clamp(1, dispatch.max_players))
                    .unwrap_or(dispatch.cur_players),
                max_players: dispatch.max_players,
                flags: dispatch.flags,
                sdp: direct_ans.sdp,
                candidates: direct_ans.candidates,
            };
            return Ok(OfferSubmitResult::Answered(answer));
        }

        if async_mode {
            return Ok(OfferSubmitResult::AsyncQueued(AsyncOfferStatus {
                offer_id,
                status: "pending".to_string(),
                answer: None,
                error: None,
            }));
        }

        let rx = rx_opt.expect("sync offer has oneshot receiver");
        match tokio::time::timeout(self.config.offer_timeout, rx).await {
            Ok(Ok(OfferResolution::Accepted(answer))) => Ok(OfferSubmitResult::Answered(answer)),
            Ok(Ok(OfferResolution::AuthFailed)) => Err(LobbyError::Forbidden("auth".to_string())),
            Ok(Ok(OfferResolution::Full)) => Err(LobbyError::ServiceUnavailable("full".to_string())),
            Ok(Ok(OfferResolution::Rejected(msg))) => Err(LobbyError::BadRequest(msg)),
            Ok(Ok(OfferResolution::GameClosed)) | Ok(Err(_)) => {
                Err(LobbyError::NotFound("game closed before host answered".to_string()))
            }
            Err(_) => {
                let mut guard = self.inner.write().await;
                if let Some(g) = guard.games.get_mut(&resolved_game_id) {
                    g.pending_offers.retain(|o| o.offer_id != offer_id);
                    g.awaiting_answers.remove(&offer_id);
                }
                Err(LobbyError::GatewayTimeout(
                    "host did not answer SDP offer in time".to_string(),
                ))
            }
        }
    }

    pub async fn poll_offers(
        &self,
        game_id: &str,
        host_token: &str,
        wait_ms: u64,
    ) -> Result<PollOffersResponse, LobbyError> {
        let clamped_wait = Duration::from_millis(wait_ms.min(15_000));
        let deadline = Instant::now() + clamped_wait;

        loop {
            let notify = {
                let mut guard = self.inner.write().await;
                let g = guard
                    .games
                    .get_mut(game_id)
                    .ok_or_else(|| LobbyError::NotFound(format!("game '{game_id}' not found")))?;
                if g.host_token != host_token {
                    return Err(LobbyError::Unauthorized("invalid host token".to_string()));
                }
                g.last_seen_ms = now_unix_ms();
                if !g.pending_offers.is_empty() {
                    let offers: Vec<PendingOfferDto> = g.pending_offers.drain(..).collect();
                    return Ok(PollOffersResponse {
                        game_id: g.id.clone(),
                        offers,
                    });
                }
                Arc::clone(&g.offer_notify)
            };

            let now = Instant::now();
            if now >= deadline {
                return Ok(PollOffersResponse {
                    game_id: game_id.to_string(),
                    offers: Vec::new(),
                });
            }
            let remaining = deadline - now;
            let _ = tokio::time::timeout(remaining, notify.notified()).await;
        }
    }

    pub async fn submit_answer(
        &self,
        game_id: &str,
        host_token: &str,
        req: HostAnswerRequest,
        host_header: Option<&str>,
    ) -> Result<AsyncOfferStatus, LobbyError> {
        let now = now_unix_ms();
        let mut guard = self.inner.write().await;
        let bound_port = guard.bound_port;

        let (room_id, updated_listing, result_status) = {
            let InnerState {
                games,
                missions,
                ..
            } = &mut *guard;
            let g = games
                .get_mut(game_id)
                .ok_or_else(|| LobbyError::NotFound(format!("game '{game_id}' not found")))?;
            if g.host_token != host_token {
                return Err(LobbyError::Unauthorized("invalid host token".to_string()));
            }
            g.last_seen_ms = now;

            if !g.awaiting_answers.contains_key(&req.offer_id) {
                return Err(LobbyError::NotFound(format!(
                    "offer '{}' not found or expired",
                    req.offer_id
                )));
            }

            let status_norm = req.status.trim().to_ascii_lowercase();
            let resolution = match status_norm.as_str() {
                "ok" | "accepted" | "" => {
                    if req.peer_id == 0 || req.sdp.trim().is_empty() {
                        return Err(LobbyError::BadRequest(
                            "accepted answer requires non-zero peer_id and non-empty sdp"
                                .to_string(),
                        ));
                    }
                    if let Some(cp) = req.cur_players {
                        g.cur_players = cp.clamp(1, g.max_players);
                    }
                    if g.cur_players >= g.max_players {
                        g.status = GameStatus::Full;
                    }
                    let answer = Phase3OfferResponse {
                        peer_id: req.peer_id,
                        host_peer_id: if req.host_peer_id == 0 {
                            OW_NET_PEER_HOST
                        } else {
                            req.host_peer_id
                        },
                        guid: g.guid.clone(),
                        name: g.name.clone(),
                        mission: g.mission.clone(),
                        cur_players: g.cur_players,
                        max_players: g.max_players,
                        flags: g.flags,
                        sdp: req.sdp,
                        candidates: req.candidates,
                    };
                    OfferResolution::Accepted(answer)
                }
                "auth" | "forbidden" => OfferResolution::AuthFailed,
                "full" => OfferResolution::Full,
                _ => OfferResolution::Rejected(
                    req.error.unwrap_or_else(|| "offer rejected".to_string()),
                ),
            };

            let slot = g
                .awaiting_answers
                .get_mut(&req.offer_id)
                .expect("checked contains_key");
            match &resolution {
                OfferResolution::Accepted(ans) => {
                    slot.status = AsyncOfferStatus {
                        offer_id: req.offer_id.clone(),
                        status: "answered".to_string(),
                        answer: Some(ans.clone()),
                        error: None,
                    };
                }
                OfferResolution::AuthFailed => {
                    slot.status = AsyncOfferStatus {
                        offer_id: req.offer_id.clone(),
                        status: "auth".to_string(),
                        answer: None,
                        error: Some("auth".to_string()),
                    };
                }
                OfferResolution::Full => {
                    slot.status = AsyncOfferStatus {
                        offer_id: req.offer_id.clone(),
                        status: "full".to_string(),
                        answer: None,
                        error: Some("full".to_string()),
                    };
                }
                OfferResolution::Rejected(err) => {
                    slot.status = AsyncOfferStatus {
                        offer_id: req.offer_id.clone(),
                        status: "rejected".to_string(),
                        answer: None,
                        error: Some(err.clone()),
                    };
                }
                OfferResolution::GameClosed => {}
            }
            let out_status = slot.status.clone();
            if let Some(tx) = slot.responder.take() {
                let _ = tx.send(resolution);
                // Synchronous caller received it; we can remove immediately.
                g.awaiting_answers.remove(&req.offer_id);
            }
            g.pending_offers.retain(|o| o.offer_id != req.offer_id);
            let listing = self.build_game_listing(g, missions, bound_port, host_header);
            (g.room_id.clone(), listing, out_status)
        };

        if let Some(room) = guard.rooms.get(&room_id) {
            let _ = room.events_tx.send(RoomWsEvent::GameUpdated {
                game: updated_listing,
            });
        }
        Ok(result_status)
    }

    pub async fn get_async_offer_status(
        &self,
        game_id: &str,
        offer_id: &str,
    ) -> Result<AsyncOfferStatus, LobbyError> {
        let guard = self.inner.read().await;
        let g = guard
            .games
            .get(game_id)
            .ok_or_else(|| LobbyError::NotFound(format!("game '{game_id}' not found")))?;
        let slot = g
            .awaiting_answers
            .get(offer_id)
            .ok_or_else(|| LobbyError::NotFound(format!("offer '{offer_id}' not found")))?;
        Ok(slot.status.clone())
    }

    /* -----------------------------------------------------------------------
     * Custom Mission Hosting
     * ----------------------------------------------------------------------- */

    pub async fn upload_mission(
        &self,
        name: &str,
        bytes: Vec<u8>,
        uploader: Option<&str>,
    ) -> Result<(CustomMissionMeta, bool), LobbyError> {
        let clean_uploader = match uploader {
            Some(u) if !u.trim().is_empty() => {
                sanitize_callsign(u).unwrap_or_else(|_| "Pilot".to_string())
            }
            _ => "Pilot".to_string(),
        };
        let now = now_unix_ms();

        let mut guard = self.inner.write().await;
        let (meta, created) = guard
            .missions
            .put(name, bytes, clean_uploader, now, self.config.max_missions)
            .map_err(LobbyError::from_mission_err)?;

        if created {
            for room in guard.rooms.values() {
                let _ = room.events_tx.send(RoomWsEvent::MissionUploaded {
                    mission: meta.clone(),
                });
            }
        }
        Ok((meta, created))
    }

    pub async fn list_missions(&self) -> Vec<CustomMissionMeta> {
        self.inner.read().await.missions.list()
    }

    pub async fn get_mission_bytes(
        &self,
        name: &str,
    ) -> Result<(CustomMissionMeta, Vec<u8>), LobbyError> {
        let guard = self.inner.read().await;
        let stored = guard
            .missions
            .get(name)
            .map_err(LobbyError::from_mission_err)?
            .ok_or_else(|| LobbyError::NotFound(format!("mission '{name}' not found")))?;
        Ok((stored.meta.clone(), stored.bytes.clone()))
    }

    pub async fn get_mission_meta(&self, name: &str) -> Result<CustomMissionMeta, LobbyError> {
        let guard = self.inner.read().await;
        let stored = guard
            .missions
            .get(name)
            .map_err(LobbyError::from_mission_err)?
            .ok_or_else(|| LobbyError::NotFound(format!("mission '{name}' not found")))?;
        Ok(stored.meta.clone())
    }

    /* -----------------------------------------------------------------------
     * Background TTL Expiry Reaper
     * ----------------------------------------------------------------------- */

    pub async fn reap_expired(&self) -> (usize, usize) {
        let now = now_unix_ms();
        let game_ttl_ms = self.config.game_ttl.as_millis() as u64;
        let player_ttl_ms = self.config.player_ttl.as_millis() as u64;
        let async_offer_ttl_ms: u64 = 30_000;

        let mut guard = self.inner.write().await;

        let expired_game_ids: Vec<String> = guard
            .games
            .iter()
            .filter(|(_, g)| now.saturating_sub(g.last_seen_ms) > game_ttl_ms)
            .map(|(id, _)| id.clone())
            .collect();

        let mut removed_games = 0usize;
        for gid in expired_game_ids {
            if let Some(mut removed) = guard.games.remove(&gid) {
                removed_games += 1;
                for (_, mut slot) in removed.awaiting_answers.drain() {
                    if let Some(tx) = slot.responder.take() {
                        let _ = tx.send(OfferResolution::GameClosed);
                    }
                }
                if let Some(room) = guard.rooms.get(&removed.room_id) {
                    let _ = room.events_tx.send(RoomWsEvent::GameRemoved {
                        game_id: removed.id,
                        room_id: removed.room_id,
                    });
                }
            }
        }

        // Clean stale pending offers & completed async offers inside remaining games.
        let pending_offer_ttl_ms = (self.config.offer_timeout.as_millis() as u64)
            .saturating_mul(2)
            .max(5_000)
            .min(async_offer_ttl_ms);
        for g in guard.games.values_mut() {
            g.pending_offers
                .retain(|o| now.saturating_sub(o.created_at_ms) <= pending_offer_ttl_ms);
            g.awaiting_answers
                .retain(|_, slot| now.saturating_sub(slot.created_at_ms) <= async_offer_ttl_ms);
        }

        // Evict idle HTTP-only players (WebSocket players disconnect explicitly).
        let mut removed_players = 0usize;
        for room in guard.rooms.values_mut() {
            let stale: Vec<String> = room
                .players
                .iter()
                .filter(|(_, p)| !p.via_ws && now.saturating_sub(p.last_seen_ms) > player_ttl_ms)
                .map(|(id, _)| id.clone())
                .collect();
            for pid in stale {
                if let Some(p) = room.players.remove(&pid) {
                    removed_players += 1;
                    let _ = room.events_tx.send(RoomWsEvent::PresenceLeave {
                        player_id: p.player_id,
                        callsign: p.callsign,
                        room_id: room.id.clone(),
                    });
                }
            }
        }

        (removed_games, removed_players)
    }
}

pub enum OfferSubmitResult {
    Answered(Phase3OfferResponse),
    AsyncQueued(AsyncOfferStatus),
}
