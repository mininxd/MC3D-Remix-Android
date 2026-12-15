use std::env;
use std::time::{SystemTime, UNIX_EPOCH};

pub(crate) const DEFAULT_HOST: &str = "0.0.0.0";
pub(crate) const DEFAULT_PORT: u16 = 7777;
pub(crate) const DEFAULT_BOTS_PER_CITY: usize = 0;
pub(crate) const DEFAULT_AUTOBOTS_PER_CITY: usize = 5;
pub(crate) const MAX_BOTS_PER_CITY: usize = 200;
pub(crate) const MAX_STREAMED_BOTS_PER_ROOM: usize = 32;
pub(crate) const MAX_ROOM_PLAYERS: usize = 256;
pub(crate) const UDP_MAGIC: &[u8; 4] = b"MC3D";
pub(crate) const COMPACT_POSE_MAGIC: &[u8; 4] = b"MC3Q";
pub(crate) const UDP_RELAY_MAGIC: &[u8; 4] = b"MC3U";
pub(crate) const UDP_HELLO_MAGIC: &[u8; 4] = b"MC3H";
pub(crate) const UDP_ACK_MAGIC: &[u8; 4] = b"MC3A";
pub(crate) const BOTS_MAGIC: &[u8; 4] = b"BOTS";
pub(crate) const DIAG_MAGIC: &[u8; 4] = b"DIAG";
pub(crate) const MAX_DIAG_FILE_BYTES: u64 = 8 * 1024 * 1024;
pub(crate) const WS_GUID: &str = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
pub(crate) const MAX_WS_PAYLOAD: usize = 65536;
pub(crate) const HTTP_RATE_LIMIT_MAX_REQUESTS: usize = 30;
pub(crate) const HTTP_RATE_LIMIT_WINDOW_SECS: u64 = 60;
pub(crate) const HTTP_RATE_LIMIT_MAX_TRACKED_IPS: usize = 16384;
pub(crate) const BOT_CITIES: [(&str, u32, f32, f32, f32, f32, f32); 4] = [
    // (name, city_id, min_x, max_x, min_z, max_z, default_y)
    ("SanDiego", 0, -750.0, 750.0, -750.0, 750.0, 2.0),
    ("Atlanta", 1, -700.0, 850.0, -1150.0, 650.0, 2.0),
    ("Detroit", 2, -750.0, 750.0, -750.0, 750.0, 2.0),
    ("Tokyo", 3, -750.0, 750.0, -750.0, 750.0, 2.0),
];

pub(crate) struct Rng {
    pub(crate) state: u64,
}

impl Rng {
    pub(crate) fn from_seed(seed: u64) -> Self {
        Self {
            state: if seed == 0 { 0x9E3779B97F4A7C15 } else { seed },
        }
    }

    pub(crate) fn from_time() -> Self {
        let nanos = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_nanos() as u64)
            .unwrap_or(0x1234_5678_9ABC_DEF0);
        Self::from_seed(nanos ^ 0xA5A5_5A5A_F0F0_0F0F)
    }

    pub(crate) fn next_u64(&mut self) -> u64 {
        let mut x = self.state;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        self.state = x;
        x
    }

    pub(crate) fn next_f32(&mut self) -> f32 {
        ((self.next_u64() >> 40) as f32) / ((1u64 << 24) as f32)
    }

    pub(crate) fn range(&mut self, lo: f32, hi: f32) -> f32 {
        lo + (hi - lo) * self.next_f32()
    }
}

pub(crate) struct Config {
    pub(crate) host: String,
    pub(crate) port: u16,
    pub(crate) udp_port: u16,
    pub(crate) bots_per_city: usize,
    pub(crate) bot_city: String,
    pub(crate) autobot: bool,
}

impl Config {
    pub(crate) fn from_args_with_env(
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

    pub(crate) fn from_args() -> Self {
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
