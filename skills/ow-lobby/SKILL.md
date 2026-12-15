---
name: ow-lobby
description: Build, run, deploy, and verify Outwars Dropzone (ow-lobby) — the open-source Zone-style lobby, live room chat, custom .MIS hosting, and Phase 3/Phase 4 WebRTC SDP/ICE signalling service for OpenOutwars.
---

# Outwars Dropzone (`ow-lobby`) Skill

Use this skill when building, configuring, deploying, troubleshooting, or verifying the **Outwars Dropzone** lobby & WebRTC signalling server (`lobby/`).

## Key Files
- Crate & binary: `lobby/Cargo.toml`, `lobby/src/{main.rs, lib.rs, routes.rs, state.rs, model.rs, mission.rs, http_proxy.rs}`
- Embedded Zone-style UI (compiled into `ow-lobby`): `lobby/static/{index.html, style.css, app.js, logo.svg}`
- Integration tests: `lobby/tests/lobby_integration.rs`
- Live Phase 3 interop harness: `lobby/scripts/{phase3_interop.c, run_phase3_interop.sh}`
- Deployment templates: `lobby/Dockerfile`, `lobby/deploy/ow-lobby.service`
- Full reference: `docs/lobby.md`

## Non-Negotiable Rules
1. **Out-of-tree builds only:** Always set `CARGO_TARGET_DIR` outside the git repository (e.g. `/root/openoutwars-build/lobby-target`). Never commit build targets or binaries.
2. **Never host or commit original game files:** `ow-lobby` rejects uploads matching any of the 38 retail Outwars `.MIS` filenames (`misn/` + `netmisn/`). Only fan-made `v1.8`/`v1.9` `.MIS` files (`<= 256 KB`) are permitted. Keep `outwars-gog/` strictly read-only.
3. **Original branding only:** Use **Outwars Dropzone** and original SVG/CSS assets — zero Microsoft, MSN, or Internet Gaming Zone trademarks or logos.
4. **Protocol compatibility:** Keep `GET /info`, `POST /offer`, `GET /mission/<name>`, and `/api/v1/games/{id}/{info,offer,mission/<name>}` wire-compatible with `src/net/ow_net_lan_signal.c` and `src/net/ow_net_webrtc.cpp` (top-level depth-1 JSON keys, Outwars GUID `{AC660000-8AF9-11D0-A8BC-00A0C9008A48}`, `Content-Length` responses without chunked transfer encoding, `403` -> `OW_NET_ERR_AUTH`, `503` -> `OW_NET_ERR_FULL`, `404` -> `OW_NET_ERR_NOT_FOUND`).
5. **SSRF & direct-mode safety (Issue #8):** Keep `signaling_mode: "direct"` **off by default** (`OW_LOBBY_ALLOW_DIRECT_SIGNALING=false`; opt in only with `--allow-direct-signaling` when publicly routable direct hosts are needed). Never relax resolve-then-validate-then-connect IP checks (loopback, private, link-local, unique-local, unspecified, CGNAT, multicast/reserved, and IPv4-mapped IPv6), strict typed offer-answer parsing, or opaque `502` failure responses.

## Common Workflows

### 1. Build & Run Unit + Integration Tests
```bash
export CARGO_TARGET_DIR=/root/openoutwars-build/lobby-target
export RUSTFLAGS="-D warnings"
cd lobby
cargo test --all-targets
cargo build --release --bin ow-lobby
```
*(Run `cargo clippy --all-targets -- -D warnings` as well when `clippy` is installed in the toolchain.)*

### 2. Run Locally (LAN / Internet)
```bash
/root/openoutwars-build/lobby-target/release/ow-lobby \
  --bind 0.0.0.0 \
  --port 27920 \
  --data-dir /var/lib/ow-lobby \
  --ice-servers "stun:stun.l.google.com:19302,stun:stun.cloudflare.com:3478"
```
Open `http://127.0.0.1:27920/` in any browser for the embedded **Outwars Dropzone** UI.

### 3. Connect Phase 3 Desktop Clients (`libdatachannel`)
- **Specific table:** Copy the table's Signal URL from the UI (or `GET /api/v1/games`):
  ```bash
  OW_NET=webrtc OW_NET_SIGNAL="http://<lobby>:27920/api/v1/games/<game_id>"
  ```
- **Drop-in root endpoint (auto-routes to active open table):**
  ```bash
  OW_NET=webrtc OW_NET_SIGNAL="http://<lobby>:27920"
  ```
- For NAT traversal across the internet, set `OW_ICE_SERVERS` (or let clients read `ice_servers` from `GET /api/v1/games/{id}/info`) to include a STUN server and, for strict/symmetric NATs, a `turn:`/`turns:` relay (e.g. `coturn`).

### 4. Upload & Verify a Fan-Made `.MIS` Mission
```bash
curl -fsS -X POST \
  -H 'Content-Type: application/octet-stream' \
  --data-binary @my_custom_arena.mis \
  "http://127.0.0.1:27920/api/v1/missions/my_custom_arena.mis?uploader=Pilot"
```
Verify download + `X-Mission-SHA256` receipt:
```bash
curl -fsSI "http://127.0.0.1:27920/mission/my_custom_arena.mis" | grep -i x-mission-sha256
```

### 5. Run Live Phase 3 `libow_phase3.so` WebRTC + `.MIS` Interop Suite
Requires a compiled Phase 3 `libow_phase3.so` (with `OW_ENABLE_NET=ON` / `libdatachannel`) and `gcc` + `libcurl`:
```bash
OW_PHASE3_SO=/root/openoutwars-build/p2p3-gcc/libow_phase3.so \
OW_TEST_GAME_DIR=/mnt/c/Users/Andrei/OpenOutwars-work/outwars-gog \
  lobby/scripts/run_phase3_interop.sh
```
This spins up a real `ow-lobby` instance and two independent OS processes `dlopen()`-ing `libow_phase3.so` to verify:
- Lobby discovery + **Relay** signalling (`POST /api/v1/games/{id}/offer` <-> `GET /poll-offers` <-> `POST /answer`)
- Bare root **`OW_NET_SIGNAL=<lobby>` Relay** drop-in signalling (`GET /info`, `POST /offer`)
- Real DTLS+SCTP `"ow-rel"` & `"ow-unrel"` dual DataChannel bidirectional packet delivery
- Issue #8 SSRF rejection (`403` direct-mode disabled by default; `400` loopback/private/IPv4-mapped targets refused even with `--allow-direct-signaling`)
- Stock retail filename upload rejection (`HTTP 403`) + sandboxed `.MIS` downloads with byte-for-byte SHA-256 receipts.
