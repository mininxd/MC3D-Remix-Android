use std::collections::HashMap;
use std::sync::Arc;
use std::thread;
use std::time::{Duration, Instant};

use crate::config::{Rng, MAX_STREAMED_BOTS_PER_ROOM, UDP_MAGIC};
use crate::protocol::Transport;
use crate::state::ServerState;
use crate::tracks::RecordedPose;

#[derive(Clone, Copy)]
pub(crate) struct RoomAnchor {
    pub(crate) x: f32,
    pub(crate) y: f32,
    pub(crate) z: f32,
    pub(crate) updated_at: Instant,
}

#[derive(Clone, Copy)]
pub(crate) struct RoadNode {
    pub(crate) x: f32,
    pub(crate) y: f32,
    pub(crate) z: f32,
    pub(crate) yaw: f32,
}

pub(crate) struct BotInfo {
    pub(crate) player_id: u32,
    pub(crate) room_id: u32,
    pub(crate) city_id: u32,
    pub(crate) local_slot: usize,
    pub(crate) min_x: f32,
    pub(crate) max_x: f32,
    pub(crate) min_z: f32,
    pub(crate) max_z: f32,
    pub(crate) x: f32,
    pub(crate) y: f32,
    pub(crate) z: f32,
    pub(crate) yaw: f32,
    pub(crate) speed: f32,
    pub(crate) cruise_speed: f32,
    pub(crate) wp_x: f32,
    pub(crate) wp_z: f32,
    pub(crate) autobot: bool,
    pub(crate) rng: Rng,
    pub(crate) seeded_near_player: bool,
    pub(crate) mat34: [f32; 12],
    pub(crate) has_real_mat: bool,
    pub(crate) last_client_sync: Option<Instant>,
    pub(crate) last_moving_sync: Option<Instant>,
    /// Host position at the last time it was seen genuinely moving (stall detection reference).
    pub(crate) host_ref: Option<(f32, f32)>,
    /// Host client streamed parked frames for an autobot; server AI owns this bot from now on.
    pub(crate) host_stalled: bool,
    /// Set once when host_stalled flips so the simulator can revoke room bot authority.
    pub(crate) host_stall_pending: bool,
    pub(crate) track_idx: usize,
    pub(crate) track_seg: usize,
    pub(crate) track_t: f32,
    pub(crate) track_reverse: bool,
    pub(crate) track_initialized: bool,
}

fn norm3(v: [f32; 3], fallback: [f32; 3]) -> [f32; 3] {
    let l2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    if l2 > 1e-8 && l2.is_finite() {
        let inv = 1.0 / l2.sqrt();
        [v[0] * inv, v[1] * inv, v[2] * inv]
    } else {
        fallback
    }
}

fn cross3(a: [f32; 3], b: [f32; 3]) -> [f32; 3] {
    [
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    ]
}

fn dot3(a: [f32; 3], b: [f32; 3]) -> f32 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}

/// How long an authority client may stream frames without the autobot moving >= HOST_MOVE_EPS_M.
const HOST_STALL_TIMEOUT: Duration = Duration::from_millis(3500);
const HOST_MOVE_EPS_M: f32 = 3.0;

