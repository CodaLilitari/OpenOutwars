use crate::model::{
    CreateGameRequest, HostAnswerRequest, Phase3OfferRequest, PostChatRequest, RoomJoinRequest,
    RoomJoinResponse, RoomWsCommand, RoomWsEvent, UpdateGameRequest,
};
use crate::state::{now_unix_ms, LobbyError, LobbyState, OfferSubmitResult};
use axum::body::Bytes;
use axum::extract::ws::{Message, WebSocket, WebSocketUpgrade};
use axum::extract::{ConnectInfo, DefaultBodyLimit, FromRequestParts, Path, Query, State};
use axum::http::request::Parts;
use axum::http::{header, HeaderMap, HeaderValue, StatusCode};
use axum::response::{IntoResponse, Response};
use axum::routing::{delete, get, post};
use axum::{Json, Router};
use futures_util::{SinkExt, StreamExt};
use serde::Deserialize;
use std::convert::Infallible;
use std::net::SocketAddr;
use std::sync::Arc;
use tower_http::cors::CorsLayer;

const WS_MAX_MESSAGE_BYTES: usize = 4096;
const WS_MAX_FRAME_BYTES: usize = 4096;

struct ClientIp(String);

impl<S: Send + Sync> FromRequestParts<S> for ClientIp {
    type Rejection = Infallible;

    async fn from_request_parts(parts: &mut Parts, _state: &S) -> Result<Self, Self::Rejection> {
        let key = parts
            .extensions
            .get::<ConnectInfo<SocketAddr>>()
            .map(|ConnectInfo(a)| a.ip().to_string())
            .unwrap_or_else(|| "local".to_string());
        Ok(Self(key))
    }
}

const INDEX_HTML: &str = include_str!("../static/index.html");
const STYLE_CSS: &str = include_str!("../static/style.css");
const APP_JS: &str = include_str!("../static/app.js");
const LOGO_SVG: &str = include_str!("../static/logo.svg");

impl IntoResponse for LobbyError {
    fn into_response(self) -> Response {
        let (status, msg) = match self {
            LobbyError::BadRequest(m) => (StatusCode::BAD_REQUEST, m),
            LobbyError::Unauthorized(m) => (StatusCode::UNAUTHORIZED, m),
            LobbyError::Forbidden(m) => (StatusCode::FORBIDDEN, m),
            LobbyError::NotFound(m) => (StatusCode::NOT_FOUND, m),
            LobbyError::Conflict(m) => (StatusCode::CONFLICT, m),
            LobbyError::PayloadTooLarge(m) => (StatusCode::PAYLOAD_TOO_LARGE, m),
            LobbyError::TooManyRequests(m) => (StatusCode::TOO_MANY_REQUESTS, m),
            LobbyError::BadGateway(m) => (StatusCode::BAD_GATEWAY, m),
            LobbyError::ServiceUnavailable(m) => (StatusCode::SERVICE_UNAVAILABLE, m),
            LobbyError::GatewayTimeout(m) => (StatusCode::GATEWAY_TIMEOUT, m),
            LobbyError::Internal(m) => (StatusCode::INTERNAL_SERVER_ERROR, m),
        };
        (status, Json(serde_json::json!({ "error": msg }))).into_response()
    }
}

fn host_header(headers: &HeaderMap) -> Option<&str> {
    headers
        .get(header::HOST)
        .and_then(|v| v.to_str().ok())
}

fn extract_host_token<'a>(headers: &'a HeaderMap, query_token: Option<&'a str>) -> Result<&'a str, LobbyError> {
    if let Some(h) = headers.get("x-host-token").and_then(|v| v.to_str().ok()) {
        if !h.trim().is_empty() {
            return Ok(h.trim());
        }
    }
    if let Some(q) = query_token {
        if !q.trim().is_empty() {
            return Ok(q.trim());
        }
    }
    Err(LobbyError::Unauthorized(
        "missing X-Host-Token header or host_token query parameter".to_string(),
    ))
}

