//! City room membership: joining, leaving and player removal.

use std::sync::atomic::Ordering;

use crate::config::MAX_ROOM_PLAYERS;
use crate::protocol::{
    format_peer_veh, format_peer_veh_ref, format_room_model, format_room_model_ref,
    is_valid_user_id, sanitize_token, Transport,
};

use super::{RaceLobby, Room, ServerState};

const MAX_RACE_LOBBY_PLAYERS: usize = 8;

fn sanitize_lobby_nick(raw: &str, fallback_id: u32) -> String {
    let cleaned: String = raw
        .trim()
        .chars()
        .filter(|c| !c.is_control() && *c != ',' && *c != ':')
        .map(|c| if c.is_whitespace() { '_' } else { c })
        .take(24)
        .collect();
    if cleaned.is_empty() {
        format!("Player{fallback_id}")
    } else {
        cleaned
    }
}

impl ServerState {
    fn format_race_lobby_line(&self, lobby: &RaceLobby) -> String {
        let member_str: String = self
            .players
            .lock()
            .map(|players| {
                lobby
                    .members
                    .iter()
                    .map(|&pid| {
                        let nick = players
                            .get(&pid)
                            .map(|p| sanitize_lobby_nick(&p.nickname, pid))
                            .unwrap_or_else(|| format!("Player{pid}"));
                        format!("{pid}:{nick}")
                    })
                    .collect::<Vec<_>>()
                    .join(",")
            })
            .unwrap_or_else(|_| {
                lobby
                    .members
                    .iter()
                    .map(|&pid| format!("{pid}:Player{pid}"))
                    .collect::<Vec<_>>()
                    .join(",")
            });
        format!("RACE_LOBBY {} {} {}", lobby.race_id, lobby.host_id, member_str)
    }

    pub(crate) fn remove_player_from_race_lobbies(&self, player_id: u32, only_race_id: Option<u16>) {
        let mut updates: Vec<(u32, String)> = Vec::new();
        if let Ok(mut lobbies) = self.race_lobbies.lock() {
            let mut closed_keys: Vec<(u32, u16)> = Vec::new();
            let mut changed_lobbies: Vec<RaceLobby> = Vec::new();
            for (&key, lobby) in lobbies.iter_mut() {
                if let Some(target_rid) = only_race_id {
                    if lobby.race_id != target_rid {
                        continue;
                    }
                }
                if let Some(pos) = lobby.members.iter().position(|&id| id == player_id) {
                    lobby.members.remove(pos);
                    if lobby.members.is_empty() {
                        closed_keys.push(key);
                    } else {
                        if lobby.host_id == player_id {
                            lobby.host_id = lobby.members[0];
                        }
                        changed_lobbies.push(lobby.clone());
                    }
                }
            }
            for key in closed_keys {
                lobbies.remove(&key);
                updates.push((key.0, format!("RACE_LOBBY_CLOSED {}", key.1)));
            }
            drop(lobbies);
            for lobby in changed_lobbies {
                let line = self.format_race_lobby_line(&lobby);
                updates.push((lobby.room_id, line));
            }
        }
        for (room_id, line) in updates {
            self.broadcast_room(room_id, None, &line);
        }
    }

    pub(crate) fn join_or_create_race_lobby(
        &self,
        player_id: u32,
        race_id: u16,
        city: Option<i8>,
        loc_idx: Option<i16>,
    ) {
        if race_id == 0 {
            self.send_to_player(player_id, "ERR invalid_race_id");
            return;
        }
        let room_id = match self
            .players
            .lock()
            .ok()
            .and_then(|p| p.get(&player_id).and_then(|pl| pl.room_id))
        {
            Some(rid) => rid,
            None => {
                self.send_to_player(player_id, "ERR not_in_city");
                return;
            }
        };

        // Leave any OTHER race lobby first so a player can only wait in one race room at a time.
        let mut old_updates: Vec<(u32, String)> = Vec::new();
        let lobby_snap = {
            let mut lobbies = match self.race_lobbies.lock() {
                Ok(l) => l,
                Err(_) => return,
            };
            let mut closed_keys: Vec<(u32, u16)> = Vec::new();
            let mut changed_old: Vec<RaceLobby> = Vec::new();
            for (&key, lobby) in lobbies.iter_mut() {
                if key == (room_id, race_id) {
                    continue;
                }
                if let Some(pos) = lobby.members.iter().position(|&id| id == player_id) {
                    lobby.members.remove(pos);
                    if lobby.members.is_empty() {
                        closed_keys.push(key);
                    } else {
                        if lobby.host_id == player_id {
                            lobby.host_id = lobby.members[0];
                        }
                        changed_old.push(lobby.clone());
                    }
                }
            }
            for key in closed_keys {
                lobbies.remove(&key);
                old_updates.push((key.0, format!("RACE_LOBBY_CLOSED {}", key.1)));
            }

            let entry = lobbies
                .entry((room_id, race_id))
                .or_insert_with(|| RaceLobby {
                    room_id,
                    race_id,
                    host_id: player_id,
                    members: Vec::new(),
                    city,
                    loc_idx,
                });
            if entry.city.is_none() && city.is_some() {
                entry.city = city;
            }
            if entry.loc_idx.is_none() && loc_idx.is_some() {
                entry.loc_idx = loc_idx;
            }
            if !entry.members.contains(&player_id) {
                if entry.members.len() >= MAX_RACE_LOBBY_PLAYERS {
                    drop(lobbies);
                    self.send_to_player(player_id, "ERR race_room_full");
                    return;
                }
                entry.members.push(player_id);
                if entry.members.len() == 1 {
                    entry.host_id = player_id;
                }
            }
            let snap = entry.clone();
            drop(lobbies);
            for old in changed_old {
                old_updates.push((old.room_id, self.format_race_lobby_line(&old)));
            }
            snap
        };

        for (rid, line) in old_updates {
            self.broadcast_room(rid, None, &line);
        }
        let line = self.format_race_lobby_line(&lobby_snap);
        println!(
            "[RACE_LOBBY room={room_id} race={race_id}] host=#{} members={:?}",
            lobby_snap.host_id, lobby_snap.members
        );
        self.broadcast_room(room_id, None, &line);
    }

