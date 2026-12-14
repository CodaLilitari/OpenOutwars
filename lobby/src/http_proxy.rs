use std::time::Duration;
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::TcpStream;

const MAX_PROXY_RESP_BYTES: usize = 128 * 1024;

#[derive(Debug, Clone)]
pub struct ProxyResponse {
    pub status: u16,
    pub body: Vec<u8>,
}

#[derive(Debug, Clone)]
pub enum ProxyError {
    InvalidEndpoint(String),
    Timeout(String),
    Unreachable(String),
}

impl std::fmt::Display for ProxyError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::InvalidEndpoint(m) | Self::Timeout(m) | Self::Unreachable(m) => f.write_str(m),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedEndpoint {
    pub host: String,
    pub port: u16,
    pub base_path: String,
    pub is_ipv6: bool,
}

impl ParsedEndpoint {
    pub fn connect_addr(&self) -> String {
        if self.is_ipv6 {
            format!("[{}]:{}", self.host, self.port)
        } else {
            format!("{}:{}", self.host, self.port)
        }
    }

    pub fn host_header(&self) -> String {
        self.connect_addr()
    }

    pub fn normalized_url(&self) -> String {
        format!("http://{}{}", self.host_header(), self.base_path)
    }

    pub fn is_loopback_or_unspecified(&self) -> bool {
        let lower = self.host.to_ascii_lowercase();
        if lower == "localhost" || lower == "::1" || lower == "::" || lower == "0.0.0.0" {
            return true;
        }
        if let Ok(ip) = self.host.parse::<std::net::IpAddr>() {
            return ip.is_loopback() || ip.is_unspecified();
        }
        false
    }
}

/// Parse and strictly validate an `http://host[:port][/base_path]` endpoint (IPv4, hostname, or `[IPv6]`).
pub fn parse_http_endpoint(url: &str) -> Result<ParsedEndpoint, String> {
    let trimmed = url.trim();
    if trimmed.is_empty() || trimmed.len() > 256 {
        return Err("invalid direct_signal_url length".to_string());
    }
    if trimmed.bytes().any(|b| b <= 0x20 || b == 0x7F) {
        return Err("direct_signal_url contains whitespace or control characters".to_string());
    }
    let rest = trimmed
        .strip_prefix("http://")
        .ok_or_else(|| "direct_signal_url must use http://".to_string())?;
    let (authority, raw_path) = match rest.find('/') {
        Some(idx) => (&rest[..idx], &rest[idx..]),
        None => (rest, ""),
    };
    if authority.is_empty() || authority.contains('@') || authority.contains('?') || authority.contains('#') {
        return Err("invalid host authority in direct_signal_url".to_string());
    }
    if raw_path.contains('?') || raw_path.contains('#') {
        return Err("direct_signal_url path must not contain query or fragment".to_string());
    }
    let base_path = raw_path.trim_end_matches('/').to_string();

    let (host, port, is_ipv6) = if let Some(after_open) = authority.strip_prefix('[') {
        let close = after_open
            .find(']')
            .ok_or_else(|| "unclosed IPv6 bracket in direct_signal_url".to_string())?;
        let ip_str = &after_open[..close];
        ip_str
            .parse::<std::net::Ipv6Addr>()
            .map_err(|_| format!("invalid IPv6 address in direct_signal_url: [{ip_str}]"))?;
        let rem = &after_open[close + 1..];
        let port = if rem.is_empty() {
            27916u16
        } else if let Some(p_str) = rem.strip_prefix(':') {
            parse_nonzero_port(p_str)?
        } else {
            return Err("unexpected characters after IPv6 host".to_string());
        };
        (ip_str.to_string(), port, true)
    } else {
        let colon_count = authority.bytes().filter(|&b| b == b':').count();
        if colon_count > 1 {
            return Err("IPv6 hosts in direct_signal_url must be enclosed in [...]".to_string());
        }
        if let Some((h, p_str)) = authority.split_once(':') {
            validate_hostname_or_ipv4(h)?;
            let port = parse_nonzero_port(p_str)?;
            (h.to_string(), port, false)
        } else {
            validate_hostname_or_ipv4(authority)?;
            (authority.to_string(), 27916u16, false)
        }
    };

    Ok(ParsedEndpoint {
        host,
        port,
        base_path,
        is_ipv6,
    })
}

fn parse_nonzero_port(p_str: &str) -> Result<u16, String> {
    if p_str.is_empty() || !p_str.bytes().all(|b| b.is_ascii_digit()) {
        return Err(format!("invalid port in direct_signal_url: '{p_str}'"));
    }
    let p: u16 = p_str
        .parse()
        .map_err(|_| format!("port out of range in direct_signal_url: '{p_str}'"))?;
    if p == 0 {
        return Err("port must be non-zero in direct_signal_url".to_string());
    }
    Ok(p)
}

