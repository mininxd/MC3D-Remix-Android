//! Persistent per-player vehicle modification snapshots (`player_data/<username>@<userid>/vehicle.json`)
//! enabling async HTTP fetch + local client disk caching instead of pushing full body/mod blobs over WebSocket.

use std::io::Write;
use std::path::PathBuf;

use crate::protocol::{
    base64_decode, format_peer_veh, format_peer_veh_ref, is_valid_user_id, json_escape,
    unix_now_secs,
};

use super::ServerState;

#[derive(Clone)]
pub(crate) struct CachedVehicleJson {
    pub(crate) folder: String,
    pub(crate) rev: String,
    pub(crate) json: String,
}

pub(crate) fn compute_vehicle_rev(
    model: &str,
    paint_finish: u8,
    paint_color: u8,
    rim_id: u16,
    custom_b64: &str,
) -> String {
    let mut h: u64 = 0xcbf29ce484222325u64;
    let mut feed = |bytes: &[u8]| {
        for &b in bytes {
            h ^= b as u64;
            h = h.wrapping_mul(0x100000001b3u64);
        }
        h ^= 0xFFu64;
        h = h.wrapping_mul(0x100000001b3u64);
    };
    feed(model.as_bytes());
    feed(&[paint_finish, paint_color]);
    feed(&rim_id.to_le_bytes());
    feed(custom_b64.as_bytes());
    format!("{h:016x}")
}

fn sanitize_folder_part(raw: &str, fallback: &str, max_len: usize) -> String {
    let mut out: String = raw
        .chars()
        .filter(|c| c.is_ascii_alphanumeric() || matches!(*c, '_' | '-'))
        .take(max_len)
        .collect();
    if out.is_empty() {
        out = fallback.to_string();
    }
    out
}

fn fnv1a_hex(bytes: &[u8]) -> String {
    let mut h: u64 = 0xcbf29ce484222325u64;
    for &b in bytes {
        h ^= b as u64;
        h = h.wrapping_mul(0x100000001b3u64);
    }
    format!("{h:016x}")
}

fn fmt_u8_array(slice: &[u8]) -> String {
    let mut s = String::with_capacity(slice.len() * 4 + 2);
    s.push('[');
    for (i, &b) in slice.iter().enumerate() {
        if i > 0 {
            s.push(',');
        }
        s.push_str(&b.to_string());
    }
    s.push(']');
    s
}

fn build_vehicle_json(
    user_id: &str,
    username: &str,
    rev: &str,
    model: &str,
    paint_finish: u8,
    paint_color: u8,
    rim_id: u16,
    custom_b64: &str,
) -> String {
    let now = unix_now_secs();
    // Decode MC3 mcVehicleData customization blob (+0x08..+0xE2 + +0xF9..+0x107 = 234B v2,
    // or +0x0C..+0xE2 = 215B v1) into structured part fields (verified against sub_00272020).
    let mut rear_rim_id: u16 = rim_id;
    let mut body_hash = String::new();
    let mut parts_json = String::from("null");
    if let Some(decoded) = base64_decode(custom_b64) {
        let base_off: Option<usize> = if decoded.len() == 234 {
            Some(0x08)
        } else if decoded.len() == 215 {
            Some(0x0C)
        } else {
            None
        };
        if let Some(base) = base_off {
            let at = |guest_off: usize| -> u8 {
                decoded.get(guest_off.saturating_sub(base)).copied().unwrap_or(0)
            };
            let slice = |start: usize, len: usize| -> &[u8] {
                let s = start.saturating_sub(base);
                let e = (s + len).min(decoded.len());
                if s <= e { &decoded[s..e] } else { &[] }
            };
            let rear_lo = at(0x7A);
            let rear_hi = at(0x7B);
            let rr = u16::from_le_bytes([rear_lo, rear_hi]);
            if rr != 0 {
                rear_rim_id = rr;
            }
            let body_aero = slice(0x24, 15);        // +0x24..+0x32 (bumpers, skirts, hood, spoiler, aero)
            let vinyl_colors = slice(0x36, 7);      // +0x36..+0x3C
            let hydraulics = slice(0x63, 2);        // +0x63..+0x64
            let stance = slice(0x16, 8);            // +0x16..+0x1D
            let neon_tint_plate = slice(0xA1, 15);  // +0xA1..+0xAF
            body_hash = fnv1a_hex(body_aero);
            parts_json = format!(
                "{{\"body_aero\":{},\"vinyl_type\":{},\"vinyl_layer\":{},\"vinyl_id\":{},\"vinyl_colors\":{},\"hydraulics\":{},\"stance\":{},\"neon_tint_plate\":{}}}",
                fmt_u8_array(body_aero),
                at(0x33),
                at(0x34),
                at(0x35),
                fmt_u8_array(vinyl_colors),
                fmt_u8_array(hydraulics),
                fmt_u8_array(stance),
                fmt_u8_array(neon_tint_plate),
            );
        }
    }
    format!(
        "{{\"user_id\":\"{}\",\"username\":\"{}\",\"rev\":\"{}\",\"updated_at\":{},\"model\":\"{}\",\"paint_finish\":{},\"paint_color\":{},\"rim_id\":{},\"rear_rim_id\":{},\"body_hash\":\"{}\",\"parts\":{},\"custom_b64\":\"{}\"}}\n",
        json_escape(user_id),
        json_escape(username),
        json_escape(rev),
        now,
        json_escape(model),
        paint_finish,
        paint_color,
        rim_id,
        rear_rim_id,
        json_escape(&body_hash),
        parts_json,
        json_escape(custom_b64),
    )
}

