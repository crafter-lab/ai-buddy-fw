//! Authenticated LAN WebSocket tunnel (#23, 0.5.0).
//! Clean-room RFC 6455 text-frame server carrying `hub/PROTOCOL.md` (`ab-link`) lines over local Wi-Fi.
//! Security does NOT rely on LAN trust: every session performs `ab-link` `hello`/`auth` challenge with
//! shared pairing key `K` and 64-bit HMAC tags per sequence number (`q=<seq> t=<mac>`).
use base64::Engine;
use serde::Serialize;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{TcpListener, TcpStream, UdpSocket};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;

pub const LAN_WS_PORT: u16 = 7432;
const WS_MAGIC: &str = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

#[derive(Clone, Debug, Serialize)]
pub struct LanStatus {
    pub enabled: bool,
    pub listening: bool,
    pub port: u16,
    pub local_ip: String,
    pub url: String,
}

/// Minimal pure-Rust SHA-1 (FIPS 180-4) used exclusively for RFC 6455 `Sec-WebSocket-Accept`.
fn sha1(data: &[u8]) -> [u8; 20] {
    let mut h: [u32; 5] = [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0];
    let bit_len = (data.len() as u64).wrapping_mul(8);
    let mut msg = data.to_vec();
    msg.push(0x80);
    while (msg.len() % 64) != 56 {
        msg.push(0);
    }
    msg.extend_from_slice(&bit_len.to_be_bytes());
    for chunk in msg.chunks_exact(64) {
        let mut w = [0u32; 80];
        for i in 0..16 {
            w[i] = u32::from_be_bytes([chunk[4 * i], chunk[4 * i + 1], chunk[4 * i + 2], chunk[4 * i + 3]]);
        }
        for i in 16..80 {
            w[i] = (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]).rotate_left(1);
        }
        let (mut a, mut b, mut c, mut d, mut e) = (h[0], h[1], h[2], h[3], h[4]);
        for (i, &wi) in w.iter().enumerate() {
            let (f, k) = match i {
                0..=19 => ((b & c) | ((!b) & d), 0x5A827999u32),
                20..=39 => (b ^ c ^ d, 0x6ED9EBA1u32),
                40..=59 => ((b & c) | (b & d) | (c & d), 0x8F1BBCDCu32),
                _ => (b ^ c ^ d, 0xCA62C1D6u32),
            };
            let temp = a
                .rotate_left(5)
                .wrapping_add(f)
                .wrapping_add(e)
                .wrapping_add(k)
                .wrapping_add(wi);
            e = d;
            d = c;
            c = b.rotate_left(30);
            b = a;
            a = temp;
        }
        h[0] = h[0].wrapping_add(a);
        h[1] = h[1].wrapping_add(b);
        h[2] = h[2].wrapping_add(c);
        h[3] = h[3].wrapping_add(d);
        h[4] = h[4].wrapping_add(e);
    }
    let mut out = [0u8; 20];
    for (i, v) in h.iter().enumerate() {
        out[4 * i..4 * i + 4].copy_from_slice(&v.to_be_bytes());
    }
    out
}

pub fn ws_accept_key(client_key: &str) -> String {
    let mut input = Vec::with_capacity(client_key.len() + WS_MAGIC.len());
    input.extend_from_slice(client_key.trim().as_bytes());
    input.extend_from_slice(WS_MAGIC.as_bytes());
    base64::engine::general_purpose::STANDARD.encode(sha1(&input))
}

/// Encodes one unmasked server->client RFC 6455 text frame (payload <= 65535 B).
pub fn encode_ws_text_frame(payload: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(payload.len() + 4);
    out.push(0x81); // FIN + text opcode
    if payload.len() < 126 {
        out.push(payload.len() as u8);
    } else {
        out.push(126);
        out.extend_from_slice(&(payload.len() as u16).to_be_bytes());
    }
    out.extend_from_slice(payload);
    out
}

/// Reads one RFC 6455 frame from a client socket (unmasks if masked). Returns `Ok(Some(text))` for
/// text frames, `Ok(None)` for close frames or pings (handled internally).
pub fn read_ws_frame(stream: &mut TcpStream) -> std::io::Result<Option<String>> {
    loop {
        let mut hdr = [0u8; 2];
        stream.read_exact(&mut hdr)?;
        let opcode = hdr[0] & 0x0F;
        let masked = (hdr[1] & 0x80) != 0;
        let mut len = (hdr[1] & 0x7F) as usize;
        if len == 126 {
            let mut b = [0u8; 2];
            stream.read_exact(&mut b)?;
            len = u16::from_be_bytes(b) as usize;
        } else if len == 127 || len > 4096 {
            return Err(std::io::Error::new(std::io::ErrorKind::InvalidData, "frame too large"));
        }
        let mut mask = [0u8; 4];
        if masked {
            stream.read_exact(&mut mask)?;
        }
        let mut buf = vec![0u8; len];
        if len > 0 {
            stream.read_exact(&mut buf)?;
        }
        if masked {
            for (i, b) in buf.iter_mut().enumerate() {
                *b ^= mask[i % 4];
            }
        }
        match opcode {
            0x8 => return Ok(None), // Close
            0x9 => {
                // Ping -> Pong
                let mut pong = Vec::with_capacity(len + 2);
                pong.push(0x8A);
                pong.push(len.min(125) as u8);
                pong.extend_from_slice(&buf[..len.min(125)]);
                let _ = stream.write_all(&pong);
                continue;
            }
            0x1 | 0x2 => {
                let s = String::from_utf8(buf)
                    .map_err(|_| std::io::Error::new(std::io::ErrorKind::InvalidData, "utf8"))?;
                return Ok(Some(s));
            }
            _ => continue,
        }
    }
}

