pub mod http_proxy;
pub mod mission;
pub mod model;
pub mod routes;
pub mod state;

use crate::routes::build_router;
use crate::state::{LobbyConfig, LobbyState};
use std::future::Future;
use std::net::SocketAddr;
use std::sync::Arc;
use std::time::Duration;
use tokio::net::TcpListener;
use tokio::sync::watch;

pub struct RunningLobby {
    pub addr: SocketAddr,
    pub state: Arc<LobbyState>,
    shutdown_tx: Option<watch::Sender<bool>>,
    server_task: tokio::task::JoinHandle<Result<(), std::io::Error>>,
}

impl RunningLobby {
    pub fn base_url(&self) -> String {
        format!("http://{}", self.addr)
    }

    pub async fn shutdown(mut self) -> Result<(), std::io::Error> {
        if let Some(tx) = self.shutdown_tx.take() {
            let _ = tx.send(true);
        }
        match self.server_task.await {
            Ok(res) => res,
            Err(join_err) => Err(std::io::Error::other(format!(
                "lobby server task panicked: {join_err}"
            ))),
        }
    }
}

/// Bind and spawn an Outwars Dropzone server with background TTL reaper and graceful shutdown.
pub async fn spawn_lobby(config: LobbyConfig) -> Result<RunningLobby, Box<dyn std::error::Error + Send + Sync>> {
    let bind_target = format!("{}:{}", config.bind_addr, config.port);
    let listener = TcpListener::bind(&bind_target).await?;
    let addr = listener.local_addr()?;

    let state = LobbyState::new(config)?;
    state.set_bound_port(addr.port()).await;

    let (shutdown_tx, mut shutdown_rx) = watch::channel(false);
    let reaper_state = Arc::clone(&state);
    let mut reaper_rx = shutdown_rx.clone();

    let ttl = reaper_state.config().game_ttl;
    let tick = (ttl / 4)
        .clamp(Duration::from_millis(50), Duration::from_secs(5));

    let reaper_handle = tokio::spawn(async move {
        let mut interval = tokio::time::interval(tick);
        interval.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Skip);
        loop {
            tokio::select! {
                _ = interval.tick() => {
                    let _ = reaper_state.reap_expired().await;
                }
                _ = reaper_rx.changed() => {
                    if *reaper_rx.borrow() {
                        break;
                    }
                }
            }
        }
    });

    let app = build_router(Arc::clone(&state));
    let server_task = tokio::spawn(async move {
        let res = axum::serve(
            listener,
            app.into_make_service_with_connect_info::<SocketAddr>(),
        )
        .with_graceful_shutdown(async move {
            while !*shutdown_rx.borrow() {
                if shutdown_rx.changed().await.is_err() {
                    break;
                }
            }
        })
        .await;
        let _ = reaper_handle.await;
        res
    });

    Ok(RunningLobby {
        addr,
        state,
        shutdown_tx: Some(shutdown_tx),
        server_task,
    })
}

/// Run the Outwars Dropzone server until `shutdown_signal` resolves.
pub async fn run_server<F>(
    config: LobbyConfig,
    shutdown_signal: F,
) -> Result<SocketAddr, Box<dyn std::error::Error + Send + Sync>>
where
    F: Future<Output = ()> + Send + 'static,
{
    let direct_enabled = config.allow_direct_signaling;
    let running = spawn_lobby(config).await?;
    let addr = running.addr;
    tracing::info!(
        "Outwars Dropzone listening on http://{addr} (GUID {}, direct_signaling={direct_enabled})",
        model::OW_OUTWARS_APP_GUID
    );
    shutdown_signal.await;
    tracing::info!("Shutdown signal received; draining connections...");
    running.shutdown().await?;
    tracing::info!("Outwars Dropzone stopped cleanly.");
    Ok(addr)
}
