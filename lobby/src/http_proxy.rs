use crate::model::{is_valid_outwars_guid, OW_SIGNAL_MAX_CANDIDATES, OW_SIGNAL_MAX_SDP_LEN};
use serde::Deserialize;
use std::net::{IpAddr, Ipv4Addr, Ipv6Addr, SocketAddr};
use std::time::Duration;
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::TcpStream;

/// Maximum response size accepted from a direct host signalling server.
/// A valid WebRTC SDP answer (<= 16 KiB) plus up to 32 ICE candidates fits well under 64 KiB.
const MAX_PROXY_RESP_BYTES: usize = 64 * 1024;
const MAX_CANDIDATE_LEN: usize = 512;

/// Fixed opaque error returned to clients for any direct-signalling failure
/// (connect refused, timeout, DNS failure, disallowed address, non-200 HTTP,
/// malformed response, or invalid offer-answer JSON). Never leaks OS connect
/// diagnostics or upstream response bodies.
pub const OPAQUE_DIRECT_ERROR: &str = "direct signaling target unavailable";

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ProxyError {
    Unavailable,
}

impl std::fmt::Display for ProxyError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::Unavailable => f.write_str(OPAQUE_DIRECT_ERROR),
        }
    }
}

impl std::error::Error for ProxyError {}

/// Strict typed subset of a direct host's `POST /offer` JSON answer.
/// Unknown upstream fields are silently discarded and never forwarded to callers.
#[derive(Debug, Clone, PartialEq, Eq, Deserialize)]
pub struct DirectOfferAnswer {
    pub peer_id: u32,
    #[serde(default)]
    pub host_peer_id: Option<u32>,
    #[serde(default)]
    pub guid: Option<String>,
    #[serde(default)]
    pub cur_players: Option<u32>,
    pub sdp: String,
    #[serde(default)]
    pub candidates: Vec<String>,
}

impl DirectOfferAnswer {
    /// Validate that every field matches the expected WebRTC SDP answer schema
    /// required by `ow_lan_signal_http_post_offer` (`ow_net_lan_signal.c`) and
    /// `ow_net_webrtc.cpp`.
    pub fn validate(&self) -> Result<(), &'static str> {
        if self.peer_id == 0 {
            return Err("direct answer missing non-zero peer_id");
        }
        if let Some(ref g) = self.guid {
            if !is_valid_outwars_guid(g) {
                return Err("direct answer guid does not match Outwars app GUID");
            }
        }
        validate_sdp_answer(&self.sdp)?;
        if self.candidates.len() > OW_SIGNAL_MAX_CANDIDATES {
            return Err("direct answer exceeded maximum ICE candidates");
        }
        for cand in &self.candidates {
            validate_ice_candidate(cand)?;
        }
        Ok(())
    }
}

fn validate_sdp_answer(sdp: &str) -> Result<(), &'static str> {
    if sdp.is_empty() || sdp.len() > OW_SIGNAL_MAX_SDP_LEN {
        return Err("direct answer sdp length out of range");
    }
    if !(sdp == "v=0" || sdp.starts_with("v=0\r\n") || sdp.starts_with("v=0\n")) {
        return Err("direct answer sdp must begin with RFC 4566 version line 'v=0'");
    }
    let mut line_count = 0usize;
    for raw_line in sdp.split('\n') {
        let line = raw_line.strip_suffix('\r').unwrap_or(raw_line);
        if line.is_empty() {
            continue;
        }
        line_count += 1;
        let bytes = line.as_bytes();
        if bytes.len() < 2 || !bytes[0].is_ascii_lowercase() || bytes[1] != b'=' {
            return Err("direct answer sdp contains non-SDP line");
        }
        if !bytes
            .iter()
            .all(|&b| (0x20..=0x7E).contains(&b) || b == b'\t')
        {
            return Err("direct answer sdp contains non-printable bytes");
        }
    }
    if line_count == 0 {
        return Err("direct answer sdp has no lines");
    }
    Ok(())
}

