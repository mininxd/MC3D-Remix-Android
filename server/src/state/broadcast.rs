//! Sending text/binary frames to single players, rooms and everyone.

use std::time::Instant;

use crate::bots::RoomAnchor;
use crate::config::{
    BOTS_MAGIC, COMPACT_POSE_MAGIC, DIAG_MAGIC, UDP_MAGIC,
};
use crate::protocol::{
    should_forward_spatial, Transport,
    SPATIAL_DISCRETE_FX_MASK,
};

use super::ServerState;

impl ServerState {
    pub(crate) fn send_to_player(&self, player_id: u32, line: &str) {
        if let Ok(mut players) = self.players.lock() {
            if let Some(p) = players.get_mut(&player_id) {
                p.write_text(line);
            }
        }
    }

    pub(crate) fn send_ws_pong(&self, player_id: u32, payload: &[u8]) {
        if let Ok(mut players) = self.players.lock() {
            if let Some(p) = players.get_mut(&player_id) {
                p.write_ws_pong(payload);
            }
        }
    }

    pub(crate) fn broadcast_room(&self, room_id: u32, exclude_id: Option<u32>, line: &str) {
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

    pub(crate) fn refresh_bot_authority(&self, room_id: u32) {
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
        if humans.is_empty() {
            if let Ok(mut rev_map) = self.bot_auth_revoked.lock() {
                rev_map.remove(&room_id);
            }
            return;
        }
        let candidate_pid = humans[0];
        let track_replay_only = self
            .bots
            .lock()
            .ok()
            .and_then(|bots| {
                let mut room_has_static_bot = false;
                let mut city_opt = None;
                for b in bots.iter() {
                    if b.room_id == room_id {
                        city_opt = Some(b.city_id);
                        if b.autobot {
                            return Some(false);
                        }
                        room_has_static_bot = true;
                    }
                }
                if !room_has_static_bot {
                    return Some(false);
                }
                let cid = city_opt?;
                let has_tracks = self
                    .track_store
                    .lock()
                    .map(|ts| ts.has_tracks(cid))
                    .unwrap_or(false);
                Some(has_tracks)
            })
            .unwrap_or(false);

        let revoked = if track_replay_only {
            true
        } else if let Ok(mut rev_map) = self.bot_auth_revoked.lock() {
            match rev_map.get(&room_id).copied() {
                Some(rev_pid) if rev_pid == candidate_pid => true,
                Some(_) => {
                    rev_map.remove(&room_id);
                    false
                }
                None => false,
            }
        } else {
            false
        };
        for (idx, pid) in humans.into_iter().enumerate() {
            let is_auth = if idx == 0 && !revoked { 1 } else { 0 };
            self.send_to_player(pid, &format!("BOT_AUTH {is_auth}"));
        }
    }

    /// Stop delegating bot physics to the current host client in this room (its native AI left --autobot cars parked).
    pub(crate) fn revoke_bot_authority(&self, room_id: u32) {
        let host_pid = {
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
                .find(|id| players.get(id).map(|p| p.transport != crate::protocol::Transport::Bot).unwrap_or(false))
        };
        let Some(host_pid) = host_pid else {
            return;
        };
        let newly = self
            .bot_auth_revoked
            .lock()
            .map(|mut m| m.insert(room_id, host_pid) != Some(host_pid))
            .unwrap_or(false);
        if newly {
            println!("[BOT] Room {room_id}: host #{host_pid} native AI left autobots stalled; server AI now drives them until host changes");
            self.refresh_bot_authority(room_id);
        }
    }

    pub(crate) fn record_city_road(&self, city_id: u32, x: f32, y: f32, z: f32, yaw: f32) {
        if !x.is_finite() || !y.is_finite() || !z.is_finite() || !yaw.is_finite() {
            return;
        }
        // Ignore sky spawns (y > 95) and hidden underground park points (y < -95).
        if y.abs() > 95.0 {
            return;
        }
        let Ok(mut map) = self.city_roads.lock() else {
            return;
        };
        let nodes = map.entry(city_id).or_default();
        const MIN_SPACING_SQ: f32 = 20.0 * 20.0;
        const MAX_NODES_PER_CITY: usize = 384;
        if nodes.iter().any(|n| {
            let dx = n.x - x;
            let dz = n.z - z;
            dx * dx + dz * dz < MIN_SPACING_SQ && (n.y - y).abs() < 6.0
        }) {
            return;
        }
        if nodes.len() >= MAX_NODES_PER_CITY {
            nodes.remove(0);
        }
        nodes.push(crate::bots::RoadNode { x, y, z, yaw });
    }

    pub(crate) fn broadcast_room_binary(&self, sender_id: u32, payload: &[u8]) {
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
                    let mut rec_city: Option<u32> = None;
                    if let Ok(mut bots) = self.bots.lock() {
                        if let Some(bot) = bots.iter_mut().find(|b| b.player_id == bot_pid && b.room_id == rid) {
                            updated = bot.sync_from_client(mat34, speed, now);
                            if updated && speed >= 2.5 {
                                rec_city = Some(bot.city_id);
                            }
                        }
                    }
                    if let Some(cid) = rec_city {
                        let yaw = (-mat34[6]).atan2(-mat34[8]);
                        self.record_city_road(cid, mat34[9], mat34[10], mat34[11], yaw);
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
        // Supports both compact 48-byte `MC3Q` poses (quaternion + quantized vel) and legacy 64/88-byte `MC3D` poses.
        let mut sender_pos: Option<[f32; 3]> = None;
        let mut fx_changed = false;
        let is_compact_pose = payload.len() >= 48 && &payload[0..4] == COMPACT_POSE_MAGIC;
        let is_legacy_pose = payload.len() >= 64 && &payload[0..4] == UDP_MAGIC;
        if is_compact_pose || is_legacy_pose {
            let (city_id, px, py, pz, spd_mps, vflags, p_mat_opt) = if is_compact_pose {
                let cid = payload[8] as u32;
                let spd = (i16::from_le_bytes([payload[10], payload[11]]) as f32) * 0.01;
                let x = f32::from_le_bytes([payload[12], payload[13], payload[14], payload[15]]);
                let y = f32::from_le_bytes([payload[16], payload[17], payload[18], payload[19]]);
                let z = f32::from_le_bytes([payload[20], payload[21], payload[22], payload[23]]);
                let qx = (i16::from_le_bytes([payload[24], payload[25]]) as f32) / 32767.0;
                let qy = (i16::from_le_bytes([payload[26], payload[27]]) as f32) / 32767.0;
                let qz = (i16::from_le_bytes([payload[28], payload[29]]) as f32) / 32767.0;
                let qw = (i16::from_le_bytes([payload[30], payload[31]]) as f32) / 32767.0;
                let vf = u32::from_le_bytes([payload[40], payload[41], payload[42], payload[43]]);
                let qlen = (qx * qx + qy * qy + qz * qz + qw * qw).sqrt();
                let mat_opt = if qlen > 1e-4 && x.is_finite() && y.is_finite() && z.is_finite() {
                    let (nx, ny, nz, nw) = (qx / qlen, qy / qlen, qz / qlen, qw / qlen);
                    let xx = nx * nx;
                    let yy = ny * ny;
                    let zz = nz * nz;
                    let xy = nx * ny;
                    let xz = nx * nz;
                    let yz = ny * nz;
                    let wx = nw * nx;
                    let wy = nw * ny;
                    let wz = nw * nz;
                    Some([
                        1.0 - 2.0 * (yy + zz),
                        2.0 * (xy + wz),
                        2.0 * (xz - wy),
                        2.0 * (xy - wz),
                        1.0 - 2.0 * (xx + zz),
                        2.0 * (yz + wx),
                        2.0 * (xz + wy),
                        2.0 * (yz - wx),
                        1.0 - 2.0 * (xx + yy),
                        x,
                        y,
                        z,
                    ])
                } else {
                    None
                };
                (cid, x, y, z, spd, Some(vf), mat_opt)
            } else {
                let cid = u32::from_le_bytes([payload[8], payload[9], payload[10], payload[11]]);
                let x = f32::from_le_bytes([payload[48], payload[49], payload[50], payload[51]]);
                let y = f32::from_le_bytes([payload[52], payload[53], payload[54], payload[55]]);
                let z = f32::from_le_bytes([payload[56], payload[57], payload[58], payload[59]]);
                let spd = f32::from_le_bytes([payload[60], payload[61], payload[62], payload[63]]);
                let vf = if payload.len() >= 88 {
                    Some(u32::from_le_bytes([payload[84], payload[85], payload[86], payload[87]]))
                } else {
                    None
                };
                let mut p_mat = [0.0f32; 12];
                let mut mat_ok = true;
                for i in 0..12 {
                    let off = 12 + i * 4;
                    let v = f32::from_le_bytes([
                        payload[off],
                        payload[off + 1],
                        payload[off + 2],
                        payload[off + 3],
                    ]);
                    if !v.is_finite() {
                        mat_ok = false;
                        break;
                    }
                    p_mat[i] = v;
                }
                (cid, x, y, z, spd, vf, if mat_ok { Some(p_mat) } else { None })
            };
            let pos_ok = px.is_finite() && py.is_finite() && pz.is_finite();
            if pos_ok {
                sender_pos = Some([px, py, pz]);
            }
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
                let spd_ok = spd_mps.is_finite() && spd_mps >= 2.0;
                if spd_ok {
                    if let Some(p_mat) = p_mat_opt {
                        let fx = -p_mat[6];
                        let fz = -p_mat[8];
                        if (fx * fx + fz * fz) > 1e-4 {
                            self.record_city_road(city_id, px, py, pz, fx.atan2(fz));
                        }
                        let gained_first_track = self
                            .track_store
                            .lock()
                            .map(|mut ts| {
                                ts.record_human_pose(sender_id, city_id, p_mat, spd_mps, Instant::now())
                            })
                            .unwrap_or(false);
                        if gained_first_track {
                            if let Some(rid) = room_id {
                                self.refresh_bot_authority(rid);
                            }
                        }
                    }
                }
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

        let sender_active_race = self
            .active_race_players
            .lock()
            .ok()
            .and_then(|m| m.get(&sender_id).copied());
        let active_race_snap: Option<std::collections::HashMap<u32, (u32, u16)>> =
            if sender_active_race.is_some() {
                self.active_race_players.lock().ok().map(|m| m.clone())
            } else {
                None
            };

        let udp_sock = self.udp_socket.lock().ok().and_then(|g| g.clone());
        let mut udp_targets: Vec<std::net::SocketAddr> = Vec::new();
        let now = Instant::now();
        if let Ok(mut players) = self.players.lock() {
            let mut far_map = self.spatial_far_sent.lock().ok();
            for pid in recipients {
                if let Some(p) = players.get_mut(&pid) {
                    let same_active_race = sender_active_race.is_some()
                        && active_race_snap
                            .as_ref()
                            .and_then(|m| m.get(&pid).copied())
                            == sender_active_race;
                    let allow = if same_active_race {
                        true
                    } else {
                        let recv_pos = if p.has_pos { Some(p.pos) } else { None };
                        let prev = far_map
                            .as_ref()
                            .and_then(|m| m.get(&(sender_id, pid)).copied());
                        let (ok, is_far) =
                            should_forward_spatial(sender_pos, recv_pos, fx_changed, prev, now);
                        if ok && is_far {
                            if let Some(m) = far_map.as_mut() {
                                m.insert((sender_id, pid), now);
                            }
                        }
                        ok
                    };
                    if allow {
                        if let Some(dst) = p.udp_addr {
                            if udp_sock.is_some() {
                                udp_targets.push(dst);
                                continue;
                            }
                        }
                        p.write_binary(payload);
                    }
                }
            }
        }
        if let Some(sock) = udp_sock {
            for dst in udp_targets {
                let _ = sock.send_to(payload, dst);
            }
        }
    }

    pub(crate) fn broadcast_all(&self, exclude_id: Option<u32>, line: &str) {
        if let Ok(mut players) = self.players.lock() {
            for (pid, p) in players.iter_mut() {
                if Some(*pid) == exclude_id {
                    continue;
                }
                p.write_text(line);
            }
        }
    }

    pub(crate) fn broadcast_online_count(&self) {
        let count = self.online_count();
        self.broadcast_all(None, &format!("ONLINE_COUNT {count}"));
        self.broadcast_city_counts();
    }

    pub(crate) fn city_counts_line(&self) -> String {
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

    pub(crate) fn broadcast_city_counts(&self) {
        let line = self.city_counts_line();
        self.broadcast_all(None, &line);
    }
}
