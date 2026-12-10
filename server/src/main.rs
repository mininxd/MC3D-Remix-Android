use std::collections::{HashMap, VecDeque};
use std::env;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{IpAddr, SocketAddr, TcpListener, TcpStream, UdpSocket};
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

const DEFAULT_HOST: &str = "0.0.0.0";
const DEFAULT_PORT: u16 = 7777;
const DEFAULT_BOTS_PER_CITY: usize = 0;
const DEFAULT_AUTOBOTS_PER_CITY: usize = 5;
const MAX_BOTS_PER_CITY: usize = 200;
const MAX_STREAMED_BOTS_PER_ROOM: usize = 32;
const MAX_ROOM_PLAYERS: usize = 256;
const UDP_MAGIC: &[u8; 4] = b"MC3D";
const BOTS_MAGIC: &[u8; 4] = b"BOTS";
const DIAG_MAGIC: &[u8; 4] = b"DIAG";
const MAX_DIAG_FILE_BYTES: u64 = 8 * 1024 * 1024;
const WS_GUID: &str = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
const MAX_WS_PAYLOAD: usize = 65536;
const HTTP_RATE_LIMIT_MAX_REQUESTS: usize = 30;
const HTTP_RATE_LIMIT_WINDOW_SECS: u64 = 60;
const HTTP_RATE_LIMIT_MAX_TRACKED_IPS: usize = 16384;
const BOT_CITIES: [(&str, u32, f32, f32, f32, f32, f32); 4] = [
    // (name, city_id, min_x, max_x, min_z, max_z, default_y)
    ("SanDiego", 0, -750.0, 750.0, -750.0, 750.0, 2.0),
    ("Atlanta", 1, -700.0, 850.0, -1150.0, 650.0, 2.0),
    ("Detroit", 2, -750.0, 750.0, -750.0, 750.0, 2.0),
    ("Tokyo", 3, -750.0, 750.0, -750.0, 750.0, 2.0),
];

struct Rng {
    state: u64,
}

impl Rng {
    fn from_seed(seed: u64) -> Self {
        Self {
            state: if seed == 0 { 0x9E3779B97F4A7C15 } else { seed },
        }
    }

    fn from_time() -> Self {
        let nanos = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_nanos() as u64)
            .unwrap_or(0x1234_5678_9ABC_DEF0);
        Self::from_seed(nanos ^ 0xA5A5_5A5A_F0F0_0F0F)
    }

    fn next_u64(&mut self) -> u64 {
        let mut x = self.state;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        self.state = x;
        x
    }

    fn next_f32(&mut self) -> f32 {
        ((self.next_u64() >> 40) as f32) / ((1u64 << 24) as f32)
    }

    fn range(&mut self, lo: f32, hi: f32) -> f32 {
        lo + (hi - lo) * self.next_f32()
    }
}

struct Config {
    host: String,
    port: u16,
    udp_port: u16,
    bots_per_city: usize,
    bot_city: String,
    autobot: bool,
}

impl Config {
    fn from_args_with_env(
        args: &[String],
        env_host: Option<String>,
        env_port: Option<String>,
        env_udp_port: Option<String>,
        env_bots: Option<String>,
        env_bot_city: Option<String>,
        env_autobot: Option<String>,
    ) -> Self {
        let mut host = env_host.unwrap_or_else(|| DEFAULT_HOST.to_string());
        let mut port = env_port
            .and_then(|v| v.parse::<u16>().ok())
            .unwrap_or(DEFAULT_PORT);
        let mut udp_port: Option<u16> = env_udp_port.and_then(|v| v.parse::<u16>().ok());
        let env_bots_parsed = env_bots.and_then(|v| v.trim().parse::<usize>().ok());
        let mut bot_count_explicit = env_bots_parsed.is_some();
        let mut bots_per_city = env_bots_parsed
            .unwrap_or(DEFAULT_BOTS_PER_CITY)
            .min(MAX_BOTS_PER_CITY);
        let mut bot_city = env_bot_city.unwrap_or_else(|| "all".to_string());
        let mut autobot = env_autobot
            .map(|v| matches!(v.trim().to_ascii_lowercase().as_str(), "1" | "true" | "yes" | "on"))
            .unwrap_or(false);

        let mut i = 1;
        while i < args.len() {
            let arg = args[i].as_str();
            if let Some(val) = arg.strip_prefix("--bot=").or_else(|| arg.strip_prefix("--bots=")) {
                if let Ok(n) = val.parse::<usize>() {
                    bots_per_city = n.min(MAX_BOTS_PER_CITY);
                    bot_count_explicit = true;
                }
                i += 1;
                continue;
            }
            if let Some(val) = arg.strip_prefix("--autobot=") {
                autobot = matches!(val.trim().to_ascii_lowercase().as_str(), "1" | "true" | "yes" | "on");
                i += 1;
                continue;
            }
            match arg {
                "-h" | "--help" => {
                    println!("MC3D Remix Online Server (Rust WebSocket + TCP + UDP)");
                    println!("Usage: mc3dr-server [OPTIONS]");
                    println!("  --host <ADDR>      Bind address (default: {DEFAULT_HOST}, env: MC3DR_HOST)");
                    println!("  --port <PORT>      WebSocket/TCP port (default: {DEFAULT_PORT}, env: MC3DR_PORT)");
                    println!("  --udp-port <PORT>  UDP relay port (default: same as port, env: MC3DR_UDP_PORT)");
                    println!("  --bot <N>          Spawn N stationary debug bots in EACH city (alias: --bots, env: MC3DR_BOTS)");
                    println!("  --autobot          Enable AI-moving bots (defaults to {DEFAULT_AUTOBOTS_PER_CITY}/city if --bot omitted, env: MC3DR_AUTOBOT=1)");
                    println!("  --bot-city <CITY>  all | SanDiego | Atlanta | Detroit | Tokyo (default: all, env: MC3DR_BOT_CITY)");
                    std::process::exit(0);
                }
                "--host" if i + 1 < args.len() => {
                    host = args[i + 1].clone();
                    i += 1;
                }
                "--port" if i + 1 < args.len() => {
                    if let Ok(p) = args[i + 1].parse::<u16>() {
                        port = p;
                    }
                    i += 1;
                }
                "--udp-port" if i + 1 < args.len() => {
                    if let Ok(p) = args[i + 1].parse::<u16>() {
                        udp_port = Some(p);
                    }
                    i += 1;
                }
                "--bot" | "--bots" if i + 1 < args.len() => {
                    if let Ok(n) = args[i + 1].parse::<usize>() {
                        bots_per_city = n.min(MAX_BOTS_PER_CITY);
                        bot_count_explicit = true;
                    }
                    i += 1;
                }
                "--autobot" => {
                    autobot = true;
                }
                "--bot-city" if i + 1 < args.len() => {
                    bot_city = args[i + 1].clone();
                    i += 1;
                }
                _ => {}
            }
            i += 1;
        }

        // Passing --autobot standalone without --bot <N> spawns DEFAULT_AUTOBOTS_PER_CITY per city
        // (while still honoring explicit --bot 0 --autobot).
        if autobot && !bot_count_explicit && bots_per_city == 0 {
            bots_per_city = DEFAULT_AUTOBOTS_PER_CITY;
        }

        Self {
            host,
            port,
            udp_port: udp_port.unwrap_or(port),
            bots_per_city,
            bot_city,
            autobot,
        }
    }

    fn from_args() -> Self {
        let args: Vec<String> = env::args().collect();
        Self::from_args_with_env(
            &args,
            env::var("MC3DR_HOST").ok(),
            env::var("MC3DR_PORT").ok(),
            env::var("MC3DR_UDP_PORT").ok(),
            env::var("MC3DR_BOTS").ok(),
            env::var("MC3DR_BOT_CITY").ok(),
            env::var("MC3DR_AUTOBOT").ok(),
        )
    }
}

// Minimal RFC 3174 SHA-1 for RFC 6455 Sec-WebSocket-Accept (zero external crates)
fn sha1(input: &[u8]) -> [u8; 20] {
    let mut h0: u32 = 0x67452301;
    let mut h1: u32 = 0xEFCDAB89;
    let mut h2: u32 = 0x98BADCFE;
    let mut h3: u32 = 0x10325476;
    let mut h4: u32 = 0xC3D2E1F0;

    let bit_len = (input.len() as u64).wrapping_mul(8);
    let mut msg = input.to_vec();
    msg.push(0x80);
    while (msg.len() % 64) != 56 {
        msg.push(0);
    }
    msg.extend_from_slice(&bit_len.to_be_bytes());

    for chunk in msg.chunks_exact(64) {
        let mut w = [0u32; 80];
        for (i, word) in chunk.chunks_exact(4).enumerate() {
            w[i] = u32::from_be_bytes([word[0], word[1], word[2], word[3]]);
        }
        for i in 16..80 {
            w[i] = (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]).rotate_left(1);
        }

        let (mut a, mut b, mut c, mut d, mut e) = (h0, h1, h2, h3, h4);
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
        h0 = h0.wrapping_add(a);
        h1 = h1.wrapping_add(b);
        h2 = h2.wrapping_add(c);
        h3 = h3.wrapping_add(d);
        h4 = h4.wrapping_add(e);
    }

    let mut out = [0u8; 20];
    out[0..4].copy_from_slice(&h0.to_be_bytes());
    out[4..8].copy_from_slice(&h1.to_be_bytes());
    out[8..12].copy_from_slice(&h2.to_be_bytes());
    out[12..16].copy_from_slice(&h3.to_be_bytes());
    out[16..20].copy_from_slice(&h4.to_be_bytes());
    out
}

fn base64_encode(bytes: &[u8]) -> String {
    const TABLE: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(bytes.len().div_ceil(3) * 4);
    for chunk in bytes.chunks(3) {
        let b0 = chunk[0] as u32;
        let b1 = if chunk.len() > 1 { chunk[1] as u32 } else { 0 };
        let b2 = if chunk.len() > 2 { chunk[2] as u32 } else { 0 };
        let n = (b0 << 16) | (b1 << 8) | b2;
        out.push(TABLE[((n >> 18) & 0x3F) as usize] as char);
        out.push(TABLE[((n >> 12) & 0x3F) as usize] as char);
        if chunk.len() > 1 {
            out.push(TABLE[((n >> 6) & 0x3F) as usize] as char);
        } else {
            out.push('=');
        }
        if chunk.len() > 2 {
            out.push(TABLE[(n & 0x3F) as usize] as char);
        } else {
            out.push('=');
        }
    }
    out
}

fn ws_accept_key(client_key: &str) -> String {
    let mut combined = String::with_capacity(client_key.len() + WS_GUID.len());
    combined.push_str(client_key.trim());
    combined.push_str(WS_GUID);
    base64_encode(&sha1(combined.as_bytes()))
}

fn write_ws_frame(stream: &mut TcpStream, opcode: u8, payload: &[u8]) -> std::io::Result<()> {
    let mut header = Vec::with_capacity(10);
    header.push(0x80 | (opcode & 0x0F));
    let len = payload.len();
    if len <= 125 {
        header.push(len as u8);
    } else if len <= 65535 {
        header.push(126);
        header.extend_from_slice(&(len as u16).to_be_bytes());
    } else {
        header.push(127);
        header.extend_from_slice(&(len as u64).to_be_bytes());
    }
    stream.write_all(&header)?;
    stream.write_all(payload)?;
    Ok(())
}

enum WsFrame {
    Text(String),
    Binary(Vec<u8>),
    Ping(Vec<u8>),
    Pong,
    Close,
}

fn read_ws_frame<R: Read>(reader: &mut R) -> std::io::Result<WsFrame> {
    let mut hdr = [0u8; 2];
    reader.read_exact(&mut hdr)?;
    let opcode = hdr[0] & 0x0F;
    let masked = (hdr[1] & 0x80) != 0;
    let len_code = hdr[1] & 0x7F;

    let payload_len: usize = if len_code <= 125 {
        len_code as usize
    } else if len_code == 126 {
        let mut ext = [0u8; 2];
        reader.read_exact(&mut ext)?;
        u16::from_be_bytes(ext) as usize
    } else {
        let mut ext = [0u8; 8];
        reader.read_exact(&mut ext)?;
        u64::from_be_bytes(ext) as usize
    };

    if payload_len > MAX_WS_PAYLOAD {
        return Err(std::io::Error::new(
            std::io::ErrorKind::InvalidData,
            "websocket payload too large",
        ));
    }

    let mut mask = [0u8; 4];
    if masked {
        reader.read_exact(&mut mask)?;
    }

    let mut payload = vec![0u8; payload_len];
    if payload_len > 0 {
        reader.read_exact(&mut payload)?;
        if masked {
            for (i, b) in payload.iter_mut().enumerate() {
                *b ^= mask[i & 3];
            }
        }
    }

    match opcode {
        0x1 => Ok(WsFrame::Text(String::from_utf8_lossy(&payload).into_owned())),
        0x2 => Ok(WsFrame::Binary(payload)),
        0x8 => Ok(WsFrame::Close),
        0x9 => Ok(WsFrame::Ping(payload)),
        0xA => Ok(WsFrame::Pong),
        _ => Ok(WsFrame::Pong),
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Transport {
    RawTcp,
    WebSocket,
    Bot,
}

struct Player {
    id: u32,
    nickname: String,
    user_id: String,
    addr: SocketAddr,
    udp_addr: Option<SocketAddr>,
    room_id: Option<u32>,
    transport: Transport,
    writer: Option<TcpStream>,
    veh_model: String,
    paint_finish: u8,
    paint_color: u8,
    rim_id: u16,
    veh_custom: String,
    pos: [f32; 3],
    has_pos: bool,
    last_visual_flags: u32,
    connected_at: Instant,
    top_speed_kmh: f32,
    last_speed_kmh: f32,
    packets_sent: u64,
}

#[derive(Clone)]
struct PlayerRecord {
    user_id: String,
    username: String,
    online: bool,
    active_player_id: Option<u32>,
    city: String,
    room: String,
    veh_model: String,
    paint_finish: u8,
    paint_color: u8,
    rim_id: u16,
    sessions: u64,
    total_playtime_seconds: u64,
    top_speed_kmh: f32,
    last_speed_kmh: f32,
    packets_sent: u64,
    first_seen_unix: u64,
    last_seen_unix: u64,
}

fn unix_now_secs() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

fn is_valid_user_id(s: &str) -> bool {
    s.len() == 8 && s.bytes().all(|b| b.is_ascii_digit())
}

const SPATIAL_NEAR_RADIUS_M: f32 = 420.0;
const SPATIAL_NEAR_RADIUS_SQ: f32 = SPATIAL_NEAR_RADIUS_M * SPATIAL_NEAR_RADIUS_M;
const SPATIAL_FAR_INTERVAL_MS: u128 = 500;
const SPATIAL_DISCRETE_FX_MASK: u32 =
    (1u32 << 5) | (1u32 << 6) | (1u32 << 7) | (1u32 << 24) | (1u32 << 25) | (1u32 << 26) | (1u32 << 27);

fn sanitize_custom_b64(raw: &str) -> String {
    raw.chars()
        .filter(|c| c.is_ascii_alphanumeric() || matches!(*c, '+' | '/' | '=' | '-' | '_'))
        .take(320)
        .collect()
}

fn format_peer_veh(pid: u32, model: &str, fin: u8, col: u8, rim: u16, custom: &str) -> String {
    if custom.is_empty() {
        format!("PEER_VEH {pid} {model} {fin} {col} {rim}")
    } else {
        format!("PEER_VEH {pid} {model} {fin} {col} {rim} {custom}")
    }
}

fn should_forward_spatial(
    sender_pos: Option<[f32; 3]>,
    recv_pos: Option<[f32; 3]>,
    fx_changed: bool,
    last_far_sent: Option<Instant>,
    now: Instant,
) -> (bool, bool) {
    if fx_changed {
        return (true, false);
    }
    let (Some(sp), Some(rp)) = (sender_pos, recv_pos) else {
        return (true, false);
    };
    let dx = sp[0] - rp[0];
    let dy = sp[1] - rp[1];
    let dz = sp[2] - rp[2];
    let dist_sq = dx * dx + dy * dy + dz * dz;
    if !dist_sq.is_finite() || dist_sq <= SPATIAL_NEAR_RADIUS_SQ {
        return (true, false);
    }
    let allow = last_far_sent
        .map(|prev| now.duration_since(prev).as_millis() >= SPATIAL_FAR_INTERVAL_MS)
        .unwrap_or(true);
    (allow, true)
}

fn slug_alnum_lower(s: &str) -> String {
    s.chars()
        .filter(|c| c.is_ascii_alphanumeric())
        .map(|c| c.to_ascii_lowercase())
        .collect()
}

fn json_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 4);
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 => {
                out.push_str(&format!("\\u{:04x}", c as u32));
            }
            c => out.push(c),
        }
    }
    out
}

