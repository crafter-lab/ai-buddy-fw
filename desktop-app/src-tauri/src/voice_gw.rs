//! LAN Voice Gateway (0.8.2): speaks the exact `ab_xz` WebSocket v1 + 16 kHz 60 ms Opus protocol
//! over local Wi-Fi (`ws://<local_ip>:7434/voice?agent=<id>`) so the ESP32-S3 can hold live voice
//! conversations with ANY of the 16 agents (Claude Code, Codex, Omniroute/Hermes, Beeper WhatsApp
//! Instinct / Telegram Cue / Grok Bot / Meta Muse, Maritime OpenClaw VM, or custom commands) with
//! zero extra firmware RAM and zero secrets on the device.
use base64::Engine;
use serde_json::Value;
use std::fs;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{TcpListener, TcpStream};
use std::path::PathBuf;
use std::process::Command;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};
use tauri::{AppHandle, Emitter};

pub const VOICE_GW_PORT: u16 = 7434;
const WS_MAGIC: &str = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

/// Pure-Rust SHA-1 for RFC 6455 `Sec-WebSocket-Accept`.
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
    for (i, &word) in h.iter().enumerate() {
        out[4 * i..4 * i + 4].copy_from_slice(&word.to_be_bytes());
    }
    out
}

fn ws_accept_key(client_key: &str) -> String {
    let mut s = String::with_capacity(client_key.len() + WS_MAGIC.len());
    s.push_str(client_key.trim());
    s.push_str(WS_MAGIC);
    base64::engine::general_purpose::STANDARD.encode(sha1(s.as_bytes()))
}

fn ws_write_frame(stream: &mut TcpStream, opcode: u8, payload: &[u8]) -> std::io::Result<()> {
    let mut hdr = Vec::with_capacity(10);
    hdr.push(0x80 | (opcode & 0x0F));
    if payload.len() < 126 {
        hdr.push(payload.len() as u8);
    } else if payload.len() <= u16::MAX as usize {
        hdr.push(126);
        hdr.extend_from_slice(&(payload.len() as u16).to_be_bytes());
    } else {
        hdr.push(127);
        hdr.extend_from_slice(&(payload.len() as u64).to_be_bytes());
    }
    stream.write_all(&hdr)?;
    stream.write_all(payload)?;
    stream.flush()
}

fn ws_send_text(stream: &mut TcpStream, txt: &str) -> std::io::Result<()> {
    ws_write_frame(stream, 0x01, txt.as_bytes())
}

fn ws_send_bin(stream: &mut TcpStream, data: &[u8]) -> std::io::Result<()> {
    ws_write_frame(stream, 0x02, data)
}

#[derive(Debug)]
enum WsFrame {
    Text(String),
    Bin(Vec<u8>),
    Ping(Vec<u8>),
    Close,
    Timeout,
}

fn ws_read_frame(stream: &mut TcpStream, idle_timeout: Duration) -> std::io::Result<WsFrame> {
    let _ = stream.set_read_timeout(Some(idle_timeout));
    let mut b0 = [0u8; 1];
    match stream.read(&mut b0) {
        Ok(0) => return Ok(WsFrame::Close),
        Ok(_) => {}
        Err(e) if e.kind() == std::io::ErrorKind::WouldBlock || e.kind() == std::io::ErrorKind::TimedOut => {
            return Ok(WsFrame::Timeout);
        }
        Err(e) => return Err(e),
    }
    // Once byte 0 of a frame arrived, give up to 3 s for the remainder of the frame over Wi-Fi.
    let _ = stream.set_read_timeout(Some(Duration::from_secs(3)));
    let mut b1 = [0u8; 1];
    stream.read_exact(&mut b1)?;
    let opcode = b0[0] & 0x0F;
    let masked = (b1[0] & 0x80) != 0;
    let mut len = (b1[0] & 0x7F) as usize;
    if len == 126 {
        let mut ext = [0u8; 2];
        stream.read_exact(&mut ext)?;
        len = u16::from_be_bytes(ext) as usize;
    } else if len == 127 {
        let mut ext = [0u8; 8];
        stream.read_exact(&mut ext)?;
        len = u64::from_be_bytes(ext) as usize;
    }
    if len > 256 * 1024 {
        return Err(std::io::Error::new(std::io::ErrorKind::InvalidData, "ws frame too large"));
    }
    let mut mask = [0u8; 4];
    if masked {
        stream.read_exact(&mut mask)?;
    }
    let mut payload = vec![0u8; len];
    if len > 0 {
        stream.read_exact(&mut payload)?;
    }
    if masked {
        for (i, b) in payload.iter_mut().enumerate() {
            *b ^= mask[i % 4];
        }
    }
    match opcode {
        0x01 => Ok(WsFrame::Text(String::from_utf8_lossy(&payload).to_string())),
        0x02 => Ok(WsFrame::Bin(payload)),
        0x08 => Ok(WsFrame::Close),
        0x09 => Ok(WsFrame::Ping(payload)),
        0x0A => Ok(WsFrame::Timeout), // Pong
        _ => Ok(WsFrame::Timeout),
    }
}

