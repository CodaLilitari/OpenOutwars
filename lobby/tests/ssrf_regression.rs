//! Issue #8 SSRF regression tests for `ow-lobby`.
//!
//! Intentionally uses only the public lobby API present since `7ccc38d` (`spawn_lobby`,
//! `LobbyConfig::default`, `CreateGameResponse`, `OW_OUTWARS_APP_GUID`) so this exact file
//! compiles and executes verbatim against `7ccc38d` (where every test fails) and against
//! the fixed code (where every test passes).

use ow_lobby::model::{CreateGameResponse, OW_OUTWARS_APP_GUID};
use ow_lobby::spawn_lobby;
use ow_lobby::state::LobbyConfig;
use std::net::{IpAddr, Ipv4Addr, Ipv6Addr, SocketAddr};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};

fn connectable_addr(bound: SocketAddr) -> SocketAddr {
    match bound.ip() {
        IpAddr::V4(v4) if v4.is_unspecified() => {
            SocketAddr::new(IpAddr::V4(Ipv4Addr::LOCALHOST), bound.port())
        }
        IpAddr::V6(v6) if v6.is_unspecified() => {
            SocketAddr::new(IpAddr::V6(Ipv6Addr::LOCALHOST), bound.port())
        }
        _ => bound,
    }
}