fn url_decode(raw: &str) -> String {
    let bytes = raw.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'+' {
            out.push(b' ');
            i += 1;
        } else if bytes[i] == b'%' && i + 2 < bytes.len() {
            let hex = std::str::from_utf8(&bytes[i + 1..i + 3]).unwrap_or("");
            if let Ok(val) = u8::from_str_radix(hex, 16) {
                out.push(val);
                i += 3;
                continue;
            }
            out.push(bytes[i]);
            i += 1;
        } else {
            out.push(bytes[i]);
            i += 1;
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

fn crc32_ieee(data: &[u8]) -> u32 {
    let mut crc: u32 = 0xFFFF_FFFF;
    for &b in data {
        crc ^= b as u32;
        for _ in 0..8 {
            let mask = (crc & 1).wrapping_neg();
            crc = (crc >> 1) ^ (0xEDB8_8320 & mask);
        }
    }
    !crc
}

// Build a standards-compliant PKZIP archive (STORED method 0, UTF-8 filenames, IEEE CRC-32)
// using pure Rust stdlib so the server stays zero-dependency.
fn build_zip_archive(entries: &[(String, Vec<u8>)]) -> Vec<u8> {
    let mut out = Vec::new();
    let mut central = Vec::new();

    for (name, data) in entries {
        let name_bytes = name.as_bytes();
        let crc = crc32_ieee(data);
        let size = data.len() as u32;
        let name_len = name_bytes.len() as u16;
        let local_offset = out.len() as u32;

        // Local file header (PK\x03\x04)
        out.extend_from_slice(&0x0403_4B50u32.to_le_bytes());
        out.extend_from_slice(&20u16.to_le_bytes()); // version needed to extract (2.0)
        out.extend_from_slice(&0x0800u16.to_le_bytes()); // general purpose bit flag (UTF-8)
        out.extend_from_slice(&0u16.to_le_bytes()); // compression method (0 = stored)
        out.extend_from_slice(&0u16.to_le_bytes()); // mod time
        out.extend_from_slice(&0x5C21u16.to_le_bytes()); // mod date (2026-01-01)
        out.extend_from_slice(&crc.to_le_bytes());
        out.extend_from_slice(&size.to_le_bytes());
        out.extend_from_slice(&size.to_le_bytes());
        out.extend_from_slice(&name_len.to_le_bytes());
        out.extend_from_slice(&0u16.to_le_bytes()); // extra field length
        out.extend_from_slice(name_bytes);
        out.extend_from_slice(data);

        // Central directory file header (PK\x01\x02)
        central.extend_from_slice(&0x0201_4B50u32.to_le_bytes());
        central.extend_from_slice(&20u16.to_le_bytes()); // version made by
        central.extend_from_slice(&20u16.to_le_bytes()); // version needed
        central.extend_from_slice(&0x0800u16.to_le_bytes()); // UTF-8 flag
        central.extend_from_slice(&0u16.to_le_bytes()); // compression method (stored)
        central.extend_from_slice(&0u16.to_le_bytes()); // mod time
        central.extend_from_slice(&0x5C21u16.to_le_bytes()); // mod date
        central.extend_from_slice(&crc.to_le_bytes());
        central.extend_from_slice(&size.to_le_bytes());
        central.extend_from_slice(&size.to_le_bytes());
        central.extend_from_slice(&name_len.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes()); // extra len
        central.extend_from_slice(&0u16.to_le_bytes()); // comment len
        central.extend_from_slice(&0u16.to_le_bytes()); // disk number start
        central.extend_from_slice(&0u16.to_le_bytes()); // internal attrs
        central.extend_from_slice(&0u32.to_le_bytes()); // external attrs
        central.extend_from_slice(&local_offset.to_le_bytes());
        central.extend_from_slice(name_bytes);
    }

    let central_offset = out.len() as u32;
    let central_size = central.len() as u32;
    let count = entries.len() as u16;
    out.extend_from_slice(&central);

    // End of central directory record (PK\x05\x06)
    out.extend_from_slice(&0x0605_4B50u32.to_le_bytes());
    out.extend_from_slice(&0u16.to_le_bytes()); // disk number
    out.extend_from_slice(&0u16.to_le_bytes()); // start disk
    out.extend_from_slice(&count.to_le_bytes()); // entries on this disk
    out.extend_from_slice(&count.to_le_bytes()); // total entries
    out.extend_from_slice(&central_size.to_le_bytes());
    out.extend_from_slice(&central_offset.to_le_bytes());
    out.extend_from_slice(&0u16.to_le_bytes()); // comment length
    out
}

fn build_http_player_diagnostic_zip(
    query_id: Option<&str>,
) -> Result<(String, Vec<u8>), (u16, String)> {
    const MAX_TOTAL_ZIP_BYTES: u64 = 64 * 1024 * 1024;
    let raw_id = query_id.map(url_decode).unwrap_or_default();
    let trimmed = raw_id.trim();
    if trimmed.is_empty()
        || trimmed.len() > 64
        || trimmed.contains("..")
        || trimmed.contains('/')
        || trimmed.contains('\\')
        || !trimmed
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '@'))
    {
        return Err((
            400,
            "{\"error\":\"missing_or_invalid_id\",\"usage\":\"/player/diagnostic/?id=<userid>\"}\n"
                .to_string(),
        ));
    }

    let diag_root = std::path::Path::new("diagnostic_files");
    let read_root = match std::fs::read_dir(diag_root) {
        Ok(rd) => rd,
        Err(_) => {
            return Err((
                404,
                format!(
                    "{{\"error\":\"diagnostic_files_not_found\",\"id\":\"{}\"}}\n",
                    json_escape(trimmed)
                ),
            ));
        }
    };

    let mut matched_folders: Vec<(String, std::path::PathBuf)> = Vec::new();
    for entry in read_root.flatten() {
        let path = entry.path();
        if !path.is_dir() {
            continue;
        }
        let folder_name = match entry.file_name().into_string() {
            Ok(s) => s,
            Err(_) => continue,
        };
        let exact_match = folder_name.eq_ignore_ascii_case(trimmed);
        let userid_match = folder_name
            .rsplit_once('@')
            .map(|(_, uid)| uid.eq_ignore_ascii_case(trimmed))
            .unwrap_or(false);
        if exact_match || userid_match {
            matched_folders.push((folder_name, path));
        }
    }
    matched_folders.sort_by(|a, b| a.0.cmp(&b.0));

    let mut zip_entries: Vec<(String, Vec<u8>)> = Vec::new();
    let mut total_bytes: u64 = 0;

    for (folder_name, folder_path) in &matched_folders {
        let Ok(files) = std::fs::read_dir(folder_path) else {
            continue;
        };
        let mut txt_files: Vec<(String, std::path::PathBuf)> = Vec::new();
        for fentry in files.flatten() {
            let fpath = fentry.path();
            if !fpath.is_file() {
                continue;
            }
            let Ok(fname) = fentry.file_name().into_string() else {
                continue;
            };
            if fname.to_ascii_lowercase().ends_with(".txt") {
                txt_files.push((fname, fpath));
            }
        }
        txt_files.sort_by(|a, b| a.0.cmp(&b.0));

        for (fname, fpath) in txt_files {
            let Ok(meta) = std::fs::metadata(&fpath) else {
                continue;
            };
            let flen = meta.len();
            if flen > MAX_DIAG_FILE_BYTES || total_bytes.saturating_add(flen) > MAX_TOTAL_ZIP_BYTES {
                continue;
            }
            if let Ok(bytes) = std::fs::read(&fpath) {
                total_bytes = total_bytes.saturating_add(bytes.len() as u64);
                let archive_name = format!("{folder_name}/{fname}");
                zip_entries.push((archive_name, bytes));
            }
        }
    }

    if zip_entries.is_empty() {
        return Err((
            404,
            format!(
                "{{\"error\":\"diagnostic_files_not_found\",\"id\":\"{}\"}}\n",
                json_escape(trimmed)
            ),
        ));
    }

    let raw_label = if matched_folders.len() == 1 {
        matched_folders[0].0.as_str()
    } else {
        trimmed
    };
    let safe_zip_stem: String = raw_label
        .chars()
        .filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '@'))
        .take(64)
        .collect();
    let zip_filename = if safe_zip_stem.is_empty() {
        "diagnostic.zip".to_string()
    } else {
        format!("{safe_zip_stem}-diagnostic.zip")
    };

    Ok((zip_filename, build_zip_archive(&zip_entries)))
}

fn parse_csv_query_tokens(
    raw_param: Option<&str>,
    err_code: &str,
) -> Result<Vec<String>, (u16, String)> {
    let Some(raw) = raw_param else {
        return Ok(Vec::new());
    };
    let decoded = url_decode(raw);
    let mut tokens: Vec<String> = Vec::new();
    for part in decoded.split(',') {
        let mut tok = part.trim().to_ascii_lowercase();
        if tok.is_empty() {
            continue;
        }
        if let Some(inner) = tok.strip_prefix('[').and_then(|s| s.strip_suffix(']')) {
            let trimmed_inner = inner.trim();
            if trimmed_inner.is_empty() {
                return Err((
                    400,
                    format!(
                        "{{\"error\":\"{err_code}\",\"usage\":\"/download_log?type=crash,object,app&filter=warn,error&c=9ec3167\"}}\n"
                    ),
                ));
            }
            tok = format!("[{trimmed_inner}]");
        }
        if tok.len() > 64
            || !tok
                .chars()
                .all(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '[' | ']'))
        {
            return Err((
                400,
                format!(
                    "{{\"error\":\"{err_code}\",\"usage\":\"/download_log?type=crash,object,app&filter=warn,error&c=9ec3167\"}}\n"
                ),
            ));
        }
        if !tokens.contains(&tok) {
            tokens.push(tok);
            if tokens.len() > 16 {
                return Err((
                    400,
                    "{\"error\":\"too_many_query_tokens\",\"max\":16}\n".to_string(),
                ));
            }
        }
    }
    Ok(tokens)
}

fn matches_diagnostic_log_type(fname: &str, types: &[String]) -> bool {
    if types.is_empty() {
        return true;
    }
    let low = fname.to_ascii_lowercase();
    for t in types {
        let matched = match t.as_str() {
            "all" => true,
            "app" => low == "log.txt" || low == "logs.txt" || low.contains("app"),
            "crash" => low.contains("crash"),
            "object" | "objects" => low.contains("object"),
            "network" | "net" | "online" => low.contains("network") || low.contains("online"),
            other => low.contains(other),
        };
        if matched {
            return true;
        }
    }
    false
}

fn canonical_log_level(tok: &str) -> Option<&'static str> {
    let inner = tok
        .strip_prefix('[')
        .and_then(|s| s.strip_suffix(']'))
        .unwrap_or(tok)
        .trim();
    match inner {
        "debug" | "dbg" => Some("debug"),
        "info" => Some("info"),
        "ok" => Some("ok"),
        "warn" | "warning" => Some("warn"),
        "error" | "err" => Some("error"),
        "danger" => Some("danger"),
        "fatal" | "crit" | "critical" => Some("fatal"),
        "report" => Some("report"),
        _ => None,
    }
}

fn line_has_log_level(line: &str, target_level: &str) -> bool {
    let mut rest = line.trim_start();
    let mut tag_count = 0usize;
    while rest.starts_with('[') && tag_count < 6 {
        let Some(end) = rest.find(']') else {
            break;
        };
        let tag_lower = rest[1..end].trim().to_ascii_lowercase();
        if canonical_log_level(&tag_lower) == Some(target_level) {
            return true;
        }
        rest = rest[end + 1..].trim_start();
        tag_count += 1;
    }
    false
}

fn line_matches_filter_token(line: &str, tok: &str) -> bool {
    if let Some(target_level) = canonical_log_level(tok) {
        return line_has_log_level(line, target_level);
    }

    let trimmed = line.trim_start();
    if trimmed.starts_with('#') {
        return false;
    }

    if let Some(target_tag) = tok.strip_prefix('[').and_then(|s| s.strip_suffix(']')) {
        let mut rest = trimmed;
        let mut tag_count = 0usize;
        while rest.starts_with('[') && tag_count < 6 {
            let Some(end) = rest.find(']') else {
                break;
            };
            if rest[1..end].trim().eq_ignore_ascii_case(target_tag) {
                return true;
            }
            rest = rest[end + 1..].trim_start();
            tag_count += 1;
        }
        return false;
    }

    line.to_ascii_lowercase().contains(tok)
}

fn filter_diagnostic_log_bytes(bytes: &[u8], filters: &[String]) -> Vec<u8> {
    if filters.is_empty() {
        return bytes.to_vec();
    }
    let text = String::from_utf8_lossy(bytes);
    let mut out = String::new();
    for line in text.lines() {
        if filters
            .iter()
            .any(|tok| line_matches_filter_token(line, tok.as_str()))
        {
            out.push_str(line);
            out.push('\n');
        }
    }
    out.into_bytes()
}

fn extract_build_commit_from_file(path: &std::path::Path) -> Option<String> {
    let mut file = std::fs::File::open(path).ok()?;
    let mut buf = [0u8; 4096];
    let n = file.read(&mut buf).ok()?;
    if n == 0 {
        return None;
    }
    let header = String::from_utf8_lossy(&buf[..n]);
    for line in header.lines() {
        let trimmed = line.trim();
        if let Some((k, v)) = trimmed.split_once(':') {
            if k.trim().eq_ignore_ascii_case("build commit") {
                let commit = v.trim().to_ascii_lowercase();
                if !commit.is_empty() {
                    return Some(commit);
                }
            }
        }
    }
    None
}

fn folder_matches_build_commit(folder_path: &std::path::Path, commits: &[String]) -> bool {
    if commits.is_empty() {
        return true;
    }
    let commit = extract_build_commit_from_file(&folder_path.join("app_logs.txt"))
        .or_else(|| extract_build_commit_from_file(&folder_path.join("crash_log.txt")));
    let Some(commit) = commit else {
        return false;
    };
    commits
        .iter()
        .any(|c| commit == c.as_str() || commit.starts_with(c.as_str()))
}

fn build_http_all_diagnostics_zip_from_dir(
    diag_root: &std::path::Path,
    query_type: Option<&str>,
    query_filter: Option<&str>,
    query_commit: Option<&str>,
) -> Result<(String, Vec<u8>), (u16, String)> {
    const MAX_TOTAL_ZIP_BYTES: u64 = 128 * 1024 * 1024;
    let types = parse_csv_query_tokens(query_type, "invalid_type")?;
    let filters = parse_csv_query_tokens(query_filter, "invalid_filter")?;
    let commits = parse_csv_query_tokens(query_commit, "invalid_commit")?;

    let read_root = match std::fs::read_dir(diag_root) {
        Ok(rd) => rd,
        Err(_) => {
            return Err((
                404,
                "{\"error\":\"diagnostic_files_not_found\"}\n".to_string(),
            ));
        }
    };

    let mut folders: Vec<(String, std::path::PathBuf)> = Vec::new();
    for entry in read_root.flatten() {
        let path = entry.path();
        if !path.is_dir() {
            continue;
        }
        let Ok(folder_name) = entry.file_name().into_string() else {
            continue;
        };
        folders.push((folder_name, path));
    }
    folders.sort_by(|a, b| a.0.cmp(&b.0));

    let mut zip_entries: Vec<(String, Vec<u8>)> = Vec::new();
    let mut total_bytes: u64 = 0;

    for (folder_name, folder_path) in &folders {
        if !folder_matches_build_commit(folder_path, &commits) {
            continue;
        }
        let Ok(files) = std::fs::read_dir(folder_path) else {
            continue;
        };
        let mut txt_files: Vec<(String, std::path::PathBuf)> = Vec::new();
        for fentry in files.flatten() {
            let fpath = fentry.path();
            if !fpath.is_file() {
                continue;
            }
            let Ok(fname) = fentry.file_name().into_string() else {
                continue;
            };
            if fname.to_ascii_lowercase().ends_with(".txt")
                && matches_diagnostic_log_type(&fname, &types)
            {
                txt_files.push((fname, fpath));
            }
        }
        txt_files.sort_by(|a, b| a.0.cmp(&b.0));

        for (fname, fpath) in txt_files {
            let Ok(meta) = std::fs::metadata(&fpath) else {
                continue;
            };
            if meta.len() > MAX_DIAG_FILE_BYTES {
                continue;
            }
            let Ok(raw_bytes) = std::fs::read(&fpath) else {
                continue;
            };
            let filtered = filter_diagnostic_log_bytes(&raw_bytes, &filters);
            if !filters.is_empty() && filtered.is_empty() {
                continue;
            }
            let flen = filtered.len() as u64;
            if total_bytes.saturating_add(flen) > MAX_TOTAL_ZIP_BYTES {
                continue;
            }
            total_bytes = total_bytes.saturating_add(flen);
            zip_entries.push((format!("{folder_name}/{fname}"), filtered));
        }
    }

    if zip_entries.is_empty() {
        let type_label = types.join(",");
        let filter_label = filters.join(",");
        let commit_label = commits.join(",");
        return Err((
            404,
            format!(
                "{{\"error\":\"no_matching_diagnostic_logs\",\"type\":\"{}\",\"filter\":\"{}\",\"c\":\"{}\"}}\n",
                json_escape(&type_label),
                json_escape(&filter_label),
                json_escape(&commit_label)
            ),
        ));
    }

    let sanitize_stem = |parts: &[String]| -> String {
        parts
            .join("_")
            .chars()
            .filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-'))
            .take(32)
            .collect()
    };
    let mut zip_name = "all-player-logs".to_string();
    if !types.is_empty() {
        let st = sanitize_stem(&types);
        if !st.is_empty() {
            zip_name.push('-');
            zip_name.push_str(&st);
        }
    }
    if !filters.is_empty() {
        let sf = sanitize_stem(&filters);
        if !sf.is_empty() {
            zip_name.push('-');
            zip_name.push_str(&sf);
        }
    }
    if !commits.is_empty() {
        let sc = sanitize_stem(&commits);
        if !sc.is_empty() {
            zip_name.push_str("-c_");
            zip_name.push_str(&sc);
        }
    }
    zip_name.push_str(".zip");

    Ok((zip_name, build_zip_archive(&zip_entries)))
}