impl BotInfo {
    pub(crate) fn pick_next_waypoint(&mut self) {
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

    pub(crate) fn pick_next_waypoint_with_roads(&mut self, roads: &[RoadNode]) {
        if !roads.is_empty() {
            let mut forward: Vec<RoadNode> = Vec::new();
            let mut fallback: Vec<RoadNode> = Vec::new();
            let hx = self.yaw.sin();
            let hz = self.yaw.cos();
            for &n in roads {
                let dx = n.x - self.x;
                let dz = n.z - self.z;
                let d2 = dx * dx + dz * dz;
                if !(22.0 * 22.0..=145.0 * 145.0).contains(&d2) {
                    continue;
                }
                if (n.y - self.y).abs() > 14.0 && roads.len() > 8 {
                    continue;
                }
                let inv_d = 1.0 / d2.sqrt();
                let dot = (dx * hx + dz * hz) * inv_d;
                if dot > -0.25 {
                    forward.push(n);
                } else {
                    fallback.push(n);
                }
            }
            let chosen = if !forward.is_empty() {
                let idx = (self.rng.next_f32() * forward.len() as f32) as usize % forward.len();
                Some(forward[idx])
            } else if !fallback.is_empty() {
                let idx = (self.rng.next_f32() * fallback.len() as f32) as usize % fallback.len();
                Some(fallback[idx])
            } else {
                // Steer back toward nearest known street breadcrumb if outside mapped network.
                roads.iter().copied().min_by(|a, b| {
                    let da = (a.x - self.x).powi(2) + (a.z - self.z).powi(2);
                    let db = (b.x - self.x).powi(2) + (b.z - self.z).powi(2);
                    da.total_cmp(&db)
                })
            };
            if let Some(n) = chosen {
                self.wp_x = n.x;
                self.wp_z = n.z;
                self.cruise_speed = if self.rng.next_f32() < 0.25 {
                    self.rng.range(28.0, 38.0)
                } else {
                    self.rng.range(16.0, 27.0)
                };
                return;
            }
        }
        self.pick_next_waypoint();
    }

    #[cfg(test)]
    pub(crate) fn step_ai(&mut self, dt: f32, anchor: Option<RoomAnchor>) {
        self.step_ai_with_roads(dt, anchor, &[]);
    }

    pub(crate) fn step_track_playback(&mut self, dt: f32, tracks: &[Vec<RecordedPose>]) -> bool {
        let playable: Vec<usize> = tracks
            .iter()
            .enumerate()
            .filter_map(|(i, t)| (t.len() >= 2).then_some(i))
            .collect();
        if playable.is_empty() {
            self.track_initialized = false;
            return false;
        }

        if !self.track_initialized
            || self.track_idx >= tracks.len()
            || tracks[self.track_idx].len() < 2
        {
            let pick = playable[self.local_slot % playable.len()];
            let len = tracks[pick].len();
            let stride = (len / 4).max(1);
            let seg = ((self.local_slot / playable.len()) * stride) % (len - 1);
            self.track_idx = pick;
            self.track_seg = seg;
            self.track_t = 0.0;
            self.track_reverse = false;
            self.track_initialized = true;
        }

        let mut remaining_dist = {
            let cur_track = &tracks[self.track_idx];
            let s_idx = self.track_seg.min(cur_track.len() - 1);
            let spd = cur_track[s_idx].speed.clamp(5.0, 42.0);
            spd * dt
        };

        for _ in 0..8 {
            if remaining_dist <= 0.0 {
                break;
            }
            let cur_track = &tracks[self.track_idx];
            let n = cur_track.len();
            if n < 2 {
                break;
            }
            let (a_idx, b_idx) = if !self.track_reverse {
                if self.track_seg + 1 >= n {
                    (n - 2, n - 1)
                } else {
                    (self.track_seg, self.track_seg + 1)
                }
            } else if self.track_seg == 0 {
                (1, 0)
            } else {
                let s = self.track_seg.min(n - 1);
                (s, s - 1)
            };

            let pa = &cur_track[a_idx];
            let pb = &cur_track[b_idx];
            let dx = pb.mat34[9] - pa.mat34[9];
            let dy = pb.mat34[10] - pa.mat34[10];
            let dz = pb.mat34[11] - pa.mat34[11];
            let seg_len = (dx * dx + dy * dy + dz * dz).sqrt().max(0.25);

            let left_on_seg = (1.0 - self.track_t).max(0.0) * seg_len;
            if remaining_dist < left_on_seg {
                self.track_t = (self.track_t + remaining_dist / seg_len).clamp(0.0, 1.0);
                break;
            }

            remaining_dist -= left_on_seg;
            self.track_t = 0.0;

            if !self.track_reverse {
                if self.track_seg + 2 < n {
                    self.track_seg += 1;
                } else {
                    // End of forward route: try nearby connecting street track, closed loop, or clean return lane.
                    let end_p = cur_track[n - 1].mat34;
                    let mut switched = false;
                    if tracks.len() > 1 {
                        let start_off = (self.rng.next_f32() * tracks.len() as f32) as usize;
                        for k in 0..tracks.len() {
                            let cand = (start_off + k) % tracks.len();
                            if cand == self.track_idx || tracks[cand].len() < 2 {
                                continue;
                            }
                            let c0 = tracks[cand][0].mat34;
                            let d2 = (c0[9] - end_p[9]).powi(2) + (c0[11] - end_p[11]).powi(2);
                            if d2 <= 24.0 * 24.0 && (c0[10] - end_p[10]).abs() <= 6.0 {
                                self.track_idx = cand;
                                self.track_seg = 0;
                                self.track_reverse = false;
                                switched = true;
                                break;
                            }
                        }
                    }
                    if !switched {
                        let s0 = cur_track[0].mat34;
                        let loop_d2 = (s0[9] - end_p[9]).powi(2) + (s0[11] - end_p[11]).powi(2);
                        if loop_d2 <= 28.0 * 28.0 && (s0[10] - end_p[10]).abs() <= 6.0 {
                            self.track_seg = 0;
                        } else {
                            self.track_reverse = true;
                            self.track_seg = n - 1;
                        }
                    }
                }
            } else if self.track_seg > 1 {
                self.track_seg -= 1;
            } else {
                // Reached start while reversing: check another street start or resume forward A -> B.
                let start_p = cur_track[0].mat34;
                let mut switched = false;
                if tracks.len() > 1 {
                    let start_off = (self.rng.next_f32() * tracks.len() as f32) as usize;
                    for k in 0..tracks.len() {
                        let cand = (start_off + k) % tracks.len();
                        if cand == self.track_idx || tracks[cand].len() < 2 {
                            continue;
                        }
                        let c0 = tracks[cand][0].mat34;
                        let d2 = (c0[9] - start_p[9]).powi(2) + (c0[11] - start_p[11]).powi(2);
                        if d2 <= 24.0 * 24.0 && (c0[10] - start_p[10]).abs() <= 6.0 {
                            self.track_idx = cand;
                            self.track_seg = 0;
                            self.track_reverse = false;
                            switched = true;
                            break;
                        }
                    }
                }
                if !switched {
                    self.track_reverse = false;
                    self.track_seg = 0;
                }
            }
        }

        let cur_track = &tracks[self.track_idx];
        let n = cur_track.len();
        let (a_idx, b_idx) = if !self.track_reverse {
            let s = self.track_seg.min(n - 2);
            (s, s + 1)
        } else {
            let s = self.track_seg.clamp(1, n - 1);
            (s, s - 1)
        };
        let pa = &cur_track[a_idx];
        let pb = &cur_track[b_idx];
        let t = self.track_t.clamp(0.0, 1.0);
        let lerp = |u: f32, v: f32| u + (v - u) * t;

        let dir_sign = if self.track_reverse { -1.0f32 } else { 1.0f32 };
        let raw_up = [
            lerp(pa.mat34[3], pb.mat34[3]),
            lerp(pa.mat34[4], pb.mat34[4]),
            lerp(pa.mat34[5], pb.mat34[5]),
        ];
        let raw_nf = [
            lerp(pa.mat34[6], pb.mat34[6]) * dir_sign,
            lerp(pa.mat34[7], pb.mat34[7]) * dir_sign,
            lerp(pa.mat34[8], pb.mat34[8]) * dir_sign,
        ];
        let u = norm3(raw_up, [0.0, 1.0, 0.0]);
        let nf_proj = [
            raw_nf[0] - u[0] * dot3(raw_nf, u),
            raw_nf[1] - u[1] * dot3(raw_nf, u),
            raw_nf[2] - u[2] * dot3(raw_nf, u),
        ];
        let nf0 = norm3(nf_proj, [0.0, 0.0, -1.0]);
        let r = norm3(cross3(u, nf0), [-1.0, 0.0, 0.0]);
        let nf = norm3(cross3(r, u), nf0);

        // On reverse leg along an unlooped street, shift onto oncoming right lane cleanly.
        let lane_shift = if self.track_reverse { 2.8f32 } else { 0.0f32 };
        let px = lerp(pa.mat34[9], pb.mat34[9]) - r[0] * lane_shift;
        let py = lerp(pa.mat34[10], pb.mat34[10]);
        let pz = lerp(pa.mat34[11], pb.mat34[11]) - r[2] * lane_shift;
        let spd = lerp(pa.speed, pb.speed).clamp(5.0, 42.0);

        self.mat34 = [
            r[0], r[1], r[2],
            u[0], u[1], u[2],
            nf[0], nf[1], nf[2],
            px, py, pz,
        ];
        self.x = px;
        self.y = py;
        self.z = pz;
        self.yaw = (-nf[0]).atan2(-nf[2]);
        self.speed = spd;
        true
    }

    pub(crate) fn step_ai_with_roads(&mut self, dt: f32, anchor: Option<RoomAnchor>, roads: &[RoadNode]) {
        // Track grounded road height from recorded street breadcrumbs first, falling back to grounded anchor only.
        let road_ground = roads
            .iter()
            .filter(|n| {
                let dx = n.x - self.x;
                let dz = n.z - self.z;
                dx * dx + dz * dz <= 160.0 * 160.0
            })
            .min_by(|a, b| {
                let da = (a.x - self.x).powi(2) + (a.z - self.z).powi(2) + ((a.y - self.y) * 2.0).powi(2);
                let db = (b.x - self.x).powi(2) + (b.z - self.z).powi(2) + ((b.y - self.y) * 2.0).powi(2);
                da.total_cmp(&db)
            })
            .map(|n| n.y);

        if let Some(a) = anchor {
            // Put the first 2 bots per city into the player's broad neighborhood once so they are easy to spot,
            // preferring a mapped road breadcrumb when available.
            if !self.seeded_near_player && self.local_slot < 2 {
                self.seeded_near_player = true;
                let road_seed = roads.iter().copied().find(|n| {
                    let dx = n.x - a.x;
                    let dz = n.z - a.z;
                    (35.0 * 35.0..=150.0 * 150.0).contains(&(dx * dx + dz * dz))
                });
                if let Some(rn) = road_seed {
                    self.x = rn.x.clamp(self.min_x, self.max_x);
                    self.z = rn.z.clamp(self.min_z, self.max_z);
                    self.y = rn.y;
                    self.yaw = rn.yaw;
                } else {
                    let ang = self.rng.range(0.0, std::f32::consts::TAU);
                    let dist = self.rng.range(45.0, 140.0);
                    self.x = (a.x + ang.cos() * dist).clamp(self.min_x, self.max_x);
                    self.z = (a.z + ang.sin() * dist).clamp(self.min_z, self.max_z);
                    if a.y.abs() <= 95.0 {
                        self.y = a.y;
                    }
                    self.yaw = self.rng.range(-std::f32::consts::PI, std::f32::consts::PI);
                }
                if self.autobot {
                    self.pick_next_waypoint_with_roads(roads);
                }
            }
        } else {
            self.seeded_near_player = false;
        }

        // Enforce downward gravity when above street level and smooth slope climb toward road surface.
        if let Some(gy) = road_ground.or_else(|| anchor.filter(|a| a.y.abs() <= 95.0 && roads.is_empty()).map(|a| a.y)) {
            if self.y > gy + 0.12 {
                let fall = (12.0 * dt).max((self.y - gy) * (dt * 4.5).min(1.0));
                self.y = (self.y - fall).max(gy);
            } else if self.y < gy {
                self.y += (gy - self.y) * (dt * 6.0).min(1.0);
            }
        }

        if !self.autobot {
            self.speed = 0.0;
            return;
        }

        let dx = self.wp_x - self.x;
        let dz = self.wp_z - self.z;
        let dist = (dx * dx + dz * dz).sqrt();
        if dist < 24.0 {
            self.pick_next_waypoint_with_roads(roads);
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

    /// Returns false when the frame is ignored (host stalled), so it is not relayed to other clients.
    pub(crate) fn sync_from_client(&mut self, mat34: [f32; 12], speed: f32, now: Instant) -> bool {
        if self.autobot && self.host_stalled {
            return false;
        }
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
        // Measure real displacement over time against a reference point; the host's reported speed
        // can be a nonzero AI target while the car sits still.
        let moved = match self.host_ref {
            Some((rx, rz)) => {
                let dx = self.x - rx;
                let dz = self.z - rz;
                dx * dx + dz * dz > HOST_MOVE_EPS_M * HOST_MOVE_EPS_M
            }
            None => true,
        };
        if !self.autobot || !self.has_real_mat || moved {
            self.last_moving_sync = Some(now);
            self.host_ref = Some((self.x, self.z));
        }
        self.has_real_mat = true;
        self.last_client_sync = Some(now);
        true
    }

    #[cfg(test)]
    pub(crate) fn tick_broadcast(&mut self, dt: f32, has_humans: bool, anchor: Option<RoomAnchor>, now: Instant) -> Option<(u8, [u8; 64])> {
        self.tick_broadcast_with_roads(dt, has_humans, anchor, &[], &[], now)
    }

    pub(crate) fn tick_broadcast_with_roads(
        &mut self,
        dt: f32,
        has_humans: bool,
        anchor: Option<RoomAnchor>,
        roads: &[RoadNode],
        tracks: &[Vec<RecordedPose>],
        now: Instant,
    ) -> Option<(u8, [u8; 64])> {
        // When recorded player movement tracks exist, drive `--bot` along real player paths cleanly on streets.
        if !self.autobot && !tracks.is_empty() && self.step_track_playback(dt, tracks) {
            if !has_humans {
                return None;
            }
            return Some((0, build_bot_mat_packet(self.player_id, self.city_id, &self.mat34, self.speed)));
        }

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
                if sync_age <= Duration::from_millis(400) && moving_age <= HOST_STALL_TIMEOUT {
                    // Live BOTS relay in handle_binary already forwards MC3D frames to other humans cleanly.
                    return None;
                }
                if sync_age <= Duration::from_millis(1800) && moving_age > HOST_STALL_TIMEOUT {
                    // Host is alive but its native AI never moves the car: take over permanently so its
                    // parked frames can't keep snapping the bot back to the spawn point.
                    self.host_stalled = true;
                    self.host_stall_pending = true;
                    self.has_real_mat = false;
                    self.last_client_sync = None;
                    self.last_moving_sync = None;
                    self.host_ref = None;
                    self.speed = self.speed.max(self.cruise_speed * 0.5);
                    self.pick_next_waypoint();
                } else if sync_age > Duration::from_millis(1800) {
                    // Host stopped streaming (paused/left): resume server-side road-grid AI.
                    self.has_real_mat = false;
                    self.last_client_sync = None;
                    self.last_moving_sync = None;
                    self.host_ref = None;
                    self.pick_next_waypoint();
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

        if self.autobot && !tracks.is_empty() && self.step_track_playback(dt, tracks) {
            if !has_humans {
                return None;
            }
            return Some((0, build_bot_mat_packet(self.player_id, self.city_id, &self.mat34, self.speed)));
        }

        self.step_ai_with_roads(dt, anchor, roads);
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

pub(crate) fn build_bot_mat_packet(player_id: u32, city_id: u32, mat34: &[f32; 12], speed: f32) -> [u8; 64] {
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

pub(crate) fn build_bot_packet(player_id: u32, city_id: u32, x: f32, y: f32, z: f32, yaw: f32, speed: f32) -> [u8; 64] {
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

pub(crate) fn run_bot_simulator(state: Arc<ServerState>) {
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
        let city_roads: HashMap<u32, Vec<RoadNode>> = state
            .city_roads
            .lock()
            .map(|m| m.clone())
            .unwrap_or_default();
        let city_tracks: HashMap<u32, Vec<Vec<RecordedPose>>> = state
            .track_store
            .lock()
            .map(|ts| ts.city_tracks.clone())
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
        let mut stalled_rooms: Vec<u32> = Vec::new();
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
                let roads = city_roads.get(&bot.city_id).map(|v| v.as_slice()).unwrap_or(&[]);
                let tracks = city_tracks.get(&bot.city_id).map(|v| v.as_slice()).unwrap_or(&[]);
                let tick = bot.tick_broadcast_with_roads(dt, has_humans, live_anchor, roads, tracks, now);
                if bot.host_stall_pending {
                    bot.host_stall_pending = false;
                    if !stalled_rooms.contains(&bot.room_id) {
                        stalled_rooms.push(bot.room_id);
                    }
                }
                if let Some((prio, pkt)) = tick {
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

        for rid in stalled_rooms {
            state.revoke_bot_authority(rid);
        }
        for (pid, pkt) in packets_to_send {
            state.broadcast_room_binary(pid, &pkt);
        }
    }
}