/* ---- Pure-Rust Ogg Opus container muxer & demuxer (RFC 3533 / RFC 7845) ---- */

fn ogg_crc32(data: &[u8]) -> u32 {
    let mut crc: u32 = 0;
    for &b in data {
        crc ^= (b as u32) << 24;
        for _ in 0..8 {
            if (crc & 0x8000_0000) != 0 {
                crc = (crc << 1) ^ 0x04C1_1DB7;
            } else {
                crc <<= 1;
            }
        }
    }
    crc
}

fn write_ogg_page(out: &mut Vec<u8>, header_type: u8, granule: u64, serial: u32, seq: u32, packets: &[&[u8]]) {
    let mut seg_table: Vec<u8> = Vec::new();
    let mut body: Vec<u8> = Vec::new();
    for pkt in packets {
        let mut rem = pkt.len();
        while rem >= 255 {
            seg_table.push(255);
            rem -= 255;
        }
        seg_table.push(rem as u8);
        body.extend_from_slice(pkt);
    }
    let start = out.len();
    out.extend_from_slice(b"OggS");
    out.push(0); // version
    out.push(header_type);
    out.extend_from_slice(&granule.to_le_bytes());
    out.extend_from_slice(&serial.to_le_bytes());
    out.extend_from_slice(&seq.to_le_bytes());
    out.extend_from_slice(&0u32.to_le_bytes()); // CRC placeholder
    out.push(seg_table.len() as u8);
    out.extend_from_slice(&seg_table);
    out.extend_from_slice(&body);
    let crc = ogg_crc32(&out[start..]);
    out[start + 22..start + 26].copy_from_slice(&crc.to_le_bytes());
}

/// Wraps raw 16 kHz mono 60 ms Opus packets from `ab_xz.c` into a valid Ogg Opus file.
pub fn mux_raw_opus_to_ogg(frames: &[Vec<u8>]) -> Vec<u8> {
    let mut out = Vec::new();
    let serial = 0xA1B0_DD01u32;
    // Page 0: OpusHead (19 bytes, mono, 16 kHz original rate, pre-skip 312)
    let mut head = Vec::with_capacity(19);
    head.extend_from_slice(b"OpusHead");
    head.push(1); // version
    head.push(1); // channels = 1
    head.extend_from_slice(&312u16.to_le_bytes()); // pre-skip
    head.extend_from_slice(&16000u32.to_le_bytes()); // input sample rate
    head.extend_from_slice(&0i16.to_le_bytes()); // output gain
    head.push(0); // channel mapping family 0
    write_ogg_page(&mut out, 0x02, 0, serial, 0, &[&head]);

    // Page 1: OpusTags
    let vendor = b"ai-buddy";
    let mut tags = Vec::with_capacity(16 + vendor.len());
    tags.extend_from_slice(b"OpusTags");
    tags.extend_from_slice(&(vendor.len() as u32).to_le_bytes());
    tags.extend_from_slice(vendor);
    tags.extend_from_slice(&0u32.to_le_bytes()); // 0 user comments
    write_ogg_page(&mut out, 0x00, 0, serial, 1, &[&tags]);

    // Audio pages: 60 ms @ 48 kHz Ogg granule clock = 2880 samples per frame
    let mut granule: u64 = 312;
    for (idx, pkt) in frames.iter().enumerate() {
        granule = granule.saturating_add(2880);
        let htype = if idx + 1 == frames.len() { 0x04 } else { 0x00 };
        write_ogg_page(&mut out, htype, granule, serial, (idx + 2) as u32, &[pkt.as_slice()]);
    }
    out
}

/// Extracts raw audio Opus packets from an Ogg Opus buffer (skipping OpusHead and OpusTags).
pub fn demux_ogg_to_raw_opus(ogg: &[u8]) -> Vec<Vec<u8>> {
    let mut out = Vec::new();
    let mut pos = 0usize;
    let mut cur_pkt: Vec<u8> = Vec::new();
    while pos + 27 <= ogg.len() {
        if &ogg[pos..pos + 4] != b"OggS" {
            pos += 1;
            continue;
        }
        let n_segs = ogg[pos + 26] as usize;
        let seg_start = pos + 27;
        let body_start = seg_start + n_segs;
        if body_start > ogg.len() {
            break;
        }
        let segs = &ogg[seg_start..body_start];
        let total_body: usize = segs.iter().map(|&s| s as usize).sum();
        if body_start + total_body > ogg.len() {
            break;
        }
        let mut bpos = body_start;
        for &s in segs {
            let slen = s as usize;
            cur_pkt.extend_from_slice(&ogg[bpos..bpos + slen]);
            bpos += slen;
            if s < 255 {
                if !cur_pkt.is_empty()
                    && !cur_pkt.starts_with(b"OpusHead")
                    && !cur_pkt.starts_with(b"OpusTags")
                {
                    out.push(std::mem::take(&mut cur_pkt));
                } else {
                    cur_pkt.clear();
                }
            }
        }
        pos = body_start + total_body;
    }
    out
}

