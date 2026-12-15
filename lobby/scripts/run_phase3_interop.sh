#!/usr/bin/env bash
set -euo pipefail

# Live End-to-End Interop Test:
#   Outwars Dropzone (ow-lobby) <-> TWO real Phase 3 libow_phase3.so (libdatachannel) peers
#
# Environment variables (all optional; sensible defaults):
#   OW_REPO_DIR       : path to OpenOutwars checkout (default: script's repo root)
#   OW_BUILD_DIR      : out-of-tree build/work dir (default: /root/openoutwars-build/lobby-target)
#   OW_PHASE3_SO      : path to libow_phase3.so (default: /root/openoutwars-build/p2p3-gcc/libow_phase3.so)
#   OW_TEST_GAME_DIR  : optional read-only Outwars install dir containing misn/Mik01.mis

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="${OW_REPO_DIR:-$(cd "$SCRIPT_DIR/../.." && pwd)}"
BUILD_DIR="${OW_BUILD_DIR:-/root/openoutwars-build/lobby-target}"
PHASE3_SO="${OW_PHASE3_SO:-/root/openoutwars-build/p2p3-gcc/libow_phase3.so}"
GAME_DIR="${OW_TEST_GAME_DIR:-}"

export CARGO_TARGET_DIR="$BUILD_DIR"

if [ ! -f "$PHASE3_SO" ]; then
  echo "error: libow_phase3.so not found at $PHASE3_SO" >&2
  exit 1
fi

echo "==> Building ow-lobby binary (target: $BUILD_DIR)"
cargo build --manifest-path "$REPO_DIR/lobby/Cargo.toml" --bin ow-lobby

LOBBY_BIN="$BUILD_DIR/debug/ow-lobby"
HARNESS_BIN="$BUILD_DIR/phase3_lobby_interop"
WORK_DIR="$BUILD_DIR/interop_run_$$"
CUSTOM_DIR="$WORK_DIR/custom_missions"
mkdir -p "$CUSTOM_DIR"

echo "==> Compiling C Phase 3 interop harness into $HARNESS_BIN"
gcc -std=c11 -O2 -Wall -Wextra -Werror \
  -I"$REPO_DIR/src" \
  "$SCRIPT_DIR/phase3_interop.c" \
  -o "$HARNESS_BIN" \
  -ldl -lcurl -lpthread

LOBBY_PORT="$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1]); s.close()')"
LOBBY_BASE="http://127.0.0.1:${LOBBY_PORT}"
LOBBY_LOG="$WORK_DIR/ow-lobby.log"

LOBBY_PID=""
cleanup() {
  if [ -n "$LOBBY_PID" ]; then
    kill -TERM "$LOBBY_PID" 2>/dev/null || true
    wait "$LOBBY_PID" 2>/dev/null || true
  fi
  rm -rf "$WORK_DIR"
}
trap cleanup EXIT

echo "==> Starting ow-lobby on $LOBBY_BASE"
"$LOBBY_BIN" \
  --bind 127.0.0.1 \
  --port "$LOBBY_PORT" \
  --ice-servers "" \
  --offer-timeout-ms 4500 \
  >"$LOBBY_LOG" 2>&1 &
LOBBY_PID=$!

for _ in $(seq 1 50); do
  if curl -sS --noproxy '*' "$LOBBY_BASE/api/v1/health" >/dev/null 2>&1; then
    break
  fi
  sleep 0.1
done
curl -sS --noproxy '*' "$LOBBY_BASE/api/v1/health" | grep -q "Outwars Dropzone"
echo "  [ok] ow-lobby healthy on $LOBBY_BASE"

# 1. Upload synthetic v1.9 custom mission and verify SHA-256 receipt
SYNTH_MIS="$WORK_DIR/synth_v19.mis"
python3 - "$SYNTH_MIS" <<'PY'
import sys
data = b"\x14Mission Builder v1.9" + b"\x11Dropzone Interop!" + bytes((i * 29 + 7) & 0xFF for i in range(128))
open(sys.argv[1], "wb").write(data)
PY
SYNTH_SHA="$(sha256sum "$SYNTH_MIS" | awk '{print $1}')"
UPLOAD_OUT="$(curl -sS --noproxy '*' -X POST \
  -H 'Content-Type: application/octet-stream' \
  --data-binary "@$SYNTH_MIS" \
  "$LOBBY_BASE/api/v1/missions/dropzone_synth_v19.mis?uploader=VesperaHost")"
echo "$UPLOAD_OUT" | grep -q "$SYNTH_SHA"
echo "  [ok] uploaded dropzone_synth_v19.mis SHA-256=$SYNTH_SHA"