fn extract_json_string_field(json: &str, key: &str) -> Option<String> {
    let needle = format!("\"{key}\":\"");
    let start = json.find(&needle)? + needle.len();
    let rest = &json[start..];
    let end = rest.find('"')?;
    Some(rest[..end].to_string())
}

impl ServerState {
    /// Persist the player's latest cruise/garage vehicle configuration into
    /// `player_data/<username>@<userid>/vehicle.json` and update the in-memory HTTP cache.
    pub(crate) fn save_player_vehicle_data(&self, player_id: u32) {
        let snap = {
            let players = match self.players.lock() {
                Ok(p) => p,
                Err(_) => return,
            };
            players.get(&player_id).map(|p| {
                (
                    p.user_id.clone(),
                    p.nickname.clone(),
                    p.veh_model.clone(),
                    p.paint_finish,
                    p.paint_color,
                    p.rim_id,
                    p.veh_custom.clone(),
                    p.veh_rev.clone(),
                )
            })
        };
        let Some((user_id, nickname, model, fin, col, rim, custom_b64, rev)) = snap else {
            return;
        };
        if model.is_empty() || !is_valid_user_id(&user_id) || rev.is_empty() {
            return;
        }
        let safe_user = sanitize_folder_part(&nickname, "Player", 24);
        let folder = format!("{safe_user}@{user_id}");
        let json = build_vehicle_json(&user_id, &nickname, &rev, &model, fin, col, rim, &custom_b64);

        if let Ok(mut cache) = self.vehicle_cache.lock() {
            cache.insert(
                user_id.clone(),
                CachedVehicleJson {
                    folder: folder.clone(),
                    rev,
                    json: json.clone(),
                },
            );
        }

        if cfg!(test) {
            return;
        }

        // Write atomically to player_data/<username>@<userid>/vehicle.json
        let base_dir = PathBuf::from("player_data");
        let dir_path = base_dir.join(&folder);
        if std::fs::create_dir_all(&dir_path).is_err() {
            return;
        }
        let tmp_path = dir_path.join("vehicle.json.tmp");
        let final_path = dir_path.join("vehicle.json");
        if let Ok(mut f) = std::fs::OpenOptions::new()
            .create(true)
            .write(true)
            .truncate(true)
            .open(&tmp_path)
        {
            if f.write_all(json.as_bytes()).is_ok() {
                let _ = f.flush();
                drop(f);
                let _ = std::fs::rename(&tmp_path, &final_path);
            }
        }
    }

    /// Resolve a player's saved `vehicle.json` by 8-digit `user_id` or `username@userid` folder.
    pub(crate) fn load_player_vehicle_json(&self, id_or_folder: &str) -> Option<(String, String)> {
        let trimmed = id_or_folder.trim();
        if trimmed.is_empty() || trimmed.contains("..") || trimmed.contains('/') || trimmed.contains('\\') {
            return None;
        }

        let target_uid = if is_valid_user_id(trimmed) {
            Some(trimmed)
        } else {
            trimmed.rsplit_once('@').and_then(|(_, u)| is_valid_user_id(u).then_some(u))
        };

        if let Ok(cache) = self.vehicle_cache.lock() {
            if let Some(uid) = target_uid {
                if let Some(entry) = cache.get(uid) {
                    return Some((entry.rev.clone(), entry.json.clone()));
                }
            }
            for entry in cache.values() {
                if entry.folder.eq_ignore_ascii_case(trimmed) {
                    return Some((entry.rev.clone(), entry.json.clone()));
                }
            }
        }

        // Disk fallback (survives server restarts!)
        let base_dir = PathBuf::from("player_data");
        if !base_dir.is_dir() {
            return None;
        }
        let direct = base_dir.join(trimmed).join("vehicle.json");
        let found_path = if direct.is_file() {
            Some(direct)
        } else if let Some(uid) = target_uid {
            let suffix = format!("@{uid}");
            std::fs::read_dir(&base_dir).ok().and_then(|rd| {
                rd.flatten()
                    .filter(|e| e.file_type().map(|t| t.is_dir()).unwrap_or(false))
                    .find(|e| e.file_name().to_string_lossy().ends_with(&suffix))
                    .map(|e| e.path().join("vehicle.json"))
                    .filter(|p| p.is_file())
            })
        } else {
            None
        }?;

        let json = std::fs::read_to_string(&found_path).ok()?;
        let rev = extract_json_string_field(&json, "rev").unwrap_or_else(|| "disk".to_string());
        if let Some(uid) = target_uid {
            let folder = found_path
                .parent()
                .and_then(|p| p.file_name())
                .map(|n| n.to_string_lossy().to_string())
                .unwrap_or_default();
            if let Ok(mut cache) = self.vehicle_cache.lock() {
                cache.insert(
                    uid.to_string(),
                    CachedVehicleJson {
                        folder,
                        rev: rev.clone(),
                        json: json.clone(),
                    },
                );
            }
        }
        Some((rev, json))
    }