fn validate_hostname_or_ipv4(host: &str) -> Result<(), String> {
    if host.is_empty() || host.len() > 253 {
        return Err("invalid host length in direct_signal_url".to_string());
    }
    if host.starts_with('.') || host.starts_with('-') || host.ends_with('-') {
        return Err("invalid host syntax in direct_signal_url".to_string());
    }
    if !host
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || b == b'.' || b == b'-')
    {
        return Err("invalid host character in direct_signal_url".to_string());
    }
    Ok(())
}

/// Forward a Phase 3 `POST /offer` JSON body to a host's embedded `ow_lan_signal_server`.
pub async fn forward_offer_post(
    direct_signal_url: &str,
    json_body: &[u8],
    timeout: Duration,
) -> Result<ProxyResponse, ProxyError> {
    let ep = parse_http_endpoint(direct_signal_url).map_err(ProxyError::InvalidEndpoint)?;
    let path = format!("{}/offer", ep.base_path);
    let addr = ep.connect_addr();
    let host_hdr = ep.host_header();

    tokio::time::timeout(timeout, async move {
        let mut stream = TcpStream::connect(&addr)
            .await
            .map_err(|e| ProxyError::Unreachable(format!("connect {addr}: {e}")))?;
        let req_head = format!(
            "POST {path} HTTP/1.1\r\n\
             Host: {host_hdr}\r\n\
             Content-Type: application/json\r\n\
             Content-Length: {}\r\n\
             Connection: close\r\n\
             \r\n",
            json_body.len()
        );
        stream
            .write_all(req_head.as_bytes())
            .await
            .map_err(|e| ProxyError::Unreachable(format!("write headers: {e}")))?;
        stream
            .write_all(json_body)
            .await
            .map_err(|e| ProxyError::Unreachable(format!("write body: {e}")))?;
        stream
            .flush()
            .await
            .map_err(|e| ProxyError::Unreachable(format!("flush: {e}")))?;

        let mut raw = Vec::with_capacity(4096);
        let mut chunk = [0u8; 4096];
        loop {
            let n = stream
                .read(&mut chunk)
                .await
                .map_err(|e| ProxyError::Unreachable(format!("read response: {e}")))?;
            if n == 0 {
                break;
            }
            if raw.len() + n > MAX_PROXY_RESP_BYTES {
                return Err(ProxyError::Unreachable(
                    "host signal response exceeded 128 KB".to_string(),
                ));
            }
            raw.extend_from_slice(&chunk[..n]);
        }

        let header_end = raw
            .windows(4)
            .position(|w| w == b"\r\n\r\n")
            .ok_or_else(|| ProxyError::Unreachable("malformed HTTP response from host".to_string()))?;
        let head_str = std::str::from_utf8(&raw[..header_end])
            .map_err(|_| ProxyError::Unreachable("non-UTF8 HTTP headers from host".to_string()))?;
        let status_line = head_str
            .lines()
            .next()
            .ok_or_else(|| ProxyError::Unreachable("empty HTTP response from host".to_string()))?;
        let status: u16 = status_line
            .split_whitespace()
            .nth(1)
            .and_then(|s| s.parse().ok())
            .ok_or_else(|| {
                ProxyError::Unreachable(format!("unparseable HTTP status line: {status_line}"))
            })?;

        let body = raw[header_end + 4..].to_vec();
        Ok(ProxyResponse { status, body })
    })
    .await
    .map_err(|_| ProxyError::Timeout("timed out contacting direct host signal server".to_string()))?
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_valid_ipv4_hostname_and_ipv6_endpoints() {
        let ep1 = parse_http_endpoint("http://127.0.0.1:27916/").unwrap();
        assert_eq!(ep1.host, "127.0.0.1");
        assert_eq!(ep1.port, 27916);
        assert!(ep1.is_loopback_or_unspecified());

        let ep2 = parse_http_endpoint("http://[::1]:27916/prefix/").unwrap();
        assert_eq!(ep2.host, "::1");
        assert_eq!(ep2.port, 27916);
        assert!(ep2.is_ipv6);
        assert_eq!(ep2.base_path, "/prefix");
        assert!(ep2.is_loopback_or_unspecified());
    }

    #[test]
    fn rejects_malformed_ports_and_unbracketed_ipv6() {
        assert!(parse_http_endpoint("http://127.0.0.1:notaport").is_err());
        assert!(parse_http_endpoint("http://127.0.0.1:0").is_err());
        assert!(parse_http_endpoint("http://127.0.0.1:99999").is_err());
        assert!(parse_http_endpoint("http://::1:27916").is_err());
        assert!(parse_http_endpoint("http://[::1:27916").is_err());
        assert!(parse_http_endpoint("http://user@127.0.0.1:27916").is_err());
    }
}