/* ---- STT (Omniroute /v1/audio/transcriptions) & TTS (Omniroute /v1/audio/speech + macOS say fallback) ---- */

fn ffmpeg_bin() -> &'static str {
    if PathBuf::from("/opt/homebrew/bin/ffmpeg").exists() {
        "/opt/homebrew/bin/ffmpeg"
    } else if PathBuf::from("/usr/local/bin/ffmpeg").exists() {
        "/usr/local/bin/ffmpeg"
    } else {
        "ffmpeg"
    }
}

fn voice_log(msg: &str) {
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    let dir = PathBuf::from(home).join(".aibuddy");
    let _ = fs::create_dir_all(&dir);
    let ts = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    if let Ok(mut f) = fs::OpenOptions::new()
        .create(true)
        .append(true)
        .open(dir.join("voice-gw.log"))
    {
        let _ = writeln!(f, "[{ts}] {msg}");
    }
}

fn temp_file(prefix: &str, ext: &str) -> PathBuf {
    let home = std::env::var("HOME").unwrap_or_else(|_| "/tmp".into());
    let dir = PathBuf::from(home).join(".aibuddy").join("tmp");
    let _ = fs::create_dir_all(&dir);
    let ns = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or(0);
    dir.join(format!("aibuddy-{prefix}-{ns}.{ext}"))
}

/// Wraps raw 16-bit signed little-endian mono PCM bytes into a standard 44-byte RIFF/WAVE buffer.
pub fn pcm16_le_to_wav(pcm: &[u8], sample_rate: u32) -> Vec<u8> {
    let data_len = pcm.len() as u32;
    let byte_rate = sample_rate.saturating_mul(2);
    let mut out = Vec::with_capacity(44 + pcm.len());
    out.extend_from_slice(b"RIFF");
    out.extend_from_slice(&data_len.saturating_add(36).to_le_bytes());
    out.extend_from_slice(b"WAVE");
    out.extend_from_slice(b"fmt ");
    out.extend_from_slice(&16u32.to_le_bytes());
    out.extend_from_slice(&1u16.to_le_bytes());
    out.extend_from_slice(&1u16.to_le_bytes());
    out.extend_from_slice(&sample_rate.to_le_bytes());
    out.extend_from_slice(&byte_rate.to_le_bytes());
    out.extend_from_slice(&2u16.to_le_bytes());
    out.extend_from_slice(&16u16.to_le_bytes());
    out.extend_from_slice(b"data");
    out.extend_from_slice(&data_len.to_le_bytes());
    out.extend_from_slice(pcm);
    out
}

/// Reports whether the local STT backend (Omniroute /v1/audio/transcriptions) is ready.
pub fn stt_engine_status() -> (bool, String) {
    let key_ok = crate::agent_router::resolve_omniroute_key().is_some();
    let up = crate::agent_router::omniroute_health_ok();
    if key_ok && up {
        (true, "Omniroute STT (:20128)".into())
    } else if !up {
        (false, "Omniroute offline (:20128)".into())
    } else {
        (false, "Missing local Omniroute API key for STT".into())
    }
}

/// Transcribes a WAV audio payload using the configured local STT gateway (Omniroute).
pub fn stt_transcribe_wav_bytes(wav: &[u8]) -> Result<String, String> {
    if wav.len() < 44 || &wav[0..4] != b"RIFF" || &wav[8..12] != b"WAVE" {
        return Err("Invalid WAV audio payload".into());
    }
    let key = crate::agent_router::resolve_omniroute_key()
        .ok_or_else(|| "STT unavailable: missing local Omniroute API key".to_string())?;
    let wav_path = temp_file("dm-stt", "wav");
    fs::write(&wav_path, wav).map_err(|e| format!("Failed writing temp WAV: {e}"))?;
    let base = crate::agent_router::OMNIROUTE_BASE_URL;
    let mut last_err = "Could not transcribe audio".to_string();
    for model in [
        "openrouter/openai/whisper-1",
        "openrouter/deepgram/nova-3",
        "whisper-1",
    ] {
        let out = Command::new("/usr/bin/curl")
            .args([
                "-sS",
                "--max-time",
                "16",
                "-X",
                "POST",
                &format!("{base}/v1/audio/transcriptions"),
                "-H",
                &format!("Authorization: Bearer {key}"),
                "-F",
                &format!("file=@{}", wav_path.to_string_lossy()),
                "-F",
                &format!("model={model}"),
                "-F",
                "language=es",
            ])
            .output();
        if let Ok(o) = out {
            let body = String::from_utf8_lossy(&o.stdout).to_string();
            if let Ok(v) = serde_json::from_str::<Value>(&body) {
                if let Some(txt) = v.get("text").and_then(|x| x.as_str()) {
                    let clean = txt.trim().to_string();
                    if !clean.is_empty() {
                        let _ = fs::remove_file(&wav_path);
                        voice_log(&format!("dm stt ok via {model} ({} chars)", clean.chars().count()));
                        return Ok(clean);
                    }
                }
                if let Some(err) = v.get("error").and_then(|e| e.get("message")).and_then(|x| x.as_str()) {
                    last_err = format!("STT ({model}): {}", err.chars().take(120).collect::<String>());
                }
            } else if !o.status.success() {
                last_err = format!("STT gateway unreachable ({model})");
            }
        }
    }
    let _ = fs::remove_file(&wav_path);
    voice_log(&format!("dm stt failed: {last_err}"));
    Err(last_err)
}

