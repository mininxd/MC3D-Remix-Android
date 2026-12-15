use std::collections::HashMap;
use std::net::{IpAddr, SocketAddr, UdpSocket};
use std::sync::atomic::AtomicU32;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use crate::bots::{BotInfo, RoadNode, RoomAnchor};
use crate::config::{
    HTTP_RATE_LIMIT_MAX_REQUESTS, HTTP_RATE_LIMIT_MAX_TRACKED_IPS,
    HTTP_RATE_LIMIT_WINDOW_SECS,
};
use crate::tracks::{TrackStore, DEFAULT_TRACKS_FILE};
use crate::peer_writer::PeerWriter;
use crate::protocol::{
    json_escape, slug_alnum_lower, Transport,
};
use crate::rate_limit::{HttpRateLimitDecision, HttpRateLimiter};

mod broadcast;
mod debug_bots;
mod diag;
mod history;
mod http_info;
mod player_data;
mod rooms;

pub(crate) use player_data::{compute_vehicle_rev, CachedVehicleJson};

pub(crate) struct Player {
    pub(crate) id: u32,
    pub(crate) nickname: String,
    pub(crate) user_id: String,
    pub(crate) addr: SocketAddr,
    pub(crate) udp_addr: Option<SocketAddr>,
    pub(crate) room_id: Option<u32>,
    pub(crate) transport: Transport,
    pub(crate) writer: Option<PeerWriter>,
    pub(crate) veh_model: String,
    pub(crate) paint_finish: u8,
    pub(crate) paint_color: u8,
    pub(crate) rim_id: u16,
    pub(crate) veh_custom: String,
    pub(crate) veh_rev: String,
    pub(crate) veh_cache_capable: bool,
    pub(crate) pos: [f32; 3],
    pub(crate) has_pos: bool,
    pub(crate) last_visual_flags: u32,
    pub(crate) connected_at: Instant,
    pub(crate) top_speed_kmh: f32,
    pub(crate) last_speed_kmh: f32,
    pub(crate) packets_sent: u64,
}

#[derive(Clone)]
pub(crate) struct PlayerRecord {
    pub(crate) user_id: String,
    pub(crate) username: String,
    pub(crate) online: bool,
    pub(crate) active_player_id: Option<u32>,
    pub(crate) city: String,
    pub(crate) room: String,
    pub(crate) veh_model: String,
    pub(crate) paint_finish: u8,
    pub(crate) paint_color: u8,
    pub(crate) rim_id: u16,
    pub(crate) sessions: u64,
    pub(crate) total_playtime_seconds: u64,
    pub(crate) top_speed_kmh: f32,
    pub(crate) last_speed_kmh: f32,
    pub(crate) packets_sent: u64,
    pub(crate) first_seen_unix: u64,
    pub(crate) last_seen_unix: u64,
}

impl PlayerRecord {
    pub(crate) fn short_id(&self) -> &str {
        if self.user_id.len() >= 4 {
            &self.user_id[..4]
        } else {
            ""
        }
    }

    pub(crate) fn handle(&self) -> String {
        let slug = slug_alnum_lower(&self.username);
        if !self.user_id.is_empty() {
            format!("{slug}{}", self.user_id)
        } else {
            slug
        }
    }

    pub(crate) fn short_handle(&self) -> String {
        let slug = slug_alnum_lower(&self.username);
        let sid = self.short_id();
        if !sid.is_empty() {
            format!("{slug}{sid}")
        } else {
            slug
        }
    }

    pub(crate) fn display_name(&self) -> String {
        if !self.user_id.is_empty() {
            format!("{} #{}", self.username, self.user_id)
        } else {
            self.username.clone()
        }
    }

    pub(crate) fn in_game_tag(&self) -> String {
        let sid = self.short_id();
        if !sid.is_empty() {
            format!("{} #{sid}", self.username)
        } else {
            self.username.clone()
        }
    }

