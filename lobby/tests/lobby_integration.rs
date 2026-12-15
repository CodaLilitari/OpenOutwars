use futures_util::{SinkExt, StreamExt};
use ow_lobby::http_proxy::OPAQUE_DIRECT_ERROR;
use ow_lobby::mission::{compute_sha256_hex, MIS_MAGIC_V18, MIS_MAGIC_V19};
use ow_lobby::model::{
    AsyncOfferStatus, CreateGameResponse, CustomMissionMeta, GameListing, HealthResponse,
    LobbyPublicConfig, Phase3OfferResponse, Phase3SessionInfo, PollOffersResponse, RoomWsEvent,
    OW_NET_MAX_MIS_BYTES, OW_OUTWARS_APP_GUID,
};
use ow_lobby::spawn_lobby;
use ow_lobby::state::LobbyConfig;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};
use tokio_tungstenite::tungstenite::Message as WsMsg;

/// Lightweight HTTP/1.1 test client (explicit Connection: close, no external deps).
async fn http_req(
    addr: std::net::SocketAddr,
    method: &str,
    path: &str,
    headers: &[(&str, &str)],
    body: &[u8],
) -> (u16, Vec<(String, String)>, Vec<u8>) {
    let mut stream = TcpStream::connect(addr).await.expect("connect test lobby");
    let mut req = format!(
        "{method} {path} HTTP/1.1\r\nHost: {addr}\r\nContent-Length: {}\r\nConnection: close\r\n",
        body.len()
    );
    for (k, v) in headers {
        req.push_str(&format!("{k}: {v}\r\n"));
    }
    req.push_str("\r\n");
    stream.write_all(req.as_bytes()).await.unwrap();
    if !body.is_empty() {
        stream.write_all(body).await.unwrap();
    }
    stream.flush().await.unwrap();

    let mut raw = Vec::new();
    stream.read_to_end(&mut raw).await.unwrap();
    let split = raw
        .windows(4)
        .position(|w| w == b"\r\n\r\n")
        .expect("HTTP header separator");
    let head = std::str::from_utf8(&raw[..split]).unwrap();
    let mut lines = head.lines();
    let status_line = lines.next().unwrap();
    let status: u16 = status_line
        .split_whitespace()
        .nth(1)
        .unwrap()
        .parse()
        .unwrap();
    let mut hdrs = Vec::new();
    for line in lines {
        if let Some((k, v)) = line.split_once(':') {
            hdrs.push((k.trim().to_ascii_lowercase(), v.trim().to_string()));
        }
    }
    (status, hdrs, raw[split + 4..].to_vec())
}

fn header_val<'a>(hdrs: &'a [(String, String)], name: &str) -> Option<&'a str> {
    hdrs.iter()
        .find(|(k, _)| k.eq_ignore_ascii_case(name))
        .map(|(_, v)| v.as_str())
}

fn build_synthetic_mis(v19: bool, corrupt: bool) -> Vec<u8> {
    let mut buf = Vec::new();
    if corrupt {
        buf.extend_from_slice(b"\x14Mission Builder v1.7");
    } else if v19 {
        buf.extend_from_slice(MIS_MAGIC_V19);
    } else {
        buf.extend_from_slice(MIS_MAGIC_V18);
    }
    let title = b"Dropzone Synthetic Arena";
    buf.push(title.len() as u8);
    buf.extend_from_slice(title);
    for i in 0..96u8 {
        buf.push(i.wrapping_mul(37).wrapping_add(if v19 { 19 } else { 18 }));
    }
    buf
}

fn test_config() -> LobbyConfig {
    LobbyConfig {
        bind_addr: "127.0.0.1".to_string(),
        port: 0,
        offer_timeout: Duration::from_millis(2000),
        ..LobbyConfig::default()
    }
}