fn stt_transcribe_opus(frames: &[Vec<u8>]) -> Result<String, String> {
    if frames.is_empty() {
        return Err("No se recibió audio del micrófono.".into());
    }
    let ogg = mux_raw_opus_to_ogg(frames);
    let ogg_path = temp_file("stt-in", "ogg");
    let wav_path = temp_file("stt-in", "wav");
    fs::write(&ogg_path, &ogg).map_err(|e| format!("Error escribiendo Ogg temporal: {e}"))?;

    let conv = Command::new(ffmpeg_bin())
        .args([
            "-y",
            "-hide_banner",
            "-loglevel",
            "error",
            "-i",
            &ogg_path.to_string_lossy(),
            "-ar",
            "16000",
            "-ac",
            "1",
            "-f",
            "wav",
            &wav_path.to_string_lossy(),
        ])
        .output();
    let _ = fs::remove_file(&ogg_path);
    match conv {
        Ok(o) if o.status.success() && wav_path.exists() => {}
        Ok(o) => {
            let _ = fs::remove_file(&wav_path);
            return Err(format!(
                "ffmpeg decode fallo: {}",
                String::from_utf8_lossy(&o.stderr).chars().take(100).collect::<String>()
            ));
        }
        Err(e) => {
            let _ = fs::remove_file(&wav_path);
            return Err(format!("ffmpeg no disponible: {e}"));
        }
    }

    let key = crate::agent_router::resolve_omniroute_key()
        .ok_or_else(|| "Sin clave local de Omniroute para STT.".to_string())?;
    let base = crate::agent_router::OMNIROUTE_BASE_URL;
    let mut last_err = "No se pudo transcribir el audio.".to_string();
    for model in [
        "openrouter/openai/whisper-1",
        "openrouter/deepgram/nova-3",
        "whisper-1",
    ] {
        let out = Command::new("/usr/bin/curl")
            .args([
                "-sS",
                "--max-time",
                "18",
                "-X",
                "POST",
                &format!("{base}/v1/audio/transcriptions"),
                "-H",
                &format!("Authorization: Bearer {key}"),
                "-F",
                &format!("file=@{}", wav_path.to_string_lossy()),
                "-F",
                &format!("model={model}"),
                "-F",
                "language=es",
            ])
            .output();
        if let Ok(o) = out {
            let body = String::from_utf8_lossy(&o.stdout).to_string();
            if let Ok(v) = serde_json::from_str::<Value>(&body) {
                if let Some(txt) = v.get("text").and_then(|x| x.as_str()) {
                    let clean = txt.trim().to_string();
                    if !clean.is_empty() {
                        let _ = fs::remove_file(&wav_path);
                        voice_log(&format!("stt ok via {model} ({} chars)", clean.chars().count()));
                        return Ok(clean);
                    }
                }
                if let Some(err) = v.get("error").and_then(|e| e.get("message")).and_then(|x| x.as_str()) {
                    last_err = format!("STT ({model}): {}", err.chars().take(120).collect::<String>());
                }
            }
        }
    }
    let _ = fs::remove_file(&wav_path);
    voice_log(&format!("stt failed: {last_err}"));
    Err(last_err)
}

/// Splits a spoken reply into natural short sentences (<= 170 chars each) so subtitles on the
/// AMOLED advance in exact lockstep with TTS playback and no unspoken text flashes ahead.
pub fn split_into_sentences(text: &str) -> Vec<String> {
    let clean = text.trim();
    if clean.is_empty() {
        return Vec::new();
    }
    let mut out = Vec::new();
    let mut cur = String::new();
    for ch in clean.chars() {
        cur.push(ch);
        let at_end = matches!(ch, '.' | '!' | '?' | ';');
        if (at_end && cur.chars().count() >= 12) || cur.chars().count() >= 155 {
            let trimmed = cur.trim().to_string();
            if !trimmed.is_empty() {
                out.push(trimmed);
            }
            cur.clear();
        }
    }
    let tail = cur.trim().to_string();
    if !tail.is_empty() {
        out.push(tail);
    }
    out
}