pub fn build_router(state: Arc<LobbyState>) -> Router {
    let cors = CorsLayer::permissive().expose_headers([
        header::HeaderName::from_static("x-mission-sha256"),
        header::CONTENT_LENGTH,
    ]);

    Router::new()
        // Embedded Zone-style web UI ("Outwars Dropzone")
        .route("/", get(serve_index))
        .route("/index.html", get(serve_index))
        .route("/static/style.css", get(serve_css))
        .route("/static/app.js", get(serve_js))
        .route("/static/logo.svg", get(serve_logo))
        .route("/favicon.svg", get(serve_logo))
        // Direct Phase 3 OW_NET_SIGNAL drop-in endpoints (100% ow_net_webrtc.cpp compatible)
        .route("/info", get(root_phase3_info))
        .route("/offer", post(root_phase3_offer))
        .route("/mission/{*name}", get(download_mission))
        // Health & Config
        .route("/api/v1/health", get(api_health))
        .route("/api/v1/config", get(api_config))
        // Rooms, Presence & Chat (WebSocket + HTTP polling fallback)
        .route("/api/v1/rooms", get(api_list_rooms))
        .route("/api/v1/rooms/{room_id}/snapshot", get(api_room_snapshot))
        .route("/api/v1/rooms/{room_id}/join", post(api_room_join))
        .route("/api/v1/rooms/{room_id}/players", get(api_room_players))
        .route(
            "/api/v1/rooms/{room_id}/players/{player_id}",
            delete(api_room_leave),
        )
        .route(
            "/api/v1/rooms/{room_id}/players/{player_id}/heartbeat",
            post(api_room_heartbeat),
        )
        .route(
            "/api/v1/rooms/{room_id}/chat",
            get(api_poll_chat).post(api_post_chat),
        )
        .route("/ws/rooms/{room_id}", get(ws_room_handler))
        // Game Tables & Session Directory
        .route("/api/v1/games", get(api_list_games).post(api_create_game))
        .route(
            "/api/v1/games/{game_id}",
            get(api_get_game)
                .patch(api_update_game)
                .delete(api_delete_game),
        )
        .route(
            "/api/v1/games/{game_id}/heartbeat",
            post(api_heartbeat_game),
        )
        // Game-scoped Phase 3 + Browser WebRTC SDP/ICE Signalling Relay
        .route("/api/v1/games/{game_id}/info", get(api_game_info))
        .route("/api/v1/games/{game_id}/offer", post(api_game_offer))
        .route(
            "/api/v1/games/{game_id}/offers/{offer_id}",
            get(api_game_offer_status),
        )
        .route(
            "/api/v1/games/{game_id}/poll-offers",
            get(api_game_poll_offers),
        )
        .route("/api/v1/games/{game_id}/answer", post(api_game_answer))
        .route(
            "/api/v1/games/{game_id}/mission/{*name}",
            get(download_game_mission),
        )
        // Custom .MIS Mission Hosting (strict v1.8/v1.9 validation + SHA-256 receipts)
        .route("/api/v1/missions", get(api_list_missions))
        .route(
            "/api/v1/missions/{*name}",
            get(api_get_mission_meta)
                .post(api_upload_mission)
                .put(api_upload_mission),
        )
        .layer(DefaultBodyLimit::max(1024 * 1024))
        .layer(cors)
        .with_state(state)
}

/* ---------------------------------------------------------------------------
 * Static UI Handlers
 * --------------------------------------------------------------------------- */

async fn serve_index() -> Response {
    (
        StatusCode::OK,
        [(header::CONTENT_TYPE, "text/html; charset=utf-8")],
        INDEX_HTML,
    )
        .into_response()
}

async fn serve_css() -> Response {
    (
        StatusCode::OK,
        [(header::CONTENT_TYPE, "text/css; charset=utf-8")],
        STYLE_CSS,
    )
        .into_response()
}

async fn serve_js() -> Response {
    (
        StatusCode::OK,
        [(
            header::CONTENT_TYPE,
            "application/javascript; charset=utf-8",
        )],
        APP_JS,
    )
        .into_response()
}

