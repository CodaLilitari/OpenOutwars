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

fn parse_bool_flag(raw: &str, name: &str) -> Result<bool, String> {
    match raw.trim().to_ascii_lowercase().as_str() {
        "1" | "true" | "yes" | "on" => Ok(true),
        "0" | "false" | "no" | "off" | "" => Ok(false),
        other => Err(format!(
            "invalid {name}: '{other}' (expected true/false or 1/0)"
        )),
    }
}

fn print_usage() {
    eprintln!(
        "Outwars Dropzone (ow-lobby {ver})\n\
Zone-style lobby, chat, custom .MIS hosting, and WebRTC SDP/ICE signalling service.\n\n\
OPTIONS:\n\
  --bind <IP>                   Bind address (env: OW_LOBBY_BIND, default: 0.0.0.0)\n\
  --port <PORT>                 Listen TCP port (env: OW_LOBBY_PORT, default: {port})\n\
  --public-url <URL>            Public base URL for signal/join links (env: OW_LOBBY_PUBLIC_URL)\n\
  --wasm-url <URL>              Browser WASM client base URL (env: OW_LOBBY_WASM_URL, default: /play/)\n\
  --data-dir <DIR>              Optional persistent storage dir for custom .MIS uploads (env: OW_LOBBY_DATA_DIR)\n\
  --ice-servers <CSV>           Comma-separated STUN/TURN URIs (env: OW_LOBBY_ICE_SERVERS or OW_ICE_SERVERS)\n\
  --game-ttl-secs <SECS>        Game listing expiry TTL in seconds (env: OW_LOBBY_GAME_TTL_SECS, default: 60)\n\
  --offer-timeout-ms <MS>       Sync /offer wait timeout in ms (env: OW_LOBBY_OFFER_TIMEOUT_MS, default: 4500)\n\
  --allow-direct-signaling      Enable direct-mode HTTP offer forwarding to public IPs only\n\
                                (env: OW_LOBBY_ALLOW_DIRECT_SIGNALING, default: false; relay mode handles NAT)\n\
  --disable-direct-signaling    Explicitly disable direct-mode signalling (overrides env)\n\
  -h, --help                    Show this help\n",
        ver = env!("CARGO_PKG_VERSION"),
        port = OW_NET_DEFAULT_LOBBY_PORT
    );
}

fn parse_config_from_env_and_args<F, I>(get_env: F, args: I) -> Result<Option<LobbyConfig>, String>
where
    F: Fn(&str) -> Option<String>,
    I: IntoIterator<Item = String>,
{
    let mut cfg = LobbyConfig::default();

    if let Some(v) = get_env("OW_LOBBY_BIND") {
        if !v.trim().is_empty() {
            cfg.bind_addr = v.trim().to_string();
        }
    }
    if let Some(v) = get_env("OW_LOBBY_PORT") {
        if !v.trim().is_empty() {
            cfg.port = v
                .trim()
                .parse()
                .map_err(|_| format!("invalid OW_LOBBY_PORT: {v}"))?;
        }
    }
    if let Some(v) = get_env("OW_LOBBY_PUBLIC_URL") {
        if !v.trim().is_empty() {
            cfg.public_base_url = Some(v.trim().to_string());
        }
    }
    if let Some(v) = get_env("OW_LOBBY_WASM_URL") {
        if !v.trim().is_empty() {
            cfg.wasm_client_url = v.trim().to_string();
        }
    }
    if let Some(v) = get_env("OW_LOBBY_DATA_DIR") {
        if !v.trim().is_empty() {
            cfg.data_dir = Some(PathBuf::from(v.trim()));
        }
    }
    if let Some(v) = get_env("OW_LOBBY_ICE_SERVERS").or_else(|| get_env("OW_ICE_SERVERS")) {
        cfg.default_ice_servers = parse_ice_csv(&v);
    }
    if let Some(v) = get_env("OW_LOBBY_GAME_TTL_SECS") {
        if !v.trim().is_empty() {
            let secs: u64 = v
                .trim()
                .parse()
                .map_err(|_| format!("invalid OW_LOBBY_GAME_TTL_SECS: {v}"))?;
            cfg.game_ttl = Duration::from_secs(secs.max(1));
        }
    }
    if let Some(v) = get_env("OW_LOBBY_OFFER_TIMEOUT_MS") {
        if !v.trim().is_empty() {
            let ms: u64 = v
                .trim()
                .parse()
                .map_err(|_| format!("invalid OW_LOBBY_OFFER_TIMEOUT_MS: {v}"))?;
            cfg.offer_timeout = Duration::from_millis(ms.max(100));
        }
    }
    if let Some(v) = get_env("OW_LOBBY_ALLOW_DIRECT_SIGNALING") {
        cfg.allow_direct_signaling = parse_bool_flag(&v, "OW_LOBBY_ALLOW_DIRECT_SIGNALING")?;
    }

    let mut iter = args.into_iter();
    while let Some(arg) = iter.next() {
        match arg.as_str() {
            "-h" | "--help" => {
                print_usage();
                return Ok(None);
            }
            "--bind" => {
                cfg.bind_addr = iter
                    .next()
                    .ok_or_else(|| "--bind requires a value".to_string())?;
            }
            "--port" => {
                let raw = iter
                    .next()
                    .ok_or_else(|| "--port requires a value".to_string())?;
                cfg.port = raw
                    .parse()
                    .map_err(|_| format!("invalid --port value: {raw}"))?;
            }
            "--public-url" => {
                cfg.public_base_url = Some(
                    iter.next()
                        .ok_or_else(|| "--public-url requires a value".to_string())?,
                );
            }
            "--wasm-url" => {
                cfg.wasm_client_url = iter
                    .next()
                    .ok_or_else(|| "--wasm-url requires a value".to_string())?;
            }
            "--data-dir" => {
                cfg.data_dir = Some(PathBuf::from(
                    iter.next()
                        .ok_or_else(|| "--data-dir requires a value".to_string())?,
                ));
            }
            "--ice-servers" => {
                let raw = iter
                    .next()
                    .ok_or_else(|| "--ice-servers requires a value".to_string())?;
                cfg.default_ice_servers = parse_ice_csv(&raw);
            }
            "--game-ttl-secs" => {
                let raw = iter
                    .next()
                    .ok_or_else(|| "--game-ttl-secs requires a value".to_string())?;
                let secs: u64 = raw
                    .parse()
                    .map_err(|_| format!("invalid --game-ttl-secs value: {raw}"))?;
                cfg.game_ttl = Duration::from_secs(secs.max(1));
            }
            "--offer-timeout-ms" => {
                let raw = iter
                    .next()
                    .ok_or_else(|| "--offer-timeout-ms requires a value".to_string())?;
                let ms: u64 = raw
                    .parse()
                    .map_err(|_| format!("invalid --offer-timeout-ms value: {raw}"))?;
                cfg.offer_timeout = Duration::from_millis(ms.max(100));
            }
            "--allow-direct-signaling" => {
                cfg.allow_direct_signaling = true;
            }
            "--disable-direct-signaling" | "--no-direct-signaling" => {
                cfg.allow_direct_signaling = false;
            }
            other => {
                if let Some(val) = other.strip_prefix("--allow-direct-signaling=") {
                    cfg.allow_direct_signaling =
                        parse_bool_flag(val, "--allow-direct-signaling")?;
                } else {
                    return Err(format!("unknown argument: {other}"));
                }
            }
        }
    }

    // Never enable private direct targets from CLI/env.
    cfg.allow_private_direct_targets = false;

    Ok(Some(cfg))
}