fn tts_to_opus_packets(text: &str) -> Result<Vec<Vec<u8>>, String> {
    let clean: String = text.trim().chars().take(480).collect();
    if clean.is_empty() {
        return Ok(Vec::new());
    }
    let in_audio = temp_file("tts-raw", "audio");
    let out_ogg = temp_file("tts-out", "ogg");
    let mut got_audio = false;

    // 1) Try Omniroute /v1/audio/speech first.
    if let Some(key) = crate::agent_router::resolve_omniroute_key() {
        let base = crate::agent_router::OMNIROUTE_BASE_URL;
        let payload = serde_json::json!({
            "model": "tts-1",
            "voice": "alloy",
            "input": clean,
            "response_format": "mp3"
        });
        if let Ok(resp) = ureq::post(&format!("{base}/v1/audio/speech"))
            .set("Authorization", &format!("Bearer {key}"))
            .set("Content-Type", "application/json")
            .timeout(Duration::from_secs(18))
            .send_json(payload)
        {
            if resp.status() == 200 {
                let mut bytes = Vec::new();
                if resp.into_reader().take(2 * 1024 * 1024).read_to_end(&mut bytes).is_ok()
                    && bytes.len() > 256
                {
                    if fs::write(&in_audio, &bytes).is_ok() {
                        got_audio = true;
                    }
                }
            }
        }
    }

    // 2) Graceful local fallback: natural macOS Spanish voice (`Paulina` / `Mónica`).
    #[cfg(target_os = "macos")]
    if !got_audio {
        let aiff = temp_file("tts-say", "aiff");
        let say_ok = Command::new("/usr/bin/say")
            .args(["-v", "Paulina", "-o", &aiff.to_string_lossy(), &clean])
            .status()
            .map(|s| s.success())
            .unwrap_or(false)
            || Command::new("/usr/bin/say")
                .args(["-v", "Mónica", "-o", &aiff.to_string_lossy(), &clean])
                .status()
                .map(|s| s.success())
                .unwrap_or(false)
            || Command::new("/usr/bin/say")
                .args(["-o", &aiff.to_string_lossy(), &clean])
                .status()
                .map(|s| s.success())
                .unwrap_or(false);
        if say_ok && aiff.exists() {
            if fs::rename(&aiff, &in_audio).is_ok() {
                got_audio = true;
            } else {
                let _ = fs::remove_file(&aiff);
            }
        }
    }

    if !got_audio {
        let _ = fs::remove_file(&in_audio);
        return Err("No se pudo sintetizar voz (Omniroute TTS ni say).".into());
    }

    // Encode to 16 kHz mono 60 ms Opus inside Ogg container matching `ab_xz.c` decoder exactly.
    let enc = Command::new(ffmpeg_bin())
        .args([
            "-y",
            "-hide_banner",
            "-loglevel",
            "error",
            "-i",
            &in_audio.to_string_lossy(),
            "-c:a",
            "libopus",
            "-ar",
            "16000",
            "-ac",
            "1",
            "-frame_duration",
            "60",
            "-b:a",
            "24000",
            "-f",
            "ogg",
            &out_ogg.to_string_lossy(),
        ])
        .output();
    let _ = fs::remove_file(&in_audio);
    let ogg_bytes = match enc {
        Ok(o) if o.status.success() && out_ogg.exists() => fs::read(&out_ogg).unwrap_or_default(),
        _ => Vec::new(),
    };
    let _ = fs::remove_file(&out_ogg);
    if ogg_bytes.is_empty() {
        return Err("Error codificando TTS a Opus 16 kHz.".into());
    }
    Ok(demux_ogg_to_raw_opus(&ogg_bytes))
}

fn parse_agent_from_upgrade(req_line: &str, agent_hdr: Option<&str>) -> String {
    if let Some(h) = agent_hdr {
        if !h.trim().is_empty() {
            return crate::agent_router::normalize_agent_id(h);
        }
    }
    if let Some(path) = req_line.split_whitespace().nth(1) {
        if let Some(q) = path.split_once('?').map(|(_, q)| q) {
            for pair in q.split('&') {
                if let Some((k, v)) = pair.split_once('=') {
                    if k == "agent" && !v.trim().is_empty() {
                        return crate::agent_router::normalize_agent_id(v);
                    }
                }
            }
        }
    }
    "claude_code".into()
}