    /// Realtime WebSocket vehicle data picker (`VEH_GET <uid_or_pid> [pid_hint]`).
    /// Responds directly on the open WSS socket with `VEH_JSON <pid> <uid> <rev> <single_line_json>`
    /// (zero extra HTTP connections, instant cache hydration).
    pub(crate) fn handle_veh_get(&self, requester_id: u32, arg: &str) {
        let mut tokens = arg.split_whitespace();
        let key = tokens.next().unwrap_or("").trim();
        let pid_hint = tokens.next().and_then(|s| s.parse::<u32>().ok()).unwrap_or(0);
        if key.is_empty() {
            return;
        }

        // First resolve live player_id & user_id if the target is currently online.
        let mut resolved_pid = pid_hint;
        let mut resolved_uid = if is_valid_user_id(key) {
            key.to_string()
        } else {
            String::new()
        };
        let mut live_fallback: Option<(u32, String, u8, u8, u16, String)> = None;
        if let Ok(players) = self.players.lock() {
            if is_valid_user_id(key) {
                if let Some((&pid, pl)) = players.iter().find(|(_, p)| p.user_id == key) {
                    resolved_pid = pid;
                    if !pl.veh_model.is_empty() {
                        live_fallback = Some((
                            pid,
                            pl.veh_model.clone(),
                            pl.paint_finish,
                            pl.paint_color,
                            pl.rim_id,
                            pl.veh_custom.clone(),
                        ));
                    }
                }
            } else if let Ok(pid_num) = key.parse::<u32>() {
                resolved_pid = pid_num;
                if let Some(pl) = players.get(&pid_num) {
                    if is_valid_user_id(&pl.user_id) {
                        resolved_uid = pl.user_id.clone();
                    }
                    if !pl.veh_model.is_empty() {
                        live_fallback = Some((
                            pid_num,
                            pl.veh_model.clone(),
                            pl.paint_finish,
                            pl.paint_color,
                            pl.rim_id,
                            pl.veh_custom.clone(),
                        ));
                    }
                }
            }
        }

        if is_valid_user_id(&resolved_uid) {
            if let Some((rev, json)) = self.load_player_vehicle_json(&resolved_uid) {
                let single_line = json.trim();
                self.send_to_player(
                    requester_id,
                    &format!("VEH_JSON {resolved_pid} {resolved_uid} {rev} {single_line}"),
                );
                return;
            }
        }
        if let Some((pid, model, fin, col, rim, custom)) = live_fallback {
            self.send_to_player(
                requester_id,
                &format_peer_veh(pid, &model, fin, col, rim, &custom),
            );
        }
    }

    /// Broadcast a player's vehicle update to everyone else in `room_id`:
    /// cache-capable clients receive a compact `PEER_VEH_REF` (~55 bytes) so they load `vehicle.json`
    /// asynchronously from local disk cache or HTTP; legacy clients still receive full `PEER_VEH`.
    pub(crate) fn broadcast_peer_vehicle(&self, room_id: u32, sender_id: u32) {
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
                    .filter(|&id| id != sender_id)
                    .collect(),
                None => return,
            }
        };
        if let Ok(mut players) = self.players.lock() {
            let sender_snap = players.get(&sender_id).map(|p| {
                (
                    p.user_id.clone(),
                    p.veh_rev.clone(),
                    p.veh_model.clone(),
                    p.paint_finish,
                    p.paint_color,
                    p.rim_id,
                    p.veh_custom.clone(),
                )
            });
            let Some((uid, rev, model, fin, col, rim, custom)) = sender_snap else {
                return;
            };
            if model.is_empty() {
                return;
            }
            let can_ref = is_valid_user_id(&uid) && !rev.is_empty() && !custom.is_empty();
            let ref_line = if can_ref {
                Some(format_peer_veh_ref(sender_id, &uid, &rev, &model, fin, col, rim))
            } else {
                None
            };
            let full_line = format_peer_veh(sender_id, &model, fin, col, rim, &custom);
            for pid in recipients {
                if let Some(p) = players.get_mut(&pid) {
                    if p.veh_cache_capable {
                        if let Some(ref rl) = ref_line {
                            p.write_text(rl);
                            continue;
                        }
                    }
                    p.write_text(&full_line);
                }
            }
        }
    }
}