#[tokio::test]
async fn test_embedded_ui_health_and_branding() {
    let lobby = spawn_lobby(test_config()).await.unwrap();

    let (st, hdrs, body) = http_req(lobby.addr, "GET", "/", &[], &[]).await;
    assert_eq!(st, 200);
    assert!(header_val(&hdrs, "content-type")
        .unwrap()
        .contains("text/html"));
    let html = String::from_utf8(body).unwrap();
    assert!(html.contains("OUTWARS DROPZONE"));
    // Zero Microsoft / MSN / Gaming Zone trademarks or external CDNs
    let lower = html.to_ascii_lowercase();
    assert!(!lower.contains("microsoft"));
    assert!(!lower.contains("msn"));
    assert!(!lower.contains("internet gaming zone"));
    assert!(!lower.contains("cdn."));
    assert!(!lower.contains("googleapis.com"));

    for (path, want_ct) in [
        ("/static/style.css", "text/css"),
        ("/static/app.js", "application/javascript"),
        ("/static/logo.svg", "image/svg+xml"),
        ("/favicon.svg", "image/svg+xml"),
    ] {
        let (s, h, b) = http_req(lobby.addr, "GET", path, &[], &[]).await;
        assert_eq!(s, 200, "path {path}");
        assert!(header_val(&h, "content-type").unwrap().contains(want_ct));
        assert!(!b.is_empty());
    }

    let (st, _, body) = http_req(lobby.addr, "GET", "/api/v1/health", &[], &[]).await;
    assert_eq!(st, 200);
    let health: HealthResponse = serde_json::from_slice(&body).unwrap();
    assert_eq!(health.service, "Outwars Dropzone");
    assert_eq!(health.app_guid, OW_OUTWARS_APP_GUID);
    assert_eq!(health.rooms, 5);

    let (st, _, body) = http_req(lobby.addr, "GET", "/api/v1/config", &[], &[]).await;
    assert_eq!(st, 200);
    let cfg: LobbyPublicConfig = serde_json::from_slice(&body).unwrap();
    assert_eq!(cfg.max_mis_bytes, OW_NET_MAX_MIS_BYTES);
    assert_eq!(cfg.classic_missions.len(), 11);
    assert_eq!(cfg.game_modes.len(), 5);
    assert!(!cfg.allow_direct_signaling);

    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_rooms_ws_chat_and_http_polling_fallback() {
    let lobby = spawn_lobby(test_config()).await.unwrap();

    // 1. List built-in rooms
    let (st, _, body) = http_req(lobby.addr, "GET", "/api/v1/rooms", &[], &[]).await;
    assert_eq!(st, 200);
    let rooms_val: serde_json::Value = serde_json::from_slice(&body).unwrap();
    assert_eq!(rooms_val["rooms"].as_array().unwrap().len(), 5);

    // 2. Connect two WebSocket pilots to drop-bay-alpha
    let ws1_url = format!("ws://{}/ws/rooms/drop-bay-alpha?callsign=Vespera", lobby.addr);
    let (mut ws1, _) = tokio_tungstenite::connect_async(&ws1_url).await.unwrap();
    let welcome1_txt = ws1.next().await.unwrap().unwrap().into_text().unwrap();
    let welcome1: RoomWsEvent = serde_json::from_str(&welcome1_txt).unwrap();
    match welcome1 {
        RoomWsEvent::Welcome { player, .. } => assert_eq!(player.callsign, "Vespera"),
        other => panic!("expected Welcome, got {other:?}"),
    }

    let ws2_url = format!("ws://{}/ws/rooms/drop-bay-alpha?callsign=Judd", lobby.addr);
    let (mut ws2, _) = tokio_tungstenite::connect_async(&ws2_url).await.unwrap();
    let _welcome2 = ws2.next().await.unwrap().unwrap();

    // ws1 should receive PresenceJoin for Judd
    let join_ev_txt = tokio::time::timeout(Duration::from_secs(2), ws1.next())
        .await
        .unwrap()
        .unwrap()
        .unwrap()
        .into_text()
        .unwrap();
    let join_ev: RoomWsEvent = serde_json::from_str(&join_ev_txt).unwrap();
    match join_ev {
        RoomWsEvent::PresenceJoin { player } => assert_eq!(player.callsign, "Judd"),
        other => panic!("expected PresenceJoin, got {other:?}"),
    }

    // 3. Real-time WS chat from Vespera -> Judd receives it
    ws1.send(WsMsg::Text(
        serde_json::json!({ "cmd": "chat", "text": "Drop pods ready on Mikhal!" })
            .to_string()
            .into(),
    ))
    .await
    .unwrap();

    let chat_ev_txt = tokio::time::timeout(Duration::from_secs(2), ws2.next())
        .await
        .unwrap()
        .unwrap()
        .unwrap()
        .into_text()
        .unwrap();
    let chat_ev: RoomWsEvent = serde_json::from_str(&chat_ev_txt).unwrap();
    let first_seq = match chat_ev {
        RoomWsEvent::Chat { message } => {
            assert_eq!(message.sender, "Vespera");
            assert_eq!(message.text, "Drop pods ready on Mikhal!");
            assert_eq!(message.kind, "chat");
            message.seq
        }
        other => panic!("expected Chat, got {other:?}"),
    };
    // Drain ws1's own echo
    let _ = tokio::time::timeout(Duration::from_secs(2), ws1.next())
        .await
        .unwrap();

    // 4. HTTP polling fallback client joins, sends message, and polls with ?since=
    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/rooms/drop-bay-alpha/join",
        &[("Content-Type", "application/json")],
        br#"{"callsign":"Jett"}"#,
    )
    .await;
    assert_eq!(st, 201);
    let joined: serde_json::Value = serde_json::from_slice(&body).unwrap();
    let jett_id = joined["player"]["player_id"].as_str().unwrap().to_string();

    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/rooms/drop-bay-alpha/chat",
        &[("Content-Type", "application/json")],
        br#"{"callsign":"Jett","text":"Joining via HTTP fallback!"}"#,
    )
    .await;
    assert_eq!(st, 201);

    let poll_path = format!("/api/v1/rooms/drop-bay-alpha/chat?since={first_seq}");
    let (st, _, body) = http_req(lobby.addr, "GET", &poll_path, &[], &[]).await;
    assert_eq!(st, 200);
    let polled: serde_json::Value = serde_json::from_slice(&body).unwrap();
    let msgs = polled["messages"].as_array().unwrap();
    assert_eq!(msgs.len(), 1);
    assert_eq!(msgs[0]["sender"], "Jett");
    assert_eq!(msgs[0]["text"], "Joining via HTTP fallback!");

    // 5. Disconnect Judd WS & Jett HTTP -> room drops back to 1 pilot (Vespera)
    let _ = ws2.close(None).await;
    let leave_path = format!("/api/v1/rooms/drop-bay-alpha/players/{jett_id}");
    let (st, _, _) = http_req(lobby.addr, "DELETE", &leave_path, &[], &[]).await;
    assert_eq!(st, 204);

    tokio::time::sleep(Duration::from_millis(80)).await;
    let (st, _, body) =
        http_req(lobby.addr, "GET", "/api/v1/rooms/drop-bay-alpha/players", &[], &[]).await;
    assert_eq!(st, 200);
    let plist: serde_json::Value = serde_json::from_slice(&body).unwrap();
    let players = plist["players"].as_array().unwrap();
    assert_eq!(players.len(), 1);
    assert_eq!(players[0]["callsign"], "Vespera");

    let _ = ws1.close(None).await;
    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_game_lifecycle_filtering_and_ttl_expiry() {
    let mut cfg = test_config();
    cfg.game_ttl = Duration::from_millis(250);
    let lobby = spawn_lobby(cfg).await.unwrap();

    // Create password-protected game in team-war
    let req_body = serde_json::json!({
        "room_id": "team-war",
        "name": "Anubis Squad Clash",
        "host_callsign": "Vespera",
        "mission": "anub1m.mis",
        "mode": "Team War",
        "max_players": 4,
        "password": "secret-password"
    });
    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&req_body).unwrap(),
    )
    .await;
    assert_eq!(st, 201);
    let created: CreateGameResponse = serde_json::from_slice(&body).unwrap();
    assert!(created.game.has_password);
    assert_eq!(created.game.room_id, "team-war");
    assert_eq!(created.game.cur_players, 1);
    assert!(!created.host_token.is_empty());

    // Password must NEVER appear in public game list JSON
    let (st, _, list_body) =
        http_req(lobby.addr, "GET", "/api/v1/games?room=team-war&open_only=true", &[], &[]).await;
    assert_eq!(st, 200);
    let list_text = String::from_utf8(list_body.clone()).unwrap();
    assert!(!list_text.contains("secret-password"));
    let list_json: serde_json::Value = serde_json::from_slice(&list_body).unwrap();
    assert_eq!(list_json["games"].as_array().unwrap().len(), 1);

    // Unauthorized PATCH rejected with 401
    let game_path = format!("/api/v1/games/{}", created.game.id);
    let (st, _, _) = http_req(
        lobby.addr,
        "PATCH",
        &game_path,
        &[
            ("Content-Type", "application/json"),
            ("X-Host-Token", "ht_wrong"),
        ],
        br#"{"cur_players":2}"#,
    )
    .await;
    assert_eq!(st, 401);

    // Valid PATCH updates players & refreshes TTL
    let (st, _, body) = http_req(
        lobby.addr,
        "PATCH",
        &game_path,
        &[
            ("Content-Type", "application/json"),
            ("X-Host-Token", &created.host_token),
        ],
        br#"{"cur_players":3,"mission":"rag2m.mis"}"#,
    )
    .await;
    assert_eq!(st, 200);
    let updated: GameListing = serde_json::from_slice(&body).unwrap();
    assert_eq!(updated.cur_players, 3);
    assert_eq!(updated.mission, "rag2m.mis");

    // Wait beyond 250 ms TTL -> background reaper removes stale game
    tokio::time::sleep(Duration::from_millis(480)).await;
    let (st, _, _) = http_req(lobby.addr, "GET", &game_path, &[], &[]).await;
    assert_eq!(st, 404);

    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_custom_mission_upload_validation_and_persistence() {
    let tmp_dir = std::env::temp_dir().join(format!(
        "ow_lobby_test_mis_store_{}",
        std::process::id()
    ));
    let _ = std::fs::remove_dir_all(&tmp_dir);

    let mut cfg = test_config();
    cfg.data_dir = Some(tmp_dir.clone());
    let lobby = spawn_lobby(cfg.clone()).await.unwrap();

    // 1. Valid v1.9 & v1.8 custom .MIS accepted with SHA-256 receipts
    let v19 = build_synthetic_mis(true, false);
    let v19_sha = compute_sha256_hex(&v19);
    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/missions/custom_arena_v19.mis?uploader=Vespera",
        &[("Content-Type", "application/octet-stream")],
        &v19,
    )
    .await;
    assert_eq!(st, 201);
    let meta: CustomMissionMeta = serde_json::from_slice(&body).unwrap();
    assert_eq!(meta.version, "v1.9");
    assert_eq!(meta.size_bytes, v19.len());
    assert_eq!(meta.sha256, v19_sha);
    assert_eq!(meta.title.as_deref(), Some("Dropzone Synthetic Arena"));

    let v18 = build_synthetic_mis(false, false);
    let (st, _, body) = http_req(
        lobby.addr,
        "PUT",
        "/api/v1/missions/custom_arena_v18.mis",
        &[("Content-Type", "application/octet-stream")],
        &v18,
    )
    .await;
    assert_eq!(st, 201);
    let meta18: CustomMissionMeta = serde_json::from_slice(&body).unwrap();
    assert_eq!(meta18.version, "v1.8");

    // Download via Phase 3 root /mission/<name> verifies exact bytes & X-Mission-SHA256
    let (st, hdrs, dl_bytes) =
        http_req(lobby.addr, "GET", "/mission/custom_arena_v19.mis", &[], &[]).await;
    assert_eq!(st, 200);
    assert_eq!(dl_bytes, v19);
    assert_eq!(header_val(&hdrs, "x-mission-sha256"), Some(v19_sha.as_str()));

    // 2. Reject corrupt magic
    let corrupt = build_synthetic_mis(true, true);
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/missions/corrupt.mis",
        &[("Content-Type", "application/octet-stream")],
        &corrupt,
    )
    .await;
    assert_eq!(st, 400);

    // 3. Reject oversized (> 256 KB) even with valid v1.9 header
    let mut big = vec![0u8; OW_NET_MAX_MIS_BYTES + 128];
    big[..MIS_MAGIC_V19.len()].copy_from_slice(MIS_MAGIC_V19);
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/missions/too_big.mis",
        &[("Content-Type", "application/octet-stream")],
        &big,
    )
    .await;
    assert_eq!(st, 413);

    // 4. Reject path traversal & non-.mis filenames
    for bad_path in [
        "/api/v1/missions/../escape.mis",
        "/api/v1/missions/sub/nested.mis",
        "/api/v1/missions/.hidden.mis",
        "/api/v1/missions/evil.exe",
    ] {
        let (st, _, _) = http_req(
            lobby.addr,
            "POST",
            bad_path,
            &[("Content-Type", "application/octet-stream")],
            &v19,
        )
        .await;
        assert!(
            st == 403 || st == 404 || st == 400,
            "bad path {bad_path} returned unexpected {st}"
        );
    }

    // 5. Reject original retail Outwars mission filenames (never host original game data)
    for stock in ["Mik01.mis", "anub1m.mis", "RAG04.MIS"] {
        let path = format!("/api/v1/missions/{stock}");
        let (st, _, _) = http_req(
            lobby.addr,
            "POST",
            &path,
            &[("Content-Type", "application/octet-stream")],
            &v19,
        )
        .await;
        assert_eq!(st, 403, "stock mission {stock} must be forbidden");
    }

    // 5b. Immutable mission protection & zero case-variant disk orphans
    // Same bytes under different case -> idempotent 200 OK, no second file on disk
    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/missions/Custom_Arena_V19.mis",
        &[("Content-Type", "application/octet-stream")],
        &v19,
    )
    .await;
    assert_eq!(st, 200);
    let same_meta: CustomMissionMeta = serde_json::from_slice(&body).unwrap();
    assert_eq!(same_meta.name, "custom_arena_v19.mis");
    assert_eq!(same_meta.sha256, v19_sha);

    // Different bytes under same/case-variant name -> 409 Conflict, original intact
    let mut altered = v19.clone();
    altered.push(0x42);
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/missions/Custom_Arena_V19.mis",
        &[("Content-Type", "application/octet-stream")],
        &altered,
    )
    .await;
    assert_eq!(st, 409);

    // URL-unsafe '#' in filename rejected with 403
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/missions/bad%23hash.mis",
        &[("Content-Type", "application/octet-stream")],
        &v19,
    )
    .await;
    assert_eq!(st, 403);

    // Verify strictly 2 files exist on disk (no case-variant orphan)
    let on_disk: Vec<String> = std::fs::read_dir(tmp_dir.join("missions"))
        .unwrap()
        .flatten()
        .map(|e| e.file_name().to_string_lossy().into_owned())
        .collect();
    assert_eq!(on_disk.len(), 2, "expected strictly 2 mission files on disk, got {on_disk:?}");

    // 6. Restart lobby on same data_dir -> persisted custom missions reload with same SHA-256
    lobby.shutdown().await.unwrap();
    let lobby2 = spawn_lobby(cfg).await.unwrap();
    let (st, hdrs, dl_bytes2) =
        http_req(lobby2.addr, "GET", "/mission/custom_arena_v19.mis", &[], &[]).await;
    assert_eq!(st, 200);
    assert_eq!(dl_bytes2, v19);
    assert_eq!(header_val(&hdrs, "x-mission-sha256"), Some(v19_sha.as_str()));

    lobby2.shutdown().await.unwrap();
    let _ = std::fs::remove_dir_all(&tmp_dir);
}