fn handle_voice_client(
    mut stream: TcpStream,
    router: crate::agent_router::AgentRouterState,
    app: AppHandle,
    stopping: Arc<AtomicBool>,
) {
    // macOS inherits O_NONBLOCK from the non-blocking TcpListener; switch back to blocking so
    // read_exact() respects read_timeout instead of failing mid-frame on fragmented TCP packets.
    let _ = stream.set_nonblocking(false);
    let _ = stream.set_nodelay(true);
    let _ = stream.set_read_timeout(Some(Duration::from_secs(5)));
    let _ = stream.set_write_timeout(Some(Duration::from_secs(5)));

    let mut reader = BufReader::new(match stream.try_clone() {
        Ok(s) => s,
        Err(_) => return,
    });
    let mut req_line = String::new();
    if reader.read_line(&mut req_line).unwrap_or(0) == 0 {
        return;
    }
    let mut ws_key = String::new();
    let mut agent_hdr: Option<String> = None;
    loop {
        let mut line = String::new();
        if reader.read_line(&mut line).unwrap_or(0) == 0 {
            break;
        }
        let t = line.trim();
        if t.is_empty() {
            break;
        }
        if let Some((k, v)) = t.split_once(':') {
            if k.eq_ignore_ascii_case("sec-websocket-key") {
                ws_key = v.trim().to_string();
            } else if k.eq_ignore_ascii_case("agent-id") {
                agent_hdr = Some(v.trim().to_string());
            }
        }
    }
    if ws_key.is_empty() {
        return;
    }
    let agent_id = parse_agent_from_upgrade(&req_line, agent_hdr.as_deref());
    let peer = stream.peer_addr().map(|a| a.to_string()).unwrap_or_else(|_| "?".into());
    voice_log(&format!("ws connect peer={peer} agent={agent_id}"));
    let accept = ws_accept_key(&ws_key);
    let handshake = format!(
        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: {accept}\r\n\r\n"
    );
    if stream.write_all(handshake.as_bytes()).is_err() {
        return;
    }
    let _ = stream.flush();
    drop(reader);

    let _ = stream.set_read_timeout(Some(Duration::from_millis(120)));
    let sid = format!("vgw-{}", SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_millis()).unwrap_or(1));
    let mut listening = false;
    let mut opus_frames: Vec<Vec<u8>> = Vec::new();
    let mut speech_frames: usize = 0;
    let mut listen_started = Instant::now();
    let mut last_speech_at = Instant::now();
    const SPEECH_PKT_MIN_BYTES: usize = 14; // Opus DTX silence packets are 1..4 B; real speech is 20..120 B.

    while !stopping.load(Ordering::SeqCst) {
        let mut finish_turn = false;
        match ws_read_frame(&mut stream, Duration::from_millis(200)) {
            Ok(WsFrame::Text(txt)) => {
                if let Ok(v) = serde_json::from_str::<Value>(&txt) {
                    let kind = v.get("type").and_then(|x| x.as_str()).unwrap_or("");
                    match kind {
                        "hello" => {
                            let resp = serde_json::json!({
                                "type": "hello",
                                "transport": "websocket",
                                "session_id": sid,
                                "audio_params": {
                                    "format": "opus",
                                    "sample_rate": 16000,
                                    "channels": 1,
                                    "frame_duration": 60
                                }
                            })
                            .to_string();
                            if ws_send_text(&mut stream, &resp).is_err() {
                                break;
                            }
                        }
                        "listen" => {
                            let st = v.get("state").and_then(|x| x.as_str()).unwrap_or("");
                            if st == "start" {
                                listening = true;
                                opus_frames.clear();
                                speech_frames = 0;
                                listen_started = Instant::now();
                                last_speech_at = Instant::now();
                            } else if st == "stop" && listening {
                                listening = false;
                                finish_turn = true;
                            }
                        }
                        "abort" => {
                            listening = false;
                            opus_frames.clear();
                            speech_frames = 0;
                        }
                        _ => {}
                    }
                }
            }
            Ok(WsFrame::Bin(pkt)) => {
                if listening && !pkt.is_empty() && opus_frames.len() < 750 {
                    if pkt.len() >= SPEECH_PKT_MIN_BYTES {
                        speech_frames += 1;
                        last_speech_at = Instant::now();
                    }
                    opus_frames.push(pkt);
                }
            }
            Ok(WsFrame::Ping(p)) => {
                let _ = ws_write_frame(&mut stream, 0x0A, &p);
            }
            Ok(WsFrame::Close) => break,
            Ok(WsFrame::Timeout) => {
                // 0.8.5 Opus DTX-aware VAD: allow up to 45 s per spoken turn, auto-submit after 1.6 s of silence following speech.
                if listening && !opus_frames.is_empty() {
                    let quiet_after_speech =
                        speech_frames >= 6 && last_speech_at.elapsed() >= Duration::from_millis(1600);
                    let max_len = listen_started.elapsed() >= Duration::from_secs(45);
                    if quiet_after_speech || max_len {
                        listening = false;
                        finish_turn = true;
                    }
                }
            }
            Err(e) => {
                voice_log(&format!("ws read closed peer={peer}: {e}"));
                break;
            }
        }

        if finish_turn {
            let captured = std::mem::take(&mut opus_frames);
            speech_frames = 0;
            let user_text = match stt_transcribe_opus(&captured) {
                Ok(t) => t,
                Err(e) => {
                    let _ = ws_send_text(&mut stream, &serde_json::json!({"type":"tts","session_id":sid,"state":"start"}).to_string());
                    let msg = serde_json::json!({
                        "type": "tts",
                        "session_id": sid,
                        "state": "sentence_start",
                        "text": e
                    })
                    .to_string();
                    let _ = ws_send_text(&mut stream, &msg);
                    let _ = ws_send_text(&mut stream, &serde_json::json!({"type":"tts","session_id":sid,"state":"stop"}).to_string());
                    continue;
                }
            };
            let stt_msg = serde_json::json!({
                "type": "stt",
                "session_id": sid,
                "text": user_text
            })
            .to_string();
            if ws_send_text(&mut stream, &stt_msg).is_err() {
                voice_log(&format!("ws closed before stt send peer={peer}"));
                break;
            }

            // 0.8.5+: Run agent dispatch on a worker thread so the WebSocket loop keeps answering
            // ESP32 Pings and stays alive across slow agents (Claude CLI, Maritime VM, Beeper).
            let (tx, rx) = std::sync::mpsc::channel::<Result<String, String>>();
            let router_bg = router.clone();
            let app_bg = app.clone();
            let agent_bg = agent_id.clone();
            let prompt_bg = user_text.clone();
            std::thread::spawn(move || {
                let res = match crate::agent_router::dispatch_to_agent(&router_bg, &agent_bg, &prompt_bg) {
                    Ok(r) => {
                        let _ = app_bg.emit("agent_router", crate::agent_router::snapshot(&router_bg));
                        Ok(r.reply)
                    }
                    Err(e) => Err(e),
                };
                let _ = tx.send(res);
            });

            let mut reply_text_opt: Option<String> = None;
            let mut client_gone = false;
            let mut last_keepalive = Instant::now();
            while !stopping.load(Ordering::SeqCst) {
                match rx.try_recv() {
                    Ok(Ok(r)) => {
                        reply_text_opt = Some(r);
                        break;
                    }
                    Ok(Err(e)) => {
                        reply_text_opt = Some(e);
                        break;
                    }
                    Err(std::sync::mpsc::TryRecvError::Disconnected) => {
                        reply_text_opt = Some("El agente cerró sin responder.".into());
                        break;
                    }
                    Err(std::sync::mpsc::TryRecvError::Empty) => {}
                }
                match ws_read_frame(&mut stream, Duration::from_millis(180)) {
                    Ok(WsFrame::Ping(p)) => {
                        let _ = ws_write_frame(&mut stream, 0x0A, &p);
                    }
                    Ok(WsFrame::Text(t)) if t.contains("\"abort\"") => {
                        voice_log("agent dispatch aborted by user tap");
                        client_gone = false;
                        break;
                    }
                    Ok(WsFrame::Close) => {
                        voice_log(&format!("ws closed while waiting for agent={agent_id}"));
                        client_gone = true;
                        break;
                    }
                    Err(e) => {
                        voice_log(&format!("ws read err while waiting for agent={agent_id}: {e}"));
                        client_gone = true;
                        break;
                    }
                    _ => {}
                }
                if last_keepalive.elapsed() >= Duration::from_secs(4) {
                    last_keepalive = Instant::now();
                    let _ = ws_write_frame(&mut stream, 0x09, b"hb");
                }
            }
            if client_gone {
                break;
            }
            let Some(reply_text) = reply_text_opt else {
                continue;
            };

            let emo = serde_json::json!({"type":"llm","session_id":sid,"emotion":"happy"}).to_string();
            let tts_start = serde_json::json!({"type":"tts","session_id":sid,"state":"start"}).to_string();
            if ws_send_text(&mut stream, &emo).is_err()
                || ws_send_text(&mut stream, &tts_start).is_err()
            {
                voice_log(&format!("ws closed before tts_start agent={agent_id}"));
                break;
            }

            // 0.8.5: Stream sentence-by-sentence so every subtitle shown on screen is actually spoken aloud in lockstep.
            let sentences = split_into_sentences(&reply_text);
            let mut aborted = false;
            for sent in sentences {
                if stopping.load(Ordering::SeqCst) || aborted {
                    break;
                }
                let pkts = match tts_to_opus_packets(&sent) {
                    Ok(p) if !p.is_empty() => p,
                    Ok(_) => {
                        voice_log(&format!("tts empty pkts agent={agent_id}"));
                        continue;
                    }
                    Err(e) => {
                        voice_log(&format!("tts err agent={agent_id}: {e}"));
                        continue;
                    }
                };
                let tts_sent = serde_json::json!({
                    "type": "tts",
                    "session_id": sid,
                    "state": "sentence_start",
                    "text": sent.chars().take(150).collect::<String>()
                })
                .to_string();
                if ws_send_text(&mut stream, &tts_sent).is_err() {
                    return;
                }
                voice_log(&format!("tts sentence ({} opus pkts) agent={agent_id}", pkts.len()));
                for pkt in pkts {
                    if stopping.load(Ordering::SeqCst) {
                        aborted = true;
                        break;
                    }
                    if let Ok(WsFrame::Text(t)) = ws_read_frame(&mut stream, Duration::from_millis(5)) {
                        if t.contains("\"abort\"") {
                            voice_log("tts aborted by user tap");
                            aborted = true;
                            break;
                        }
                    }
                    if ws_send_bin(&mut stream, &pkt).is_err() {
                        return;
                    }
                    std::thread::sleep(Duration::from_millis(54));
                }
            }
            let tts_stop = serde_json::json!({"type":"tts","session_id":sid,"state":"stop"}).to_string();
            if ws_send_text(&mut stream, &tts_stop).is_err() {
                break;
            }
        }
    }
}