fn build_http_all_diagnostics_zip(
    query_type: Option<&str>,
    query_filter: Option<&str>,
    query_commit: Option<&str>,
) -> Result<(String, Vec<u8>), (u16, String)> {
    build_http_all_diagnostics_zip_from_dir(
        std::path::Path::new("diagnostic_files"),
        query_type,
        query_filter,
        query_commit,
    )
}

fn format_uptime_human(secs: u64) -> String {
    let days = secs / 86400;
    let hours = (secs % 86400) / 3600;
    let mins = (secs % 3600) / 60;
    let rem = secs % 60;
    if days > 0 {
        format!("{days}d {hours}h {mins}m {rem}s")
    } else if hours > 0 {
        format!("{hours}h {mins}m {rem}s")
    } else if mins > 0 {
        format!("{mins}m {rem}s")
    } else {
        format!("{rem}s")
    }
}

impl PlayerRecord {
    fn short_id(&self) -> &str {
        if self.user_id.len() >= 4 {
            &self.user_id[..4]
        } else {
            ""
        }
    }

    fn handle(&self) -> String {
        let slug = slug_alnum_lower(&self.username);
        if !self.user_id.is_empty() {
            format!("{slug}{}", self.user_id)
        } else {
            slug
        }
    }

    fn short_handle(&self) -> String {
        let slug = slug_alnum_lower(&self.username);
        let sid = self.short_id();
        if !sid.is_empty() {
            format!("{slug}{sid}")
        } else {
            slug
        }
    }

    fn display_name(&self) -> String {
        if !self.user_id.is_empty() {
            format!("{} #{}", self.username, self.user_id)
        } else {
            self.username.clone()
        }
    }

    fn in_game_tag(&self) -> String {
        let sid = self.short_id();
        if !sid.is_empty() {
            format!("{} #{sid}", self.username)
        } else {
            self.username.clone()
        }
    }

    fn to_json(&self) -> String {
        let city_json = if self.city.is_empty() {
            "null".to_string()
        } else {
            format!("\"{}\"", json_escape(&self.city))
        };
        let room_json = if self.room.is_empty() {
            "null".to_string()
        } else {
            format!("\"{}\"", json_escape(&self.room))
        };
        let model_json = if self.veh_model.is_empty() {
            "null".to_string()
        } else {
            format!("\"{}\"", json_escape(&self.veh_model))
        };
        format!(
            "{{\"handle\":\"{}\",\"short_handle\":\"{}\",\"display_name\":\"{}\",\"in_game_tag\":\"{}\",\"username\":\"{}\",\"user_id\":\"{}\",\"short_id\":\"{}\",\"online\":{},\"city\":{},\"room\":{},\"vehicle\":{{\"model\":{},\"paint_finish\":{},\"paint_color\":{},\"rim_id\":{}}},\"stats\":{{\"sessions\":{},\"total_playtime_seconds\":{},\"top_speed_kmh\":{:.1},\"last_speed_kmh\":{:.1},\"packets_sent\":{},\"first_seen_unix\":{},\"last_seen_unix\":{}}}}}",
            json_escape(&self.handle()),
            json_escape(&self.short_handle()),
            json_escape(&self.display_name()),
            json_escape(&self.in_game_tag()),
            json_escape(&self.username),
            json_escape(&self.user_id),
            json_escape(self.short_id()),
            if self.online { "true" } else { "false" },
            city_json,
            room_json,
            model_json,
            self.paint_finish,
            self.paint_color,
            self.rim_id,
            self.sessions,
            self.total_playtime_seconds,
            self.top_speed_kmh,
            self.last_speed_kmh,
            self.packets_sent,
            self.first_seen_unix,
            self.last_seen_unix,
        )
    }
}

impl Player {
    fn write_text(&mut self, line: &str) {
        let Some(ref mut stream) = self.writer else {
            return;
        };
        match self.transport {
            Transport::RawTcp => {
                let _ = stream.write_all(line.as_bytes());
                let _ = stream.write_all(b"\n");
            }
            Transport::WebSocket => {
                let _ = write_ws_frame(stream, 0x1, line.as_bytes());
            }
            Transport::Bot => {}
        }
    }

    fn write_binary(&mut self, data: &[u8]) {
        if self.transport == Transport::WebSocket {
            if let Some(ref mut stream) = self.writer {
                let _ = write_ws_frame(stream, 0x2, data);
            }
        }
    }

    fn write_ws_pong(&mut self, data: &[u8]) {
        if self.transport == Transport::WebSocket {
            if let Some(ref mut stream) = self.writer {
                let _ = write_ws_frame(stream, 0xA, data);
            }
        }
    }
}

#[derive(Clone, Copy)]
struct RoomAnchor {
    x: f32,
    y: f32,
    z: f32,
    updated_at: Instant,
}

struct BotInfo {
    player_id: u32,
    room_id: u32,
    city_id: u32,
    local_slot: usize,
    min_x: f32,
    max_x: f32,
    min_z: f32,
    max_z: f32,
    x: f32,
    y: f32,
    z: f32,
    yaw: f32,
    speed: f32,
    cruise_speed: f32,
    wp_x: f32,
    wp_z: f32,
    autobot: bool,
    rng: Rng,
    seeded_near_player: bool,
    mat34: [f32; 12],
    has_real_mat: bool,
    last_client_sync: Option<Instant>,
    last_moving_sync: Option<Instant>,
}

impl BotInfo {
    fn pick_next_waypoint(&mut self) {
        // Choose a realistic street-grid leg: mostly straight or smooth +/-90 deg intersection turn.
        let roll = self.rng.next_f32();
        let turn = if roll < 0.45 {
            self.rng.range(-0.22, 0.22) // straight / gentle curve
        } else if roll < 0.72 {
            1.5707963 + self.rng.range(-0.20, 0.20) // right street turn
        } else {
            -1.5707963 + self.rng.range(-0.20, 0.20) // left street turn
        };
        let mut desired_yaw = self.yaw + turn;
        let leg = self.rng.range(95.0, 240.0);
        let mut nx = self.x + desired_yaw.sin() * leg;
        let mut nz = self.z + desired_yaw.cos() * leg;

        // If outside city bounds, steer smoothly back toward a random downtown point.
        if nx < self.min_x || nx > self.max_x || nz < self.min_z || nz > self.max_z {
            let cx = self.rng.range(self.min_x * 0.65, self.max_x * 0.65);
            let cz = self.rng.range(self.min_z * 0.65, self.max_z * 0.65);
            desired_yaw = (cx - self.x).atan2(cz - self.z);
            nx = (self.x + desired_yaw.sin() * leg).clamp(self.min_x, self.max_x);
            nz = (self.z + desired_yaw.cos() * leg).clamp(self.min_z, self.max_z);
        }

        self.wp_x = nx;
        self.wp_z = nz;
        // Vary cruising pace like MC3 AI street racers (occasional bursts, normal cruising).
        self.cruise_speed = if self.rng.next_f32() < 0.25 {
            self.rng.range(30.0, 42.0)
        } else {
            self.rng.range(16.0, 29.0)
        };
    }

    fn step_ai(&mut self, dt: f32, anchor: Option<RoomAnchor>) {
        if let Some(a) = anchor {
            // Smoothly follow real-player ground elevation so bots stay on road level.
            self.y += (a.y - self.y) * (dt * 1.5).min(1.0);
            // Put the first 2 bots per city into the player's broad neighborhood once so they are easy to spot,
            // while still staying parked (static --bot) or cruising freely (--autobot).
            if !self.seeded_near_player && self.local_slot < 2 {
                self.seeded_near_player = true;
                let ang = self.rng.range(0.0, std::f32::consts::TAU);
                let dist = self.rng.range(45.0, 140.0);
                self.x = (a.x + ang.cos() * dist).clamp(self.min_x, self.max_x);
                self.z = (a.z + ang.sin() * dist).clamp(self.min_z, self.max_z);
                self.y = a.y;
                self.yaw = self.rng.range(-std::f32::consts::PI, std::f32::consts::PI);
                if self.autobot {
                    self.pick_next_waypoint();
                }
            }
        } else {
            self.seeded_near_player = false;
        }

        if !self.autobot {
            self.speed = 0.0;
            return;
        }

        let dx = self.wp_x - self.x;
        let dz = self.wp_z - self.z;
        let dist = (dx * dx + dz * dz).sqrt();
        if dist < 24.0 {
            self.pick_next_waypoint();
        }

        let dx = self.wp_x - self.x;
        let dz = self.wp_z - self.z;
        let desired_yaw = dx.atan2(dz);
        let mut diff = desired_yaw - self.yaw;
        while diff > std::f32::consts::PI {
            diff -= std::f32::consts::TAU;
        }
        while diff < -std::f32::consts::PI {
            diff += std::f32::consts::TAU;
        }

        // Corner speed slowdown & realistic steering turn rate (rad/s)
        let corner_factor = (1.0 - (diff.abs() / 1.4).min(0.68)).max(0.32);
        let target_speed = self.cruise_speed * corner_factor;
        let accel = if target_speed > self.speed { 8.5 } else { 14.0 };
        let delta_v = (target_speed - self.speed).clamp(-accel * dt, accel * dt);
        self.speed = (self.speed + delta_v).max(4.0);

        let max_turn_rate = (1.45 - (self.speed / 65.0)).clamp(0.65, 1.45);
        let max_step = max_turn_rate * dt;
        self.yaw += diff.clamp(-max_step, max_step);
        while self.yaw > std::f32::consts::PI {
            self.yaw -= std::f32::consts::TAU;
        }
        while self.yaw < -std::f32::consts::PI {
            self.yaw += std::f32::consts::TAU;
        }

        self.x += self.yaw.sin() * self.speed * dt;
        self.z += self.yaw.cos() * self.speed * dt;
    }

    fn sync_from_client(&mut self, mat34: [f32; 12], speed: f32, now: Instant) {
        let prev_x = self.x;
        let prev_z = self.z;
        self.mat34 = mat34;
        self.x = mat34[9];
        self.y = mat34[10];
        self.z = mat34[11];
        let fx = -mat34[6];
        let fz = -mat34[8];
        if fx * fx + fz * fz > 1e-4 {
            self.yaw = fx.atan2(fz);
        }
        self.speed = if self.autobot { speed } else { 0.0 };
        let moved_sq = (self.x - prev_x) * (self.x - prev_x) + (self.z - prev_z) * (self.z - prev_z);
        if !self.autobot || !self.has_real_mat || speed.abs() > 0.5 || moved_sq > 0.0025 {
            self.last_moving_sync = Some(now);
        }
        self.has_real_mat = true;
        self.last_client_sync = Some(now);
    }

    fn tick_broadcast(&mut self, dt: f32, has_humans: bool, anchor: Option<RoomAnchor>, now: Instant) -> Option<(u8, [u8; 64])> {
        if self.has_real_mat {
            if !has_humans {
                self.has_real_mat = false;
                self.last_client_sync = None;
                self.last_moving_sync = None;
            } else if self.autobot {
                let sync_age = self
                    .last_client_sync
                    .map(|t| now.saturating_duration_since(t))
                    .unwrap_or(Duration::MAX);
                let moving_age = self
                    .last_moving_sync
                    .map(|t| now.saturating_duration_since(t))
                    .unwrap_or(Duration::MAX);
                if sync_age <= Duration::from_millis(400) && moving_age <= Duration::from_millis(2500) {
                    // Live BOTS relay in handle_binary already forwards MC3D frames to other humans cleanly.
                    return None;
                }
                if sync_age > Duration::from_millis(1800) || moving_age > Duration::from_millis(2500) {
                    // Host stalled, paused, or stuck at 0 speed: seamlessly resume server-side road-grid AI.
                    self.has_real_mat = false;
                    self.last_client_sync = None;
                    self.last_moving_sync = None;
                } else {
                    // Brief sync gap (400..1800ms): smoothly extrapolate heading and reflect off city bounds.
                    let fx = -self.mat34[6];
                    let fz = -self.mat34[8];
                    let flen = (fx * fx + fz * fz).sqrt();
                    if flen > 0.01 {
                        let spd = self.speed.clamp(6.0, 22.0);
                        let mut nx = self.mat34[9] + (fx / flen) * spd * dt;
                        let mut nz = self.mat34[11] + (fz / flen) * spd * dt;
                        let mut rfx = fx / flen;
                        let mut rfz = fz / flen;
                        if nx < self.min_x || nx > self.max_x {
                            nx = nx.clamp(self.min_x, self.max_x);
                            rfx = -rfx;
                        }
                        if nz < self.min_z || nz > self.max_z {
                            nz = nz.clamp(self.min_z, self.max_z);
                            rfz = -rfz;
                        }
                        self.yaw = rfx.atan2(rfz);
                        let sy = self.yaw.sin();
                        let cy = self.yaw.cos();
                        self.mat34[0] = -cy;
                        self.mat34[2] = sy;
                        self.mat34[6] = -sy;
                        self.mat34[8] = -cy;
                        self.mat34[9] = nx;
                        self.mat34[11] = nz;
                        self.x = nx;
                        self.z = nz;
                        self.speed = spd;
                    }
                    return Some((0, build_bot_mat_packet(self.player_id, self.city_id, &self.mat34, self.speed)));
                }
            } else {
                let recently_synced = self
                    .last_client_sync
                    .map(|t| now.saturating_duration_since(t) <= Duration::from_millis(400))
                    .unwrap_or(false);
                if recently_synced {
                    return None;
                }
                return Some((0, build_bot_mat_packet(self.player_id, self.city_id, &self.mat34, 0.0)));
            }
        }

        self.step_ai(dt, anchor);
        if !has_humans {
            return None;
        }
        Some((
            1,
            build_bot_packet(
                self.player_id,
                self.city_id,
                self.x,
                self.y,
                self.z,
                self.yaw,
                self.speed,
            ),
        ))
    }
}

struct Room {
    id: u32,
    name: String,
    city: String,
    persistent_city: bool,
    host_id: u32,
    max_players: usize,
    members: Vec<u32>,
}

struct HttpRateLimitDecision {
    allowed: bool,
    limit: usize,
    remaining: usize,
    reset_secs: u64,
    retry_after_secs: u64,
}

struct HttpRateLimiter {
    limit: usize,
    window: Duration,
    max_ips: usize,
    buckets: HashMap<IpAddr, VecDeque<Instant>>,
    last_prune: Instant,
}

impl HttpRateLimiter {
    fn new(limit: usize, window: Duration, max_ips: usize, now: Instant) -> Self {
        Self {
            limit,
            window,
            max_ips: max_ips.max(1),
            buckets: HashMap::new(),
            last_prune: now,
        }
    }

    fn prune(&mut self, now: Instant) {
        self.buckets.retain(|_, q| {
            while q
                .front()
                .is_some_and(|&t| now.saturating_duration_since(t) >= self.window)
            {
                q.pop_front();
            }
            !q.is_empty()
        });
        self.last_prune = now;
    }

    fn check_at(&mut self, ip: IpAddr, now: Instant) -> HttpRateLimitDecision {
        if now.saturating_duration_since(self.last_prune) >= self.window
            || self.buckets.len() >= self.max_ips
        {
            self.prune(now);
        }

        if !self.buckets.contains_key(&ip) && self.buckets.len() >= self.max_ips {
            if let Some(oldest_ip) = self
                .buckets
                .iter()
                .min_by_key(|(_, q)| q.back().copied().unwrap_or(now))
                .map(|(&k, _)| k)
            {
                self.buckets.remove(&oldest_ip);
            }
        }

        let queue = self.buckets.entry(ip).or_default();
        while queue
            .front()
            .is_some_and(|&t| now.saturating_duration_since(t) >= self.window)
        {
            queue.pop_front();
        }

        if queue.len() >= self.limit {
            let oldest = *queue.front().unwrap_or(&now);
            let wait_dur = self
                .window
                .saturating_sub(now.saturating_duration_since(oldest));
            let retry_after_secs = ((wait_dur.as_millis() + 999) / 1000).max(1) as u64;
            return HttpRateLimitDecision {
                allowed: false,
                limit: self.limit,
                remaining: 0,
                reset_secs: retry_after_secs,
                retry_after_secs,
            };
        }

        queue.push_back(now);
        let remaining = self.limit.saturating_sub(queue.len());
        let oldest = *queue.front().unwrap_or(&now);
        let reset_dur = self
            .window
            .saturating_sub(now.saturating_duration_since(oldest));
        let reset_secs = ((reset_dur.as_millis() + 999) / 1000).max(1) as u64;
        HttpRateLimitDecision {
            allowed: true,
            limit: self.limit,
            remaining,
            reset_secs,
            retry_after_secs: 0,
        }
    }
}

fn canonicalize_ip(ip: IpAddr) -> IpAddr {
    match ip {
        IpAddr::V6(v6) => v6.to_ipv4_mapped().map(IpAddr::V4).unwrap_or(IpAddr::V6(v6)),
        IpAddr::V4(v4) => IpAddr::V4(v4),
    }
}

fn extract_http_client_ip(
    peer_ip: IpAddr,
    cf_connecting_ip: Option<&str>,
    x_real_ip: Option<&str>,
    x_forwarded_for: Option<&str>,
) -> IpAddr {
    let canon_peer = canonicalize_ip(peer_ip);
    if !canon_peer.is_loopback() {
        return canon_peer;
    }
    let candidates = [
        cf_connecting_ip,
        x_real_ip,
        x_forwarded_for.and_then(|s| s.split(',').next()),
    ];
    for cand in candidates.into_iter().flatten() {
        if let Ok(parsed) = cand.trim().parse::<IpAddr>() {
            return canonicalize_ip(parsed);
        }
    }
    canon_peer
}