fn validate_ice_candidate(cand: &str) -> Result<(), &'static str> {
    let trimmed = cand.trim();
    if trimmed.is_empty() || trimmed.len() > MAX_CANDIDATE_LEN {
        return Err("direct answer ICE candidate length out of range");
    }
    if !(trimmed.starts_with("candidate:") || trimmed.starts_with("a=candidate:")) {
        return Err("direct answer ICE candidate has unexpected prefix");
    }
    if !trimmed.bytes().all(|b| (0x20..=0x7E).contains(&b)) {
        return Err("direct answer ICE candidate contains invalid characters");
    }
    Ok(())
}

/// Canonicalize IPv4-mapped IPv6 addresses (`::ffff:a.b.c.d`) into their IPv4 address.
pub fn canonicalize_ip(ip: IpAddr) -> IpAddr {
    match ip {
        IpAddr::V4(v4) => IpAddr::V4(v4),
        IpAddr::V6(v6) => match v6.to_ipv4_mapped() {
            Some(v4) => IpAddr::V4(v4),
            None => IpAddr::V6(v6),
        },
    }
}

/// Returns `true` if `ip` is NOT a globally routable unicast address safe for
/// outbound direct-signalling connections.
///
/// IPv4-mapped IPv6 addresses (`::ffff:0:0/96`) are canonicalized via
/// `Ipv6Addr::to_ipv4_mapped()` and evaluated against every IPv4 rule.
pub fn is_disallowed_direct_ip(ip: IpAddr) -> bool {
    match canonicalize_ip(ip) {
        IpAddr::V4(v4) => is_disallowed_ipv4(v4),
        IpAddr::V6(v6) => is_disallowed_ipv6_non_mapped(v6),
    }
}

fn is_disallowed_ipv4(v4: Ipv4Addr) -> bool {
    let [a, b, c, _d] = v4.octets();
    a == 0                                          // 0.0.0.0/8 (unspecified / "this network")
        || a == 10                                  // 10.0.0.0/8 (RFC 1918 private)
        || (a == 100 && (b & 0xC0) == 64)           // 100.64.0.0/10 (RFC 6598 CGNAT / shared)
        || a == 127                                 // 127.0.0.0/8 (loopback)
        || (a == 169 && b == 254)                   // 169.254.0.0/16 (link-local / cloud metadata)
        || (a == 172 && (b & 0xF0) == 16)           // 172.16.0.0/12 (RFC 1918 private)
        || (a == 192 && b == 0 && c == 0)           // 192.0.0.0/24 (IETF protocol assignments)
        || (a == 192 && b == 0 && c == 2)           // 192.0.2.0/24 (TEST-NET-1 documentation)
        || (a == 192 && b == 88 && c == 99)         // 192.88.99.0/24 (deprecated 6to4 relay anycast)
        || (a == 192 && b == 168)                   // 192.168.0.0/16 (RFC 1918 private)
        || (a == 198 && (b & 0xFE) == 18)           // 198.18.0.0/15 (benchmarking)
        || (a == 198 && b == 51 && c == 100)        // 198.51.100.0/24 (TEST-NET-2 documentation)
        || (a == 203 && b == 0 && c == 113)         // 203.0.113.0/24 (TEST-NET-3 documentation)
        || a >= 224                                 // 224.0.0.0/4 multicast + 240.0.0.0/4 reserved/broadcast
}