pub fn local_ws_url() -> String {
    let ip = crate::lan::detect_lan_ip();
    format!("ws://{ip}:{VOICE_GW_PORT}")
}

pub fn push_gateway_to_device(
    app: &AppHandle,
    router: &crate::agent_router::AgentRouterHub,
    link: &crate::link::LinkState,
) {
    if !crate::link::session_is_up(link) {
        return;
    }
    let url = local_ws_url();
    let _ = crate::link::send_msg(app, link, "voice_gw", &[("url", &url)]);
    crate::agent_router::push_active_voice_agent_to_device(app, router, link);
}

pub fn start_server(
    app: AppHandle,
    router: crate::agent_router::AgentRouterState,
    link: crate::link::LinkState,
    stopping: Arc<AtomicBool>,
) {
    let stop_push = Arc::clone(&stopping);
    let app_push = app.clone();
    let router_push = Arc::clone(&router);
    let link_push = Arc::clone(&link);
    std::thread::spawn(move || {
        std::thread::sleep(Duration::from_secs(4));
        while !stop_push.load(Ordering::SeqCst) {
            push_gateway_to_device(&app_push, &router_push, &link_push);
            for _ in 0..30 {
                if stop_push.load(Ordering::SeqCst) {
                    return;
                }
                std::thread::sleep(Duration::from_secs(1));
            }
        }
    });

    std::thread::spawn(move || {
        let Ok(listener) = TcpListener::bind(("0.0.0.0", VOICE_GW_PORT)) else {
            return;
        };
        let _ = listener.set_nonblocking(true);
        while !stopping.load(Ordering::SeqCst) {
            match listener.accept() {
                Ok((stream, _)) => {
                    let r_c = Arc::clone(&router);
                    let a_c = app.clone();
                    let s_c = Arc::clone(&stopping);
                    std::thread::spawn(move || handle_voice_client(stream, r_c, a_c, s_c));
                }
                Err(e) if e.kind() == std::io::ErrorKind::WouldBlock => {
                    std::thread::sleep(Duration::from_millis(80));
                }
                Err(_) => std::thread::sleep(Duration::from_millis(200)),
            }
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ogg_opus_mux_and_demux_roundtrip_preserves_every_packet() {
        let p1 = vec![0xFC, 0x01, 0x02, 0x03, 0x04];
        let p2 = vec![0xFC, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE];
        let ogg = mux_raw_opus_to_ogg(&[p1.clone(), p2.clone()]);
        assert!(ogg.starts_with(b"OggS"));
        let out = demux_ogg_to_raw_opus(&ogg);
        assert_eq!(out.len(), 2);
        assert_eq!(out[0], p1);
        assert_eq!(out[1], p2);
    }

    #[test]
    fn pcm16_to_wav_builds_valid_riff_header() {
        let pcm = vec![0u8; 3200];
        let wav = pcm16_le_to_wav(&pcm, 16000);
        assert_eq!(wav.len(), 3244);
        assert_eq!(&wav[0..4], b"RIFF");
        assert_eq!(&wav[8..12], b"WAVE");
        assert_eq!(u32::from_le_bytes(wav[24..28].try_into().unwrap()), 16000);
        assert_eq!(u32::from_le_bytes(wav[40..44].try_into().unwrap()), 3200);
        assert!(stt_transcribe_wav_bytes(&[]).is_err());
        assert!(stt_transcribe_wav_bytes(b"not-a-wav-at-all").is_err());
    }

    #[test]
    fn parses_agent_from_ws_upgrade_query_and_header() {
        assert_eq!(
            parse_agent_from_upgrade("GET /voice?agent=instinct HTTP/1.1", None),
            "instinct"
        );
        assert_eq!(
            parse_agent_from_upgrade("GET /voice HTTP/1.1", Some("metamuse")),
            "meta_muse"
        );
        let sents = split_into_sentences("Primera frase clara. Segunda frase muy natural! ¿Todo bien?");
        assert_eq!(sents.len(), 3);
        assert_eq!(sents[0], "Primera frase clara.");
        assert_eq!(sents[1], "Segunda frase muy natural!");
        assert_eq!(sents[2], "¿Todo bien?");
    }
}
