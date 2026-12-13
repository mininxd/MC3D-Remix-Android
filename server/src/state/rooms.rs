//! City room membership: joining, leaving and player removal.

use std::sync::atomic::Ordering;

use crate::config::MAX_ROOM_PLAYERS;
use crate::protocol::{
    format_peer_veh, is_valid_user_id, sanitize_token, Transport,
};

use super::{Room, ServerState};

impl ServerState {
    pub(crate) fn leave_room(&self, player_id: u32) -> Option<u32> {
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