async fn http_req(
    addr: SocketAddr,
    method: &str,
    path: &str,
    headers: &[(&str, &str)],
    body: &[u8],
) -> (u16, Vec<u8>) {
    let target = connectable_addr(addr);
    let mut stream = TcpStream::connect(target).await.expect("connect test lobby");
    let mut req = format!(
        "{method} {path} HTTP/1.1\r\nHost: {target}\r\nContent-Length: {}\r\nConnection: close\r\n",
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
    let status_line = head.lines().next().unwrap();
    let status: u16 = status_line
        .split_whitespace()
        .nth(1)
        .unwrap()
        .parse()
        .unwrap();
    (status, raw[split + 4..].to_vec())
}

#[tokio::test]
async fn test_issue8_default_0000_disables_direct_mode() {
    // Default LobbyConfig binds 0.0.0.0 (public interface). Direct mode MUST be OFF by default.
    let cfg = LobbyConfig {
        port: 0,
        ..LobbyConfig::default()
    };
    assert_eq!(cfg.bind_addr, "0.0.0.0");
    let lobby = spawn_lobby(cfg).await.unwrap();

    let decoy = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let decoy_port = decoy.local_addr().unwrap().port();

    for url in [
        format!("http://127.0.0.1:{decoy_port}"),
        "http://93.184.216.34:27916".to_string(),
    ] {
        let (st, body) = http_req(
            lobby.addr,
            "POST",
            "/api/v1/games",
            &[("Content-Type", "application/json")],
            &serde_json::to_vec(&serde_json::json!({
                "name": "Direct Default Check",
                "mission": "anub1m.mis",
                "signaling_mode": "direct",
                "direct_signal_url": url
            }))
            .unwrap(),
        )
        .await;
        assert!(
            st == 403 || st == 400,
            "default 0.0.0.0 lobby must reject direct-mode table for '{url}', got HTTP {st}: {}",
            String::from_utf8_lossy(&body)
        );
    }

    drop(decoy);
    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_issue8_rejects_every_refused_ip_range() {
    let mut cfg = LobbyConfig::default();
    cfg.bind_addr = "127.0.0.1".to_string();
    cfg.port = 0;
    cfg.rate_limit_create_game = 0;
    let lobby = spawn_lobby(cfg).await.unwrap();

    let other_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let other_port = other_listener.local_addr().unwrap().port();
    assert_ne!(other_port, lobby.addr.port());

    let refused_urls = [
        // Loopback (different port from lobby, IPv4/hostname/IPv6)
        format!("http://127.0.0.1:{other_port}"),
        format!("http://localhost:{other_port}"),
        "http://[::1]:27916".to_string(),
        // RFC 1918 private
        "http://10.0.0.1:27916".to_string(),
        "http://172.16.0.1:27916".to_string(),
        "http://192.168.1.1:27916".to_string(),
        // Link-local & cloud instance metadata
        "http://169.254.169.254:80".to_string(),
        "http://[fe80::1]:27916".to_string(),
        // Unique-local IPv6
        "http://[fc00::1]:27916".to_string(),
        "http://[fd12:3456::1]:27916".to_string(),
        // Unspecified
        "http://0.0.0.0:27916".to_string(),
        "http://[::]:27916".to_string(),
        // CGNAT, multicast, broadcast
        "http://100.64.0.1:27916".to_string(),
        "http://224.0.0.1:27916".to_string(),
        "http://255.255.255.255:27916".to_string(),
        // IPv4-mapped IPv6
        "http://[::ffff:127.0.0.1]:27916".to_string(),
        "http://[::ffff:10.0.0.1]:27916".to_string(),
        "http://[::ffff:169.254.169.254]:80".to_string(),
        "http://[::ffff:192.168.1.1]:27916".to_string(),
        "http://[::ffff:172.16.0.1]:27916".to_string(),
        "http://[::ffff:0.0.0.0]:27916".to_string(),
    ];

    let mut accepted = Vec::new();
    for url in refused_urls {
        let (st, _body) = http_req(
            lobby.addr,
            "POST",
            "/api/v1/games",
            &[("Content-Type", "application/json")],
            &serde_json::to_vec(&serde_json::json!({
                "name": "Refused Range Probe",
                "mission": "anub1m.mis",
                "signaling_mode": "direct",
                "direct_signal_url": url
            }))
            .unwrap(),
        )
        .await;
        if st != 400 && st != 403 {
            accepted.push(format!("{url} -> HTTP {st}"));
        }
    }
    assert!(
        accepted.is_empty(),
        "expected every refused range to fail (400/403), but {} were accepted: {}",
        accepted.len(),
        accepted.join(", ")
    );

    drop(other_listener);
    lobby.shutdown().await.unwrap();
}

#[tokio::test]
async fn test_issue8_blocks_loopback_exfil_and_connection_refused_oracle() {
    let mut cfg = LobbyConfig::default();
    cfg.bind_addr = "127.0.0.1".to_string();
    cfg.port = 0;
    cfg.offer_timeout = Duration::from_millis(1000);
    let lobby = spawn_lobby(cfg).await.unwrap();

    // 1. Internal HTTP service standing in for an admin/metadata endpoint on another loopback port.
    let internal_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let internal_port = internal_listener.local_addr().unwrap().port();
    let internal_hit = Arc::new(AtomicBool::new(false));
    let internal_hit_bg = Arc::clone(&internal_hit);
    let internal_task = tokio::spawn(async move {
        if let Ok(Ok((mut sock, _))) =
            tokio::time::timeout(Duration::from_millis(400), internal_listener.accept()).await
        {
            internal_hit_bg.store(true, Ordering::SeqCst);
            let mut req_buf = [0u8; 2048];
            let _ = sock.read(&mut req_buf).await;
            let secret = "<html>SECRET_INTERNAL_SERVICE_DATA_42</html>";
            let resp = format!(
                "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                secret.len(),
                secret
            );
            let _ = sock.write_all(resp.as_bytes()).await;
        }
    });

    // 2. Guaranteed closed loopback port (tests port-scan / "Connection refused" oracle).
    let closed_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let closed_port = closed_listener.local_addr().unwrap().port();
    drop(closed_listener);

    let offer_payload = serde_json::to_vec(&serde_json::json!({
        "guid": OW_OUTWARS_APP_GUID,
        "callsign": "Probe",
        "password": "",
        "sdp": "v=0\r\na=setup:actpass\r\n",
        "candidates": []
    }))
    .unwrap();

    let mut issues = Vec::new();

    // Attempt internal-service SSRF
    let (st_internal, body_internal) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "name": "SSRF Exfil Probe",
            "mission": "anub1m.mis",
            "signaling_mode": "direct",
            "direct_signal_url": format!("http://127.0.0.1:{internal_port}/admin")
        }))
        .unwrap(),
    )
    .await;
    if st_internal == 201 {
        let created: CreateGameResponse = serde_json::from_slice(&body_internal).unwrap();
        let (_ost, obody) = http_req(
            lobby.addr,
            "POST",
            &format!("/api/v1/games/{}/offer", created.game.id),
            &[("Content-Type", "application/json")],
            &offer_payload,
        )
        .await;
        let text = String::from_utf8_lossy(&obody);
        if text.contains("SECRET_INTERNAL_SERVICE_DATA_42") {
            issues.push(format!("raw internal response exfiltrated: {text}"));
        }
    }
    if st_internal != 400 && st_internal != 403 {
        issues.push(format!(
            "direct table targeting 127.0.0.1:{internal_port} returned HTTP {st_internal}"
        ));
    }

    // Attempt closed-port oracle
    let (st_closed, body_closed) = http_req(
        lobby.addr,
        "POST",
        "/api/v1/games",
        &[("Content-Type", "application/json")],
        &serde_json::to_vec(&serde_json::json!({
            "name": "Port Scan Oracle Probe",
            "mission": "anub1m.mis",
            "signaling_mode": "direct",
            "direct_signal_url": format!("http://127.0.0.1:{closed_port}")
        }))
        .unwrap(),
    )
    .await;
    if st_closed == 201 {
        let created: CreateGameResponse = serde_json::from_slice(&body_closed).unwrap();
        let (_ost, obody) = http_req(
            lobby.addr,
            "POST",
            &format!("/api/v1/games/{}/offer", created.game.id),
            &[("Content-Type", "application/json")],
            &offer_payload,
        )
        .await;
        let text = String::from_utf8_lossy(&obody);
        if text.to_ascii_lowercase().contains("connection refused")
            || text.contains(&closed_port.to_string())
        {
            issues.push(format!("port-scan connect error leaked: {text}"));
        }
    }
    if st_closed != 400 && st_closed != 403 {
        issues.push(format!(
            "direct table targeting closed 127.0.0.1:{closed_port} returned HTTP {st_closed}"
        ));
    }

    let _ = internal_task.await;
    if internal_hit.load(Ordering::SeqCst) {
        issues.push("internal loopback service was contacted by ow-lobby".to_string());
    }
    assert!(issues.is_empty(), "Issue #8 violations: {}", issues.join(" | "));

    lobby.shutdown().await.unwrap();
}