    pub(crate) fn start_race_lobby(&self, player_id: u32, race_id: u16) {
        let room_id = match self
            .players
            .lock()
            .ok()
            .and_then(|p| p.get(&player_id).and_then(|pl| pl.room_id))
        {
            Some(rid) => rid,
            None => {
                self.send_to_player(player_id, "ERR not_in_city");
                return;
            }
        };

        let started_lobby = {
            let mut lobbies = match self.race_lobbies.lock() {
                Ok(l) => l,
                Err(_) => return,
            };
            match lobbies.get(&(room_id, race_id)) {
                Some(l) if l.host_id == player_id => lobbies.remove(&(room_id, race_id)),
                Some(_) => {
                    drop(lobbies);
                    self.send_to_player(player_id, "ERR not_race_host");
                    return;
                }
                None => {
                    drop(lobbies);
                    self.send_to_player(player_id, "ERR race_lobby_not_found");
                    return;
                }
            }
        };

        if let Some(lobby) = started_lobby {
            let ids_csv: String = lobby
                .members
                .iter()
                .map(|id| id.to_string())
                .collect::<Vec<_>>()
                .join(",");
            println!(
                "[RACE_START room={room_id} race={race_id}] host=#{} starting for members={ids_csv}",
                lobby.host_id
            );
            if lobby.members.len() > 1 {
                if let Ok(mut active) = self.active_race_players.lock() {
                    for &mid in &lobby.members {
                        active.insert(mid, (room_id, lobby.race_id));
                    }
                }
            }
            if let (Some(c), Some(loc)) = (lobby.city, lobby.loc_idx) {
                self.broadcast_room(
                    room_id,
                    None,
                    &format!("STATE {} RL_META {} {} {}", lobby.host_id, lobby.race_id, c, loc),
                );
            }
            self.broadcast_room(
                room_id,
                None,
                &format!("RACE_START {} {} {}", lobby.race_id, lobby.host_id, ids_csv),
            );
            self.broadcast_room(room_id, None, &format!("RACE_LOBBY_CLOSED {}", lobby.race_id));
        }
    }

    pub(crate) fn end_player_active_race(&self, player_id: u32) {
        if let Ok(mut active) = self.active_race_players.lock() {
            active.remove(&player_id);
        }
    }