async fn serve_logo() -> Response {
    (
        StatusCode::OK,
        [(header::CONTENT_TYPE, "image/svg+xml")],
        LOGO_SVG,
    )
        .into_response()
}

/* ---------------------------------------------------------------------------
 * Health & Config
 * --------------------------------------------------------------------------- */

async fn api_health(State(state): State<Arc<LobbyState>>) -> impl IntoResponse {
    Json(state.health().await)
}

async fn api_config(State(state): State<Arc<LobbyState>>) -> impl IntoResponse {
    Json(state.public_config())
}

/* ---------------------------------------------------------------------------
 * Rooms, Presence & Chat
 * --------------------------------------------------------------------------- */

async fn api_list_rooms(State(state): State<Arc<LobbyState>>) -> impl IntoResponse {
    let rooms = state.list_rooms().await;
    Json(serde_json::json!({ "rooms": rooms }))
}

async fn api_room_snapshot(
    State(state): State<Arc<LobbyState>>,
    Path(room_id): Path<String>,
    headers: HeaderMap,
) -> Result<impl IntoResponse, LobbyError> {
    let (room, players, recent_chat, games, missions) =
        state.room_snapshot(&room_id, host_header(&headers)).await?;
    Ok(Json(serde_json::json!({
        "room": room,
        "players": players,
        "recent_chat": recent_chat,
        "games": games,
        "missions": missions,
    })))
}

async fn api_room_join(
    State(state): State<Arc<LobbyState>>,
    Path(room_id): Path<String>,
    Json(req): Json<RoomJoinRequest>,
) -> Result<impl IntoResponse, LobbyError> {
    let (player, room, _rx) = state.join_room(&room_id, &req.callsign, false).await?;
    Ok((StatusCode::CREATED, Json(RoomJoinResponse { player, room })))
}

async fn api_room_players(
    State(state): State<Arc<LobbyState>>,
    Path(room_id): Path<String>,
) -> Result<impl IntoResponse, LobbyError> {
    let players = state.list_room_players(&room_id).await?;
    Ok(Json(serde_json::json!({
        "room_id": room_id,
        "players": players,
    })))
}

async fn api_room_leave(
    State(state): State<Arc<LobbyState>>,
    Path((room_id, player_id)): Path<(String, String)>,
) -> Result<impl IntoResponse, LobbyError> {
    state.leave_room(&room_id, &player_id).await?;
    Ok(StatusCode::NO_CONTENT)
}

async fn api_room_heartbeat(
    State(state): State<Arc<LobbyState>>,
    Path((room_id, player_id)): Path<(String, String)>,
) -> Result<impl IntoResponse, LobbyError> {
    state.heartbeat_player(&room_id, &player_id).await?;
    Ok(Json(serde_json::json!({ "ok": true })))
}

#[derive(Debug, Deserialize)]
struct ChatPollQuery {
    since: Option<u64>,
}

async fn api_poll_chat(
    State(state): State<Arc<LobbyState>>,
    Path(room_id): Path<String>,
    Query(q): Query<ChatPollQuery>,
) -> Result<impl IntoResponse, LobbyError> {
    let (messages, latest_seq) = state.poll_chat(&room_id, q.since.unwrap_or(0)).await?;
    Ok(Json(serde_json::json!({
        "room_id": room_id,
        "messages": messages,
        "latest_seq": latest_seq,
    })))
}

async fn api_post_chat(
    State(state): State<Arc<LobbyState>>,
    Path(room_id): Path<String>,
    ClientIp(key): ClientIp,
    Json(req): Json<PostChatRequest>,
) -> Result<impl IntoResponse, LobbyError> {
    state.check_rate_limit("chat", &key, state.config().rate_limit_chat)?;
    let kind = req.kind.as_deref().unwrap_or("chat");
    let message = state
        .post_chat(&room_id, &req.callsign, &req.text, kind)
        .await?;
    Ok((StatusCode::CREATED, Json(message)))
}

#[derive(Debug, Deserialize)]
struct WsJoinQuery {
    callsign: Option<String>,
}

