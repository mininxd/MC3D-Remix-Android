//! Persistent player history records (live + recently seen players).

use std::collections::HashMap;

use crate::protocol::{
    is_valid_user_id, unix_now_secs, Transport,
};

use super::{Player, PlayerRecord, ServerState};

impl ServerState {
    pub(crate) fn record_key_for(player_id: u32, user_id: &str) -> String {
        if is_valid_user_id(user_id) {
            user_id.to_string()
        } else {
            format!("session_{player_id}")
        }
    }

    pub(crate) fn upsert_player_history(&self, player_id: u32, is_new_session: bool) {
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

    pub(crate) fn finalize_player_history(&self, p: &Player) {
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

    pub(crate) fn collect_live_player_records(&self) -> Vec<PlayerRecord> {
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
}