    pub(crate) fn to_json(&self) -> String {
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
    pub(crate) fn write_text(&mut self, line: &str) {
        if let Some(ref writer) = self.writer {
            writer.send_text(line);
        }
    }

    pub(crate) fn write_binary(&mut self, data: &[u8]) {
        if self.transport == Transport::WebSocket {
            if let Some(ref writer) = self.writer {
                writer.send_binary(data);
            }
        }
    }

    pub(crate) fn write_ws_pong(&mut self, data: &[u8]) {
        if self.transport == Transport::WebSocket {
            if let Some(ref writer) = self.writer {
                writer.send_ws_pong(data);
            }
        }
    }

    pub(crate) fn close_writer(&mut self) {
        if let Some(ref writer) = self.writer {
            writer.close();
        }
    }
}

pub(crate) struct Room {
    pub(crate) id: u32,
    pub(crate) name: String,
    pub(crate) city: String,
    pub(crate) persistent_city: bool,
    pub(crate) host_id: u32,
    pub(crate) max_players: usize,
    pub(crate) members: Vec<u32>,
}

#[derive(Clone)]
pub(crate) struct RaceLobby {
    pub(crate) room_id: u32,
    pub(crate) race_id: u16,
    pub(crate) host_id: u32,
    pub(crate) members: Vec<u32>,
    pub(crate) city: Option<i8>,
    pub(crate) loc_idx: Option<i16>,
}

pub(crate) struct ServerState {
    pub(crate) started_at: Instant,
    pub(crate) udp_port: u16,
    pub(crate) next_player_id: AtomicU32,
    pub(crate) next_room_id: AtomicU32,
    pub(crate) players: Mutex<HashMap<u32, Player>>,
    pub(crate) rooms: Mutex<HashMap<u32, Room>>,
    pub(crate) race_lobbies: Mutex<HashMap<(u32, u16), RaceLobby>>,
    /// Active multiplayer race membership (`player_id -> (room_id, race_id)`) so racers in the same
    /// active race receive unthrottled full-rate position sync regardless of spatial distance.
    pub(crate) active_race_players: Mutex<HashMap<u32, (u32, u16)>>,
    pub(crate) room_anchors: Mutex<HashMap<u32, RoomAnchor>>,
    pub(crate) spatial_far_sent: Mutex<HashMap<(u32, u32), Instant>>,
    pub(crate) bots: Mutex<Vec<BotInfo>>,
    /// Per-room map of the stalled host player ID (`room_id -> host_player_id`) whose --autobot physics authority
    /// was revoked. Automatically clears if that host leaves or another human becomes host, preventing permanent lockouts.
    pub(crate) bot_auth_revoked: Mutex<HashMap<u32, u32>>,
    /// Live road breadcrumbs (`city_id -> nodes`) learned from moving players & grounded bots so server AI stays on real streets.
    pub(crate) city_roads: Mutex<HashMap<u32, Vec<RoadNode>>>,
    /// Persistent sequential player driving tracks (`city_id -> tracks`) recorded on real roads for `--bot` / `--autobot` playback.
    pub(crate) track_store: Mutex<TrackStore>,
    pub(crate) player_history: Mutex<HashMap<String, PlayerRecord>>,
    pub(crate) vehicle_cache: Mutex<HashMap<String, CachedVehicleJson>>,
    pub(crate) udp_socket: Mutex<Option<Arc<UdpSocket>>>,
    pub(crate) http_rate_limiter: Mutex<HttpRateLimiter>,
}

impl ServerState {
    pub(crate) fn new(udp_port: u16) -> Self {
        let path = if cfg!(test) {
            None
        } else {
            Some(std::path::PathBuf::from(DEFAULT_TRACKS_FILE))
        };
        Self::new_with_tracks_path(udp_port, path)
    }

    pub(crate) fn new_with_tracks_path(
        udp_port: u16,
        tracks_path: Option<std::path::PathBuf>,
    ) -> Self {
        let now = Instant::now();
        Self {
            started_at: now,
            udp_port,
            next_player_id: AtomicU32::new(1),
            next_room_id: AtomicU32::new(1),
            players: Mutex::new(HashMap::new()),
            rooms: Mutex::new(HashMap::new()),
            race_lobbies: Mutex::new(HashMap::new()),
            active_race_players: Mutex::new(HashMap::new()),
            room_anchors: Mutex::new(HashMap::new()),
            spatial_far_sent: Mutex::new(HashMap::new()),
            bots: Mutex::new(Vec::new()),
            bot_auth_revoked: Mutex::new(HashMap::new()),
            city_roads: Mutex::new(HashMap::new()),
            track_store: Mutex::new(TrackStore::new(tracks_path)),
            player_history: Mutex::new(HashMap::new()),
            vehicle_cache: Mutex::new(HashMap::new()),
            udp_socket: Mutex::new(None),
            http_rate_limiter: Mutex::new(HttpRateLimiter::new(
                HTTP_RATE_LIMIT_MAX_REQUESTS,
                Duration::from_secs(HTTP_RATE_LIMIT_WINDOW_SECS),
                HTTP_RATE_LIMIT_MAX_TRACKED_IPS,
                now,
            )),
        }
    }

    pub(crate) fn check_http_rate_limit(&self, client_ip: IpAddr) -> HttpRateLimitDecision {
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

    pub(crate) fn uptime_ms(&self) -> u128 {
        self.started_at.elapsed().as_millis()
    }

    pub(crate) fn online_count(&self) -> usize {
        self.players.lock().map(|p| p.len()).unwrap_or(0)
    }
}