async fn ws_room_handler(
    ws: WebSocketUpgrade,
    State(state): State<Arc<LobbyState>>,
    Path(room_id): Path<String>,
    Query(q): Query<WsJoinQuery>,
    ClientIp(rate_key): ClientIp,
    headers: HeaderMap,
) -> Result<Response, LobbyError> {
    let callsign = q.callsign.unwrap_or_else(|| "Trooper".to_string());
    let clean_callsign = state.validate_ws_join(&room_id, &callsign).await?;
    let host_owned = host_header(&headers).map(|s| s.to_string());
    Ok(ws
        .max_message_size(WS_MAX_MESSAGE_BYTES)
        .max_frame_size(WS_MAX_FRAME_BYTES)
        .on_upgrade(move |socket| {
            handle_room_ws(socket, state, room_id, clean_callsign, rate_key, host_owned)
        }))
}

async fn handle_room_ws(
    socket: WebSocket,
    state: Arc<LobbyState>,
    room_id: String,
    callsign: String,
    rate_key: String,
    host_owned: Option<String>,
) {
    let (mut ws_tx, mut ws_rx) = socket.split();

    let (player, _room, mut rx) = match state.join_room(&room_id, &callsign, true).await {
        Ok(joined) => joined,
        Err(err) => {
            let msg = match err {
                LobbyError::BadRequest(m)
                | LobbyError::ServiceUnavailable(m)
                | LobbyError::NotFound(m) => m,
                _ => "failed to join room".to_string(),
            };
            if let Ok(json) = serde_json::to_string(&RoomWsEvent::Error { message: msg }) {
                let _ = ws_tx.send(Message::Text(json.into())).await;
            }
            return;
        }
    };

    if let Ok((room, players, recent_chat, games, missions)) =
        state.room_snapshot(&room_id, host_owned.as_deref()).await
    {
        let welcome = RoomWsEvent::Welcome {
            player: player.clone(),
            room,
            players,
            recent_chat,
            games,
            missions,
        };
        if let Ok(json) = serde_json::to_string(&welcome) {
            if ws_tx.send(Message::Text(json.into())).await.is_err() {
                let _ = state.leave_room(&room_id, &player.player_id).await;
                return;
            }
        }
    }

    let (direct_tx, mut direct_rx) = tokio::sync::mpsc::channel::<RoomWsEvent>(32);

    let state_in = Arc::clone(&state);
    let room_in = room_id.clone();
    let callsign_in = player.callsign.clone();
    let player_id_in = player.player_id.clone();

    let mut send_task = tokio::spawn(async move {
        loop {
            tokio::select! {
                Some(direct_ev) = direct_rx.recv() => {
                    if let Ok(json) = serde_json::to_string(&direct_ev) {
                        if ws_tx.send(Message::Text(json.into())).await.is_err() {
                            break;
                        }
                    }
                }
                res = rx.recv() => {
                    match res {
                        Ok(ev) => {
                            if let Ok(json) = serde_json::to_string(&ev) {
                                if ws_tx.send(Message::Text(json.into())).await.is_err() {
                                    break;
                                }
                            }
                        }
                        Err(tokio::sync::broadcast::error::RecvError::Lagged(_)) => continue,
                        Err(tokio::sync::broadcast::error::RecvError::Closed) => break,
                    }
                }
            }
        }
    });

    let mut recv_task = tokio::spawn(async move {
        while let Some(Ok(msg)) = ws_rx.next().await {
            match msg {
                Message::Text(txt) => {
                    let _ = state_in.heartbeat_player(&room_in, &player_id_in).await;
                    match serde_json::from_str::<RoomWsCommand>(txt.as_str()) {
                        Ok(RoomWsCommand::Chat { text }) => {
                            if let Err(LobbyError::TooManyRequests(m)) = state_in.check_rate_limit(
                                "chat",
                                &rate_key,
                                state_in.config().rate_limit_chat,
                            ) {
                                let _ = direct_tx.send(RoomWsEvent::Error { message: m }).await;
                                continue;
                            }
                            if let Err(LobbyError::BadRequest(m)) =
                                state_in.post_chat(&room_in, &callsign_in, &text, "chat").await
                            {
                                let _ = direct_tx.send(RoomWsEvent::Error { message: m }).await;
                            }
                        }
                        Ok(RoomWsCommand::Action { text }) => {
                            if let Err(LobbyError::TooManyRequests(m)) = state_in.check_rate_limit(
                                "chat",
                                &rate_key,
                                state_in.config().rate_limit_chat,
                            ) {
                                let _ = direct_tx.send(RoomWsEvent::Error { message: m }).await;
                                continue;
                            }
                            if let Err(LobbyError::BadRequest(m)) =
                                state_in.post_chat(&room_in, &callsign_in, &text, "action").await
                            {
                                let _ = direct_tx.send(RoomWsEvent::Error { message: m }).await;
                            }
                        }
                        Ok(RoomWsCommand::Ping) => {
                            let _ = direct_tx
                                .send(RoomWsEvent::Pong {
                                    timestamp_ms: now_unix_ms(),
                                })
                                .await;
                        }
                        Err(_) => {
                            let _ = direct_tx
                                .send(RoomWsEvent::Error {
                                    message: "invalid websocket command".to_string(),
                                })
                                .await;
                        }
                    }
                }
                Message::Ping(_) => {
                    let _ = state_in.heartbeat_player(&room_in, &player_id_in).await;
                }
                Message::Close(_) => break,
                _ => {}
            }
        }
    });

    tokio::select! {
        _ = (&mut send_task) => { recv_task.abort(); }
        _ = (&mut recv_task) => { send_task.abort(); }
    }

    let _ = state.leave_room(&room_id, &player.player_id).await;
}