# 2. Optional read-only real Mik01.mis test (verifies stock-name blocklist + real .MIS transfer)
HAVE_REAL_MIK01=0
REAL_MIK01_SHA=""
if [ -n "$GAME_DIR" ]; then
  MIK01_SRC="$(find "$GAME_DIR" -maxdepth 2 -iname "Mik01.mis" | head -n 1 || true)"
  if [ -n "$MIK01_SRC" ] && [ -f "$MIK01_SRC" ]; then
    REAL_MIK01_SHA="$(sha256sum "$MIK01_SRC" | awk '{print $1}')"
    # Confirm stock retail filename "Mik01.mis" is REJECTED with 403
    STOCK_CODE="$(curl -sS --noproxy '*' -o /dev/null -w '%{http_code}' -X POST \
      -H 'Content-Type: application/octet-stream' \
      --data-binary "@$MIK01_SRC" \
      "$LOBBY_BASE/api/v1/missions/Mik01.mis")"
    if [ "$STOCK_CODE" != "403" ]; then
      echo "error: expected 403 rejecting stock filename Mik01.mis, got $STOCK_CODE" >&2
      exit 1
    fi
    echo "  [ok] stock retail filename Mik01.mis rejected with HTTP 403"

    # Upload real read-only bytes under custom test filename for Phase 3 download check
    MIK_UP="$(curl -sS --noproxy '*' -X POST \
      -H 'Content-Type: application/octet-stream' \
      --data-binary "@$MIK01_SRC" \
      "$LOBBY_BASE/api/v1/missions/interop_mik01_ro.mis?uploader=InteropHarness")"
    echo "$MIK_UP" | grep -q "$REAL_MIK01_SHA"
    HAVE_REAL_MIK01=1
    echo "  [ok] uploaded real read-only Mik01.mis bytes as interop_mik01_ro.mis SHA-256=$REAL_MIK01_SHA"
  fi
fi

run_scenario() {
  local mode="$1"
  local ready_file="$WORK_DIR/ready_${mode}.txt"
  rm -f "$ready_file"

  echo "==> Scenario ($mode): launching Host + Guest libow_phase3.so processes"
  "$HARNESS_BIN" host "$PHASE3_SO" "$LOBBY_BASE" "$mode" "$ready_file" &
  local host_pid=$!

  for _ in $(seq 1 60); do
    if [ -s "$ready_file" ]; then
      break
    fi
    sleep 0.1
  done
  if [ ! -s "$ready_file" ]; then
    echo "error: host ($mode) did not become ready" >&2
    kill "$host_pid" 2>/dev/null || true
    exit 1
  fi

  # Verify Phase 3 root GET /info matches schema
  INFO_JSON="$(curl -sS --noproxy '*' "$LOBBY_BASE/info")"
  echo "$INFO_JSON" | grep -q "{AC660000-8AF9-11D0-A8BC-00A0C9008A48}"

  "$HARNESS_BIN" guest "$PHASE3_SO" "$LOBBY_BASE" "$mode" "$CUSTOM_DIR" "$HAVE_REAL_MIK01"
  wait "$host_pid"
  echo "  [ok] Scenario ($mode) passed end-to-end!"
}

run_scenario "relay"
run_scenario "relay-root"

# Verify Issue #8 SSRF closure: direct mode disabled by default (403)
DIRECT_DEF_CODE="$(curl -sS --noproxy '*' -o /dev/null -w '%{http_code}' -X POST \
  -H 'Content-Type: application/json' \
  -d '{"name":"SSRF Probe","mission":"anub1m.mis","signaling_mode":"direct","direct_signal_url":"http://127.0.0.1:9999"}' \
  "$LOBBY_BASE/api/v1/games")"
if [ "$DIRECT_DEF_CODE" != "403" ]; then
  echo "error: expected 403 rejecting direct mode by default, got $DIRECT_DEF_CODE" >&2
  exit 1
fi
echo "  [ok] direct signaling mode rejected by default with HTTP 403"

# Verify downloaded .MIS files inside Guest's sandboxed custom_missions dir
DL_SYNTH_SHA="$(sha256sum "$CUSTOM_DIR/dl_synth_v19.mis" | awk '{print $1}')"
if [ "$DL_SYNTH_SHA" != "$SYNTH_SHA" ]; then
  echo "error: synthetic .MIS SHA-256 mismatch ($DL_SYNTH_SHA != $SYNTH_SHA)" >&2
  exit 1
fi
echo "  [ok] Guest dl_synth_v19.mis SHA-256 matched byte-for-byte: $DL_SYNTH_SHA"

if [ "$HAVE_REAL_MIK01" = "1" ]; then
  DL_MIK_SHA="$(sha256sum "$CUSTOM_DIR/dl_real_mik01.mis" | awk '{print $1}')"
  DL_MIK_BYTES="$(wc -c < "$CUSTOM_DIR/dl_real_mik01.mis")"
  if [ "$DL_MIK_SHA" != "$REAL_MIK01_SHA" ]; then
    echo "error: real Mik01.mis SHA-256 mismatch ($DL_MIK_SHA != $REAL_MIK01_SHA)" >&2
    exit 1
  fi
  echo "  [ok] Guest dl_real_mik01.mis SHA-256 matched byte-for-byte: $DL_MIK_SHA ($DL_MIK_BYTES bytes)"
fi

echo "==> ALL LIVE PHASE 3 <-> OW-LOBBY WEBRTC + .MIS INTEROP CHECKS PASSED!"