fn load_config_from_env_and_args() -> Result<Option<LobbyConfig>, String> {
    parse_config_from_env_and_args(|k| std::env::var(k).ok(), std::env::args().skip(1))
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

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashMap;

    fn parse_with(
        env_pairs: &[(&str, &str)],
        args: &[&str],
    ) -> Result<Option<LobbyConfig>, String> {
        let env: HashMap<String, String> = env_pairs
            .iter()
            .map(|(k, v)| ((*k).to_string(), (*v).to_string()))
            .collect();
        parse_config_from_env_and_args(
            |k| env.get(k).cloned(),
            args.iter().map(|s| (*s).to_string()),
        )
    }

    #[test]
    fn direct_signaling_defaults_off_for_public_and_loopback_binds() {
        let def = parse_with(&[], &[]).unwrap().unwrap();
        assert_eq!(def.bind_addr, "0.0.0.0");
        assert!(!def.allow_direct_signaling);
        assert!(!def.allow_private_direct_targets);

        let local = parse_with(&[], &["--bind", "127.0.0.1"]).unwrap().unwrap();
        assert_eq!(local.bind_addr, "127.0.0.1");
        assert!(!local.allow_direct_signaling);
        assert!(!local.allow_private_direct_targets);
    }

    #[test]
    fn direct_signaling_cli_and_env_switches_work() {
        let via_env = parse_with(&[("OW_LOBBY_ALLOW_DIRECT_SIGNALING", "true")], &[])
            .unwrap()
            .unwrap();
        assert!(via_env.allow_direct_signaling);
        assert!(!via_env.allow_private_direct_targets);

        let overridden = parse_with(
            &[("OW_LOBBY_ALLOW_DIRECT_SIGNALING", "1")],
            &["--disable-direct-signaling"],
        )
        .unwrap()
        .unwrap();
        assert!(!overridden.allow_direct_signaling);

        let via_flag = parse_with(&[], &["--allow-direct-signaling"])
            .unwrap()
            .unwrap();
        assert!(via_flag.allow_direct_signaling);
        assert!(!via_flag.allow_private_direct_targets);

        let via_eq = parse_with(&[], &["--allow-direct-signaling=false"])
            .unwrap()
            .unwrap();
        assert!(!via_eq.allow_direct_signaling);

        assert!(parse_with(&[("OW_LOBBY_ALLOW_DIRECT_SIGNALING", "maybe")], &[]).is_err());
    }
}