/* ---------------------------------------------------------------------------
 * Game Tables / Session Directory
 * --------------------------------------------------------------------------- */

#[derive(Debug, Deserialize)]
struct ListGamesQuery {
    room: Option<String>,
    mode: Option<String>,
    mission: Option<String>,
    q: Option<String>,
    open_only: Option<bool>,
}

async fn api_list_games(
    State(state): State<Arc<LobbyState>>,
    Query(q): Query<ListGamesQuery>,
    headers: HeaderMap,
) -> impl IntoResponse {
    let games = state
        .list_games(
            q.room.as_deref(),
            q.mode.as_deref(),
            q.mission.as_deref(),
            q.q.as_deref(),
            q.open_only.unwrap_or(false),
            host_header(&headers),
        )
        .await;
    Json(serde_json::json!({ "games": games }))
}

async fn api_create_game(
    State(state): State<Arc<LobbyState>>,
    ClientIp(key): ClientIp,
    headers: HeaderMap,
    Json(req): Json<CreateGameRequest>,
) -> Result<impl IntoResponse, LobbyError> {
    state.check_rate_limit("create_game", &key, state.config().rate_limit_create_game)?;
    let created = state.create_game(req, host_header(&headers)).await?;
    Ok((StatusCode::CREATED, Json(created)))
}

async fn api_get_game(
    State(state): State<Arc<LobbyState>>,
    Path(game_id): Path<String>,
    headers: HeaderMap,
) -> Result<impl IntoResponse, LobbyError> {
    let game = state.get_game(&game_id, host_header(&headers)).await?;
    Ok(Json(game))
}

#[derive(Debug, Deserialize)]
struct TokenQuery {
    host_token: Option<String>,
}

async fn api_update_game(
    State(state): State<Arc<LobbyState>>,
    Path(game_id): Path<String>,
    Query(q): Query<TokenQuery>,
    headers: HeaderMap,
    Json(req): Json<UpdateGameRequest>,
) -> Result<impl IntoResponse, LobbyError> {
    let token = extract_host_token(&headers, q.host_token.as_deref())?;
    let updated = state
        .update_game(&game_id, token, req, host_header(&headers))
        .await?;
    Ok(Json(updated))
}

