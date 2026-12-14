use std::time::Duration;
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::TcpStream;

const MAX_PROXY_RESP_BYTES: usize = 128 * 1024;

#[derive(Debug, Clone)]
pub struct ProxyResponse {
    pub status: u16,
    pub body: Vec<u8>,
}

/// Parse an `http://host[:port][/base_path]` endpoint into `(host, port, base_path)`.
pub fn parse_http_endpoint(url: &str) -> Result<(String, u16, String), String> {
    let rest = url
        .trim()
        .strip_prefix("http://")
        .ok_or_else(|| "only http:// direct_signal_url is supported".to_string())?;
    let (host_port, base_path) = match rest.find('/') {
        Some(idx) => (&rest[..idx], rest[idx..].trim_end_matches('/').to_string()),
        None => (rest, String::new()),
    };
    if host_port.is_empty() {
        return Err("missing host in direct_signal_url".to_string());
    }
    let (host, port) = if let Some(colon) = host_port.rfind(':') {
        let h = &host_port[..colon];
        let p_str = &host_port[colon + 1..];
        let p: u16 = p_str
            .parse()
            .map_err(|_| format!("invalid port in direct_signal_url: {p_str}"))?;
        if p == 0 {
            return Err("port must be non-zero".to_string());
        }
        (h.to_string(), p)
    } else {
        (host_port.to_string(), 27916u16)
    };
    if host.is_empty() || host.bytes().any(|b| b <= 0x20 || b == 0x7F) {
        return Err("invalid host in direct_signal_url".to_string());
    }
    Ok((host, port, base_path))
}

/// Forward a Phase 3 `POST /offer` JSON body to a host's embedded `ow_lan_signal_server`.
pub async fn forward_offer_post(
    direct_signal_url: &str,
    json_body: &[u8],
    timeout: Duration,
) -> Result<ProxyResponse, String> {
    let (host, port, base_path) = parse_http_endpoint(direct_signal_url)?;
    let path = format!("{base_path}/offer");
    let addr = format!("{host}:{port}");

    tokio::time::timeout(timeout, async move {
        let mut stream = TcpStream::connect(&addr)
            .await
            .map_err(|e| format!("connect {addr}: {e}"))?;
        let req_head = format!(
            "POST {path} HTTP/1.1\r\n\
             Host: {host}:{port}\r\n\
             Content-Type: application/json\r\n\
             Content-Length: {}\r\n\
             Connection: close\r\n\
             \r\n",
            json_body.len()
        );
        stream
            .write_all(req_head.as_bytes())
            .await
            .map_err(|e| format!("write headers: {e}"))?;
        stream
            .write_all(json_body)
            .await
            .map_err(|e| format!("write body: {e}"))?;
        stream.flush().await.map_err(|e| format!("flush: {e}"))?;

        let mut raw = Vec::with_capacity(4096);
        let mut chunk = [0u8; 4096];
        loop {
            let n = stream
                .read(&mut chunk)
                .await
                .map_err(|e| format!("read response: {e}"))?;
            if n == 0 {
                break;
            }
            if raw.len() + n > MAX_PROXY_RESP_BYTES {
                return Err("host signal response exceeded 128 KB".to_string());
            }
            raw.extend_from_slice(&chunk[..n]);
        }

        let header_end = raw
            .windows(4)
            .position(|w| w == b"\r\n\r\n")
            .ok_or_else(|| "malformed HTTP response from host".to_string())?;
        let head_str = std::str::from_utf8(&raw[..header_end])
            .map_err(|_| "non-UTF8 HTTP response headers from host".to_string())?;
        let status_line = head_str
            .lines()
            .next()
            .ok_or_else(|| "empty HTTP response from host".to_string())?;
        let status: u16 = status_line
            .split_whitespace()
            .nth(1)
            .and_then(|s| s.parse().ok())
            .ok_or_else(|| format!("unparseable HTTP status line: {status_line}"))?;

        let body = raw[header_end + 4..].to_vec();
        Ok(ProxyResponse { status, body })
    })
    .await
    .map_err(|_| "timed out contacting direct host signal server".to_string())?
}