/// Performs RFC 6455 HTTP Upgrade handshake on an accepted TCP stream.
pub fn server_handshake(stream: &mut TcpStream) -> std::io::Result<()> {
    stream.set_read_timeout(Some(Duration::from_secs(5)))?;
    let mut reader = BufReader::new(stream.try_clone()?);
    let mut key: Option<String> = None;
    let mut lines_read = 0;
    loop {
        let mut line = String::new();
        let n = reader.read_line(&mut line)?;
        if n == 0 || line == "\r\n" || line == "\n" {
            break;
        }
        lines_read += 1;
        if lines_read > 32 {
            return Err(std::io::Error::new(std::io::ErrorKind::InvalidData, "too many headers"));
        }
        if let Some((k, v)) = line.split_once(':') {
            if k.trim().eq_ignore_ascii_case("Sec-WebSocket-Key") {
                key = Some(v.trim().to_string());
            }
        }
    }
    let Some(k) = key else {
        let _ = stream.write_all(b"HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n");
        return Err(std::io::Error::new(std::io::ErrorKind::InvalidData, "missing ws key"));
    };
    let accept = ws_accept_key(&k);
    let resp = format!(
        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: {accept}\r\n\r\n"
    );
    stream.write_all(resp.as_bytes())?;
    stream.set_read_timeout(None)?;
    Ok(())
}

/// Best-effort local LAN IPv4 address (no packets sent; OS routing table probe only).
pub fn detect_lan_ip() -> String {
    if let Ok(sock) = UdpSocket::bind("0.0.0.0:0") {
        if sock.connect("192.0.2.1:80").is_ok() {
            if let Ok(addr) = sock.local_addr() {
                return addr.ip().to_string();
            }
        }
    }
    "127.0.0.1".to_string()
}

pub fn spawn_lan_ws_listener<FConn>(
    port: u16,
    enabled: Arc<AtomicBool>,
    listening: Arc<AtomicBool>,
    stopping: Arc<AtomicBool>,
    on_client: FConn,
) where
    FConn: Fn(TcpStream) + Send + Sync + 'static,
{
    let on_client = Arc::new(on_client);
    std::thread::spawn(move || {
        while !stopping.load(Ordering::SeqCst) {
            if !enabled.load(Ordering::SeqCst) {
                listening.store(false, Ordering::SeqCst);
                std::thread::sleep(Duration::from_millis(400));
                continue;
            }
            let Ok(listener) = TcpListener::bind(("0.0.0.0", port)) else {
                listening.store(false, Ordering::SeqCst);
                std::thread::sleep(Duration::from_secs(2));
                continue;
            };
            let _ = listener.set_nonblocking(true);
            listening.store(true, Ordering::SeqCst);
            while enabled.load(Ordering::SeqCst) && !stopping.load(Ordering::SeqCst) {
                match listener.accept() {
                    Ok((mut stream, _)) => {
                        let cb = Arc::clone(&on_client);
                        std::thread::spawn(move || {
                            let _ = stream.set_nodelay(true);
                            if server_handshake(&mut stream).is_ok() {
                                cb(stream);
                            }
                        });
                    }
                    Err(ref e) if e.kind() == std::io::ErrorKind::WouldBlock => {
                        std::thread::sleep(Duration::from_millis(120));
                    }
                    Err(_) => break,
                }
            }
            listening.store(false, Ordering::SeqCst);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rfc6455_accept_key_matches_standard_test_vector() {
        // RFC 6455 section 1.3 official vector
        assert_eq!(
            ws_accept_key("dGhlIHNhbXBsZSBub25jZQ=="),
            "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="
        );
    }

    #[test]
    fn ws_handshake_and_frame_exchange_roundtrip() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let port = listener.local_addr().unwrap().port();
        let srv = std::thread::spawn(move || {
            let (mut s, _) = listener.accept().unwrap();
            server_handshake(&mut s).unwrap();
            let msg = read_ws_frame(&mut s).unwrap().unwrap();
            assert_eq!(msg, "@hello v=1");
            s.write_all(&encode_ws_text_frame(b"@pong")).unwrap();
        });

        let mut c = TcpStream::connect(("127.0.0.1", port)).unwrap();
        c.write_all(
            b"GET / HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n",
        )
        .unwrap();
        let mut r = BufReader::new(c.try_clone().unwrap());
        let mut status = String::new();
        r.read_line(&mut status).unwrap();
        assert!(status.contains("101"));
        loop {
            let mut h = String::new();
            r.read_line(&mut h).unwrap();
            if h == "\r\n" || h.is_empty() {
                break;
            }
        }
        // Send masked client text frame "@hello v=1"
        let payload = b"@hello v=1";
        let mask = [0x11, 0x22, 0x33, 0x44];
        let mut frame = vec![0x81, 0x80 | (payload.len() as u8)];
        frame.extend_from_slice(&mask);
        for (i, b) in payload.iter().enumerate() {
            frame.push(b ^ mask[i % 4]);
        }
        c.write_all(&frame).unwrap();

        let mut hdr = [0u8; 2];
        r.read_exact(&mut hdr).unwrap();
        assert_eq!(hdr[0], 0x81);
        let mut reply = vec![0u8; (hdr[1] & 0x7F) as usize];
        r.read_exact(&mut reply).unwrap();
        assert_eq!(reply, b"@pong");
        srv.join().unwrap();
    }
}