async fn api_heartbeat_game(
    State(state): State<Arc<LobbyState>>,
    Path(game_id): Path<String>,
    Query(q): Query<TokenQuery>,
    headers: HeaderMap,
    body: Option<Json<UpdateGameRequest>>,
) -> Result<impl IntoResponse, LobbyError> {
    let token = extract_host_token(&headers, q.host_token.as_deref())?;
    let req = body.map(|Json(v)| v).unwrap_or(UpdateGameRequest {
        name: None,
        mission: None,
        mode: None,
        cur_players: None,
        max_players: None,
        flags: None,
        status: None,
        custom_mission: None,
    });
    let updated = state
        .update_game(&game_id, token, req, host_header(&headers))
        .await?;
    Ok(Json(updated))
}

async fn api_delete_game(
    State(state): State<Arc<LobbyState>>,
    Path(game_id): Path<String>,
    Query(q): Query<TokenQuery>,
    headers: HeaderMap,
) -> Result<impl IntoResponse, LobbyError> {
    let token = extract_host_token(&headers, q.host_token.as_deref())?;
    state.delete_game(&game_id, token).await?;
    Ok(StatusCode::NO_CONTENT)
}

/* ---------------------------------------------------------------------------
 * WebRTC SDP/ICE Signalling & Root Phase 3 Drop-in Compatibility
 * --------------------------------------------------------------------------- */

#[derive(Debug, Deserialize)]
struct InfoQuery {
    game_id: Option<String>,
}

async fn root_phase3_info(
    State(state): State<Arc<LobbyState>>,
    Query(q): Query<InfoQuery>,
) -> Result<impl IntoResponse, LobbyError> {
    let info = state.get_phase3_info(q.game_id.as_deref()).await?;
    Ok(Json(info))
}

async fn api_game_info(
    State(state): State<Arc<LobbyState>>,
    Path(game_id): Path<String>,
) -> Result<impl IntoResponse, LobbyError> {
    let info = state.get_phase3_info(Some(&game_id)).await?;
    Ok(Json(info))
}

#[derive(Debug, Deserialize)]
struct OfferQuery {
    game_id: Option<String>,
    mode: Option<String>,
}

fn offer_result_to_response(res: OfferSubmitResult) -> Response {
    match res {
        OfferSubmitResult::Answered(ans) => (StatusCode::OK, Json(ans)).into_response(),
        OfferSubmitResult::AsyncQueued(st) => (StatusCode::ACCEPTED, Json(st)).into_response(),
    }
}

async fn root_phase3_offer(
    State(state): State<Arc<LobbyState>>,
    ClientIp(key): ClientIp,
    headers: HeaderMap,
    Query(q): Query<OfferQuery>,
    Json(req): Json<Phase3OfferRequest>,
) -> Result<Response, LobbyError> {
    if headers.contains_key("x-ow-lobby-proxy") {
        return Err(LobbyError::BadRequest(
            "recursive lobby proxy request rejected".to_string(),
        ));
    }
    state.check_rate_limit("offer", &key, state.config().rate_limit_submit_offer)?;
    let async_mode = q.mode.as_deref() == Some("async");
    let res = state
        .submit_offer(q.game_id.as_deref(), req, async_mode)
        .await?;
    Ok(offer_result_to_response(res))
}

async fn api_game_offer(
    State(state): State<Arc<LobbyState>>,
    Path(game_id): Path<String>,
    ClientIp(key): ClientIp,
    headers: HeaderMap,
    Query(q): Query<OfferQuery>,
    Json(req): Json<Phase3OfferRequest>,
) -> Result<Response, LobbyError> {
    if headers.contains_key("x-ow-lobby-proxy") {
        return Err(LobbyError::BadRequest(
            "recursive lobby proxy request rejected".to_string(),
        ));
    }
    state.check_rate_limit("offer", &key, state.config().rate_limit_submit_offer)?;
    let async_mode = q.mode.as_deref() == Some("async");
    let res = state.submit_offer(Some(&game_id), req, async_mode).await?;
    Ok(offer_result_to_response(res))
}

async fn api_game_offer_status(
    State(state): State<Arc<LobbyState>>,
    Path((game_id, offer_id)): Path<(String, String)>,
) -> Result<impl IntoResponse, LobbyError> {
    let st = state.get_async_offer_status(&game_id, &offer_id).await?;
    Ok(Json(st))
}