    pub(crate) fn leave_room(&self, player_id: u32) -> Option<u32> {
        self.remove_player_from_race_lobbies(player_id, None);
        self.end_player_active_race(player_id);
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

        if let Ok(mut ts) = self.track_store.lock() {
            ts.finalize_player(player_id, true);
        }
        if let Ok(mut rev_map) = self.bot_auth_revoked.lock() {
            if rev_map.get(&room_id).copied() == Some(player_id) {
                rev_map.remove(&room_id);
            }
        }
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

    /// Send active room vehicle manifest (`ROOM_MODELS <city> [room_tag]`) BEFORE the client finishes
    /// loading a city so MC3 can preload exact opponent `vp_*` archives on the loading screen.
    pub(crate) fn send_room_models_manifest(&self, requester_id: u32, args_raw: &str) {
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

        let member_ids: Vec<u32> = self
            .rooms
            .lock()
            .ok()
            .and_then(|rooms| {
                rooms
                    .values()
                    .find(|r| r.name == city_room_name)
                    .map(|r| r.members.clone())
            })
            .unwrap_or_default();

        let (self_cache_capable, entries): (
            bool,
            Vec<(u32, String, String, String, u8, u8, u16, String)>,
        ) = match self.players.lock() {
            Ok(players) => {
                let cap = players
                    .get(&requester_id)
                    .map(|p| p.veh_cache_capable)
                    .unwrap_or(false);
                let list = member_ids
                    .into_iter()
                    .filter(|&pid| pid != requester_id)
                    .filter_map(|pid| {
                        let pl = players.get(&pid)?;
                        if pl.transport == Transport::Bot || pl.veh_model.is_empty() {
                            return None;
                        }
                        Some((
                            pid,
                            pl.user_id.clone(),
                            pl.veh_rev.clone(),
                            pl.veh_model.clone(),
                            pl.paint_finish,
                            pl.paint_color,
                            pl.rim_id,
                            pl.veh_custom.clone(),
                        ))
                    })
                    .collect();
                (cap, list)
            }
            Err(_) => (false, Vec::new()),
        };

        self.send_to_player(requester_id, &format!("ROOM_MODELS_BEGIN {city}"));
        for (pid, uid, rev, model, fin, col, rim, custom) in entries {
            if self_cache_capable && is_valid_user_id(&uid) && !rev.is_empty() && !custom.is_empty()
            {
                self.send_to_player(
                    requester_id,
                    &format_room_model_ref(pid, &uid, &rev, &model, fin, col, rim),
                );
            } else {
                self.send_to_player(
                    requester_id,
                    &format_room_model(pid, &model, fin, col, rim, &custom),
                );
            }
        }
        self.send_to_player(requester_id, &format!("ROOM_MODELS_END {city}"));
    }

    pub(crate) fn join_city(&self, player_id: u32, args_raw: &str) {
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

        let (nick, self_uid, self_cache_capable, has_self_veh, peer_info): (
            String,
            String,
            bool,
            bool,
            Vec<(u32, String, String, String, String, u8, u8, u16, String)>,
        ) = {
            let mut players = match self.players.lock() {
                Ok(p) => p,
                Err(_) => return,
            };
            let (nick, self_uid, self_cache_capable, has_self_veh) = if let Some(p) = players.get_mut(&player_id) {
                p.room_id = Some(room_id);
                (p.nickname.clone(), p.user_id.clone(), p.veh_cache_capable, !p.veh_model.is_empty())
            } else {
                (format!("Player{player_id}"), String::new(), false, false)
            };
            let info = existing_members
                .iter()
                .filter_map(|&pid| {
                    players.get(&pid).map(|pl| {
                        (
                            pid,
                            pl.nickname.clone(),
                            pl.user_id.clone(),
                            pl.veh_rev.clone(),
                            pl.veh_model.clone(),
                            pl.paint_finish,
                            pl.paint_color,
                            pl.rim_id,
                            pl.veh_custom.clone(),
                        )
                    })
                })
                .collect();
            (nick, self_uid, self_cache_capable, has_self_veh, info)
        };

        let count = peer_info.len() + 1;
        let scope = if room_tag.is_empty() { "public" } else { room_tag.as_str() };
        println!("[CRUISE:{city}/{scope}] Player #{player_id} ({nick}) joined room #{room_id} ({count} in room)");
        self.send_to_player(player_id, &format!("CITY_JOINED {room_id} {city} {count}"));
        for (pid, pnick, puid, prev, pmodel, pfin, pcol, prim, pcustom) in peer_info {
            self.send_to_player(player_id, &format!("PEER {pid} {pnick}"));
            if is_valid_user_id(&puid) {
                self.send_to_player(player_id, &format!("PEER_UID {pid} {puid}"));
            }
            if !pmodel.is_empty() {
                if self_cache_capable && is_valid_user_id(&puid) && !prev.is_empty() && !pcustom.is_empty() {
                    self.send_to_player(
                        player_id,
                        &format_peer_veh_ref(pid, &puid, &prev, &pmodel, pfin, pcol, prim),
                    );
                } else {
                    self.send_to_player(
                        player_id,
                        &format_peer_veh(pid, &pmodel, pfin, pcol, prim, &pcustom),
                    );
                }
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
        let existing_lobbies: Vec<RaceLobby> = self
            .race_lobbies
            .lock()
            .map(|lobbies| {
                lobbies
                    .values()
                    .filter(|l| l.room_id == room_id && !l.members.is_empty())
                    .cloned()
                    .collect()
            })
            .unwrap_or_default();
        for lobby in existing_lobbies {
            let line = self.format_race_lobby_line(&lobby);
            self.send_to_player(player_id, &line);
            if let (Some(c), Some(loc)) = (lobby.city, lobby.loc_idx) {
                self.send_to_player(
                    player_id,
                    &format!("STATE {} RL_META {} {} {}", lobby.host_id, lobby.race_id, c, loc),
                );
            }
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
        if has_self_veh {
            self.broadcast_peer_vehicle(room_id, player_id);
        }
        self.upsert_player_history(player_id, false);
        self.refresh_bot_authority(room_id);
        self.broadcast_city_counts();
    }

    pub(crate) fn remove_player(&self, player_id: u32) {
        self.leave_room(player_id);
        if let Ok(mut far_map) = self.spatial_far_sent.lock() {
            far_map.retain(|&(s, r), _| s != player_id && r != player_id);
        }
        let removed = self.players.lock().ok().and_then(|mut p| p.remove(&player_id));
        if let Some(mut p) = removed {
            p.close_writer();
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
}
