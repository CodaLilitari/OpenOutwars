# Multi-stage build for Outwars Dropzone (ow-lobby) — single self-contained binary
FROM rust:1.93-bookworm AS builder
WORKDIR /build/lobby
COPY Cargo.toml Cargo.lock ./
COPY src ./src
COPY static ./static
RUN cargo build --release --bin ow-lobby --locked

FROM debian:bookworm-slim
RUN useradd --system --create-home --home-dir /var/lib/ow-lobby ow-lobby \
 && mkdir -p /var/lib/ow-lobby/missions \
 && chown -R ow-lobby:ow-lobby /var/lib/ow-lobby
COPY --from=builder /build/lobby/target/release/ow-lobby /usr/local/bin/ow-lobby

USER ow-lobby
EXPOSE 27920
ENV OW_LOBBY_BIND=0.0.0.0 \
    OW_LOBBY_PORT=27920 \
    OW_LOBBY_DATA_DIR=/var/lib/ow-lobby \
    OW_LOBBY_ALLOW_DIRECT_SIGNALING=false \
    OW_LOBBY_ICE_SERVERS=stun:stun.l.google.com:19302,stun:stun.cloudflare.com:3478

HEALTHCHECK --interval=30s --timeout=3s --start-period=5s \
  CMD ["/bin/bash", "-c", "exec 3<>/dev/tcp/127.0.0.1/${OW_LOBBY_PORT:-27920} && printf 'GET /api/v1/health HTTP/1.1\\r\\nHost: localhost\\r\\nConnection: close\\r\\n\\r\\n' >&3 && grep -q 'Outwars Dropzone' <&3"]

ENTRYPOINT ["/usr/local/bin/ow-lobby"]
