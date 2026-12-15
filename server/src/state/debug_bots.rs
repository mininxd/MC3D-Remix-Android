//! Debug bot spawning and cleanup.

use std::net::SocketAddr;
use std::sync::atomic::Ordering;
use std::time::Instant;

use crate::bots::BotInfo;
use crate::config::{
    Rng, BOT_CITIES,
};
use crate::protocol::Transport;

use super::{Player, ServerState};

impl ServerState {
    pub(crate) fn clear_bots(&self) {
        let bot_ids: Vec<u32> = self
            .bots
            .lock()
            .map(|mut list| list.drain(..).map(|b| b.player_id).collect())
            .unwrap_or_default();
        for pid in bot_ids {
            self.remove_player(pid);
        }
    }

    pub(crate) fn spawn_debug_bots(&self, per_city: usize, city_filter: &str, autobot: bool) {
        self.clear_bots();
        if let Ok(mut revoked) = self.bot_auth_revoked.lock() {
            revoked.clear();
        }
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
                            veh_rev: String::new(),
                            veh_cache_capable: false,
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
                        host_ref: None,
                        host_stalled: false,
                        host_stall_pending: false,
                        track_idx: 0,
                        track_seg: 0,
                        track_t: 0.0,
                        track_reverse: false,
                        track_initialized: false,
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
