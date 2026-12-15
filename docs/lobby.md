# Outwars Dropzone — Open-Source Zone-Style Lobby & WebRTC Signalling Service

**Outwars Dropzone** (`ow-lobby`, source in `lobby/`) is OpenOutwars' unified, self-hostable multiplayer lobby, live room chat server, custom `.MIS` mission host, and WebRTC SDP/ICE signalling relay ([roadmap.md](roadmap.md#down-the-road-a-zone-style-lobby), [multiplayer.md](multiplayer.md#no-port-forwarding)).

It evokes the classic 1998 Internet Gaming Zone room/chat/game-table experience using **original branding and vector artwork** (zero Microsoft, MSN, or Gaming Zone trademarks or logos) compiled into a **single self-contained Rust binary** (`axum` + `tokio`, zero external CDN dependencies).

> **[Issue #8](https://github.com/CodaLilitari/OpenOutwars/issues/8) (fixed after `v0.1.0`):** `signaling_mode: "direct"` is off unless the lobby is started with `--allow-direct-signaling`. When it is on, the lobby resolves the target, refuses loopback, private, link-local and IPv4-mapped addresses, and connects only to the address it checked. The `v0.1.0` release bundles contain the earlier build, which forwards to any address: do not expose that build to untrusted clients.

---

## 1. Architecture & Protocol Compatibility

One binary serves both:

1. **Human & Browser Lobby (`/` + `/api/v1/*` + `/ws/rooms/{room}`):**
   - Five built-in Zone-style staging rooms: **Drop Bay Alpha**, **Free For All**, **Team War**, **Capture the Flag**, and **Custom Missions**.
   - Live pilot presence rosters and real-time room chat over WebSocket (`/ws/rooms/{room_id}`) with automatic HTTP polling fallback (`GET /api/v1/rooms/{room_id}/chat?since=<seq>`).
   - Active game table directory with mode/room/search/open filters, visual player slot pips, password lock indicators (passwords are never returned in public listings), ICE/STUN/TURN configuration, one-click browser WebAssembly join URLs, and copyable Phase 3 `OW_NET_SIGNAL` / `openoutwars://` join links.
   - Automatic TTL expiry reaper removes stale tables (default `60 s`) and idle HTTP-only presence entries.

2. **Phase 3 Desktop (`libdatachannel`) & Phase 4 Browser WebRTC Signalling:**
   - **Wire-compatible** with `src/net/ow_net_lan_signal.c` and `src/net/ow_net_webrtc.cpp`:
     - Validates the Outwars retail/trial DirectPlay application GUID `{AC660000-8AF9-11D0-A8BC-00A0C9008A48}`.
     - Emits flat top-level (`depth == 1`) JSON keys with `Content-Length` responses (no chunked transfer encoding) so Phase 3's micro-HTTP client parses responses verbatim.
     - Preserves Phase 3's exact HTTP status mapping: `200` (`OW_NET_OK`), `403` (`OW_NET_ERR_AUTH`), `503` (`OW_NET_ERR_FULL`), `404` (`OW_NET_ERR_NOT_FOUND`).
   - Supports **two signalling topologies** on the same service:
     - **Lobby Relay (`signaling_mode: "relay"`, default, NAT-friendly, zero port forwarding):** Guest submits `POST /api/v1/games/{id}/offer` (or root `POST /offer`), which holds open asynchronously while the host long-polls `GET /api/v1/games/{id}/poll-offers?wait_ms=...` and answers via `POST /api/v1/games/{id}/answer`. Browser clients can optionally pass `?mode=async` to receive `202 Accepted` and poll `GET /api/v1/games/{id}/offers/{offer_id}`.
     - **Host Direct Proxy (`signaling_mode: "direct"`, opt-in only via `--allow-direct-signaling` / `OW_LOBBY_ALLOW_DIRECT_SIGNALING=true`):** Disabled by default (`403 Forbidden`) because relay mode already handles NAT traversal without outbound server requests. When explicitly enabled, `ow-lobby` resolves `direct_signal_url` via `tokio::net::lookup_host`, refuses any non-public address (loopback, RFC 1918 private, link-local, unique-local, unspecified, CGNAT, multicast, broadcast, documentation/reserved, and IPv4-mapped IPv6 variants), connects directly to the validated `SocketAddr` without re-resolving, parses strictly into typed offer-answer fields (`peer_id`, `host_peer_id`, `sdp`, `candidates`, `cur_players`), and returns a fixed opaque `502` error (`"direct signaling target unavailable"`) on any connect, timeout, non-200 HTTP, or parse failure.
   - **Drop-in root `OW_NET_SIGNAL` compatibility:** A Phase 3 desktop client launched with bare `OW_NET_SIGNAL=http://<lobby>:27920` (no game-ID path) hits root `GET /info`, `POST /offer`, and `GET /mission/<name>.mis` directly. Passing a game-scoped URL (`OW_NET_SIGNAL=http://<lobby>:27920/api/v1/games/<game_id>`) hits `/info`, `/offer`, and `/mission/<name>.mis` under that specific table.

3. **Sandboxed Custom `.MIS` Hosting ([multiplayer.md](multiplayer.md#downloads)):**
   - Strictly enforces the same validation rules as `src/net/ow_net_http.c`:
     - Flat URL-safe ASCII filename ending in `.mis` (`5..=120` bytes, zero `/`, `\`, `..`, whitespace, `#`, `%`, `&`, `;`, control chars, or drive prefixes).
     - Exact 21-byte Outwars Pascal header: `\x14Mission Builder v1.8` or `\x14Mission Builder v1.9`.
     - Hard `256 KB` (`262,144` bytes) size ceiling (`413 Payload Too Large` above cap).
     - **Original game-data guard:** Rejects uploads matching any of the 38 shipped retail Outwars `.MIS` filenames (`11` `netmisn/` arenas + `27` `misn/` campaign files) with `403 Forbidden`. Only fan-made custom missions are hosted.
     - **Immutable uploads (anti-poisoning & single canonical disk file):** Re-uploading identical bytes under the same case-insensitive name returns idempotent `200 OK` without writing a duplicate file; attempting to overwrite an existing name with different bytes is rejected with `409 Conflict`.
   - Computes lowercase hex SHA-256 on upload, persists atomically inside `<data_dir>/missions/` when `--data-dir` is set, and serves raw bytes directly with `X-Mission-SHA256` and zero HTTP redirects (matching `CURLOPT_FOLLOWLOCATION = 0L` / `WINHTTP_DISABLE_REDIRECTS`).

4. **Security Hardening & Resource Caps:**
   - **Per-IP sliding-window rate limits (`429 Too Many Requests`):** Applied to mutating endpoints (`POST /chat`, WS chat/action, `POST /api/v1/games`, `POST`/`PUT /api/v1/missions/*`, `POST /offer`, `POST /api/v1/games/{id}/offer`).
   - **Bounded resources:** Configurable caps on active games (`256`), stored custom missions (`256`), players per room (`256`), and queued offers per game (`16`, pruned automatically by the TTL reaper).
   - **SSRF protection & direct-mode switch (Issue #8):** Direct signalling mode (`signaling_mode: "direct"`) is **disabled by default** (`403 Forbidden`, controlled via `--allow-direct-signaling` / `OW_LOBBY_ALLOW_DIRECT_SIGNALING=false`). Even when opted in, `direct_signal_url` is resolved with `tokio::net::lookup_host`, canonicalized (`Ipv6Addr::to_ipv4_mapped()`), and rejected with `400` at table creation and re-validated right before `TcpStream::connect(checked_addr)` (zero DNS rebinding) against loopback (`127.0.0.0/8`, `::1`, `localhost`), private (`10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`), link-local (`169.254.0.0/16`, `fe80::/10`), unique-local (`fc00::/7`), unspecified (`0.0.0.0/8`, `::`), CGNAT (`100.64.0.0/10`), multicast/broadcast/documentation/reserved ranges, and IPv4-mapped IPv6 variants (`::ffff:127.0.0.1`, `::ffff:10.0.0.1`, `::ffff:169.254.169.254`, etc.), as well as self-proxy loops back to the lobby's own port. Upstream replies are never forwarded raw: HTTP redirects and non-200 statuses are rejected, the JSON body is strictly parsed into typed SDP offer-answer fields, and any connect/timeout/HTTP/parse failure returns the fixed opaque `502` message `"direct signaling target unavailable"` (zero OS-error or port-scan oracle).
   - **WebSocket & input guards:** `4 KiB` WebSocket message/frame caps, post-upgrade presence registration (zero leaked ghost entries on aborted handshakes), `ping` -> `pong` keepalive responses, public chat restricted strictly to `chat`/`action` (rejects spoofed `system` notices with `400`), `direct_signal_url` strict IPv4/hostname/`[IPv6]` parser, and game-existence checks on `/api/v1/games/{id}/mission/{name}` (`404` for unknown games).

---

## 2. Embedded Retro Zone-Style Web UI

`lobby/static/{index.html, style.css, app.js, logo.svg}` are compiled directly into `ow-lobby` via `include_str!`:

- **Command Header:** Custom vector **Outwars Dropzone** hexagonal jet-wing drop-pod emblem (`logo.svg`), online telemetry counters (Pilots, Tables, Custom `.MIS`), live connection indicator (`WS LIVE` / `HTTP POLL`), and persistent callsign selector.
- **Left Rail:** Five room tabs with live pilot/table count badges, real-time room pilot roster, and the **Custom `.MIS` Hangar** (download link, `v1.8`/`v1.9` badge, byte size, copyable SHA-256, and `+ UPLOAD` modal).
- **Upper Deck (Game Tables):** Filterable Zone-style game cards showing table number, session name, mode/relay/lock/custom-map badges, host callsign, mission name, visual trooper slot pips (`2/4`), **JOIN (BROWSER)** link, **COPY SIGNAL URL** (`OW_NET_SIGNAL`), **JOIN URI** (`openoutwars://join?...`), and **CLOSE TABLE** for locally hosted tables (with automatic 20-second host heartbeat).
- **Lower Deck (Bay Comms):** Retro terminal-styled live chat with timestamps, system table notices, `/me <action>`, `/help`, and `/clear`.

---

## 3. HTTP & WebSocket API Reference

### Phase 3 Drop-In & Signalling Endpoints

| Method & Path | Auth | Purpose |
| --- | --- | --- |
| `GET /info` | Public | Active/newest open game in exact Phase 3 `/info` JSON schema (optional `?game_id=`). |
| `POST /offer` | Public | Phase 3 SDP/ICE offer (`guid`, `callsign`, `password`, `sdp`, `candidates`) routed to active or specified `game_id`. |
| `GET /mission/{name}` | Public | Raw `.MIS` binary download (`application/octet-stream`, `X-Mission-SHA256`, no redirects). |
| `GET /api/v1/games/{id}/info` | Public | Game-scoped Phase 3 `/info` JSON (+ `ice_servers`, `signaling_mode`, custom mission receipt). |
| `POST /api/v1/games/{id}/offer` | Public | Game-scoped SDP/ICE offer (sync default for Phase 3; `?mode=async` -> `202 Accepted` for browser polling). |
| `GET /api/v1/games/{id}/offers/{offer_id}` | Public | Poll status/answer for an `?mode=async` offer. |
| `GET /api/v1/games/{id}/poll-offers?wait_ms=2000` | `X-Host-Token` | Host long-poll for incoming guest SDP offers (also refreshes game TTL). |
| `POST /api/v1/games/{id}/answer` | `X-Host-Token` | Host submits SDP answer (`offer_id`, `status`, `peer_id`, `host_peer_id`, `sdp`, `candidates`, `cur_players`). |
| `GET /api/v1/games/{id}/mission/{name}` | Public | Game-scoped `.MIS` binary download (used automatically by `ow_net_webrtc.cpp` relative mission downloads). |

### Lobby, Rooms, Chat & Custom Missions API

| Method & Path | Purpose |
| --- | --- |
| `GET /api/v1/health` | Service status, Outwars GUID, uptime, online pilots, active games, custom mission count. |
| `GET /api/v1/config` | Default ICE servers, WASM URL, 5 game modes, 11 classic arenas, max `.MIS` bytes, game TTL, `allow_direct_signaling`. |
| `GET /api/v1/rooms` | List all 5 Zone-style staging rooms with live player & game counts. |
| `GET /api/v1/rooms/{room}/snapshot` | Room summary, pilot roster, recent chat, room game tables, and uploaded custom missions. |
| `POST /api/v1/rooms/{room}/join` | HTTP presence join (`{"callsign": "..."}`) -> `player_id`. |
| `GET /api/v1/rooms/{room}/players` | List pilots in room. |
| `POST /api/v1/rooms/{room}/players/{pid}/heartbeat` | Refresh HTTP presence TTL. |
| `DELETE /api/v1/rooms/{room}/players/{pid}` | Leave room explicitly. |
| `GET /api/v1/rooms/{room}/chat?since=<seq>` | HTTP polling fallback for chat history since sequence number. |
| `POST /api/v1/rooms/{room}/chat` | Post chat or action message (`{"callsign","text","kind"}`). |
| `GET /ws/rooms/{room}?callsign=<name>` | Real-time WebSocket stream (`welcome`, `chat`, `presence_join`, `presence_leave`, `game_*`, `mission_uploaded`). |
| `GET /api/v1/games` | List/filter games (`?room=&mode=&mission=&q=&open_only=true`). |
| `POST /api/v1/games` | Open a game table -> returns public `game` + private `host_token`, `poll_offers_url`, `answer_url`. |
| `GET /api/v1/games/{id}` | Inspect single game table. |
| `PATCH /api/v1/games/{id}` / `POST .../heartbeat` | Host updates players/mission/status or refreshes TTL (`X-Host-Token`). |
| `DELETE /api/v1/games/{id}` | Host closes game table and unblocks any waiting offers (`X-Host-Token`). |
| `GET /api/v1/missions` | List uploaded custom `.MIS` files with SHA-256 receipts. |
| `POST` / `PUT /api/v1/missions/{name}` | Upload raw `.MIS` bytes (`?uploader=` or `X-Uploader`), returning `201 Created` (new), `200 OK` (idempotent same SHA-256), or `409 Conflict` (different bytes for existing case-insensitive name). |
| `GET /api/v1/missions/{name}` | Metadata & SHA-256 receipt JSON for an uploaded `.MIS`. |

---

## 4. Build, Deployment & STUN/TURN Configuration

### Local / LAN Build (Out-of-Tree Target)

```bash
export CARGO_TARGET_DIR=/root/openoutwars-build/lobby-target
cd lobby
cargo build --release --bin ow-lobby
"$CARGO_TARGET_DIR/release/ow-lobby" \
  --bind 0.0.0.0 \
  --port 27920 \
  --data-dir /var/lib/ow-lobby \
  --ice-servers "stun:stun.l.google.com:19302,stun:stun.cloudflare.com:3478"
```

### Configuration Reference (CLI Flags & Environment Variables)

| CLI Flag | Environment Variable | Default | Notes |
| --- | --- | --- | --- |
| `--bind` | `OW_LOBBY_BIND` | `0.0.0.0` | Listen IP (`127.0.0.1` behind reverse proxy). |
| `--port` | `OW_LOBBY_PORT` | `27920` | Listen TCP port (`0` = OS ephemeral). |
| `--public-url` | `OW_LOBBY_PUBLIC_URL` | inferred `Host` | External base URL (`https://dropzone.example.org`) for generated join/signal links. |
| `--wasm-url` | `OW_LOBBY_WASM_URL` | `/play/` | Base URL of the Phase 4 browser WebAssembly build. |
| `--data-dir` | `OW_LOBBY_DATA_DIR` | *(in-memory)* | Optional writable directory for persistent custom `.MIS` uploads (`<data_dir>/missions/`). |
| `--ice-servers` | `OW_LOBBY_ICE_SERVERS` / `OW_ICE_SERVERS` | Google + Cloudflare STUN | Comma-separated STUN/TURN URIs advertised to clients. |
| `--game-ttl-secs` | `OW_LOBBY_GAME_TTL_SECS` | `60` | Seconds before an un-heartbeated table expires. |
| `--offer-timeout-ms` | `OW_LOBBY_OFFER_TIMEOUT_MS` | `4500` | Max wait for host SDP answer on sync `POST /offer` (kept below Phase 3's 5000 ms socket timeout). |
| `--allow-direct-signaling` / `--disable-direct-signaling` | `OW_LOBBY_ALLOW_DIRECT_SIGNALING` | `false` | Opt-in switch for `signaling_mode: "direct"` tables. Off by default (including on `0.0.0.0` and behind reverse proxies); even when enabled, only globally routable public IPs are permitted. |

### Docker Deployment (`lobby/Dockerfile`)

```bash
docker build -t openoutwars-dropzone:latest lobby/
docker run -d --name ow-lobby --restart unless-stopped \
  -p 27920:27920 \
  -v ow-lobby-data:/var/lib/ow-lobby \
  -e OW_LOBBY_PUBLIC_URL="https://dropzone.example.org" \
  -e OW_LOBBY_ICE_SERVERS="stun:stun.l.google.com:19302,turn:user:pass@turn.example.org:3478" \
  openoutwars-dropzone:latest
```

### systemd Service (`lobby/deploy/ow-lobby.service`)

```bash
sudo install -m 0755 /root/openoutwars-build/lobby-target/release/ow-lobby /usr/local/bin/ow-lobby
sudo useradd --system --no-create-home ow-lobby
sudo install -m 0644 lobby/deploy/ow-lobby.service /etc/systemd/system/ow-lobby.service
sudo systemctl daemon-reload && sudo systemctl enable --now ow-lobby
```

### STUN / TURN (NAT Traversal & Carrier-Grade NAT Relay)

- **LAN / localhost:** Pass `--ice-servers ""` (or set `OW_ICE_SERVERS=""`) to exchange direct host ICE candidates with mandatory DTLS encryption and zero external dependencies.
- **Internet home routers:** Public STUN (`stun:stun.l.google.com:19302,stun:stun.cloudflare.com:3478`) enables UDP hole punching with zero host port forwarding.
- **Strict firewalls / symmetric NAT / CGNAT:** Add a self-hosted [`coturn`](https://github.com/coturn/coturn) relay URI (`turn:<user>:<pass>@turn.example.org:3478` or `turns:...:5349`) to `OW_LOBBY_ICE_SERVERS`. Outwars gameplay packets are tiny, so TURN bandwidth cost is minimal.
- **Reverse proxy (TLS + WebSocket):** Put Caddy or nginx in front of `127.0.0.1:27920` with `Upgrade` / `Connection: upgrade` forwarded for `/ws/rooms/*` and set `OW_LOBBY_PUBLIC_URL=https://dropzone.example.org`.

---

## 5. Build, Test & Phase 3 Interop Receipts

All checks below ran out-of-tree (`CARGO_TARGET_DIR=/root/openoutwars-build/item1-lobby-target`) with `rustc 1.93.1` / `cargo 1.93.1` and strictly read-only GOG assets (`outwars-gog/` unmodified):

### Artifact & Unit/Integration Suite

| Check | Result | Measured Details |
| --- | --- | --- |
| `RUSTFLAGS="-D warnings" cargo test --all-targets` | **24/24 PASS** (`0` warnings) | `12/12` unit tests (`10` in `ow_lobby` lib + `2` in `ow-lobby` CLI: GUID normalization, callsign/URL/IPv6/port/octal-hex-IPv4 parsing, exhaustive IPv4/IPv6/IPv4-mapped IPv6 SSRF blocklist, typed `DirectOfferAnswer` SDP/candidate validation, non-connecting loopback refusal, CLI/env `--allow-direct-signaling` default-OFF parsing, `.MIS` filename/stock-blocklist/magic/size checks) + `9/9` async HTTP/WebSocket integration tests (`tests/lobby_integration.rs`: embedded UI, WS+HTTP chat, game lifecycle/TTL, `.MIS` upload immutability/persistence, sync+async relay + opt-in direct proxy, capacity/close, security caps/rate-limits, direct-enabled SSRF allowlist & public IP acceptance, reply sanitization / raw HTML & metadata JSON rejection / HTTP 302 no-redirect / `Content-Length` overflow & chunked rejection / identical opaque `502` on closed port vs timeout) + `3/3` cross-version Issue #8 SSRF regression tests (`tests/ssrf_regression.rs`, confirmed **0 passed / 3 failed** verbatim on `7ccc38d`, **3 passed / 0 failed** after fix). |
| `RUSTFLAGS="-D warnings" cargo build --release --bin ow-lobby` | **PASS** (`0` warnings) | Single static-asset ELF64 binary: `4.9 MB`, SHA-256 `1dff78cca867cedce12fc99ce4a3f6e44864e2a20def7b8a29cc270a3c0502f5`. |

### Live Phase 3 `libow_phase3.so` (`libdatachannel v0.25.0`) Cross-Process Interop

Executed via `OW_TEST_GAME_DIR=/mnt/c/Users/Andrei/OpenOutwars-work/outwars-gog bash lobby/scripts/run_phase3_interop.sh` against a `libdatachannel v0.25.0` `libow_phase3.so` (`gcc -std=c11 -Wall -Wextra -Werror`, two separate OS processes `dlopen()`-ing `libow_phase3.so`):

| Scenario | Exercised Path | Result & Receipt |
| --- | --- | --- |
| **Stock Retail Upload Guard** | `POST /api/v1/missions/Mik01.mis` | **PASS** — Rejected with `HTTP 403` (original retail game filenames blocked). |
| **Scenario A — Lobby Relay** | Host `libow_phase3.so` registers `signaling_mode: "relay"` -> Guest discovers `signal_url` via `GET /api/v1/games` -> `POST /api/v1/games/{id}/offer` <-> Host `GET /poll-offers` + `POST /answer` -> DTLS+SCTP `"ow-rel"` & `"ow-unrel"` | **PASS** — Guest joined as `peer_id=2`; bidirectional reliable (`ow-rel`) & unreliable (`ow-unrel`) payloads matched byte-for-byte on both peers. |
| **Scenario B — Root `OW_NET_SIGNAL` Relay Drop-In** | Host registers `signaling_mode: "relay"` -> Guest sets bare `OW_NET_SIGNAL=http://127.0.0.1:<port>` (zero path suffix) -> root `GET /info` + `POST /offer` -> DTLS+SCTP `"ow-rel"` & `"ow-unrel"` | **PASS** — Root `/info` returned `{AC660000-8AF9-11D0-A8BC-00A0C9008A48}`; Guest joined as `peer_id=2`; bidirectional reliable & unreliable payloads matched byte-for-byte on both peers. |
| **Issue #8 Direct-Mode Default-OFF Guard** | `POST /api/v1/games` with `signaling_mode: "direct"` & `http://127.0.0.1:9999` on default `ow-lobby` | **PASS** — Rejected with `HTTP 403`. |
| **Custom `.MIS` Download (Synthetic v1.9)** | Guest `api->net.download_mission("dropzone_synth_v19.mis", ...)` via game-scoped `/api/v1/games/{id}/mission/dropzone_synth_v19.mis` (`libcurl`) | **PASS** — Exact byte-for-byte SHA-256 `d74603e927f8fb8f3d28b81443d997d6be2bdefeb33d0d9af9a7c8fee10a30cb`. |
| **Real `.MIS` Download (Read-Only `Mik01.mis`)** | Guest `api->net.download_mission("http://.../mission/interop_mik01_ro.mis", ...)` (`libcurl`, source read-only from `outwars-gog/misn/Mik01.mis`) | **PASS** — Exact `7,325` bytes, SHA-256 `eafc26bd7ccbdee0700e2694db8d95399c22dd61cb694e8270f71d83468efe61`. |