#[tokio::test]
async fn test_webrtc_signalling_relay_root_and_direct_proxy() {
    let lobby = spawn_lobby(test_config()).await.unwrap();

    // 1. Create relay-mode game with password "ow3d"
    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "room_id": "free-for-all",
            "name": "Dropzone Signal Test",
            "host_callsign": "VesperaHost",
            "mission": "mikhal1m.mis",
            "max_players": 4,
            "password": "ow3d",
            "signaling_mode": "relay"
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 201);
    let created: CreateGameResponse = serde_json::from_slice(&body).unwrap();
    let gid = created.game.id.clone();
    let token = created.host_token.clone();

    // 2. Verify root Phase 3 GET /info and game-scoped GET /api/v1/games/{id}/info
    for path in ["/info".to_string(), format!("/api/v1/games/{gid}/info")] {
        let (st, _, body) = http_req(lobby.addr, "GET", &path, &[], &[]).await;
        assert_eq!(st, 200);
        let info: Phase3SessionInfo = serde_json::from_slice(&body).unwrap();
        assert_eq!(info.guid, OW_OUTWARS_APP_GUID);
        assert_eq!(info.name, "Dropzone Signal Test");
        assert_eq!(info.mission, "mikhal1m.mis");
        assert_eq!(info.max_players, 4);
    }

    // 3. Reject wrong GUID (400) and wrong password (403)
    let bad_guid = serde_json::json!({
        "guid": "{00000000-0000-0000-0000-000000000000}",
        "callsign": "Guest",
        "password": "ow3d",
        "sdp": "v=0\r\n",
        "candidates": []
    });
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/offer",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&bad_guid).unwrap(),
    )
    .await;
    assert_eq!(st, 400);

    let bad_pw = serde_json::json!({
        "guid": OW_OUTWARS_APP_GUID,
        "callsign": "Guest",
        "password": "wrong",
        "sdp": "v=0\r\n",
        "candidates": []
    });
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/offer",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&bad_pw).unwrap(),
    )
    .await;
    assert_eq!(st, 403);

    // 4. Live synchronous SDP offer/answer roundtrip via root POST /offer (Phase 3 drop-in!)
    let addr = lobby.addr;
    let gid_h = gid.clone();
    let tok_h = token.clone();
    let host_task = tokio::spawn(async move {
        let poll_path = format!("/api/v1/games/{gid_h}/poll-offers?wait_ms=2000");
        let (st, _, body) = http_req(addr, "GET", &poll_path, &[("X-Host-Token", &tok_h)], &[]).await;
        assert_eq!(st, 200);
        let polled: PollOffersResponse = serde_json::from_slice(&body).unwrap();
        assert_eq!(polled.offers.len(), 1);
        let off = &polled.offers[0];
        assert_eq!(off.callsign, "VesperaClient");
        assert!(off.sdp.contains("a=setup:actpass"));

        let ans_path = format!("/api/v1/games/{gid_h}/answer");
        let ans_body = serde_json::json!({
            "offer_id": off.offer_id,
            "status": "ok",
            "peer_id": 2,
            "host_peer_id": 1,
            "sdp": "v=0\r\no=- 1 1 IN IP4 127.0.0.1\r\na=setup:active\r\n",
            "candidates": ["a=candidate:1 1 UDP 2130706431 127.0.0.1 50000 typ host"],
            "cur_players": 2
        });
        let (st, _, _) = http_req(
            addr,
            "POST",
            &ans_path,
            &[
                ("Content-Type", "application/json"),
                ("X-Host-Token", &tok_h),
            ],
            &serde_json::to_vec(&ans_body).unwrap(),
        )
        .await;
        assert_eq!(st, 200);
    });

    tokio::time::sleep(Duration::from_millis(40)).await;
    let offer_body = serde_json::json!({
        "guid": OW_OUTWARS_APP_GUID,
        "callsign": "VesperaClient",
        "password": "ow3d",
        "sdp": "v=0\r\no=- 0 0 IN IP4 127.0.0.1\r\na=setup:actpass\r\n",
        "candidates": ["a=candidate:1 1 UDP 2130706431 127.0.0.1 40000 typ host"]
    });
    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        "/offer",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&offer_body).unwrap(),
    )
    .await;
    assert_eq!(st, 200);
    let ans: Phase3OfferResponse = serde_json::from_slice(&body).unwrap();
    assert_eq!(ans.peer_id, 2);
    assert_eq!(ans.host_peer_id, 1);
    assert_eq!(ans.guid, OW_OUTWARS_APP_GUID);
    assert_eq!(ans.cur_players, 2);
    assert!(ans.sdp.contains("a=setup:active"));
    assert_eq!(ans.candidates.len(), 1);
    host_task.await.unwrap();

    // 5. Async browser offer mode (?mode=async -> 202 -> poll status)
    let async_offer_path = format!("/api/v1/games/{gid}/offer?mode=async");
    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        &async_offer_path,
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&offer_body).unwrap(),
    )
    .await;
    assert_eq!(st, 202);
    let queued: AsyncOfferStatus = serde_json::from_slice(&body).unwrap();
    assert_eq!(queued.status, "pending");

    let poll_path = format!("/api/v1/games/{gid}/poll-offers");
    let (st, _, body) =
        http_req(lobby.addr, "GET", &poll_path, &[("X-Host-Token", &token)], &[]).await;
    assert_eq!(st, 200);
    let polled: PollOffersResponse = serde_json::from_slice(&body).unwrap();
    assert_eq!(polled.offers[0].offer_id, queued.offer_id);

    let ans_path = format!("/api/v1/games/{gid}/answer");
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        &ans_path,
        &[
            ("Content-Type", "application/json"),
            ("X-Host-Token", &token),
        ],
        &serde_json::to_vec(&serde_json::json!({
            "offer_id": queued.offer_id,
            "status": "ok",
            "peer_id": 3,
            "host_peer_id": 1,
            "sdp": "v=0\r\na=setup:active\r\n",
            "candidates": [],
            "cur_players": 3
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 200);

    let status_path = format!("/api/v1/games/{gid}/offers/{}", queued.offer_id);
    let (st, _, body) = http_req(lobby.addr, "GET", &status_path, &[], &[]).await;
    assert_eq!(st, 200);
    let done: AsyncOfferStatus = serde_json::from_slice(&body).unwrap();
    assert_eq!(done.status, "answered");
    assert_eq!(done.answer.unwrap().peer_id, 3);

    // 6. Direct-mode HTTP proxy forwards POST /offer directly to host's embedded server
    //    ONLY when explicitly enabled (and loopback targets require test-only opt-in).
    let mut direct_cfg = test_config();
    direct_cfg.allow_direct_signaling = true;
    direct_cfg.allow_private_direct_targets = true;
    let direct_lobby = spawn_lobby(direct_cfg).await.unwrap();

    let mock_host = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let mock_addr = mock_host.local_addr().unwrap();
    let mock_task = tokio::spawn(async move {
        let (mut sock, _) = mock_host.accept().await.unwrap();
        let mut req_buf = [0u8; 4096];
        let _ = sock.read(&mut req_buf).await.unwrap();
        let resp_json = serde_json::json!({
            "peer_id": 7,
            "host_peer_id": 1,
            "guid": OW_OUTWARS_APP_GUID,
            "name": "Direct Host Arena",
            "mission": "anub2m.mis",
            "cur_players": 2,
            "max_players": 4,
            "flags": 0,
            "sdp": "v=0\r\na=direct-host-answer\r\n",
            "candidates": ["a=candidate:1 1 UDP 2130706431 127.0.0.1 50000 typ host"],
            "extra_internal_field": "must_be_stripped"
        })
        .to_string();
        let http = format!(
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
            resp_json.len(),
            resp_json
        );
        sock.write_all(http.as_bytes()).await.unwrap();
    });

    let (st, _, body) = http_req(
        direct_lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "room_id": "drop-bay-alpha",
            "name": "Direct Host Arena",
            "host_callsign": "LanHost",
            "mission": "anub2m.mis",
            "max_players": 4,
            "signaling_mode": "direct",
            "direct_signal_url": format!("http://{mock_addr}")
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 201);
    let direct_created: CreateGameResponse = serde_json::from_slice(&body).unwrap();
    let direct_offer_path = format!("/api/v1/games/{}/offer", direct_created.game.id);
    let (st, _, body) = http_req(
        direct_lobby.addr,
        "POST",
        &direct_offer_path,
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "guid": OW_OUTWARS_APP_GUID,
            "callsign": "DirectGuest",
            "password": "",
            "sdp": "v=0\r\na=direct-offer\r\n",
            "candidates": []
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 200);
    let raw_text = String::from_utf8(body.clone()).unwrap();
    assert!(!raw_text.contains("extra_internal_field"));
    assert!(!raw_text.contains("must_be_stripped"));
    let direct_ans: Phase3OfferResponse = serde_json::from_slice(&body).unwrap();
    assert_eq!(direct_ans.peer_id, 7);
    assert!(direct_ans.sdp.contains("a=direct-host-answer"));
    assert_eq!(direct_ans.candidates.len(), 1);
    mock_task.await.unwrap();
    direct_lobby.shutdown().await.unwrap();

    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_offer_edge_cases_full_rejection_and_game_close() {
    let lobby = spawn_lobby(test_config()).await.unwrap();

    // Upload a custom mission and verify game-scoped /api/v1/games/{id}/mission/{name}
    let v19 = build_synthetic_mis(true, false);
    let sha = compute_sha256_hex(&v19);
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/missions/scoped_map.mis",
        &[("Content-Type", "application/octet-stream")],
        &v19,
    )
    .await;
    assert_eq!(st, 201);

    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "room_id": "custom-missions",
            "name": "Capacity & Close Test",
            "host_callsign": "Host",
            "mission": "scoped_map.mis",
            "custom_mission": "scoped_map.mis",
            "max_players": 2,
            "cur_players": 2,
            "signaling_mode": "relay"
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 201);
    let created: CreateGameResponse = serde_json::from_slice(&body).unwrap();
    let gid = created.game.id.clone();
    let token = created.host_token.clone();

    // Game-scoped mission endpoint matches exact bytes and SHA-256 header
    let scoped_mis_path = format!("/api/v1/games/{gid}/mission/scoped_map.mis");
    let (st, hdrs, dl) = http_req(lobby.addr, "GET", &scoped_mis_path, &[], &[]).await;
    assert_eq!(st, 200);
    assert_eq!(dl, v19);
    assert_eq!(header_val(&hdrs, "x-mission-sha256"), Some(sha.as_str()));

    // Full game rejects /offer immediately with 503 Service Unavailable (maps to OW_NET_ERR_FULL)
    let offer_path = format!("/api/v1/games/{gid}/offer");
    let offer_json = serde_json::to_vec(&serde_json::json!({
        "guid": OW_OUTWARS_APP_GUID,
        "callsign": "LatePilot",
        "password": "",
        "sdp": "v=0\r\na=setup:actpass\r\n",
        "candidates": []
    }))
    .unwrap();
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        &offer_path,
        &[("Content-Type", "application/json")],
        &offer_json,
    )
    .await;
    assert_eq!(st, 503);

    // Open a slot back up via PATCH, then test host deleting game while an offer is waiting
    let game_path = format!("/api/v1/games/{gid}");
    let (st, _, _) = http_req(
        lobby.addr,
        "PATCH",
        &game_path,
        &[
            ("Content-Type", "application/json"),
            ("X-Host-Token", &token),
        ],
        br#"{"cur_players":1}"#,
    )
    .await;
    assert_eq!(st, 200);

    let addr = lobby.addr;
    let del_path = game_path.clone();
    let del_tok = token.clone();
    let closer = tokio::spawn(async move {
        tokio::time::sleep(Duration::from_millis(60)).await;
        let (st, _, _) = http_req(addr, "DELETE", &del_path, &[("X-Host-Token", &del_tok)], &[]).await;
        assert_eq!(st, 204);
    });

    // Waiting guest wakes up immediately with 404 when host closes table
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        &offer_path,
        &[("Content-Type", "application/json")],
        &offer_json,
    )
    .await;
    assert_eq!(st, 404);
    closer.await.unwrap();

    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_security_hardening_caps_rate_limits_ws_and_validation() {
    let mut cfg = test_config();
    cfg.max_games = 2;
    cfg.max_players_per_room = 2;
    cfg.max_pending_offers_per_game = 2;
    cfg.rate_limit_chat = 4; // 1 rejected spoof + 3 valid = 4; 5th hits 429
    let lobby = spawn_lobby(cfg).await.unwrap();

    // 1. Public chat must reject spoofed "kind": "system"
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/rooms/drop-bay-alpha/chat",
        &[("Content-Type", "application/json")],
        br#"{"callsign":"Spoofer","text":"Fake notice","kind":"system"}"#,
    )
    .await;
    assert_eq!(st, 400);

    // 2. Chat rate limit (3 permitted in window, 4th -> 429)
    for i in 0..3 {
        let payload = serde_json::json!({
            "callsign": "Vespera",
            "text": format!("msg {i}"),
            "kind": "chat"
        });
        let (st, _, _) = http_req(
            lobby.addr,
            "POST",
            "/api/v1/rooms/drop-bay-alpha/chat",
            &[("Content-Type", "application/json")],
            &serde_json::to_vec(&payload).unwrap(),
        )
        .await;
        assert_eq!(st, 201);
    }
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/rooms/drop-bay-alpha/chat",
        &[("Content-Type", "application/json")],
        br#"{"callsign":"Vespera","text":"over limit"}"#,
    )
    .await;
    assert_eq!(st, 429);

    // 3. Upload custom mission & verify nonexistent game_id on /api/v1/games/{id}/mission/{name} -> 404
    let v19 = build_synthetic_mis(true, false);
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/missions/hardening_map.mis",
        &[("Content-Type", "application/octet-stream")],
        &v19,
    )
    .await;
    assert_eq!(st, 201);

    let (st, _, _) = http_req(
        lobby.addr,
        "GET",
        "/api/v1/games/gm_does_not_exist/mission/hardening_map.mis",
        &[],
        &[],
    )
    .await;
    assert_eq!(st, 404);

    // 4. Reject direct mode by default with 403 Forbidden
    for bad_url in [
        "http://93.184.216.34:27916".to_string(),
        format!("http://127.0.0.1:{}", lobby.addr.port()),
        format!("http://localhost:{}", lobby.addr.port()),
        "http://::1:27916".to_string(),
    ] {
        let (st, _, _) = http_req(
            lobby.addr,
            "POST",
            "/api/v1/games",
            &[("Content-Type", "application/json")],
            &serde_json::to_vec(&serde_json::json!({
                "name": "Bad Direct",
                "mission": "anub1m.mis",
                "signaling_mode": "direct",
                "direct_signal_url": bad_url
            }))
            .unwrap(),
        )
        .await;
        assert_eq!(st, 403, "direct mode disabled by default for '{bad_url}' must fail with 403");
    }

    // 5. Create custom-mission relay game, then PATCH mission to stock map -> custom_mission cleared
    let (st, _, body) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "room_id": "custom-missions",
            "name": "Custom Then Stock",
            "mission": "hardening_map.mis",
            "custom_mission": "hardening_map.mis",
            "signaling_mode": "relay"
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 201);
    let g1: CreateGameResponse = serde_json::from_slice(&body).unwrap();
    assert!(g1.game.custom_mission.is_some());

    let (st, _, body) = http_req(
        lobby.addr,
        "PATCH",
        &format!("/api/v1/games/{}", g1.game.id),
        &[
            ("Content-Type", "application/json"),
            ("X-Host-Token", &g1.host_token),
        ],
        br#"{"mission":"anub1m.mis"}"#,
    )
    .await;
    assert_eq!(st, 200);
    let patched: GameListing = serde_json::from_slice(&body).unwrap();
    assert_eq!(patched.mission, "anub1m.mis");
    assert!(patched.custom_mission.is_none());

    let (st, _, body) = http_req(
        lobby.addr,
        "GET",
        &format!("/api/v1/games/{}/info", g1.game.id),
        &[],
        &[],
    )
    .await;
    assert_eq!(st, 200);
    let p3_info: Phase3SessionInfo = serde_json::from_slice(&body).unwrap();
    assert!(p3_info.custom_mission_url.is_none());
    assert!(p3_info.custom_mission_sha256.is_none());

    // 6. Pending offer cap per game (max_pending_offers_per_game = 2 -> 3rd returns 429)
    let offer_body = serde_json::to_vec(&serde_json::json!({
        "guid": OW_OUTWARS_APP_GUID,
        "callsign": "Guest",
        "password": "",
        "sdp": "v=0\r\na=setup:actpass\r\n",
        "candidates": []
    }))
    .unwrap();
    for expected in [202u16, 202u16, 429u16] {
        let (st, _, _) = http_req(
            lobby.addr,
            "POST",
            &format!("/api/v1/games/{}/offer?mode=async", g1.game.id),
            &[("Content-Type", "application/json")],
            &offer_body,
        )
        .await;
        assert_eq!(st, expected);
    }

    // 7. Create a second relay game, then verify global max_games cap (=2) -> 3rd game returns 503
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "room_id": "drop-bay-alpha",
            "name": "Second Relay Table",
            "mission": "anub1m.mis",
            "signaling_mode": "relay"
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 201);

    // 8. Global max_games cap (=2) -> 3rd game returns 503
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        br#"{"name":"Overflow Table","mission":"anub1m.mis"}"#,
    )
    .await;
    assert_eq!(st, 503);

    // 9. WebSocket Ping -> Pong & oversized WS message (>4096 bytes) rejected cleanly with no ghost leak
    let ws_url = format!("ws://{}/ws/rooms/team-war?callsign=PingPilot", lobby.addr);
    let (mut ws, _) = tokio_tungstenite::connect_async(&ws_url).await.unwrap();
    let _welcome = ws.next().await.unwrap().unwrap();
    ws.send(WsMsg::Text(r#"{"cmd":"ping"}"#.into())).await.unwrap();
    let pong_txt = tokio::time::timeout(Duration::from_secs(2), ws.next())
        .await
        .unwrap()
        .unwrap()
        .unwrap()
        .into_text()
        .unwrap();
    let pong_ev: RoomWsEvent = serde_json::from_str(&pong_txt).unwrap();
    assert!(matches!(pong_ev, RoomWsEvent::Pong { timestamp_ms } if timestamp_ms > 0));

    // Sending oversized 8192-byte frame triggers server disconnect & clean presence removal
    let big_msg = "A".repeat(8192);
    let _ = ws.send(WsMsg::Text(big_msg.into())).await;
    let _ = tokio::time::timeout(Duration::from_secs(2), ws.next()).await;
    tokio::time::sleep(Duration::from_millis(80)).await;
    let (st, _, body) =
        http_req(lobby.addr, "GET", "/api/v1/rooms/team-war/players", &[], &[]).await;
    assert_eq!(st, 200);
    let plist: serde_json::Value = serde_json::from_slice(&body).unwrap();
    assert_eq!(plist["players"].as_array().unwrap().len(), 0);

    // 10. Room player cap (=2) -> 3rd join returns 503
    for name in ["P1", "P2"] {
        let (st, _, _) = http_req(
            lobby.addr,
            "POST",
            "/api/v1/rooms/team-war/join",
            &[("Content-Type", "application/json")],
            &serde_json::to_vec(&serde_json::json!({ "callsign": name })).unwrap(),
        )
        .await;
        assert_eq!(st, 201);
    }
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/rooms/team-war/join",
        &[("Content-Type", "application/json")],
        br#"{"callsign":"P3"}"#,
    )
    .await;
    assert_eq!(st, 503);

    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_direct_signaling_enabled_enforces_ssrf_allowlist_and_accepts_public_ips() {
    let mut cfg = test_config();
    cfg.allow_direct_signaling = true;
    cfg.allow_private_direct_targets = false;
    cfg.rate_limit_create_game = 0;
    let lobby = spawn_lobby(cfg).await.unwrap();

    // /api/v1/config reflects allow_direct_signaling = true
    let (st, _, body) = http_req(lobby.addr, "GET", "/api/v1/config", &[], &[]).await;
    assert_eq!(st, 200);
    let pub_cfg: LobbyPublicConfig = serde_json::from_slice(&body).unwrap();
    assert!(pub_cfg.allow_direct_signaling);

    let other_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let other_port = other_listener.local_addr().unwrap().port();

    // Every non-public range and malformed URL must fail with 400 Bad Request even when direct mode is enabled.
    let refused = [
        "http://127.0.0.1:notaport".to_string(),
        "http://::1:27916".to_string(),
        format!("http://127.0.0.1:{}", lobby.addr.port()),
        format!("http://127.0.0.1:{other_port}"),
        format!("http://localhost:{other_port}"),
        format!("http://localhost.:{other_port}"),
        format!("http://sub.localhost:{other_port}"),
        "http://0177.0.0.1:27916".to_string(),
        "http://0x7f000001:27916".to_string(),
        "http://2130706433:27916".to_string(),
        "http://127.1:27916".to_string(),
        "http://2852039166:80".to_string(),
        "http://0xa9fea9fe:80".to_string(),
        "http://0251.0376.0251.0376:80".to_string(),
        "http://[::1]:27916".to_string(),
        "http://10.0.0.1:27916".to_string(),
        "http://172.16.0.1:27916".to_string(),
        "http://172.31.255.254:27916".to_string(),
        "http://192.168.1.1:27916".to_string(),
        "http://169.254.169.254:80".to_string(),
        "http://100.64.0.1:27916".to_string(),
        "http://0.0.0.0:27916".to_string(),
        "http://0.1.2.3:27916".to_string(),
        "http://192.0.2.1:27916".to_string(),
        "http://198.18.0.1:27916".to_string(),
        "http://198.51.100.1:27916".to_string(),
        "http://203.0.113.1:27916".to_string(),
        "http://224.0.0.1:27916".to_string(),
        "http://240.0.0.1:27916".to_string(),
        "http://255.255.255.255:27916".to_string(),
        "http://[fc00::1]:27916".to_string(),
        "http://[fd12:3456::1]:27916".to_string(),
        "http://[fe80::1]:27916".to_string(),
        "http://[::]:27916".to_string(),
        "http://[ff02::1]:27916".to_string(),
        "http://[2001:db8::1]:27916".to_string(),
        "http://[64:ff9b::127.0.0.1]:27916".to_string(),
        "http://[::ffff:127.0.0.1]:27916".to_string(),
        "http://[::ffff:7f00:1]:27916".to_string(),
        "http://[::ffff:10.0.0.1]:27916".to_string(),
        "http://[::ffff:169.254.169.254]:80".to_string(),
        "http://[::ffff:192.168.1.1]:27916".to_string(),
        "http://[::ffff:172.16.0.1]:27916".to_string(),
        "http://[::ffff:0.0.0.0]:27916".to_string(),
        "http://[::ffff:100.64.0.1]:27916".to_string(),
    ];

    for bad_url in refused {
        let (st, _, _) = http_req(
            lobby.addr,
            "POST",
            "/api/v1/games",
            &[("Content-Type", "application/json")],
            &serde_json::to_vec(&serde_json::json!({
                "name": "SSRF Block Check",
                "mission": "anub1m.mis",
                "signaling_mode": "direct",
                "direct_signal_url": bad_url
            }))
            .unwrap(),
        )
        .await;
        assert_eq!(st, 400, "direct_signal_url '{bad_url}' must fail with 400");
    }

    // Relay table with a direct_signal_url must also be rejected (400)
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "name": "Relay With Direct URL",
            "mission": "anub1m.mis",
            "signaling_mode": "relay",
            "direct_signal_url": "http://93.184.216.34:27916"
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 400);

    // Globally routable IPv4 and IPv6 targets are accepted at table creation when direct mode is enabled.
    for public_url in [
        "http://93.184.216.34:27916",
        "http://[2606:4700:4700::1111]:27916",
    ] {
        let (st, _, _) = http_req(
            lobby.addr,
            "POST",
            "/api/v1/games",
            &[("Content-Type", "application/json")],
            &serde_json::to_vec(&serde_json::json!({
                "name": "Public Direct Host",
                "mission": "anub1m.mis",
                "signaling_mode": "direct",
                "direct_signal_url": public_url
            }))
            .unwrap(),
        )
        .await;
        assert_eq!(st, 201, "public direct_signal_url '{public_url}' should succeed");
    }

    drop(other_listener);
    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_direct_proxy_sanitizes_replies_rejects_raw_bodies_and_hides_oracles() {
    let mut cfg = test_config();
    cfg.allow_direct_signaling = true;
    cfg.allow_private_direct_targets = true;
    cfg.offer_timeout = Duration::from_millis(350);
    cfg.rate_limit_create_game = 0;
    cfg.rate_limit_submit_offer = 0;
    let lobby = spawn_lobby(cfg).await.unwrap();

    // Self-proxy loop is STILL blocked with 400 even when private targets are allowed for testing.
    let (st, _, _) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "name": "Self Loop",
            "mission": "anub1m.mis",
            "signaling_mode": "direct",
            "direct_signal_url": format!("http://127.0.0.1:{}", lobby.addr.port())
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(st, 400);

    let offer_body = serde_json::to_vec(&serde_json::json!({
        "guid": OW_OUTWARS_APP_GUID,
        "callsign": "Guest",
        "password": "",
        "sdp": "v=0\r\na=setup:actpass\r\n",
        "candidates": []
    }))
    .unwrap();

    let expected_opaque = serde_json::json!({ "error": OPAQUE_DIRECT_ERROR });

    // Helper: spawn single-response mock HTTP server, register direct table, POST /offer.
    async fn run_mock_case(
        lobby_addr: std::net::SocketAddr,
        offer_body: &[u8],
        raw_http_reply: String,
    ) -> (u16, Vec<u8>) {
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let maddr = listener.local_addr().unwrap();
        let srv = tokio::spawn(async move {
            let (mut sock, _) = listener.accept().await.unwrap();
            let mut buf = [0u8; 4096];
            let _ = sock.read(&mut buf).await;
            let _ = sock.write_all(raw_http_reply.as_bytes()).await;
            let _ = sock.flush().await;
        });

        let (cst, _, cbody) = http_req(
            lobby_addr,
            "POST",
            "/api/v1/games",
            &[("Content-Type", "application/json")],
            &serde_json::to_vec(&serde_json::json!({
                "name": "Sanitized Direct Arena",
                "mission": "anub2m.mis",
                "signaling_mode": "direct",
                "direct_signal_url": format!("http://{maddr}")
            }))
            .unwrap(),
        )
        .await;
        assert_eq!(cst, 201);
        let created: CreateGameResponse = serde_json::from_slice(&cbody).unwrap();

        let (ost, _, obody) = http_req(
            lobby_addr,
            "POST",
            &format!("/api/v1/games/{}/offer", created.game.id),
            &[("Content-Type", "application/json")],
            offer_body,
        )
        .await;
        srv.await.unwrap();
        (ost, obody)
    }

    // 1. Valid answer JSON strips extra fields and keeps lobby's own session metadata (name/mission/guid).
    let valid_json = serde_json::json!({
        "peer_id": 4,
        "host_peer_id": 1,
        "guid": OW_OUTWARS_APP_GUID,
        "name": "SPOOFED_EXFIL_NAME",
        "mission": "SPOOFED_EXFIL_MISSION",
        "secret_metadata": "DO_NOT_EXFIL_999",
        "sdp": "v=0\r\no=- 1 1 IN IP4 127.0.0.1\r\na=setup:active\r\n",
        "candidates": ["a=candidate:1 1 UDP 2130706431 127.0.0.1 50000 typ host"]
    })
    .to_string();
    let (st, body) = run_mock_case(
        lobby.addr,
        &offer_body,
        format!(
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
            valid_json.len(),
            valid_json
        ),
    )
    .await;
    assert_eq!(st, 200);
    let body_str = String::from_utf8(body.clone()).unwrap();
    assert!(!body_str.contains("DO_NOT_EXFIL_999"));
    assert!(!body_str.contains("SPOOFED_EXFIL_NAME"));
    assert!(!body_str.contains("SPOOFED_EXFIL_MISSION"));
    let parsed: Phase3OfferResponse = serde_json::from_slice(&body).unwrap();
    assert_eq!(parsed.peer_id, 4);
    assert_eq!(parsed.name, "Sanitized Direct Arena");
    assert_eq!(parsed.mission, "anub2m.mis");

    // 2. Raw HTML body -> 502 opaque error, zero body leaked.
    let html_body = "<html><body>INTERNAL_ADMIN_SECRET_HTML</body></html>";
    let (st, body) = run_mock_case(
        lobby.addr,
        &offer_body,
        format!(
            "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
            html_body.len(),
            html_body
        ),
    )
    .await;
    assert_eq!(st, 502);
    assert_eq!(serde_json::from_slice::<serde_json::Value>(&body).unwrap(), expected_opaque);

    // 3. Arbitrary non-answer JSON (e.g. cloud metadata) -> 502 opaque error, zero body leaked.
    let meta_json = r#"{"AccessKeyId":"ASIA123456","SecretAccessKey":"SUPER_SECRET_KEY"}"#;
    let (st, body) = run_mock_case(
        lobby.addr,
        &offer_body,
        format!(
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
            meta_json.len(),
            meta_json
        ),
    )
    .await;
    assert_eq!(st, 502);
    assert_eq!(serde_json::from_slice::<serde_json::Value>(&body).unwrap(), expected_opaque);

    // 4. Non-SDP string disguised inside "sdp" -> 502 opaque error.
    let fake_sdp = r#"{"peer_id":2,"sdp":"SECRET_NOT_SDP_DATA","candidates":[]}"#;
    let (st, body) = run_mock_case(
        lobby.addr,
        &offer_body,
        format!(
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
            fake_sdp.len(),
            fake_sdp
        ),
    )
    .await;
    assert_eq!(st, 502);
    assert_eq!(serde_json::from_slice::<serde_json::Value>(&body).unwrap(), expected_opaque);

    // 5. HTTP 302 redirect is NEVER followed -> 502 opaque error.
    let redir_target = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let redir_port = redir_target.local_addr().unwrap().port();
    let redir_hit = Arc::new(AtomicBool::new(false));
    let redir_hit_bg = Arc::clone(&redir_hit);
    let redir_task = tokio::spawn(async move {
        if let Ok(Ok(_)) =
            tokio::time::timeout(Duration::from_millis(250), redir_target.accept()).await
        {
            redir_hit_bg.store(true, Ordering::SeqCst);
        }
    });
    let (st, body) = run_mock_case(
        lobby.addr,
        &offer_body,
        format!(
            "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:{redir_port}/secret\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
        ),
    )
    .await;
    assert_eq!(st, 502);
    assert_eq!(serde_json::from_slice::<serde_json::Value>(&body).unwrap(), expected_opaque);
    let _ = redir_task.await;
    assert!(!redir_hit.load(Ordering::SeqCst), "302 redirect must never be followed");

    // 6. Upstream 500 error body, Content-Length overflow, conflicting Content-Length,
    //    and Transfer-Encoding: chunked are all rejected with the exact same opaque 502 error.
    let err_body = "Internal stack trace: /etc/shadow";
    for bad_http in [
        format!(
            "HTTP/1.1 500 Internal Server Error\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
            err_body.len(),
            err_body
        ),
        "HTTP/1.1 200 OK\r\nContent-Length: 18446744073709551615\r\nConnection: close\r\n\r\n{}".to_string(),
        "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 99\r\nConnection: close\r\n\r\n{}".to_string(),
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n2\r\n{}\r\n0\r\n\r\n".to_string(),
    ] {
        let (st, body) = run_mock_case(lobby.addr, &offer_body, bad_http).await;
        assert_eq!(st, 502);
        assert_eq!(
            serde_json::from_slice::<serde_json::Value>(&body).unwrap(),
            expected_opaque
        );
    }

    // 7. Closed port (Connection refused) -> 502 opaque error, ZERO OS error / port detail.
    let closed = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let closed_port = closed.local_addr().unwrap().port();
    drop(closed);
    let (cst, _, cbody) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "name": "Closed Port Target",
            "mission": "anub1m.mis",
            "signaling_mode": "direct",
            "direct_signal_url": format!("http://127.0.0.1:{closed_port}")
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(cst, 201);
    let closed_game: CreateGameResponse = serde_json::from_slice(&cbody).unwrap();
    let (st_closed, _, body_closed) = http_req(
        lobby.addr,
        "POST",
        &format!("/api/v1/games/{}/offer", closed_game.game.id),
        &[("Content-Type", "application/json")],
        &offer_body,
    )
    .await;
    assert_eq!(st_closed, 502);
    let closed_text = String::from_utf8(body_closed.clone()).unwrap();
    assert!(!closed_text.to_ascii_lowercase().contains("connection refused"));
    assert!(!closed_text.contains(&closed_port.to_string()));
    assert_eq!(
        serde_json::from_slice::<serde_json::Value>(&body_closed).unwrap(),
        expected_opaque
    );

    // 8. Hanging/unresponsive port (timeout) returns the EXACT SAME 502 opaque error (no port-scan oracle).
    let hang_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let hang_addr = hang_listener.local_addr().unwrap();
    let hang_task = tokio::spawn(async move {
        if let Ok((_sock, _)) = hang_listener.accept().await {
            tokio::time::sleep(Duration::from_millis(600)).await;
        }
    });
    let (cst, _, cbody) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "name": "Timeout Port Target",
            "mission": "anub1m.mis",
            "signaling_mode": "direct",
            "direct_signal_url": format!("http://{hang_addr}")
        }))
        .unwrap(),
    )
    .await;
    assert_eq!(cst, 201);
    let hang_game: CreateGameResponse = serde_json::from_slice(&cbody).unwrap();
    let (st_hang, _, body_hang) = http_req(
        lobby.addr,
        "POST",
        &format!("/api/v1/games/{}/offer", hang_game.game.id),
        &[("Content-Type", "application/json")],
        &offer_body,
    )
    .await;
    assert_eq!(st_hang, st_closed);
    assert_eq!(body_hang, body_closed);
    let _ = hang_task.await;

    lobby.shutdown().await.unwrap();
}