struct ServerState {
    started_at: Instant,
    udp_port: u16,
    next_player_id: AtomicU32,
    next_room_id: AtomicU32,
    players: Mutex<HashMap<u32, Player>>,
    rooms: Mutex<HashMap<u32, Room>>,
    room_anchors: Mutex<HashMap<u32, RoomAnchor>>,
    spatial_far_sent: Mutex<HashMap<(u32, u32), Instant>>,
    bots: Mutex<Vec<BotInfo>>,
    player_history: Mutex<HashMap<String, PlayerRecord>>,
    http_rate_limiter: Mutex<HttpRateLimiter>,
}

impl ServerState {
    fn new(udp_port: u16) -> Self {
        let now = Instant::now();
        Self {
            started_at: now,
            udp_port,
            next_player_id: AtomicU32::new(1),
            next_room_id: AtomicU32::new(1),
            players: Mutex::new(HashMap::new()),
            rooms: Mutex::new(HashMap::new()),
            room_anchors: Mutex::new(HashMap::new()),
            spatial_far_sent: Mutex::new(HashMap::new()),
            bots: Mutex::new(Vec::new()),
            player_history: Mutex::new(HashMap::new()),
            http_rate_limiter: Mutex::new(HttpRateLimiter::new(
                HTTP_RATE_LIMIT_MAX_REQUESTS,
                Duration::from_secs(HTTP_RATE_LIMIT_WINDOW_SECS),
                HTTP_RATE_LIMIT_MAX_TRACKED_IPS,
                now,
            )),
        }
    }

    fn check_http_rate_limit(&self, client_ip: IpAddr) -> HttpRateLimitDecision {
        if let Ok(mut rl) = self.http_rate_limiter.lock() {
            rl.check_at(client_ip, Instant::now())
        } else {
            HttpRateLimitDecision {
                allowed: true,
                limit: HTTP_RATE_LIMIT_MAX_REQUESTS,
                remaining: HTTP_RATE_LIMIT_MAX_REQUESTS.saturating_sub(1),
                reset_secs: HTTP_RATE_LIMIT_WINDOW_SECS,
                retry_after_secs: 0,
            }
        }
    }

    fn record_key_for(player_id: u32, user_id: &str) -> String {
        if is_valid_user_id(user_id) {
            user_id.to_string()
        } else {
            format!("session_{player_id}")
        }
    }

    fn upsert_player_history(&self, player_id: u32, is_new_session: bool) {
        let snap = {
            let players = match self.players.lock() {
                Ok(p) => p,
                Err(_) => return,
            };
            let Some(p) = players.get(&player_id) else {
                return;
            };
            if p.transport == Transport::Bot {
                return;
            }
            (
                p.nickname.clone(),
                p.user_id.clone(),
                p.room_id,
                p.veh_model.clone(),
                p.paint_finish,
                p.paint_color,
                p.rim_id,
                p.top_speed_kmh,
                p.last_speed_kmh,
                p.packets_sent,
            )
        };
        let (nick, uid, room_id, model, pfin, pcol, prim, top_spd, last_spd, pkts) = snap;
        let (city, room_label) = if let Some(rid) = room_id {
            self.rooms
                .lock()
                .ok()
                .and_then(|rooms| {
                    rooms.get(&rid).map(|r| {
                        let rlabel = if r.persistent_city {
                            "public".to_string()
                        } else {
                            r.name.clone()
                        };
                        (r.city.clone(), rlabel)
                    })
                })
                .unwrap_or_default()
        } else {
            (String::new(), String::new())
        };

        let now = unix_now_secs();
        let key = Self::record_key_for(player_id, &uid);
        let legacy_key = format!("session_{player_id}");
        if let Ok(mut hist) = self.player_history.lock() {
            // If player previously registered under session_<pid> before sending USER_ID, merge cleanly!
            let migrated = if key != legacy_key {
                hist.remove(&legacy_key)
            } else {
                None
            };
            let entry = hist.entry(key).or_insert_with(|| {
                if let Some(m) = migrated.clone() {
                    m
                } else {
                    PlayerRecord {
                        user_id: uid.clone(),
                        username: nick.clone(),
                        online: true,
                        active_player_id: Some(player_id),
                        city: city.clone(),
                        room: room_label.clone(),
                        veh_model: model.clone(),
                        paint_finish: pfin,
                        paint_color: pcol,
                        rim_id: prim,
                        sessions: 0,
                        total_playtime_seconds: 0,
                        top_speed_kmh: top_spd,
                        last_speed_kmh: last_spd,
                        packets_sent: pkts,
                        first_seen_unix: now,
                        last_seen_unix: now,
                    }
                }
            });
            if let Some(m) = migrated {
                if m.first_seen_unix > 0 && (entry.first_seen_unix == 0 || m.first_seen_unix < entry.first_seen_unix) {
                    entry.first_seen_unix = m.first_seen_unix;
                }
                entry.top_speed_kmh = entry.top_speed_kmh.max(m.top_speed_kmh);
                if entry.sessions == 0 {
                    entry.sessions = m.sessions;
                }
            }
            if is_valid_user_id(&uid) {
                entry.user_id = uid;
            }
            entry.username = nick;
            entry.online = true;
            entry.active_player_id = Some(player_id);
            if !city.is_empty() {
                entry.city = city;
            }
            if !room_label.is_empty() {
                entry.room = room_label;
            }
            if !model.is_empty() {
                entry.veh_model = model;
                entry.paint_finish = pfin;
                entry.paint_color = pcol;
                entry.rim_id = prim;
            }
            if is_new_session || entry.sessions == 0 {
                entry.sessions = entry.sessions.saturating_add(1);
            }
            entry.top_speed_kmh = entry.top_speed_kmh.max(top_spd);
            entry.last_speed_kmh = last_spd;
            entry.last_seen_unix = now;

            // Keep memory bounded if thousands of unique players ever connect over months of uptime
            if hist.len() > 5000 {
                let mut offline_keys: Vec<(u64, String)> = hist
                    .iter()
                    .filter(|(_, r)| !r.online)
                    .map(|(k, r)| (r.last_seen_unix, k.clone()))
                    .collect();
                offline_keys.sort_by_key(|(ts, _)| *ts);
                let to_drop = hist.len().saturating_sub(4500);
                for (_, k) in offline_keys.into_iter().take(to_drop) {
                    hist.remove(&k);
                }
            }
        }
    }

    fn finalize_player_history(&self, p: &Player) {
        if p.transport == Transport::Bot {
            return;
        }
        let now = unix_now_secs();
        let elapsed = p.connected_at.elapsed().as_secs();
        let key = Self::record_key_for(p.id, &p.user_id);
        if let Ok(mut hist) = self.player_history.lock() {
            if let Some(rec) = hist.get_mut(&key) {
                if rec.active_player_id == Some(p.id) {
                    rec.online = false;
                    rec.active_player_id = None;
                }
                rec.total_playtime_seconds = rec.total_playtime_seconds.saturating_add(elapsed);
                rec.top_speed_kmh = rec.top_speed_kmh.max(p.top_speed_kmh);
                rec.last_speed_kmh = p.last_speed_kmh;
                rec.packets_sent = rec.packets_sent.saturating_add(p.packets_sent);
                rec.last_seen_unix = now;
            }
        }
    }

    fn collect_live_player_records(&self) -> Vec<PlayerRecord> {
        let now = unix_now_secs();
        let live_map: HashMap<u32, (String, String, Option<u32>, String, u8, u8, u16, u64, f32, f32, u64)> = self
            .players
            .lock()
            .map(|players| {
                players
                    .values()
                    .filter(|p| p.transport != Transport::Bot)
                    .map(|p| {
                        (
                            p.id,
                            (
                                p.nickname.clone(),
                                p.user_id.clone(),
                                p.room_id,
                                p.veh_model.clone(),
                                p.paint_finish,
                                p.paint_color,
                                p.rim_id,
                                p.connected_at.elapsed().as_secs(),
                                p.top_speed_kmh,
                                p.last_speed_kmh,
                                p.packets_sent,
                            ),
                        )
                    })
                    .collect()
            })
            .unwrap_or_default();

        let room_meta: HashMap<u32, (String, String)> = self
            .rooms
            .lock()
            .map(|rooms| {
                rooms
                    .values()
                    .map(|r| {
                        (
                            r.id,
                            (
                                r.city.clone(),
                                if r.persistent_city {
                                    "public".to_string()
                                } else {
                                    r.name.clone()
                                },
                            ),
                        )
                    })
                    .collect()
            })
            .unwrap_or_default();

        let mut records: Vec<PlayerRecord> = self
            .player_history
            .lock()
            .map(|hist| hist.values().cloned().collect())
            .unwrap_or_default();

        for rec in &mut records {
            if let Some(pid) = rec.active_player_id {
                if let Some((nick, uid, rid, model, pfin, pcol, prim, elapsed, top_spd, last_spd, pkts)) =
                    live_map.get(&pid)
                {
                    rec.online = true;
                    rec.username = nick.clone();
                    if is_valid_user_id(uid) {
                        rec.user_id = uid.clone();
                    }
                    if let Some(r) = rid.and_then(|id| room_meta.get(&id)) {
                        rec.city = r.0.clone();
                        rec.room = r.1.clone();
                    }
                    if !model.is_empty() {
                        rec.veh_model = model.clone();
                        rec.paint_finish = *pfin;
                        rec.paint_color = *pcol;
                        rec.rim_id = *prim;
                    }
                    rec.total_playtime_seconds = rec.total_playtime_seconds.saturating_add(*elapsed);
                    rec.top_speed_kmh = rec.top_speed_kmh.max(*top_spd);
                    rec.last_speed_kmh = *last_spd;
                    rec.packets_sent = rec.packets_sent.saturating_add(*pkts);
                    rec.last_seen_unix = now;
                } else {
                    rec.online = false;
                    rec.active_player_id = None;
                }
            }
        }

        records.sort_by(|a, b| {
            b.online
                .cmp(&a.online)
                .then_with(|| b.last_seen_unix.cmp(&a.last_seen_unix))
                .then_with(|| a.username.cmp(&b.username))
        });
        records
    }

    fn build_http_server_info_json(&self) -> String {
        let uptime_secs = self.started_at.elapsed().as_secs();
        let uptime_human = format_uptime_human(uptime_secs);
        let (total, humans, bots) = self
            .players
            .lock()
            .map(|players| {
                let mut h = 0usize;
                let mut b = 0usize;
                for p in players.values() {
                    if p.transport == Transport::Bot {
                        b += 1;
                    } else {
                        h += 1;
                    }
                }
                (players.len(), h, b)
            })
            .unwrap_or((0, 0, 0));

        let (mut sd, mut atl, mut det, mut tok) = (0usize, 0usize, 0usize, 0usize);
        let mut rooms_active = 0usize;
        if let Ok(rooms) = self.rooms.lock() {
            for r in rooms.values() {
                let n = r.members.len();
                if n == 0 {
                    continue;
                }
                rooms_active += 1;
                match r.city.to_ascii_lowercase().as_str() {
                    "sandiego" | "san_diego" => sd += n,
                    "atlanta" => atl += n,
                    "detroit" => det += n,
                    "tokyo" => tok += n,
                    _ => {}
                }
            }
        }
        let recent_count = self
            .player_history
            .lock()
            .map(|h| h.len().min(50))
            .unwrap_or(0);

        format!(
            "{{\"server\":\"mc3dr-server\",\"version\":\"0.3.0\",\"status\":\"online\",\"uptime_seconds\":{uptime_secs},\"uptime_human\":\"{}\",\"online_total\":{total},\"online_humans\":{humans},\"online_bots\":{bots},\"cities\":{{\"SanDiego\":{sd},\"Atlanta\":{atl},\"Detroit\":{det},\"Tokyo\":{tok}}},\"rooms_active\":{rooms_active},\"recent_players_count\":{recent_count}}}\n",
            json_escape(&uptime_human)
        )
    }

    fn build_http_players_json(&self, query_id: Option<&str>) -> (u16, String) {
        let records = self.collect_live_player_records();
        if let Some(raw_q) = query_id {
            let decoded = url_decode(raw_q).trim().to_string();
            let norm_q = slug_alnum_lower(&decoded);
            if norm_q.is_empty() {
                return (
                    400,
                    "{\"error\":\"empty_id_parameter\",\"usage\":\"/players?id=mininxd1234\"}\n".to_string(),
                );
            }
            let mut scored: Vec<(u8, u64, &PlayerRecord)> = Vec::new();
            for rec in &records {
                let full_handle = rec.handle();
                let short_handle = rec.short_handle();
                let uname = slug_alnum_lower(&rec.username);
                let uid = rec.user_id.as_str();
                let sid = rec.short_id();

                let rank = if norm_q == full_handle || (!uid.is_empty() && norm_q == uid) {
                    Some(0u8)
                } else if !short_handle.is_empty() && norm_q == short_handle {
                    Some(1u8)
                } else if norm_q == uname || (!sid.is_empty() && norm_q == sid) {
                    Some(2u8)
                } else if (!full_handle.is_empty() && full_handle.starts_with(&norm_q))
                    || (!uid.is_empty() && uid.starts_with(&norm_q))
                {
                    Some(3u8)
                } else {
                    None
                };
                if let Some(r) = rank {
                    scored.push((r, rec.last_seen_unix, rec));
                }
            }
            scored.sort_by(|a, b| {
                a.0.cmp(&b.0)
                    .then_with(|| b.2.online.cmp(&a.2.online))
                    .then_with(|| b.1.cmp(&a.1))
            });
            if let Some((_, _, best)) = scored.first() {
                let matches_count = scored.len();
                let body = format!(
                    "{{\"query\":\"{}\",\"matches_count\":{matches_count},\"player\":{}}}\n",
                    json_escape(&decoded),
                    best.to_json()
                );
                return (200, body);
            }
            return (
                404,
                format!(
                    "{{\"error\":\"player_not_found\",\"query\":\"{}\"}}\n",
                    json_escape(&decoded)
                ),
            );
        }

        let online_humans = records.iter().filter(|r| r.online).count();
        let top50: Vec<String> = records.iter().take(50).map(|r| r.to_json()).collect();
        let body = format!(
            "{{\"count\":{},\"limit\":50,\"online_humans\":{online_humans},\"players\":[{}]}}\n",
            top50.len(),
            top50.join(",")
        );
        (200, body)
    }

    fn uptime_ms(&self) -> u128 {
        self.started_at.elapsed().as_millis()
    }

    fn online_count(&self) -> usize {
        self.players.lock().map(|p| p.len()).unwrap_or(0)
    }

    fn send_to_player(&self, player_id: u32, line: &str) {
        if let Ok(mut players) = self.players.lock() {
            if let Some(p) = players.get_mut(&player_id) {
                p.write_text(line);
            }
        }
    }

    fn send_ws_pong(&self, player_id: u32, payload: &[u8]) {
        if let Ok(mut players) = self.players.lock() {
            if let Some(p) = players.get_mut(&player_id) {
                p.write_ws_pong(payload);
            }
        }
    }

    fn broadcast_room(&self, room_id: u32, exclude_id: Option<u32>, line: &str) {
        let recipients: Vec<u32> = {
            let rooms = match self.rooms.lock() {
                Ok(r) => r,
                Err(_) => return,
            };
            match rooms.get(&room_id) {
                Some(room) => room
                    .members
                    .iter()
                    .copied()
                    .filter(|id| Some(*id) != exclude_id)
                    .collect(),
                None => return,
            }
        };
        if let Ok(mut players) = self.players.lock() {
            for pid in recipients {
                if let Some(p) = players.get_mut(&pid) {
                    p.write_text(line);
                }
            }
        }
    }

    fn refresh_bot_authority(&self, room_id: u32) {
        let humans: Vec<u32> = {
            let members = self
                .rooms
                .lock()
                .ok()
                .and_then(|rooms| rooms.get(&room_id).map(|r| r.members.clone()))
                .unwrap_or_default();
            let players = match self.players.lock() {
                Ok(p) => p,
                Err(_) => return,
            };
            members
                .into_iter()
                .filter(|id| players.get(id).map(|p| p.transport != Transport::Bot).unwrap_or(false))
                .collect()
        };
        for (idx, pid) in humans.into_iter().enumerate() {
            let is_auth = if idx == 0 { 1 } else { 0 };
            self.send_to_player(pid, &format!("BOT_AUTH {is_auth}"));
        }
    }

