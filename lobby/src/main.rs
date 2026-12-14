use ow_lobby::model::OW_NET_DEFAULT_LOBBY_PORT;
use ow_lobby::run_server;
use ow_lobby::state::LobbyConfig;
use std::path::PathBuf;
use std::time::Duration;

fn parse_ice_csv(raw: &str) -> Vec<String> {
    raw.split([',', ';'])
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
        .collect()
}

fn print_usage() {
    eprintln!(
        "Outwars Dropzone (ow-lobby {})\n\
         Zone-style lobby, chat, custom .MIS hosting, and WebRTC SDP/ICE signalling service.\n\n\
         OPTIONS:\n\
           --bind <IP>              Bind address (env: OW_LOBBY_BIND, default: 0.0.0.0)\n\
           --port <PORT>            Listen TCP port (env: OW_LOBBY_PORT, default: {OW_NET_DEFAULT_LOBBY_PORT})\n\
           --public-url <URL>       Public base URL for signal/join links (env: OW_LOBBY_PUBLIC_URL)\n\
           --wasm-url <URL>         Browser WASM client base URL (env: OW_LOBBY_WASM_URL, default: /play/)\n\
           --data-dir <DIR>         Optional persistent storage dir for custom .MIS uploads (env: OW_LOBBY_DATA_DIR)\n\
           --ice-servers <CSV>      Comma-separated STUN/TURN URIs (env: OW_LOBBY_ICE_SERVERS or OW_ICE_SERVERS)\n\
           --game-ttl-secs <SECS>   Game listing expiry TTL in seconds (env: OW_LOBBY_GAME_TTL_SECS, default: 60)\n\
           --offer-timeout-ms <MS>  Sync /offer wait timeout in ms (env: OW_LOBBY_OFFER_TIMEOUT_MS, default: 4500)\n\
           -h, --help               Show this help\n",
        env!("CARGO_PKG_VERSION")
    );
}

fn load_config_from_env_and_args() -> Result<Option<LobbyConfig>, String> {
    let mut cfg = LobbyConfig::default();

    if let Ok(v) = std::env::var("OW_LOBBY_BIND") {
        if !v.trim().is_empty() {
            cfg.bind_addr = v.trim().to_string();
        }
    }
    if let Ok(v) = std::env::var("OW_LOBBY_PORT") {
        if !v.trim().is_empty() {
            cfg.port = v
                .trim()
                .parse()
                .map_err(|_| format!("invalid OW_LOBBY_PORT: {v}"))?;
        }
    }
    if let Ok(v) = std::env::var("OW_LOBBY_PUBLIC_URL") {
        if !v.trim().is_empty() {
            cfg.public_base_url = Some(v.trim().to_string());
        }
    }
    if let Ok(v) = std::env::var("OW_LOBBY_WASM_URL") {
        if !v.trim().is_empty() {
            cfg.wasm_client_url = v.trim().to_string();
        }
    }
    if let Ok(v) = std::env::var("OW_LOBBY_DATA_DIR") {
        if !v.trim().is_empty() {
            cfg.data_dir = Some(PathBuf::from(v.trim()));
        }
    }
    if let Ok(v) = std::env::var("OW_LOBBY_ICE_SERVERS").or_else(|_| std::env::var("OW_ICE_SERVERS")) {
        cfg.default_ice_servers = parse_ice_csv(&v);
    }
    if let Ok(v) = std::env::var("OW_LOBBY_GAME_TTL_SECS") {
        if !v.trim().is_empty() {
            let secs: u64 = v
                .trim()
                .parse()
                .map_err(|_| format!("invalid OW_LOBBY_GAME_TTL_SECS: {v}"))?;
            cfg.game_ttl = Duration::from_secs(secs.max(1));
        }
    }
    if let Ok(v) = std::env::var("OW_LOBBY_OFFER_TIMEOUT_MS") {
        if !v.trim().is_empty() {
            let ms: u64 = v
                .trim()
                .parse()
                .map_err(|_| format!("invalid OW_LOBBY_OFFER_TIMEOUT_MS: {v}"))?;
            cfg.offer_timeout = Duration::from_millis(ms.max(100));
        }
    }

    let mut args = std::env::args().skip(1);
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "-h" | "--help" => {
                print_usage();
                return Ok(None);
            }
            "--bind" => {
                cfg.bind_addr = args
                    .next()
                    .ok_or_else(|| "--bind requires a value".to_string())?;
            }
            "--port" => {
                let raw = args
                    .next()
                    .ok_or_else(|| "--port requires a value".to_string())?;
                cfg.port = raw
                    .parse()
                    .map_err(|_| format!("invalid --port value: {raw}"))?;
            }
            "--public-url" => {
                cfg.public_base_url = Some(
                    args.next()
                        .ok_or_else(|| "--public-url requires a value".to_string())?,
                );
            }
            "--wasm-url" => {
                cfg.wasm_client_url = args
                    .next()
                    .ok_or_else(|| "--wasm-url requires a value".to_string())?;
            }
            "--data-dir" => {
                cfg.data_dir = Some(PathBuf::from(
                    args.next()
                        .ok_or_else(|| "--data-dir requires a value".to_string())?,
                ));
            }
            "--ice-servers" => {
                let raw = args
                    .next()
                    .ok_or_else(|| "--ice-servers requires a value".to_string())?;
                cfg.default_ice_servers = parse_ice_csv(&raw);
            }
            "--game-ttl-secs" => {
                let raw = args
                    .next()
                    .ok_or_else(|| "--game-ttl-secs requires a value".to_string())?;
                let secs: u64 = raw
                    .parse()
                    .map_err(|_| format!("invalid --game-ttl-secs value: {raw}"))?;
                cfg.game_ttl = Duration::from_secs(secs.max(1));
            }
            "--offer-timeout-ms" => {
                let raw = args
                    .next()
                    .ok_or_else(|| "--offer-timeout-ms requires a value".to_string())?;
                let ms: u64 = raw
                    .parse()
                    .map_err(|_| format!("invalid --offer-timeout-ms value: {raw}"))?;
                cfg.offer_timeout = Duration::from_millis(ms.max(100));
            }
            other => return Err(format!("unknown argument: {other}")),
        }
    }

    Ok(Some(cfg))
}

async fn shutdown_signal() {
    let ctrl_c = async {
        let _ = tokio::signal::ctrl_c().await;
    };

    #[cfg(unix)]
    let terminate = async {
        if let Ok(mut sig) =
            tokio::signal::unix::signal(tokio::signal::unix::SignalKind::terminate())
        {
            sig.recv().await;
        }
    };

    #[cfg(not(unix))]
    let terminate = std::future::pending::<()>();

    tokio::select! {
        _ = ctrl_c => {}
        _ = terminate => {}
    }
}

#[tokio::main]
async fn main() {
    tracing_subscriber::fmt()
        .with_env_filter(
            tracing_subscriber::EnvFilter::try_from_default_env()
                .unwrap_or_else(|_| tracing_subscriber::EnvFilter::new("info")),
        )
        .init();

    let cfg = match load_config_from_env_and_args() {
        Ok(Some(c)) => c,
        Ok(None) => return,
        Err(e) => {
            eprintln!("error: {e}");
            std::process::exit(2);
        }
    };

    if let Err(e) = run_server(cfg, shutdown_signal()).await {
        tracing::error!("Outwars Dropzone failed: {e}");
        std::process::exit(1);
    }
}