fn is_disallowed_ipv6_non_mapped(v6: Ipv6Addr) -> bool {
    let s = v6.segments();
    if v6.is_loopback()
        || v6.is_unspecified()
        || v6.is_multicast()
        || (s[0] & 0xFE00) == 0xFC00                // fc00::/7 (unique-local)
        || (s[0] & 0xFFC0) == 0xFE80                // fe80::/10 (link-local)
        || (s[0] & 0xFFC0) == 0xFEC0                // fec0::/10 (deprecated site-local)
    {
        return true;
    }
    // Only IANA Global Unicast (2000::/3) is globally routable. This also rejects
    // ::/96 (IPv4-compatible), ::ffff:0:0:0/96 (IPv4-translated), 64:ff9b::/96 and
    // 64:ff9b:1::/48 (NAT64), 100::/64 (discard), and unallocated space.
    if (s[0] & 0xE000) != 0x2000 {
        return true;
    }
    // Special-purpose allocations inside 2000::/3:
    if (s[0] == 0x2001 && (s[1] & 0xFE00) == 0)     // 2001::/23 (IETF protocol / Teredo / ORCHID / benchmark)
        || (s[0] == 0x2001 && s[1] == 0x0DB8)       // 2001:db8::/32 (documentation)
        || s[0] == 0x2002                           // 2002::/16 (deprecated 6to4)
        || (s[0] == 0x3FFF && s[1] < 0x1000)        // 3fff::/20 (documentation, RFC 9637)
    {
        return true;
    }
    false
}

/// Returns `true` if `host` is a literal localhost name (including trailing dot or `*.localhost`).
pub fn is_localhost_name(host: &str) -> bool {
    let trimmed = host.trim_end_matches('.');
    trimmed.eq_ignore_ascii_case("localhost")
        || trimmed
            .to_ascii_lowercase()
            .ends_with(".localhost")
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
        if is_localhost_name(&self.host) {
            return true;
        }
        if let Ok(ip) = self.host.parse::<IpAddr>() {
            let canon = canonicalize_ip(ip);
            return canon.is_loopback() || canon.is_unspecified();
        }
        false
    }
}

#[derive(Debug, Clone)]
pub struct ValidatedDirectEndpoint {
    pub endpoint: ParsedEndpoint,
    pub addrs: Vec<SocketAddr>,
}