    fn handle_diag_binary(&self, sender_id: u32, payload: &[u8]) {
        if payload.len() < 9 || &payload[0..4] != DIAG_MAGIC {
            return;
        }
        let op = payload[4];
        let folder_len = u16::from_le_bytes([payload[5], payload[6]]) as usize;
        let name_len = u16::from_le_bytes([payload[7], payload[8]]) as usize;
        if folder_len == 0 || folder_len > 64 || name_len == 0 || name_len > 64 {
            return;
        }
        let hdr_len = 9 + folder_len + name_len;
        if payload.len() < hdr_len {
            return;
        }
        let raw_folder = String::from_utf8_lossy(&payload[9..9 + folder_len]);
        let raw_name = String::from_utf8_lossy(&payload[9 + folder_len..hdr_len]);
        let data = &payload[hdr_len..];

        // Strictly sanitize folder ("username@userid") and filename ("*log.txt") against path traversal.
        let safe_folder: String = raw_folder
            .chars()
            .filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '@'))
            .take(64)
            .collect();
        let safe_folder = safe_folder.trim_start_matches('.').to_string();
        if safe_folder.is_empty() || safe_folder.contains("..") {
            return;
        }

        let safe_name: String = raw_name
            .chars()
            .filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.'))
            .take(64)
            .collect();
        let safe_name = safe_name.trim_start_matches('.').to_string();
        if safe_name.is_empty()
            || safe_name.contains("..")
            || !safe_name.to_ascii_lowercase().ends_with(".txt")
        {
            return;
        }

        let dir_path = std::path::Path::new("diagnostic_files").join(&safe_folder);
        if std::fs::create_dir_all(&dir_path).is_err() {
            return;
        }
        let file_path = dir_path.join(&safe_name);

        match op {
            0 => {
                if (data.len() as u64) > MAX_DIAG_FILE_BYTES {
                    return;
                }
                if let Ok(mut f) = std::fs::OpenOptions::new()
                    .create(true)
                    .write(true)
                    .truncate(true)
                    .open(&file_path)
                {
                    let _ = f.write_all(data);
                }
            }
            1 => {
                if data.is_empty() {
                    return;
                }
                let cur_len = std::fs::metadata(&file_path).map(|m| m.len()).unwrap_or(0);
                if cur_len.saturating_add(data.len() as u64) > MAX_DIAG_FILE_BYTES {
                    return;
                }
                if let Ok(mut f) = std::fs::OpenOptions::new()
                    .create(true)
                    .append(true)
                    .open(&file_path)
                {
                    let _ = f.write_all(data);
                }
            }
            2 => {
                let final_len = std::fs::metadata(&file_path).map(|m| m.len()).unwrap_or(0);
                println!(
                    "[DIAG] Saved {} ({} B) from Player #{}",
                    file_path.display(),
                    final_len,
                    sender_id
                );
            }
            _ => {}
        }
    }

    fn broadcast_room_binary(&self, sender_id: u32, payload: &[u8]) {
        // Silent diagnostic log upload over WSS ("DIAG" binary frames) — works in Main Menu before joining a city!
        if payload.len() >= 9 && &payload[0..4] == DIAG_MAGIC {
            self.handle_diag_binary(sender_id, payload);
            return;
        }

        let (room_id, is_bot) = self
            .players
            .lock()
            .ok()
            .and_then(|p| {
                p.get(&sender_id)
                    .map(|pl| (pl.room_id, pl.transport == Transport::Bot))
            })
            .unwrap_or((None, false));

        // Authoritative client-side MC3 physics/gravity/road-AI sync for debug bots ("BOTS" 64-byte frame).
        if !is_bot && payload.len() >= 64 && &payload[0..4] == BOTS_MAGIC {
            if let Some(rid) = room_id {
                let bot_pid = u32::from_le_bytes([payload[4], payload[5], payload[6], payload[7]]);
                let mut mat34 = [0.0f32; 12];
                let mut all_finite = true;
                for i in 0..12 {
                    let off = 12 + i * 4;
                    let v = f32::from_le_bytes([
                        payload[off],
                        payload[off + 1],
                        payload[off + 2],
                        payload[off + 3],
                    ]);
                    if !v.is_finite() {
                        all_finite = false;
                        break;
                    }
                    mat34[i] = v;
                }
                let speed = f32::from_le_bytes([payload[60], payload[61], payload[62], payload[63]]);
                if all_finite && speed.is_finite() {
                    let now = Instant::now();
                    let mut updated = false;
                    if let Ok(mut bots) = self.bots.lock() {
                        if let Some(bot) = bots.iter_mut().find(|b| b.player_id == bot_pid && b.room_id == rid) {
                            bot.sync_from_client(mat34, speed, now);
                            updated = true;
                        }
                    }
                    if updated {
                        let fwd_len = payload.len().min(88);
                        let mut fwd = vec![0u8; fwd_len];
                        fwd.copy_from_slice(&payload[0..fwd_len]);
                        fwd[0..4].copy_from_slice(UDP_MAGIC);
                        // Forward grounded MC3 physics bot state to all OTHER human clients in the room.
                        let recipients: Vec<u32> = self
                            .rooms
                            .lock()
                            .ok()
                            .and_then(|rooms| {
                                rooms.get(&rid).map(|r| {
                                    r.members
                                        .iter()
                                        .copied()
                                        .filter(|&id| id != sender_id && id != bot_pid)
                                        .collect()
                                })
                            })
                            .unwrap_or_default();
                        let bot_pos = Some([mat34[9], mat34[10], mat34[11]]);
                        let now = Instant::now();
                        if let Ok(mut players) = self.players.lock() {
                            if let Some(bp) = players.get_mut(&bot_pid) {
                                bp.pos = [mat34[9], mat34[10], mat34[11]];
                                bp.has_pos = true;
                            }
                            let mut far_map = self.spatial_far_sent.lock().ok();
                            for pid in recipients {
                                if let Some(p) = players.get_mut(&pid) {
                                    let recv_pos = if p.has_pos { Some(p.pos) } else { None };
                                    let prev = far_map
                                        .as_ref()
                                        .and_then(|m| m.get(&(bot_pid, pid)).copied());
                                    let (allow, is_far) =
                                        should_forward_spatial(bot_pos, recv_pos, false, prev, now);
                                    if allow {
                                        p.write_binary(&fwd);
                                        if is_far {
                                            if let Some(m) = far_map.as_mut() {
                                                m.insert((bot_pid, pid), now);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            return;
        }

        // Record sender world position, live speed telemetry, and discrete FX edges for Spatial Interest Management.
        let mut sender_pos: Option<[f32; 3]> = None;
        let mut fx_changed = false;
        if payload.len() >= 64 && &payload[0..4] == UDP_MAGIC {
            let px = f32::from_le_bytes([payload[48], payload[49], payload[50], payload[51]]);
            let py = f32::from_le_bytes([payload[52], payload[53], payload[54], payload[55]]);
            let pz = f32::from_le_bytes([payload[56], payload[57], payload[58], payload[59]]);
            let pos_ok = px.is_finite() && py.is_finite() && pz.is_finite();
            if pos_ok {
                sender_pos = Some([px, py, pz]);
            }
            let spd_mps = f32::from_le_bytes([payload[60], payload[61], payload[62], payload[63]]);
            let vflags = if payload.len() >= 88 {
                Some(u32::from_le_bytes([payload[84], payload[85], payload[86], payload[87]]))
            } else {
                None
            };
            if let Ok(mut players) = self.players.lock() {
                if let Some(p) = players.get_mut(&sender_id) {
                    if pos_ok {
                        p.pos = [px, py, pz];
                        p.has_pos = true;
                    }
                    if let Some(vf) = vflags {
                        if (vf & SPATIAL_DISCRETE_FX_MASK) != (p.last_visual_flags & SPATIAL_DISCRETE_FX_MASK) {
                            fx_changed = true;
                        }
                        p.last_visual_flags = vf;
                    }
                    if !is_bot && spd_mps.is_finite() {
                        let kmh = (spd_mps.abs() * 3.6).clamp(0.0, 650.0);
                        p.packets_sent = p.packets_sent.saturating_add(1);
                        p.last_speed_kmh = kmh;
                        if kmh > p.top_speed_kmh {
                            p.top_speed_kmh = kmh;
                        }
                    }
                }
            }
            if !is_bot && pos_ok {
                if let Some(rid) = room_id {
                    if let Ok(mut anchors) = self.room_anchors.lock() {
                        anchors.insert(
                            rid,
                            RoomAnchor {
                                x: px,
                                y: py,
                                z: pz,
                                updated_at: Instant::now(),
                            },
                        );
                    }
                }
            }
        }

        let recipients: Vec<u32> = if let Some(rid) = room_id {
            self.rooms
                .lock()
                .ok()
                .and_then(|rooms| {
                    rooms.get(&rid).map(|r| {
                        r.members
                            .iter()
                            .copied()
                            .filter(|&id| id != sender_id)
                            .collect()
                    })
                })
                .unwrap_or_default()
        } else {
            self.players
                .lock()
                .ok()
                .map(|p| p.keys().copied().filter(|&id| id != sender_id).collect())
                .unwrap_or_default()
        };

        let now = Instant::now();
        if let Ok(mut players) = self.players.lock() {
            let mut far_map = self.spatial_far_sent.lock().ok();
            for pid in recipients {
                if let Some(p) = players.get_mut(&pid) {
                    let recv_pos = if p.has_pos { Some(p.pos) } else { None };
                    let prev = far_map
                        .as_ref()
                        .and_then(|m| m.get(&(sender_id, pid)).copied());
                    let (allow, is_far) =
                        should_forward_spatial(sender_pos, recv_pos, fx_changed, prev, now);
                    if allow {
                        p.write_binary(payload);
                        if is_far {
                            if let Some(m) = far_map.as_mut() {
                                m.insert((sender_id, pid), now);
                            }
                        }
                    }
                }
            }
        }
    }

    fn broadcast_all(&self, exclude_id: Option<u32>, line: &str) {
        if let Ok(mut players) = self.players.lock() {
            for (pid, p) in players.iter_mut() {
                if Some(*pid) == exclude_id {
                    continue;
                }
                p.write_text(line);
            }
        }
    }

    fn broadcast_online_count(&self) {
        let count = self.online_count();
        self.broadcast_all(None, &format!("ONLINE_COUNT {count}"));
        self.broadcast_city_counts();
    }

    fn city_counts_line(&self) -> String {
        let total = self.online_count();
        let (mut sd, mut atl, mut det, mut tok) = (0usize, 0usize, 0usize, 0usize);
        if let Ok(rooms) = self.rooms.lock() {
            for r in rooms.values() {
                let n = r.members.len();
                match r.city.to_ascii_lowercase().as_str() {
                    "sandiego" | "san_diego" => sd += n,
                    "atlanta" => atl += n,
                    "detroit" => det += n,
                    "tokyo" => tok += n,
                    _ => {}
                }
            }
        }
        format!("CITY_COUNTS {total} {sd} {atl} {det} {tok}")
    }

    fn broadcast_city_counts(&self) {
        let line = self.city_counts_line();
        self.broadcast_all(None, &line);
    }

    fn leave_room(&self, player_id: u32) -> Option<u32> {
        let room_id = {
            let mut players = self.players.lock().ok()?;
            let pl = players.get_mut(&player_id)?;
            pl.has_pos = false;
            pl.room_id.take()
        }?;
        if let Ok(mut far_map) = self.spatial_far_sent.lock() {
            far_map.retain(|&(s, r), _| s != player_id && r != player_id);
        }

        let (removed_room, new_host) = {
            let mut rooms = self.rooms.lock().ok()?;
            if let Some(room) = rooms.get_mut(&room_id) {
                room.members.retain(|&id| id != player_id);
                if room.members.is_empty() && !room.persistent_city {
                    rooms.remove(&room_id);
                    (true, None)
                } else {
                    let mut reassigned = None;
                    if !room.members.is_empty() && room.host_id == player_id {
                        room.host_id = room.members[0];
                        reassigned = Some(room.host_id);
                    }
                    (false, reassigned)
                }
            } else {
                (false, None)
            }
        };

        if removed_room {
            println!("[ROOM #{room_id}] Closed (empty)");
        } else {
            self.broadcast_room(room_id, Some(player_id), &format!("PLAYER_LEFT {player_id}"));
            if let Some(host_id) = new_host {
                self.broadcast_room(room_id, None, &format!("ROOM_HOST {room_id} {host_id}"));
            }
            self.refresh_bot_authority(room_id);
        }
        self.broadcast_city_counts();
        Some(room_id)
    }

    fn join_city(&self, player_id: u32, args_raw: &str) {
        let mut parts = args_raw.split_whitespace();
        let city = sanitize_token(parts.next().unwrap_or("SanDiego"), "SanDiego", 24);
        let room_tag = parts
            .next()
            .map(|r| sanitize_token(r, "", 24))
            .unwrap_or_default();
        let city_room_name = if room_tag.is_empty() {
            format!("cruise_{}", city.to_ascii_lowercase())
        } else {
            format!("room_{}_{}", room_tag.to_ascii_lowercase(), city.to_ascii_lowercase())
        };
        let is_public = room_tag.is_empty();
        self.leave_room(player_id);

        let (room_id, existing_members) = {
            let mut rooms = match self.rooms.lock() {
                Ok(r) => r,
                Err(_) => return,
            };
            let existing_id = rooms
                .values()
                .find(|r| r.name == city_room_name)
                .map(|r| r.id);

            let rid = match existing_id {
                Some(id) => id,
                None => {
                    let id = self.next_room_id.fetch_add(1, Ordering::Relaxed);
                    rooms.insert(
                        id,
                        Room {
                            id,
                            name: city_room_name.clone(),
                            city: city.clone(),
                            persistent_city: is_public,
                            host_id: player_id,
                            max_players: MAX_ROOM_PLAYERS,
                            members: Vec::new(),
                        },
                    );
                    id
                }
            };

            let room = rooms.get_mut(&rid).unwrap();
            if room.members.len() >= room.max_players {
                drop(rooms);
                self.send_to_player(player_id, "ERR city_full");
                return;
            }
            let peers = room.members.clone();
            if !room.members.contains(&player_id) {
                room.members.push(player_id);
            }
            if room.members.len() == 1 {
                room.host_id = player_id;
            }
            (rid, peers)
        };

        let (nick, self_uid, self_veh, peer_info): (
            String,
            String,
            Option<(String, u8, u8, u16, String)>,
            Vec<(u32, String, String, String, u8, u8, u16, String)>,
        ) = {
            let mut players = match self.players.lock() {
                Ok(p) => p,
                Err(_) => return,
            };
            let (nick, self_uid, self_veh) = if let Some(p) = players.get_mut(&player_id) {
                p.room_id = Some(room_id);
                let sv = if !p.veh_model.is_empty() {
                    Some((
                        p.veh_model.clone(),
                        p.paint_finish,
                        p.paint_color,
                        p.rim_id,
                        p.veh_custom.clone(),
                    ))
                } else {
                    None
                };
                (p.nickname.clone(), p.user_id.clone(), sv)
            } else {
                (format!("Player{player_id}"), String::new(), None)
            };
            let info = existing_members
                .iter()
                .filter_map(|&pid| {
                    players.get(&pid).map(|pl| {
                        (
                            pid,
                            pl.nickname.clone(),
                            pl.user_id.clone(),
                            pl.veh_model.clone(),
                            pl.paint_finish,
                            pl.paint_color,
                            pl.rim_id,
                            pl.veh_custom.clone(),
                        )
                    })
                })
                .collect();
            (nick, self_uid, self_veh, info)
        };

        let count = peer_info.len() + 1;
        let scope = if room_tag.is_empty() { "public" } else { room_tag.as_str() };
        println!("[CRUISE:{city}/{scope}] Player #{player_id} ({nick}) joined room #{room_id} ({count} in room)");
        self.send_to_player(player_id, &format!("CITY_JOINED {room_id} {city} {count}"));
        for (pid, pnick, puid, pmodel, pfin, pcol, prim, pcustom) in peer_info {
            self.send_to_player(player_id, &format!("PEER {pid} {pnick}"));
            if is_valid_user_id(&puid) {
                self.send_to_player(player_id, &format!("PEER_UID {pid} {puid}"));
            }
            if !pmodel.is_empty() {
                self.send_to_player(
                    player_id,
                    &format_peer_veh(pid, &pmodel, pfin, pcol, prim, &pcustom),
                );
            }
        }
        let room_bots: Vec<(u32, bool)> = self
            .bots
            .lock()
            .map(|bots| {
                bots.iter()
                    .filter(|b| b.room_id == room_id && b.player_id != player_id)
                    .map(|b| (b.player_id, b.autobot))
                    .collect()
            })
            .unwrap_or_default();
        for (bpid, is_auto) in room_bots {
            self.send_to_player(player_id, &format!("BOT_MODE {bpid} {}", if is_auto { 1 } else { 0 }));
        }
        self.broadcast_room(
            room_id,
            Some(player_id),
            &format!("PLAYER_JOINED {player_id} {nick}"),
        );
        if is_valid_user_id(&self_uid) {
            self.broadcast_room(
                room_id,
                Some(player_id),
                &format!("PEER_UID {player_id} {self_uid}"),
            );
        }
        if let Some((model, fin, col, rim, custom)) = self_veh {
            self.broadcast_room(
                room_id,
                Some(player_id),
                &format_peer_veh(player_id, &model, fin, col, rim, &custom),
            );
        }
        self.upsert_player_history(player_id, false);
        self.refresh_bot_authority(room_id);
        self.broadcast_city_counts();
    }

    fn remove_player(&self, player_id: u32) {
        self.leave_room(player_id);
        if let Ok(mut far_map) = self.spatial_far_sent.lock() {
            far_map.retain(|&(s, r), _| s != player_id && r != player_id);
        }
        let removed = self.players.lock().ok().and_then(|mut p| p.remove(&player_id));
        if let Some(p) = removed {
            self.finalize_player_history(&p);
            let tag = match p.transport {
                Transport::WebSocket => "WS",
                Transport::RawTcp => "TCP",
                Transport::Bot => "BOT",
            };
            println!(
                "[{tag}] Player #{} ({}) disconnected from {} (online={})",
                p.id,
                p.nickname,
                p.addr,
                self.online_count()
            );
            self.broadcast_online_count();
        }
    }

    fn clear_bots(&self) {
        let bot_ids: Vec<u32> = self
            .bots
            .lock()
            .map(|mut list| list.drain(..).map(|b| b.player_id).collect())
            .unwrap_or_default();
        for pid in bot_ids {
            self.remove_player(pid);
        }
    }

    fn spawn_debug_bots(&self, per_city: usize, city_filter: &str, autobot: bool) {
        self.clear_bots();
        if per_city == 0 {
            println!("[BOT] Debug bots disabled (0 per city)");
            return;
        }

        let filter_low = city_filter.trim().to_ascii_lowercase();
        let cities: Vec<(&str, u32, f32, f32, f32, f32, f32)> = match filter_low.as_str() {
            "sandiego" | "san_diego" => vec![BOT_CITIES[0]],
            "atlanta" => vec![BOT_CITIES[1]],
            "detroit" => vec![BOT_CITIES[2]],
            "tokyo" => vec![BOT_CITIES[3]],
            _ => BOT_CITIES.to_vec(),
        };

        let mut master_rng = Rng::from_time();
        let mut spawned = Vec::with_capacity(per_city * cities.len());
        let mode_label = if autobot { "autobot" } else { "static" };
        for (city_name, city_id, min_x, max_x, min_z, max_z, def_y) in cities {
            for slot in 0..per_city {
                let pid = self.next_player_id.fetch_add(1, Ordering::Relaxed);
                let nick = format!("AI_{}_{}", city_name, slot + 1);
                if let Ok(mut players) = self.players.lock() {
                    players.insert(
                        pid,
                        Player {
                            id: pid,
                            nickname: nick.clone(),
                            user_id: String::new(),
                            addr: SocketAddr::from(([127, 0, 0, 1], 0)),
                            udp_addr: None,
                            room_id: None,
                            transport: Transport::Bot,
                            writer: None,
                            veh_model: String::new(),
                            paint_finish: 0,
                            paint_color: 0,
                            rim_id: 0,
                            veh_custom: String::new(),
                            pos: [0.0; 3],
                            has_pos: false,
                            last_visual_flags: 0,
                            connected_at: Instant::now(),
                            top_speed_kmh: 0.0,
                            last_speed_kmh: 0.0,
                            packets_sent: 0,
                        },
                    );
                }
                self.join_city(pid, city_name);
                let room_id = self
                    .players
                    .lock()
                    .ok()
                    .and_then(|p| p.get(&pid).and_then(|pl| pl.room_id))
                    .unwrap_or(0);
                if room_id != 0 {
                    let mut bot_rng = Rng::from_seed(master_rng.next_u64() ^ (pid as u64).wrapping_mul(0x9E37_79B9));
                    let sx = bot_rng.range(min_x * 0.85, max_x * 0.85);
                    let sz = bot_rng.range(min_z * 0.85, max_z * 0.85);
                    let syaw = bot_rng.range(-std::f32::consts::PI, std::f32::consts::PI);
                    let sspeed = if autobot { bot_rng.range(16.0, 28.0) } else { 0.0 };
                    let mut bot = BotInfo {
                        player_id: pid,
                        room_id,
                        city_id,
                        local_slot: slot,
                        min_x,
                        max_x,
                        min_z,
                        max_z,
                        x: sx,
                        y: def_y,
                        z: sz,
                        yaw: syaw,
                        speed: sspeed,
                        cruise_speed: sspeed,
                        wp_x: sx,
                        wp_z: sz,
                        autobot,
                        rng: bot_rng,
                        seeded_near_player: false,
                        mat34: [
                            -syaw.cos(), 0.0, syaw.sin(),
                            0.0, 1.0, 0.0,
                            -syaw.sin(), 0.0, -syaw.cos(),
                            sx, def_y, sz,
                        ],
                        has_real_mat: false,
                        last_client_sync: None,
                        last_moving_sync: None,
                    };
                    if autobot {
                        bot.pick_next_waypoint();
                    }
                    println!(
                        "[BOT:{mode_label}] #{pid} ({nick}) spawned at ({:.1}, {:.1}, {:.1}) heading {:.0}deg",
                        bot.x,
                        bot.y,
                        bot.z,
                        bot.yaw.to_degrees()
                    );
                    spawned.push(bot);
                }
            }
        }
        let total_spawned = spawned.len();
        let notify_bots: Vec<(u32, u32, bool)> = spawned
            .iter()
            .map(|b| (b.room_id, b.player_id, b.autobot))
            .collect();
        let mut affected_rooms: Vec<u32> = Vec::new();
        for &(rid, _, _) in &notify_bots {
            if !affected_rooms.contains(&rid) {
                affected_rooms.push(rid);
            }
        }
        if let Ok(mut bots) = self.bots.lock() {
            *bots = spawned;
        }
        for (rid, bpid, is_auto) in notify_bots {
            self.broadcast_room(
                rid,
                Some(bpid),
                &format!("BOT_MODE {bpid} {}", if is_auto { 1 } else { 0 }),
            );
        }
        for rid in affected_rooms {
            self.refresh_bot_authority(rid);
        }
        self.broadcast_online_count();
        println!(
            "[BOT] Spawned {total_spawned} {mode_label} bot(s) ({per_city}/city, filter='{city_filter}') | {}",
            self.city_counts_line()
        );
    }
}

fn build_bot_mat_packet(player_id: u32, city_id: u32, mat34: &[f32; 12], speed: f32) -> [u8; 64] {
    let mut pkt = [0u8; 64];
    pkt[0..4].copy_from_slice(UDP_MAGIC);
    pkt[4..8].copy_from_slice(&player_id.to_le_bytes());
    pkt[8..12].copy_from_slice(&city_id.to_le_bytes());
    for (i, val) in mat34.iter().enumerate() {
        let off = 12 + i * 4;
        pkt[off..off + 4].copy_from_slice(&val.to_le_bytes());
    }
    pkt[60..64].copy_from_slice(&speed.to_le_bytes());
    pkt
}

fn build_bot_packet(player_id: u32, city_id: u32, x: f32, y: f32, z: f32, yaw: f32, speed: f32) -> [u8; 64] {
    let mut pkt = [0u8; 64];
    pkt[0..4].copy_from_slice(UDP_MAGIC);
    pkt[4..8].copy_from_slice(&player_id.to_le_bytes());
    pkt[8..12].copy_from_slice(&city_id.to_le_bytes());

    // Orthonormal AGE Matrix34: a=right(-cos(yaw),0,sin(yaw)), b=up(0,1,0),
    // c=-forward(-sin(yaw),0,-cos(yaw)) so MC3 forward (-c) = (sin(yaw),0,cos(yaw)), d=pos(x,y,z)
    let sy = yaw.sin();
    let cy = yaw.cos();
    let mat34: [f32; 12] = [
        -cy, 0.0, sy,
        0.0, 1.0, 0.0,
        -sy, 0.0, -cy,
        x, y, z,
    ];
    for (i, val) in mat34.iter().enumerate() {
        let off = 12 + i * 4;
        pkt[off..off + 4].copy_from_slice(&val.to_le_bytes());
    }
    pkt[60..64].copy_from_slice(&speed.to_le_bytes());
    pkt
}

fn run_bot_simulator(state: Arc<ServerState>) {
    let mut last_tick = Instant::now();
    loop {
        thread::sleep(Duration::from_millis(50)); // 20 Hz AI simulation & telemetry broadcast
        let now = Instant::now();
        let dt = now.duration_since(last_tick).as_secs_f32().clamp(0.01, 0.15);
        last_tick = now;

        let anchors: HashMap<u32, RoomAnchor> = state
            .room_anchors
            .lock()
            .map(|m| m.clone())
            .unwrap_or_default();

        // Check which rooms currently have at least one non-bot real player so we only serialize packets when needed.
        let rooms_with_humans: Vec<u32> = {
            let players = match state.players.lock() {
                Ok(p) => p,
                Err(_) => continue,
            };
            let mut active = Vec::new();
            for p in players.values() {
                if p.transport != Transport::Bot {
                    if let Some(rid) = p.room_id {
                        if !active.contains(&rid) {
                            active.push(rid);
                        }
                    }
                }
            }
            active
        };

        let mut packets_to_send: Vec<(u32, [u8; 64])> = Vec::new();
        if let Ok(mut bots) = state.bots.lock() {
            // Track per-room candidate packets with priority (host-synced first, then closest to room anchor)
            // so even with 100-200 bots per city, each room only streams the 32 nearest bots at 20 Hz!
            let mut per_room_pkts: HashMap<u32, Vec<(u8, f32, u32, [u8; 64])>> = HashMap::new();
            for bot in bots.iter_mut() {
                let has_humans = rooms_with_humans.contains(&bot.room_id);
                let live_anchor = anchors
                    .get(&bot.room_id)
                    .copied()
                    .filter(|a| a.updated_at.elapsed() <= Duration::from_secs(12));
                if let Some((prio, pkt)) = bot.tick_broadcast(dt, has_humans, live_anchor, now) {
                    let dist_sq = live_anchor
                        .map(|a| {
                            let dx = bot.x - a.x;
                            let dz = bot.z - a.z;
                            dx * dx + dz * dz
                        })
                        .unwrap_or(0.0);
                    per_room_pkts
                        .entry(bot.room_id)
                        .or_default()
                        .push((prio, dist_sq, bot.player_id, pkt));
                }
            }
            for (_rid, mut list) in per_room_pkts {
                if list.len() > MAX_STREAMED_BOTS_PER_ROOM {
                    list.sort_by(|a, b| {
                        a.0.cmp(&b.0)
                            .then_with(|| a.1.total_cmp(&b.1))
                            .then_with(|| a.2.cmp(&b.2))
                    });
                    list.truncate(MAX_STREAMED_BOTS_PER_ROOM);
                }
                for (_prio, _d2, pid, pkt) in list {
                    packets_to_send.push((pid, pkt));
                }
            }
        }

        for (pid, pkt) in packets_to_send {
            state.broadcast_room_binary(pid, &pkt);
        }
    }
}

fn sanitize_token(raw: &str, fallback: &str, max_len: usize) -> String {
    let cleaned: String = raw
        .trim()
        .chars()
        .filter(|c| !c.is_control())
        .take(max_len)
        .collect();
    if cleaned.is_empty() {
        fallback.to_string()
    } else {
        cleaned
    }
}

fn dispatch_text_command(state: &ServerState, player_id: u32, tag: &str, raw: &str) -> bool {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return true;
    }
    let mut parts = trimmed.splitn(2, char::is_whitespace);
    let cmd = parts.next().unwrap_or("").to_ascii_uppercase();
    let arg = parts.next().unwrap_or("").trim();

    match cmd.as_str() {
        "HELLO" => {
            let nick = sanitize_token(arg, &format!("Player{player_id}"), 24);
            if let Ok(mut players) = state.players.lock() {
                if let Some(p) = players.get_mut(&player_id) {
                    p.nickname = nick.clone();
                }
            }
            state.upsert_player_history(player_id, true);
            let online = state.online_count();
            println!("[{tag}] Player #{player_id} identified as '{nick}' (online={online})");
            state.send_to_player(
                player_id,
                &format!("WELCOME {player_id} {nick} {} {online}", state.udp_port),
            );
            state.broadcast_online_count();
        }
        "USER_ID" => {
            let uid: String = arg
                .trim()
                .chars()
                .filter(|c| c.is_ascii_digit())
                .take(8)
                .collect();
            if !is_valid_user_id(&uid) {
                return true;
            }
            let room_id = if let Ok(mut players) = state.players.lock() {
                if let Some(p) = players.get_mut(&player_id) {
                    p.user_id = uid.clone();
                    p.room_id
                } else {
                    None
                }
            } else {
                None
            };
            state.upsert_player_history(player_id, false);
            if let Some(rid) = room_id {
                state.broadcast_room(rid, Some(player_id), &format!("PEER_UID {player_id} {uid}"));
            }
        }
        "PING" => {
            state.send_to_player(
                player_id,
                &format!("PONG {} {}", state.uptime_ms(), state.online_count()),
            );
        }
        "LIST" => {
            let player_count = state.online_count();
            let room_lines: Vec<String> = state
                .rooms
                .lock()
                .map(|rooms| {
                    rooms
                        .values()
                        .filter(|r| !r.members.is_empty())
                        .map(|r| {
                            format!(
                                "ROOM {} {} {} {}/{}",
                                r.id,
                                r.name,
                                r.city,
                                r.members.len(),
                                r.max_players
                            )
                        })
                        .collect()
                })
                .unwrap_or_default();
            state.send_to_player(
                player_id,
                &format!("LIST_BEGIN players={player_count} rooms={}", room_lines.len()),
            );
            for rline in room_lines {
                state.send_to_player(player_id, &rline);
            }
            state.send_to_player(player_id, "LIST_END");
        }
        "JOIN_CITY" => {
            state.join_city(player_id, arg);
        }
        "VEH_INFO" => {
            let mut tokens = arg.split_whitespace();
            let raw_model = tokens.next().unwrap_or("");
            let model: String = raw_model
                .chars()
                .filter(|c| c.is_ascii_alphanumeric() || *c == '_')
                .take(21)
                .collect();
            if model.is_empty() {
                return true;
            }
            let paint_finish = tokens
                .next()
                .and_then(|v| v.parse::<u8>().ok())
                .unwrap_or(0);
            let paint_color = tokens
                .next()
                .and_then(|v| v.parse::<u8>().ok())
                .unwrap_or(0);
            let rim_id = tokens
                .next()
                .and_then(|v| v.parse::<u16>().ok())
                .unwrap_or(0);
            let custom_b64 = tokens
                .next()
                .map(sanitize_custom_b64)
                .unwrap_or_default();
            let room_id = if let Ok(mut players) = state.players.lock() {
                if let Some(p) = players.get_mut(&player_id) {
                    p.veh_model = model.clone();
                    p.paint_finish = paint_finish;
                    p.paint_color = paint_color;
                    p.rim_id = rim_id;
                    p.veh_custom = custom_b64.clone();
                    p.room_id
                } else {
                    None
                }
            } else {
                None
            };
            if let Some(rid) = room_id {
                state.broadcast_room(
                    rid,
                    Some(player_id),
                    &format_peer_veh(player_id, &model, paint_finish, paint_color, rim_id, &custom_b64),
                );
            }
            state.upsert_player_history(player_id, false);
        }
        "CITY_STATS" => {
            let line = state.city_counts_line();
            state.send_to_player(player_id, &line);
        }
        "BOTS" => {
            let mut tokens = arg.split_whitespace();
            let n = tokens
                .next()
                .and_then(|v| v.parse::<usize>().ok())
                .unwrap_or(1)
                .min(MAX_BOTS_PER_CITY);
            let city_filter = tokens.next().unwrap_or("all");
            let autobot = tokens
                .next()
                .map(|t| t.eq_ignore_ascii_case("autobot") || t == "1" || t.eq_ignore_ascii_case("true"))
                .unwrap_or(false);
            state.spawn_debug_bots(n, city_filter, autobot);
            state.send_to_player(
                player_id,
                &format!("BOTS_SET {n} {city_filter} {}", if autobot { "autobot" } else { "static" }),
            );
        }
        "CREATE" => {
            state.leave_room(player_id);
            let mut tokens = arg.split_whitespace();
            let name = sanitize_token(tokens.next().unwrap_or("Lobby"), "Lobby", 32);
            let city = sanitize_token(tokens.next().unwrap_or("SanDiego"), "SanDiego", 24);
            let max_players = tokens
                .next()
                .and_then(|v| v.parse::<usize>().ok())
                .map(|n| n.clamp(2, MAX_ROOM_PLAYERS))
                .unwrap_or(MAX_ROOM_PLAYERS);

            let room_id = state.next_room_id.fetch_add(1, Ordering::Relaxed);
            if let Ok(mut rooms) = state.rooms.lock() {
                rooms.insert(
                    room_id,
                    Room {
                        id: room_id,
                        name: name.clone(),
                        city: city.clone(),
                        persistent_city: false,
                        host_id: player_id,
                        max_players,
                        members: vec![player_id],
                    },
                );
            }
            if let Ok(mut players) = state.players.lock() {
                if let Some(p) = players.get_mut(&player_id) {
                    p.room_id = Some(room_id);
                }
            }
            println!(
                "[ROOM #{room_id}] Created '{name}' (city={city}, max={max_players}) by Player #{player_id}"
            );
            state.send_to_player(
                player_id,
                &format!("ROOM_CREATED {room_id} {name} {city} {max_players}"),
            );
        }
        "JOIN" => {
            let target_id = match arg.parse::<u32>() {
                Ok(id) => id,
                Err(_) => {
                    state.send_to_player(player_id, "ERR invalid_room_id");
                    return true;
                }
            };
            state.leave_room(player_id);
            let join_result = {
                let mut rooms = match state.rooms.lock() {
                    Ok(r) => r,
                    Err(_) => return true,
                };
                match rooms.get_mut(&target_id) {
                    Some(room) if room.members.len() < room.max_players => {
                        if !room.members.contains(&player_id) {
                            room.members.push(player_id);
                        }
                        Ok((room.name.clone(), room.city.clone(), room.members.len()))
                    }
                    Some(_) => Err("room_full"),
                    None => Err("room_not_found"),
                }
            };
            match join_result {
                Ok((name, city, count)) => {
                    let nick = {
                        let mut players = match state.players.lock() {
                            Ok(p) => p,
                            Err(_) => return true,
                        };
                        if let Some(p) = players.get_mut(&player_id) {
                            p.room_id = Some(target_id);
                            p.nickname.clone()
                        } else {
                            format!("Player{player_id}")
                        }
                    };
                    println!(
                        "[ROOM #{target_id}] Player #{player_id} ({nick}) joined ({count} players)"
                    );
                    state.send_to_player(
                        player_id,
                        &format!("ROOM_JOINED {target_id} {name} {city} {count}"),
                    );
                    state.broadcast_room(
                        target_id,
                        Some(player_id),
                        &format!("PLAYER_JOINED {player_id} {nick}"),
                    );
                }
                Err(reason) => {
                    state.send_to_player(player_id, &format!("ERR {reason}"));
                }
            }
        }
        "LEAVE" => {
            if let Some(rid) = state.leave_room(player_id) {
                state.send_to_player(player_id, &format!("ROOM_LEFT {rid}"));
            } else {
                state.send_to_player(player_id, "ERR not_in_room");
            }
        }
        "CHAT" => {
            let msg = sanitize_token(arg, "", 160);
            if msg.is_empty() {
                return true;
            }
            let (nick, room_id) = state
                .players
                .lock()
                .ok()
                .and_then(|p| p.get(&player_id).map(|pl| (pl.nickname.clone(), pl.room_id)))
                .unwrap_or_else(|| (format!("Player{player_id}"), None));
            let out = format!("CHAT {player_id} {nick} {msg}");
            if let Some(rid) = room_id {
                state.broadcast_room(rid, None, &out);
            } else {
                state.broadcast_all(None, &out);
            }
        }
        "STATE" => {
            let room_id = state
                .players
                .lock()
                .ok()
                .and_then(|p| p.get(&player_id).and_then(|pl| pl.room_id));
            let out = format!("STATE {player_id} {arg}");
            if let Some(rid) = room_id {
                state.broadcast_room(rid, Some(player_id), &out);
            } else {
                state.broadcast_all(Some(player_id), &out);
            }
        }
        "QUIT" => {
            state.send_to_player(player_id, "BYE");
            return false;
        }
        _ => {
            state.send_to_player(player_id, &format!("ERR unknown_command {cmd}"));
        }
    }
    true
}

fn handle_client(stream: TcpStream, addr: SocketAddr, state: Arc<ServerState>) {
    let _ = stream.set_nodelay(true);
    let _ = stream.set_read_timeout(Some(Duration::from_secs(60)));

    let mut writer = match stream.try_clone() {
        Ok(s) => s,
        Err(e) => {
            eprintln!("[NET] Failed to clone stream for {addr}: {e}");
            return;
        }
    };

    let mut reader = BufReader::new(stream);
    let mut first_line = String::new();
    match reader.read_line(&mut first_line) {
        Ok(0) | Err(_) => return,
        Ok(_) => {}
    }

    let is_http_req = (first_line.starts_with("GET ")
        || first_line.starts_with("HEAD ")
        || first_line.starts_with("OPTIONS "))
        && first_line.contains("HTTP/");
    let transport = if is_http_req {
        let mut ws_key = String::new();
        let mut is_ws_upgrade = false;
        let mut cf_connecting_ip: Option<String> = None;
        let mut x_real_ip: Option<String> = None;
        let mut x_forwarded_for: Option<String> = None;
        let mut hdr_line = String::new();
        loop {
            hdr_line.clear();
            match reader.read_line(&mut hdr_line) {
                Ok(0) | Err(_) => return,
                Ok(_) => {
                    let h = hdr_line.trim();
                    if h.is_empty() {
                        break;
                    }
                    if let Some((k, v)) = h.split_once(':') {
                        let key_low = k.trim().to_ascii_lowercase();
                        let val = v.trim();
                        if key_low == "sec-websocket-key" {
                            ws_key = val.to_string();
                        } else if key_low == "upgrade" && val.eq_ignore_ascii_case("websocket") {
                            is_ws_upgrade = true;
                        } else if key_low == "cf-connecting-ip" {
                            cf_connecting_ip = Some(val.to_string());
                        } else if key_low == "x-real-ip" {
                            x_real_ip = Some(val.to_string());
                        } else if key_low == "x-forwarded-for" {
                            x_forwarded_for = Some(val.to_string());
                        }
                    }
                }
            }
        }

        if !is_ws_upgrade || ws_key.is_empty() {
            let mut req_parts = first_line.split_whitespace();
            let method = req_parts.next().unwrap_or("GET");
            let target = req_parts.next().unwrap_or("/");
            let (raw_path, raw_query) = match target.split_once('?') {
                Some((p, q)) => (p, Some(q)),
                None => (target, None),
            };
            let path = if raw_path.len() > 1 {
                raw_path.trim_end_matches('/')
            } else {
                raw_path
            };

            let client_ip = extract_http_client_ip(
                addr.ip(),
                cf_connecting_ip.as_deref(),
                x_real_ip.as_deref(),
                x_forwarded_for.as_deref(),
            );
            let rl = state.check_http_rate_limit(client_ip);
            let rate_headers = format!(
                "X-RateLimit-Limit: {}\r\nX-RateLimit-Remaining: {}\r\nX-RateLimit-Reset: {}\r\n",
                rl.limit, rl.remaining, rl.reset_secs
            );
            if !rl.allowed {
                let body = format!(
                    "{{\"error\":\"rate_limit_exceeded\",\"limit\":{},\"window_seconds\":{},\"retry_after\":{}}}\n",
                    rl.limit, HTTP_RATE_LIMIT_WINDOW_SECS, rl.retry_after_secs
                );
                let resp_head = format!(
                    "HTTP/1.1 429 Too Many Requests\r\nContent-Type: application/json; charset=utf-8\r\nRetry-After: {}\r\n{}Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                    rl.retry_after_secs,
                    rate_headers,
                    body.len()
                );
                let _ = writer.write_all(resp_head.as_bytes());
                if !method.eq_ignore_ascii_case("HEAD") {
                    let _ = writer.write_all(body.as_bytes());
                }
                return;
            }

            if method.eq_ignore_ascii_case("OPTIONS") {
                let resp = format!(
                    "HTTP/1.1 204 No Content\r\n{rate_headers}Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, HEAD, OPTIONS\r\nAccess-Control-Allow-Headers: Content-Type\r\nConnection: close\r\n\r\n"
                );
                let _ = writer.write_all(resp.as_bytes());
                return;
            }

            if path == "/player/diagnostic" {
                let mut id_param: Option<String> = None;
                if let Some(qs) = raw_query {
                    for pair in qs.split('&') {
                        if let Some((k, v)) = pair.split_once('=') {
                            if k.eq_ignore_ascii_case("id") {
                                id_param = Some(v.to_string());
                                break;
                            }
                        }
                    }
                }
                match build_http_player_diagnostic_zip(id_param.as_deref()) {
                    Ok((zip_name, zip_bytes)) => {
                        let resp_head = format!(
                            "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Disposition: attachment; filename=\"{zip_name}\"\r\n{rate_headers}Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                            zip_bytes.len()
                        );
                        let _ = writer.write_all(resp_head.as_bytes());
                        if !method.eq_ignore_ascii_case("HEAD") {
                            let _ = writer.write_all(&zip_bytes);
                        }
                        return;
                    }
                    Err((status_code, body)) => {
                        let status_text = match status_code {
                            400 => "400 Bad Request",
                            404 => "404 Not Found",
                            _ => "500 Internal Server Error",
                        };
                        let resp_head = format!(
                            "HTTP/1.1 {status_text}\r\nContent-Type: application/json; charset=utf-8\r\n{rate_headers}Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                            body.len()
                        );
                        let _ = writer.write_all(resp_head.as_bytes());
                        if !method.eq_ignore_ascii_case("HEAD") {
                            let _ = writer.write_all(body.as_bytes());
                        }
                        return;
                    }
                }
            }

            if path == "/download_log" {
                let mut type_param: Option<String> = None;
                let mut filter_param: Option<String> = None;
                let mut commit_param: Option<String> = None;
                if let Some(qs) = raw_query {
                    for pair in qs.split('&') {
                        if let Some((k, v)) = pair.split_once('=') {
                            if k.eq_ignore_ascii_case("type") {
                                match &mut type_param {
                                    Some(existing) => {
                                        existing.push(',');
                                        existing.push_str(v);
                                    }
                                    None => type_param = Some(v.to_string()),
                                }
                            } else if k.eq_ignore_ascii_case("filter") {
                                match &mut filter_param {
                                    Some(existing) => {
                                        existing.push(',');
                                        existing.push_str(v);
                                    }
                                    None => filter_param = Some(v.to_string()),
                                }
                            } else if k.eq_ignore_ascii_case("c")
                                || k.eq_ignore_ascii_case("commit")
                                || k.eq_ignore_ascii_case("b")
                            {
                                match &mut commit_param {
                                    Some(existing) => {
                                        existing.push(',');
                                        existing.push_str(v);
                                    }
                                    None => commit_param = Some(v.to_string()),
                                }
                            }
                        }
                    }
                }
                match build_http_all_diagnostics_zip(
                    type_param.as_deref(),
                    filter_param.as_deref(),
                    commit_param.as_deref(),
                ) {
                    Ok((zip_name, zip_bytes)) => {
                        let resp_head = format!(
                            "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Disposition: attachment; filename=\"{zip_name}\"\r\n{rate_headers}Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                            zip_bytes.len()
                        );
                        let _ = writer.write_all(resp_head.as_bytes());
                        if !method.eq_ignore_ascii_case("HEAD") {
                            let _ = writer.write_all(&zip_bytes);
                        }
                        return;
                    }
                    Err((status_code, body)) => {
                        let status_text = match status_code {
                            400 => "400 Bad Request",
                            404 => "404 Not Found",
                            _ => "500 Internal Server Error",
                        };
                        let resp_head = format!(
                            "HTTP/1.1 {status_text}\r\nContent-Type: application/json; charset=utf-8\r\n{rate_headers}Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                            body.len()
                        );
                        let _ = writer.write_all(resp_head.as_bytes());
                        if !method.eq_ignore_ascii_case("HEAD") {
                            let _ = writer.write_all(body.as_bytes());
                        }
                        return;
                    }
                }
            }

            let (status_code, body) = match path {
                "/" | "/status" | "/info" => (200u16, state.build_http_server_info_json()),
                "/players" => {
                    let mut id_param: Option<String> = None;
                    if let Some(qs) = raw_query {
                        for pair in qs.split('&') {
                            if let Some((k, v)) = pair.split_once('=') {
                                if k.eq_ignore_ascii_case("id") {
                                    id_param = Some(v.to_string());
                                    break;
                                }
                            }
                        }
                    }
                    state.build_http_players_json(id_param.as_deref())
                }
                _ => (404u16, "{\"error\":\"not_found\"}\n".to_string()),
            };
            let status_text = match status_code {
                200 => "200 OK",
                400 => "400 Bad Request",
                404 => "404 Not Found",
                _ => "200 OK",
            };
            let resp_head = format!(
                "HTTP/1.1 {status_text}\r\nContent-Type: application/json; charset=utf-8\r\n{rate_headers}Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                body.len()
            );
            let _ = writer.write_all(resp_head.as_bytes());
            if !method.eq_ignore_ascii_case("HEAD") {
                let _ = writer.write_all(body.as_bytes());
            }
            return;
        }

        let accept = ws_accept_key(&ws_key);
        let resp = format!(
            "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: {accept}\r\n\r\n"
        );
        if writer.write_all(resp.as_bytes()).is_err() {
            return;
        }
        Transport::WebSocket
    } else {
        Transport::RawTcp
    };

    let player_id = state.next_player_id.fetch_add(1, Ordering::Relaxed);
    {
        if let Ok(mut players) = state.players.lock() {
            players.insert(
                player_id,
                Player {
                    id: player_id,
                    nickname: format!("Player{player_id}"),
                    user_id: String::new(),
                    addr,
                    udp_addr: None,
                    room_id: None,
                    transport,
                    writer: Some(writer),
                    veh_model: String::new(),
                    paint_finish: 0,
                    paint_color: 0,
                    rim_id: 0,
                    veh_custom: String::new(),
                    pos: [0.0; 3],
                    has_pos: false,
                    last_visual_flags: 0,
                    connected_at: Instant::now(),
                    top_speed_kmh: 0.0,
                    last_speed_kmh: 0.0,
                    packets_sent: 0,
                },
            );
        }
    }

    let tag = match transport {
        Transport::WebSocket => "WS",
        Transport::RawTcp => "TCP",
        Transport::Bot => "BOT",
    };
    println!(
        "[{tag}] Connection #{player_id} from {addr} (online={})",
        state.online_count()
    );
    state.send_to_player(
        player_id,
        &format!(
            "SERVER_READY mc3dr-server 0.2.0 udp={} online={}",
            state.udp_port,
            state.online_count()
        ),
    );

    match transport {
        Transport::RawTcp => {
            if dispatch_text_command(&state, player_id, tag, &first_line) {
                let mut line = String::new();
                loop {
                    line.clear();
                    match reader.read_line(&mut line) {
                        Ok(0) | Err(_) => break,
                        Ok(_) => {
                            if !dispatch_text_command(&state, player_id, tag, &line) {
                                break;
                            }
                        }
                    }
                }
            }
        }
        Transport::WebSocket => {
            loop {
                match read_ws_frame(&mut reader) {
                    Ok(WsFrame::Text(msg)) => {
                        if !dispatch_text_command(&state, player_id, tag, &msg) {
                            break;
                        }
                    }
                    Ok(WsFrame::Binary(data)) => {
                        state.broadcast_room_binary(player_id, &data);
                    }
                    Ok(WsFrame::Ping(data)) => {
                        state.send_ws_pong(player_id, &data);
                    }
                    Ok(WsFrame::Pong) => {}
                    Ok(WsFrame::Close) | Err(_) => break,
                }
            }
        }
        Transport::Bot => {}
    }

    state.remove_player(player_id);
}

fn run_udp_relay(bind_addr: String, state: Arc<ServerState>) {
    let socket = match UdpSocket::bind(&bind_addr) {
        Ok(s) => s,
        Err(e) => {
            eprintln!("[UDP] Failed to bind {bind_addr}: {e}");
            return;
        }
    };
    println!("[UDP] Relay listening on {bind_addr}");

    let mut buf = [0u8; 2048];
    loop {
        let (len, src) = match socket.recv_from(&mut buf) {
            Ok(v) => v,
            Err(_) => continue,
        };

        if len >= 4 && &buf[..4] == b"PING" {
            let _ = socket.send_to(b"PONG", src);
            continue;
        }

        if len < 12 || &buf[..4] != UDP_MAGIC {
            continue;
        }
        let room_id = u32::from_le_bytes([buf[4], buf[5], buf[6], buf[7]]);
        let player_id = u32::from_le_bytes([buf[8], buf[9], buf[10], buf[11]]);

        let targets: Vec<SocketAddr> = {
            if let Ok(mut players) = state.players.lock() {
                if let Some(p) = players.get_mut(&player_id) {
                    p.udp_addr = Some(src);
                }
            }

            let member_ids: Vec<u32> = if room_id != 0 {
                state
                    .rooms
                    .lock()
                    .ok()
                    .and_then(|rooms| rooms.get(&room_id).map(|r| r.members.clone()))
                    .unwrap_or_default()
            } else {
                state
                    .players
                    .lock()
                    .ok()
                    .map(|p| p.keys().copied().collect())
                    .unwrap_or_default()
            };

            state
                .players
                .lock()
                .ok()
                .map(|players| {
                    member_ids
                        .into_iter()
                        .filter(|&id| id != player_id)
                        .filter_map(|id| players.get(&id).and_then(|p| p.udp_addr))
                        .collect()
                })
                .unwrap_or_default()
        };

        for dst in targets {
            let _ = socket.send_to(&buf[..len], dst);
        }
    }
}

fn main() {
    let cfg = Config::from_args();
    let listen_addr = format!("{}:{}", cfg.host, cfg.port);
    let udp_addr = format!("{}:{}", cfg.host, cfg.udp_port);

    let listener = match TcpListener::bind(&listen_addr) {
        Ok(l) => l,
        Err(e) => {
            eprintln!("[ERR] Failed to bind {listen_addr}: {e}");
            std::process::exit(1);
        }
    };

    let state = Arc::new(ServerState::new(cfg.udp_port));

    let bot_mode = if cfg.autobot { "autobot (AI moving)" } else { "static (parked)" };
    println!("================================================");
    println!("  MC3D Remix Online Server (Rust Beta v0.3.0)");
    println!("  WebSocket / TCP : ws://{listen_addr}");
    println!("  UDP Relay       : {udp_addr}");
    println!("  Debug Bots      : {} per city | mode={bot_mode} | city={}", cfg.bots_per_city, cfg.bot_city);
    println!("================================================");

    if cfg.bots_per_city > 0 {
        state.spawn_debug_bots(cfg.bots_per_city, &cfg.bot_city, cfg.autobot);
    }

    {
        let bot_state = Arc::clone(&state);
        thread::spawn(move || run_bot_simulator(bot_state));
    }

    {
        let udp_state = Arc::clone(&state);
        thread::spawn(move || run_udp_relay(udp_addr, udp_state));
    }

    for incoming in listener.incoming() {
        match incoming {
            Ok(stream) => {
                let addr = stream
                    .peer_addr()
                    .unwrap_or_else(|_| SocketAddr::from(([0, 0, 0, 0], 0)));
                let client_state = Arc::clone(&state);
                thread::spawn(move || handle_client(stream, addr, client_state));
            }
            Err(e) => {
                eprintln!("[NET] Accept error: {e}");
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crc32_ieee_matches_standard_vector() {
        assert_eq!(crc32_ieee(b"123456789"), 0xCBF4_3926);
        assert_eq!(crc32_ieee(b""), 0x0000_0000);
    }

    #[test]
    fn zip_archive_contains_valid_headers_and_entries() {
        let entries = vec![
            ("mininxd@12345678/log.txt".to_string(), b"hello world\n".to_vec()),
            ("mininxd@12345678/network_log.txt".to_string(), b"connected ok\n".to_vec()),
        ];
        let zip = build_zip_archive(&entries);
        assert_eq!(&zip[0..4], b"PK\x03\x04");
        let eocd = zip.len() - 22;
        assert_eq!(&zip[eocd..eocd + 4], b"PK\x05\x06");
        assert_eq!(u16::from_le_bytes([zip[eocd + 10], zip[eocd + 11]]), 2);
    }

    #[test]
    fn spatial_interest_management_filters_far_peers_and_keeps_fx_edges() {
        let now = Instant::now();
        // Near peers (< 420m) always forward immediately
        let (allow, far) = should_forward_spatial(Some([0.0, 0.0, 0.0]), Some([100.0, 0.0, 50.0]), false, Some(now), now);
        assert!(allow && !far);

        // Far peers (> 420m) throttle inside 500ms window
        let (allow_first, far_first) = should_forward_spatial(Some([0.0, 0.0, 0.0]), Some([900.0, 0.0, 0.0]), false, None, now);
        assert!(allow_first && far_first);
        let (allow_mid, far_mid) = should_forward_spatial(
            Some([0.0, 0.0, 0.0]),
            Some([900.0, 0.0, 0.0]),
            false,
            Some(now),
            now + Duration::from_millis(120),
        );
        assert!(!allow_mid && far_mid);
        let (allow_after, far_after) = should_forward_spatial(
            Some([0.0, 0.0, 0.0]),
            Some([900.0, 0.0, 0.0]),
            false,
            Some(now),
            now + Duration::from_millis(550),
        );
        assert!(allow_after && far_after);

        // Discrete FX edge (e.g., Ghost Mode / siren / horn) bypasses far throttle immediately
        let (allow_fx, _) = should_forward_spatial(
            Some([0.0, 0.0, 0.0]),
            Some([900.0, 0.0, 0.0]),
            true,
            Some(now),
            now + Duration::from_millis(20),
        );
        assert!(allow_fx);
    }

    #[test]
    fn peer_veh_preserves_optional_custom_blob() {
        assert_eq!(
            format_peer_veh(7, "vp_is300_04", 2, 11, 45, ""),
            "PEER_VEH 7 vp_is300_04 2 11 45"
        );
        let clean = sanitize_custom_b64("QUJD+/01=!\n ");
        assert_eq!(clean, "QUJD+/01=");
        assert_eq!(
            format_peer_veh(7, "vp_is300_04", 2, 11, 45, &clean),
            "PEER_VEH 7 vp_is300_04 2 11 45 QUJD+/01="
        );
    }

    #[test]
    fn autobot_flag_defaults_bots_when_count_omitted_and_moves_ai() {
        let standalone = Config::from_args_with_env(
            &["mc3dr-server".into(), "--autobot".into()],
            None, None, None, None, None, None,
        );
        assert!(standalone.autobot);
        assert_eq!(standalone.bots_per_city, DEFAULT_AUTOBOTS_PER_CITY);

        let zero_override = Config::from_args_with_env(
            &["mc3dr-server".into(), "--bot".into(), "0".into(), "--autobot".into()],
            None, None, None, None, None, None,
        );
        assert!(zero_override.autobot);
        assert_eq!(zero_override.bots_per_city, 0);

        let mut bot = BotInfo {
            player_id: 42,
            room_id: 1,
            city_id: 0,
            local_slot: 0,
            min_x: -750.0,
            max_x: 750.0,
            min_z: -750.0,
            max_z: 750.0,
            x: 0.0,
            y: 2.0,
            z: 0.0,
            yaw: 0.0,
            speed: 20.0,
            cruise_speed: 24.0,
            wp_x: 150.0,
            wp_z: 150.0,
            autobot: true,
            rng: Rng::from_seed(12345),
            seeded_near_player: true,
            mat34: [-1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 2.0, 0.0],
            has_real_mat: false,
            last_client_sync: None,
            last_moving_sync: None,
        };
        let t0 = Instant::now();
        // Stalled client BOTS packets at 0 speed must suppress duplicate broadcasts while recent,
        // then automatically recover back to server road-grid AI once stalled > 2.5s.
        bot.sync_from_client(bot.mat34, 0.0, t0);
        assert!(bot.tick_broadcast(0.05, true, None, t0 + Duration::from_millis(100)).is_none());
        let recovered = bot.tick_broadcast(0.05, true, None, t0 + Duration::from_secs(3));
        assert!(recovered.is_some());
        assert!(!bot.has_real_mat);
        assert!(bot.speed >= 4.0);
        assert!(bot.x != 0.0 || bot.z != 0.0);
    }

    #[test]
    fn http_rate_limiter_enforces_30_req_per_minute_per_ip() {
        let t0 = Instant::now();
        let mut limiter = HttpRateLimiter::new(
            HTTP_RATE_LIMIT_MAX_REQUESTS,
            Duration::from_secs(HTTP_RATE_LIMIT_WINDOW_SECS),
            16,
            t0,
        );
        let ip_a: IpAddr = "203.0.113.10".parse().unwrap();
        let ip_b: IpAddr = "203.0.113.11".parse().unwrap();

        for i in 0..HTTP_RATE_LIMIT_MAX_REQUESTS {
            let d = limiter.check_at(ip_a, t0 + Duration::from_millis(i as u64 * 100));
            assert!(d.allowed);
            assert_eq!(d.limit, 30);
            assert_eq!(d.remaining, HTTP_RATE_LIMIT_MAX_REQUESTS - 1 - i);
        }

        // 31st request within 60s from the same IP is rejected with 429 retry_after
        let blocked = limiter.check_at(ip_a, t0 + Duration::from_secs(5));
        assert!(!blocked.allowed);
        assert_eq!(blocked.remaining, 0);
        assert!(blocked.retry_after_secs >= 1 && blocked.retry_after_secs <= 60);

        // Separate client IP keeps its own independent 30 req/min quota
        let other = limiter.check_at(ip_b, t0 + Duration::from_secs(5));
        assert!(other.allowed);
        assert_eq!(other.remaining, 29);

        // Once the oldest timestamp expires at 60s, exactly 1 slot opens (the newer 29 remain active)
        let one_slot = limiter.check_at(ip_a, t0 + Duration::from_secs(60));
        assert!(one_slot.allowed);
        assert_eq!(one_slot.remaining, 0);
        assert!(!limiter.check_at(ip_a, t0 + Duration::from_secs(60)).allowed);

        // Once the full window past the initial burst (2.9s + 60s) elapses, only one_slot (at 60s) remains active
        let recovered = limiter.check_at(ip_a, t0 + Duration::from_secs(63));
        assert!(recovered.allowed);
        assert_eq!(recovered.remaining, 28);

        // Once 60s passes past all previous requests, a fresh request starts at full quota (29 remaining)
        let fresh = limiter.check_at(ip_a, t0 + Duration::from_secs(124));
        assert!(fresh.allowed);
        assert_eq!(fresh.remaining, 29);

        // Loopback proxies honor forwarded headers, while direct public peers cannot spoof them
        let loopback: IpAddr = "127.0.0.1".parse().unwrap();
        assert_eq!(
            extract_http_client_ip(loopback, Some("198.51.100.7"), None, Some("1.1.1.1")),
            "198.51.100.7".parse::<IpAddr>().unwrap()
        );
        assert_eq!(
            extract_http_client_ip(ip_a, Some("198.51.100.7"), None, Some("1.1.1.1")),
            ip_a
        );
    }

    #[test]
    fn download_log_filters_and_zips_all_players() {
        let tmp = std::env::temp_dir().join(format!(
            "mc3dr_diag_test_{}",
            std::process::id()
        ));
        let _ = std::fs::remove_dir_all(&tmp);
        let p1 = tmp.join("alice@11111111");
        let p2 = tmp.join("bob@22222222");
        std::fs::create_dir_all(&p1).unwrap();
        std::fs::create_dir_all(&p2).unwrap();
        std::fs::write(
            p1.join("object_logs.txt"),
            "[  1.0] [INFO ] normal\n[  2.0] [WARN ] [AUDIO_SUMMARY] underrun=1\n[  3.0] [ERROR] fatal\n",
        )
        .unwrap();
        std::fs::write(p1.join("crash_log.txt"), "Signal: 6\n[ERROR] guest trap\n").unwrap();
        std::fs::write(p1.join("log.txt"), "[  1.0] [WARN ] app warning\n").unwrap();
        std::fs::write(p1.join("network_log.txt"), "[  1.0] [ERROR] ws closed\n").unwrap();
        std::fs::write(p2.join("object_logs.txt"), "[  1.0] [INFO ] all good\n").unwrap();

        // Filtered by type=crash,object,app + filter=warn,error (excludes network_log.txt and bob's info-only log)
        let (fname, zip) = build_http_all_diagnostics_zip_from_dir(
            &tmp,
            Some("crash,object,app"),
            Some("warn,error"),
            None,
        )
        .unwrap();
        assert_eq!(fname, "all-player-logs-crash_object_app-warn_error.zip");
        assert_eq!(&zip[0..4], b"PK\x03\x04");
        let eocd = zip.len() - 22;
        assert_eq!(u16::from_le_bytes([zip[eocd + 10], zip[eocd + 11]]), 3);
        let zip_text = String::from_utf8_lossy(&zip);
        assert!(zip_text.contains("[WARN ] [AUDIO_SUMMARY]"));
        assert!(zip_text.contains("[ERROR] guest trap"));
        assert!(zip_text.contains("[WARN ] app warning"));
        assert!(!zip_text.contains("network_log.txt"));
        assert!(!zip_text.contains("[INFO ] normal"));
        assert!(!zip_text.contains("bob@22222222"));

        // Filtered by type=crash only (unfiltered lines)
        let (crash_name, crash_zip) =
            build_http_all_diagnostics_zip_from_dir(&tmp, Some("crash"), None, None).unwrap();
        assert_eq!(crash_name, "all-player-logs-crash.zip");
        let crash_eocd = crash_zip.len() - 22;
        assert_eq!(u16::from_le_bytes([crash_zip[crash_eocd + 10], crash_zip[crash_eocd + 11]]), 1);
        assert!(String::from_utf8_lossy(&crash_zip).contains("Signal: 6"));

        // Unfiltered download includes all 5 files across both players
        let (all_name, all_zip) =
            build_http_all_diagnostics_zip_from_dir(&tmp, None, None, None).unwrap();
        assert_eq!(all_name, "all-player-logs.zip");
        let all_eocd = all_zip.len() - 22;
        assert_eq!(u16::from_le_bytes([all_zip[all_eocd + 10], all_zip[all_eocd + 11]]), 5);

        // Invalid filter / type / branch returns 400
        let err = build_http_all_diagnostics_zip_from_dir(&tmp, None, Some("warn;rm -rf"), None).unwrap_err();
        assert_eq!(err.0, 400);
        let err2 = build_http_all_diagnostics_zip_from_dir(&tmp, Some("../etc"), None, None).unwrap_err();
        assert_eq!(err2.0, 400);
        let err3 = build_http_all_diagnostics_zip_from_dir(&tmp, None, None, Some("9ec3167;id")).unwrap_err();
        assert_eq!(err3.0, 400);

        let _ = std::fs::remove_dir_all(&tmp);
    }

    #[test]
    fn download_log_commit_query_filters_by_app_logs_build_commit() {
        let tmp = std::env::temp_dir().join(format!(
            "mc3dr_diag_commit_test_{}",
            std::process::id()
        ));
        let _ = std::fs::remove_dir_all(&tmp);
        let p1 = tmp.join("alice@11111111");
        let p2 = tmp.join("bob@22222222");
        let p3 = tmp.join("charlie@33333333");
        std::fs::create_dir_all(&p1).unwrap();
        std::fs::create_dir_all(&p2).unwrap();
        std::fs::create_dir_all(&p3).unwrap();

        std::fs::write(
            p1.join("app_logs.txt"),
            "Session Started: 2026-12-09 16:00:00 UTC\nBuild Commit:    9ec3167\n[    1.000] [warn  ] [t0001] alice warn\n",
        )
        .unwrap();
        std::fs::write(
            p1.join("object_logs.txt"),
            "[    2.000] [WARN  ] [OBJ3D] alice obj warn\n",
        )
        .unwrap();
        std::fs::write(
            p2.join("app_logs.txt"),
            "Session Started: 2026-12-09 16:00:00 UTC\nBuild Commit:    ede9d85\n[    1.000] [warn  ] [t0002] bob warn\n",
        )
        .unwrap();
        std::fs::write(
            p3.join("crash_log.txt"),
            "Build Commit: 9ec3167-dirty\n[    3.000] [error ] [t0003] charlie crash\n",
        )
        .unwrap();

        // ?c=9ec3167 includes alice (exact match via app_logs.txt) + charlie (prefix match via crash_log.txt), excludes bob
        let (fname, zip) = build_http_all_diagnostics_zip_from_dir(
            &tmp,
            None,
            Some("warn,error"),
            Some("9ec3167"),
        )
        .unwrap();
        assert_eq!(fname, "all-player-logs-warn_error-c_9ec3167.zip");
        let eocd = zip.len() - 22;
        assert_eq!(u16::from_le_bytes([zip[eocd + 10], zip[eocd + 11]]), 3);
        let zip_text = String::from_utf8_lossy(&zip);
        assert!(zip_text.contains("alice@11111111/app_logs.txt"));
        assert!(zip_text.contains("alice@11111111/object_logs.txt"));
        assert!(zip_text.contains("charlie@33333333/crash_log.txt"));
        assert!(!zip_text.contains("bob@22222222"));

        // Non-matching branch returns 404
        let not_found = build_http_all_diagnostics_zip_from_dir(&tmp, None, None, Some("deadbeef"))
            .unwrap_err();
        assert_eq!(not_found.0, 404);

        let _ = std::fs::remove_dir_all(&tmp);
    }

    #[test]
    fn download_log_level_filter_matches_only_exact_severity_tags() {
        let object_log = concat!(
            "=== MC3D-Remix Android 3D Object Log ===\n",
            "# Levels: [INFO  ] asset/summary  [OK    ] clean draw  [WARN  ] minor  [ERROR ] broken draw  [DANGER] critical\n",
            "# Sections: [OBJ3D] [AUDIO_WARN] [ONLINE_WARN] [SUMMARY]\n",
            "# Filter examples: grep '\\[WARN'\n",
            "[   10.000] [INFO  ] [SUMMARY] swap=100 draws=500 ok=490(+10) warn=0(+0) error=0(+0) danger=0(+0)\n",
            "[   11.000] [OK    ] [OBJ3D] mesh=car warn=0\n",
            "[   12.000] [WARN  ] [AUDIO_WARN] underrun=1\n",
            "[   13.000] [ERROR ] [OBJ3D] unbound_tex=1 warn=0\n",
        );
        let app_log = concat!(
            "[   10.000] [info  ] [t04a1] audio: warning threshold = 10\n",
            "[   11.000] [info  ] [t04a1] [OK] touch: loaded font\n",
            "[   12.000] [report] [t04a1] [OK] vulkan: RAM 8192 MB\n",
            "[   13.000] [warn  ] [t04a1] audio(oboe): stream closed\n",
            "[   14.000] [report] [t04a1] [WARN] vulkan: low-memory trim\n",
            "[   15.000] [error ] [t04a1] vulkan: device lost\n",
        );

        let warn_filters = parse_csv_query_tokens(Some("warn"), "invalid_filter").unwrap();
        let obj_filtered = String::from_utf8(filter_diagnostic_log_bytes(
            object_log.as_bytes(),
            &warn_filters,
        ))
        .unwrap();
        assert_eq!(obj_filtered, "[   12.000] [WARN  ] [AUDIO_WARN] underrun=1\n");

        let app_filtered = String::from_utf8(filter_diagnostic_log_bytes(
            app_log.as_bytes(),
            &warn_filters,
        ))
        .unwrap();
        assert_eq!(
            app_filtered,
            concat!(
                "[   13.000] [warn  ] [t04a1] audio(oboe): stream closed\n",
                "[   14.000] [report] [t04a1] [WARN] vulkan: low-memory trim\n",
            )
        );

        // Bracketed level token with padding spaces (`[warn ]`) works identically
        let bracketed = parse_csv_query_tokens(Some("%5Bwarn%20%5D"), "invalid_filter").unwrap();
        let obj_filtered_bracketed = String::from_utf8(filter_diagnostic_log_bytes(
            object_log.as_bytes(),
            &bracketed,
        ))
        .unwrap();
        assert_eq!(obj_filtered_bracketed, obj_filtered);

        // Non-level section filter skips `#` header comment lines
        let section_filters =
            parse_csv_query_tokens(Some("audio_warn"), "invalid_filter").unwrap();
        let section_filtered = String::from_utf8(filter_diagnostic_log_bytes(
            object_log.as_bytes(),
            &section_filters,
        ))
        .unwrap();
        assert_eq!(
            section_filtered,
            "[   12.000] [WARN  ] [AUDIO_WARN] underrun=1\n"
        );
    }
}