#[derive(Debug, Deserialize)]
struct PollOffersQuery {
    host_token: Option<String>,
    wait_ms: Option<u64>,
}

async fn api_game_poll_offers(
    State(state): State<Arc<LobbyState>>,
    Path(game_id): Path<String>,
    Query(q): Query<PollOffersQuery>,
    headers: HeaderMap,
) -> Result<impl IntoResponse, LobbyError> {
    let token = extract_host_token(&headers, q.host_token.as_deref())?;
    let polled = state
        .poll_offers(&game_id, token, q.wait_ms.unwrap_or(0))
        .await?;
    Ok(Json(polled))
}

async fn api_game_answer(
    State(state): State<Arc<LobbyState>>,
    Path(game_id): Path<String>,
    Query(q): Query<TokenQuery>,
    headers: HeaderMap,
    Json(req): Json<HostAnswerRequest>,
) -> Result<impl IntoResponse, LobbyError> {
    let token = extract_host_token(&headers, q.host_token.as_deref())?;
    let status = state
        .submit_answer(&game_id, token, req, host_header(&headers))
        .await?;
    Ok(Json(status))
}

/* ---------------------------------------------------------------------------
 * Custom .MIS Mission Hosting
 * --------------------------------------------------------------------------- */

async fn api_list_missions(State(state): State<Arc<LobbyState>>) -> impl IntoResponse {
    let missions = state.list_missions().await;
    Json(serde_json::json!({ "missions": missions }))
}

async fn api_get_mission_meta(
    State(state): State<Arc<LobbyState>>,
    Path(name): Path<String>,
) -> Result<impl IntoResponse, LobbyError> {
    let meta = state.get_mission_meta(&name).await?;
    Ok(Json(meta))
}

#[derive(Debug, Deserialize)]
struct UploadMissionQuery {
    uploader: Option<String>,
}

async fn api_upload_mission(
    State(state): State<Arc<LobbyState>>,
    Path(name): Path<String>,
    ClientIp(key): ClientIp,
    Query(q): Query<UploadMissionQuery>,
    headers: HeaderMap,
    body: Bytes,
) -> Result<impl IntoResponse, LobbyError> {
    state.check_rate_limit("upload_mission", &key, state.config().rate_limit_upload_mission)?;
    let uploader = q.uploader.as_deref().or_else(|| {
        headers
            .get("x-uploader")
            .and_then(|v| v.to_str().ok())
    });
    let (meta, created) = state.upload_mission(&name, body.to_vec(), uploader).await?;
    let status = if created {
        StatusCode::CREATED
    } else {
        StatusCode::OK
    };
    Ok((status, Json(meta)))
}

async fn download_mission(
    State(state): State<Arc<LobbyState>>,
    Path(name): Path<String>,
) -> Result<Response, LobbyError> {
    serve_mission_bytes(&state, &name).await
}

async fn download_game_mission(
    State(state): State<Arc<LobbyState>>,
    Path((game_id, name)): Path<(String, String)>,
) -> Result<Response, LobbyError> {
    state.ensure_game_exists(&game_id).await?;
    serve_mission_bytes(&state, &name).await
}

async fn serve_mission_bytes(state: &Arc<LobbyState>, name: &str) -> Result<Response, LobbyError> {
    let (meta, bytes) = state.get_mission_bytes(name).await?;
    let mut resp = (StatusCode::OK, bytes).into_response();
    let hdrs = resp.headers_mut();
    hdrs.insert(
        header::CONTENT_TYPE,
        HeaderValue::from_static("application/octet-stream"),
    );
    if let Ok(val) = HeaderValue::from_str(&meta.sha256) {
        hdrs.insert(header::HeaderName::from_static("x-mission-sha256"), val);
    }
    if let Ok(val) = HeaderValue::from_str(&format!("attachment; filename=\"{}\"", meta.name)) {
        hdrs.insert(header::CONTENT_DISPOSITION, val);
    }
    let _ = now_unix_ms();
    Ok(resp)
}