/// Parse and strictly validate an `http://host[:port][/base_path]` endpoint (IPv4, hostname, or `[IPv6]`).
pub fn parse_http_endpoint(url: &str) -> Result<ParsedEndpoint, String> {
    let trimmed = url.trim();
    if trimmed.is_empty() || trimmed.len() > 256 {
        return Err("invalid direct_signal_url length".to_string());
    }
    if trimmed.bytes().any(|b| b <= 0x20 || b >= 0x7F) {
        return Err("direct_signal_url contains whitespace, control, or non-ASCII characters".to_string());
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
    if raw_path.contains('?') || raw_path.contains('#') || raw_path.contains('\\') || raw_path.contains("..") {
        return Err("direct_signal_url path contains forbidden characters or segments".to_string());
    }
    let base_path = raw_path.trim_end_matches('/').to_string();

    let (host, port, is_ipv6) = if let Some(after_open) = authority.strip_prefix('[') {
        let close = after_open
            .find(']')
            .ok_or_else(|| "unclosed IPv6 bracket in direct_signal_url".to_string())?;
        let ip_str = &after_open[..close];
        ip_str
            .parse::<Ipv6Addr>()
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
    // Canonical dotted-quad IPv4 literals (strict decimal, no leading-zero octal) are accepted here
    // and checked against the IP disallow list in resolve_and_validate_direct_endpoint().
    if host.parse::<Ipv4Addr>().is_ok() {
        return Ok(());
    }
    // Otherwise validate as an RFC 1123 / RFC 3696 DNS hostname and reject ambiguous
    // inet_aton numeric forms (octal 0177.0.0.1, hex 0x7f000001, decimal 2130706433, short 127.1).
    let stripped = host.strip_suffix('.').unwrap_or(host);
    if stripped.is_empty() || stripped.ends_with('.') {
        return Err("invalid host syntax in direct_signal_url".to_string());
    }
    let labels: Vec<&str> = stripped.split('.').collect();
    for label in &labels {
        if label.is_empty()
            || label.len() > 63
            || label.starts_with('-')
            || label.ends_with('-')
        {
            return Err("invalid hostname label in direct_signal_url".to_string());
        }
    }
    let is_inet_aton_token = |tok: &str| -> bool {
        if tok.bytes().all(|b| b.is_ascii_digit()) {
            return true;
        }
        if let Some(hex) = tok.strip_prefix("0x").or_else(|| tok.strip_prefix("0X")) {
            return !hex.is_empty() && hex.bytes().all(|b| b.is_ascii_hexdigit());
        }
        false
    };
    if labels.iter().all(|l| is_inet_aton_token(l)) {
        return Err("non-canonical numeric IPv4 form is not permitted in direct_signal_url".to_string());
    }
    if let Some(last) = labels.last() {
        if last.bytes().all(|b| b.is_ascii_digit()) {
            return Err("invalid all-numeric top-level label in direct_signal_url".to_string());
        }
    }
    Ok(())
}

/// Resolve `ep.host` into concrete `SocketAddr`s (using `tokio::net::lookup_host` for
/// hostnames) and refuse the endpoint if ANY resolved address is disallowed or points
/// back to this lobby's own port.
///
/// The returned `SocketAddr`s are canonicalized (IPv4-mapped IPv6 -> IPv4) and must be
/// passed directly to `TcpStream::connect` so no second DNS resolution ever occurs.
pub async fn resolve_and_validate_direct_endpoint(
    ep: &ParsedEndpoint,
    allow_private_targets: bool,
    lobby_bound_port: u16,
    lobby_bind_addr: &str,
) -> Result<ValidatedDirectEndpoint, String> {
    if !allow_private_targets && is_localhost_name(&ep.host) {
        return Err("direct_signal_url cannot target localhost".to_string());
    }

    let raw_addrs: Vec<SocketAddr> = if let Ok(ip) = ep.host.parse::<IpAddr>() {
        vec![SocketAddr::new(ip, ep.port)]
    } else {
        tokio::net::lookup_host((ep.host.as_str(), ep.port))
            .await
            .map_err(|_| "failed to resolve direct_signal_url host".to_string())?
            .collect()
    };

    if raw_addrs.is_empty() {
        return Err("direct_signal_url host resolved to no addresses".to_string());
    }

    let lobby_bind_ip = lobby_bind_addr.parse::<IpAddr>().ok().map(canonicalize_ip);
    let mut checked = Vec::with_capacity(raw_addrs.len());

    for raw in raw_addrs {
        let ip = canonicalize_ip(raw.ip());
        let addr = SocketAddr::new(ip, raw.port());

        // Always block self-proxy loops back to this lobby's own port, even in local tests.
        if lobby_bound_port != 0 && addr.port() == lobby_bound_port {
            let points_to_self = ip.is_loopback()
                || ip.is_unspecified()
                || lobby_bind_ip.is_some_and(|b| b == ip)
                || ep.host.eq_ignore_ascii_case(lobby_bind_addr);
            if points_to_self {
                return Err(
                    "direct_signal_url cannot point back to this lobby server (self-proxy loop)"
                        .to_string(),
                );
            }
        }

        if !allow_private_targets && is_disallowed_direct_ip(ip) {
            return Err(
                "direct_signal_url resolves to a disallowed non-public IP address".to_string(),
            );
        }

        if !checked.contains(&addr) {
            checked.push(addr);
        }
    }

    Ok(ValidatedDirectEndpoint {
        endpoint: ep.clone(),
        addrs: checked,
    })
}

/// Forward a Phase 3 `POST /offer` JSON body to a direct host's embedded `ow_lan_signal_server`.
///
/// Security invariants:
/// 1. Resolves and validates EVERY candidate `SocketAddr` right before connecting, then
///    connects directly to the validated `SocketAddr` (`TcpStream::connect(checked_addr)`)
///    without re-resolving the hostname (zero DNS rebinding).
/// 2. Requires HTTP 200 (no redirects followed, no chunked smuggling) and strictly parses
///    the JSON body into `DirectOfferAnswer` (zero raw reply forwarding).
/// 3. Maps every connect, timeout, DNS, HTTP, or parse failure to `ProxyError::Unavailable`
///    (fixed opaque error, zero port-scan or OS-error oracle).
pub async fn forward_offer_post(
    direct_signal_url: &str,
    json_body: &[u8],
    timeout: Duration,
    allow_private_targets: bool,
    lobby_bound_port: u16,
    lobby_bind_addr: &str,
) -> Result<DirectOfferAnswer, ProxyError> {
    let ep = match parse_http_endpoint(direct_signal_url) {
        Ok(ep) => ep,
        Err(reason) => {
            tracing::debug!(reason = %reason, "direct offer endpoint parse failed");
            return Err(ProxyError::Unavailable);
        }
    };
    let path = format!("{}/offer", ep.base_path);
    let host_hdr = ep.host_header();
    let bind_addr_owned = lobby_bind_addr.to_string();

    let exchange = tokio::time::timeout(timeout, async move {
        let validated = match resolve_and_validate_direct_endpoint(
            &ep,
            allow_private_targets,
            lobby_bound_port,
            &bind_addr_owned,
        )
        .await
        {
            Ok(v) => v,
            Err(reason) => {
                tracing::debug!(reason = %reason, "direct offer target validation rejected");
                return Err(ProxyError::Unavailable);
            }
        };

        // Connect strictly to the validated SocketAddr(s); never pass hostname back to connect().
        let mut stream_opt = None;
        for checked_addr in validated.addrs {
            match TcpStream::connect(checked_addr).await {
                Ok(s) => {
                    stream_opt = Some(s);
                    break;
                }
                Err(err) => {
                    tracing::debug!(
                        target = %checked_addr,
                        error = %err,
                        "direct signal connect failed"
                    );
                }
            }
        }
        let mut stream = stream_opt.ok_or(ProxyError::Unavailable)?;

        let req_head = format!(
            "POST {path} HTTP/1.1\r\n\
             Host: {host_hdr}\r\n\
             Content-Type: application/json\r\n\
             Content-Length: {}\r\n\
             X-OW-Lobby-Proxy: 1\r\n\
             Connection: close\r\n\
             \r\n",
            json_body.len()
        );
        if stream.write_all(req_head.as_bytes()).await.is_err()
            || stream.write_all(json_body).await.is_err()
            || stream.flush().await.is_err()
        {
            tracing::debug!("direct signal request write failed");
            return Err(ProxyError::Unavailable);
        }

        let mut raw = Vec::with_capacity(4096);
        let mut chunk = [0u8; 4096];
        let mut parsed_header_end: Option<usize> = None;
        let mut expected_content_len: Option<usize> = None;

        loop {
            let n = match stream.read(&mut chunk).await {
                Ok(n) => n,
                Err(err) => {
                    tracing::debug!(error = %err, "direct signal read failed");
                    return Err(ProxyError::Unavailable);
                }
            };
            if n == 0 {
                break;
            }
            if raw.len().saturating_add(n) > MAX_PROXY_RESP_BYTES {
                tracing::debug!("direct signal response exceeded byte cap");
                return Err(ProxyError::Unavailable);
            }
            raw.extend_from_slice(&chunk[..n]);

            if parsed_header_end.is_none() {
                if let Some(hend) = raw.windows(4).position(|w| w == b"\r\n\r\n") {
                    let cl = parse_and_validate_http_headers(&raw[..hend])?;
                    if let Some(len) = cl {
                        let total = hend
                            .checked_add(4)
                            .and_then(|x| x.checked_add(len));
                        if total.is_none_or(|t| t > MAX_PROXY_RESP_BYTES) {
                            tracing::debug!("direct signal Content-Length exceeded byte cap");
                            return Err(ProxyError::Unavailable);
                        }
                    }
                    parsed_header_end = Some(hend);
                    expected_content_len = cl;
                }
            }

            if let (Some(hend), Some(cl)) = (parsed_header_end, expected_content_len) {
                if let Some(total) = hend.checked_add(4).and_then(|x| x.checked_add(cl)) {
                    if raw.len() >= total {
                        break;
                    }
                }
            }
        }

        let header_end = parsed_header_end.ok_or(ProxyError::Unavailable)?;
        let body_start = header_end + 4;
        let body_slice = match expected_content_len {
            Some(cl) => {
                if raw.len() < body_start + cl {
                    tracing::debug!("direct signal body truncated before Content-Length");
                    return Err(ProxyError::Unavailable);
                }
                &raw[body_start..body_start + cl]
            }
            None => &raw[body_start..],
        };

        let answer: DirectOfferAnswer = match serde_json::from_slice(body_slice) {
            Ok(ans) => ans,
            Err(err) => {
                tracing::debug!(error = %err, "direct signal JSON answer parse failed");
                return Err(ProxyError::Unavailable);
            }
        };
        if let Err(reason) = answer.validate() {
            tracing::debug!(reason = %reason, "direct signal answer validation failed");
            return Err(ProxyError::Unavailable);
        }
        Ok(answer)
    })
    .await;

    match exchange {
        Ok(res) => res,
        Err(_) => {
            tracing::debug!("direct signal request timed out");
            Err(ProxyError::Unavailable)
        }
    }
}

/// Strictly validate HTTP/1.x 200 headers from a direct host.
/// Refuses non-200 status (including 3xx redirects), chunked transfer encoding,
/// and duplicate conflicting Content-Length headers.
fn parse_and_validate_http_headers(head_bytes: &[u8]) -> Result<Option<usize>, ProxyError> {
    let head_str = std::str::from_utf8(head_bytes).map_err(|_| ProxyError::Unavailable)?;
    let mut lines = head_str.split("\r\n");
    let status_line = lines.next().ok_or(ProxyError::Unavailable)?;
    let mut parts = status_line.split_whitespace();
    let version = parts.next().ok_or(ProxyError::Unavailable)?;
    if version != "HTTP/1.1" && version != "HTTP/1.0" {
        return Err(ProxyError::Unavailable);
    }
    let status: u16 = parts
        .next()
        .and_then(|s| s.parse().ok())
        .ok_or(ProxyError::Unavailable)?;
    if status != 200 {
        tracing::debug!(status, "direct signal returned non-200 status");
        return Err(ProxyError::Unavailable);
    }

    let mut content_len: Option<usize> = None;
    for line in lines {
        if line.is_empty() {
            continue;
        }
        let (name, val) = line.split_once(':').ok_or(ProxyError::Unavailable)?;
        let name_trim = name.trim();
        let val_trim = val.trim();
        if name_trim.eq_ignore_ascii_case("transfer-encoding") {
            // ow_lan_signal_server always emits Content-Length; refuse chunked smuggling.
            return Err(ProxyError::Unavailable);
        }
        if name_trim.eq_ignore_ascii_case("content-length") {
            let parsed: usize = val_trim.parse().map_err(|_| ProxyError::Unavailable)?;
            if let Some(prev) = content_len {
                if prev != parsed {
                    return Err(ProxyError::Unavailable);
                }
            }
            content_len = Some(parsed);
        }
    }

    Ok(content_len)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::Arc;
    use tokio::net::TcpListener;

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

        let ep3 = parse_http_endpoint("http://[::ffff:127.0.0.1]:27916/").unwrap();
        assert!(ep3.is_ipv6);
        assert!(ep3.is_loopback_or_unspecified());
    }

    #[test]
    fn rejects_malformed_ports_paths_and_unbracketed_ipv6() {
        assert!(parse_http_endpoint("http://127.0.0.1:notaport").is_err());
        assert!(parse_http_endpoint("http://127.0.0.1:0").is_err());
        assert!(parse_http_endpoint("http://127.0.0.1:99999").is_err());
        assert!(parse_http_endpoint("http://::1:27916").is_err());
        assert!(parse_http_endpoint("http://[::1:27916").is_err());
        assert!(parse_http_endpoint("http://user@127.0.0.1:27916").is_err());
        assert!(parse_http_endpoint("http://93.184.216.34:27916/../admin").is_err());
        assert!(parse_http_endpoint("http://93.184.216.34:27916/foo\\bar").is_err());
        // Non-canonical octal/hex/decimal/short IPv4 forms
        assert!(parse_http_endpoint("http://0177.0.0.1:27916").is_err());
        assert!(parse_http_endpoint("http://0x7f000001:27916").is_err());
        assert!(parse_http_endpoint("http://2130706433:27916").is_err());
        assert!(parse_http_endpoint("http://127.1:27916").is_err());
        assert!(parse_http_endpoint("http://0x7f.0x00.0x00.0x01:27916").is_err());
        assert!(parse_http_endpoint("http://0251.0376.0251.0376:80").is_err());
        assert!(parse_http_endpoint("http://2852039166:80").is_err());
        assert!(parse_http_endpoint("http://0xa9fea9fe:80").is_err());
        assert!(parse_http_endpoint("http://0:27916").is_err());
    }

    #[test]
    fn refuses_every_non_public_ipv4_ipv6_and_ipv4_mapped_range() {
        let disallowed = [
            // Loopback
            "127.0.0.1",
            "127.255.255.254",
            "::1",
            // Private RFC 1918
            "10.0.0.1",
            "10.255.255.254",
            "172.16.0.1",
            "172.31.255.254",
            "192.168.0.1",
            "192.168.1.1",
            // Link-local & cloud metadata
            "169.254.0.1",
            "169.254.169.254",
            "fe80::1",
            "febf::1234",
            // Unique-local IPv6
            "fc00::1",
            "fd12:3456:789a::1",
            // Unspecified / current network
            "0.0.0.0",
            "0.1.2.3",
            "::",
            // CGNAT / shared
            "100.64.0.1",
            "100.127.255.254",
            // Multicast, broadcast, documentation, benchmarking, reserved
            "192.0.0.1",
            "192.0.2.1",
            "192.88.99.1",
            "198.18.0.1",
            "198.19.255.254",
            "198.51.100.1",
            "203.0.113.1",
            "224.0.0.1",
            "239.255.255.250",
            "240.0.0.1",
            "255.255.255.255",
            "ff02::1",
            "fec0::1",
            "2001:db8::1",
            "2001::1",
            "2002:7f00:1::1",
            "3fff::1",
            "64:ff9b::127.0.0.1",
            "64:ff9b::169.254.169.254",
            "100::1",
            "::127.0.0.1",
            "::ffff:0:127.0.0.1",
            // IPv4-mapped IPv6 variants
            "::ffff:127.0.0.1",
            "::ffff:7f00:1",
            "::ffff:10.0.0.1",
            "::ffff:169.254.169.254",
            "::ffff:192.168.1.1",
            "::ffff:172.16.0.1",
            "::ffff:0.0.0.0",
            "::ffff:100.64.0.1",
            "::ffff:224.0.0.1",
            "::ffff:255.255.255.255",
            "::ffff:192.0.2.1",
        ];
        for raw in disallowed {
            let ip: IpAddr = raw.parse().unwrap_or_else(|e| panic!("parse {raw}: {e}"));
            assert!(
                is_disallowed_direct_ip(ip),
                "expected {raw} to be disallowed for direct signalling"
            );
        }

        let allowed = [
            "1.1.1.1",
            "8.8.8.8",
            "93.184.216.34",
            "100.63.255.255",
            "100.128.0.1",
            "172.15.255.255",
            "172.32.0.1",
            "198.17.255.255",
            "198.20.0.1",
            "2001:4860:4860::8888",
            "2606:4700:4700::1111",
            "::ffff:93.184.216.34",
        ];
        for raw in allowed {
            let ip: IpAddr = raw.parse().unwrap_or_else(|e| panic!("parse {raw}: {e}"));
            assert!(
                !is_disallowed_direct_ip(ip),
                "expected public address {raw} to be allowed"
            );
        }
    }

    #[test]
    fn validates_direct_offer_answer_schema_strictly() {
        let valid: DirectOfferAnswer = serde_json::from_str(
            r#"{
                "peer_id": 2,
                "host_peer_id": 1,
                "guid": "{AC660000-8AF9-11D0-A8BC-00A0C9008A48}",
                "sdp": "v=0\r\no=- 1 1 IN IP4 127.0.0.1\r\na=setup:active\r\n",
                "candidates": ["a=candidate:1 1 UDP 2130706431 198.51.100.2 50000 typ host"],
                "unexpected_secret": "must-be-ignored"
            }"#,
        )
        .unwrap();
        assert!(valid.validate().is_ok());

        // Missing or zero peer_id rejected
        let zero_peer: DirectOfferAnswer = serde_json::from_str(
            r#"{"peer_id": 0, "sdp": "v=0\r\na=setup:active\r\n"}"#,
        )
        .unwrap();
        assert!(zero_peer.validate().is_err());

        // Non-SDP arbitrary text rejected
        let non_sdp: DirectOfferAnswer = serde_json::from_str(
            r#"{"peer_id": 2, "sdp": "<html>internal secret</html>"}"#,
        )
        .unwrap();
        assert!(non_sdp.validate().is_err());

        // Smuggled non-SDP line after v=0 rejected
        let smuggled: DirectOfferAnswer = serde_json::from_str(
            r#"{"peer_id": 2, "sdp": "v=0\r\nAWS_SECRET_KEY=12345\r\n"}"#,
        )
        .unwrap();
        assert!(smuggled.validate().is_err());

        // Non-candidate string rejected
        let bad_cand: DirectOfferAnswer = serde_json::from_str(
            r#"{"peer_id": 2, "sdp": "v=0\r\n", "candidates": ["not-a-candidate"]}"#,
        )
        .unwrap();
        assert!(bad_cand.validate().is_err());
    }

    #[tokio::test]
    async fn forward_offer_refuses_loopback_and_localhost_without_connecting() {
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let port = listener.local_addr().unwrap().port();
        let hit = Arc::new(AtomicBool::new(false));
        let hit_bg = Arc::clone(&hit);
        let accept_task = tokio::spawn(async move {
            if let Ok((_sock, _)) =
                tokio::time::timeout(Duration::from_millis(250), listener.accept()).await
                    .unwrap_or(Err(std::io::Error::new(std::io::ErrorKind::TimedOut, "timeout")))
            {
                hit_bg.store(true, Ordering::SeqCst);
            }
        });

        for url in [
            format!("http://127.0.0.1:{port}"),
            format!("http://localhost:{port}"),
            format!("http://[::ffff:127.0.0.1]:{port}"),
        ] {
            let err = forward_offer_post(
                &url,
                br#"{"sdp":"v=0\r\n"}"#,
                Duration::from_millis(500),
                false,
                27920,
                "0.0.0.0",
            )
            .await
            .unwrap_err();
            assert_eq!(err, ProxyError::Unavailable);
            assert_eq!(err.to_string(), OPAQUE_DIRECT_ERROR);
        }

        let _ = accept_task.await;
        assert!(
            !hit.load(Ordering::SeqCst),
            "lobby must never open a TCP connection to a disallowed target"
        );
    }
}
