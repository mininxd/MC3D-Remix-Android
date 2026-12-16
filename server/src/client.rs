use std::io::{BufRead, BufReader, Write};
use std::net::{SocketAddr, TcpStream, UdpSocket};
use std::sync::atomic::Ordering;
use std::sync::Arc;
use std::time::{Duration, Instant};

use crate::config::{
    COMPACT_POSE_MAGIC, HTTP_RATE_LIMIT_WINDOW_SECS, MAX_BOTS_PER_CITY, MAX_ROOM_PLAYERS,
    UDP_ACK_MAGIC, UDP_HELLO_MAGIC, UDP_MAGIC, UDP_RELAY_MAGIC,
};
use crate::diagnostics::{build_http_all_diagnostics_zip, build_http_player_diagnostic_zip};
use crate::peer_writer::PeerWriter;
use crate::protocol::{
    is_valid_user_id, read_ws_frame, sanitize_custom_b64, sanitize_token,
    ws_accept_key, Transport, WsFrame,
};
use crate::rate_limit::extract_http_client_ip;
use crate::state::{compute_vehicle_rev, Player, Room, ServerState};

pub(crate) fn dispatch_text_command(state: &ServerState, player_id: u32, tag: &str, raw: &str) -> bool {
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
            state.save_player_vehicle_data(player_id);
            state.upsert_player_history(player_id, false);
            if let Some(rid) = room_id {
                state.broadcast_room(rid, Some(player_id), &format!("PEER_UID {player_id} {uid}"));
            }
        }
        "VEH_CACHE" => {
            let enabled = arg.trim() != "0";
            if let Ok(mut players) = state.players.lock() {
                if let Some(p) = players.get_mut(&player_id) {
                    p.veh_cache_capable = enabled;
                }
            }
        }
        "VEH_GET" => {
            state.handle_veh_get(player_id, arg);
        }
        "ROOM_MODELS" => {
            // Pre-join manifest disabled: only sync vehicles for peers connected in the same room.
            let city = sanitize_token(
                arg.split_whitespace().next().unwrap_or("SanDiego"),
                "SanDiego",
                24,
            );
            state.send_to_player(player_id, &format!("ROOM_MODELS_BEGIN {city}"));
            state.send_to_player(player_id, &format!("ROOM_MODELS_END {city}"));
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
            let rev = compute_vehicle_rev(&model, paint_finish, paint_color, rim_id, &custom_b64);
            let (room_id, changed) = if let Ok(mut players) = state.players.lock() {
                if let Some(p) = players.get_mut(&player_id) {
                    let changed = p.veh_rev != rev || p.veh_model != model;
                    p.veh_model = model.clone();
                    p.paint_finish = paint_finish;
                    p.paint_color = paint_color;
                    p.rim_id = rim_id;
                    p.veh_custom = custom_b64.clone();
                    p.veh_rev = rev;
                    (p.room_id, changed)
                } else {
                    (None, false)
                }
            } else {
                (None, false)
            };
            if changed {
                state.save_player_vehicle_data(player_id);
                if let Some(rid) = room_id {
                    state.broadcast_peer_vehicle(rid, player_id);
                }
                state.upsert_player_history(player_id, false);
            }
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
        "RACE_JOIN" => {
            let mut parts = arg.split_whitespace();
            let race_id = parts
                .next()
                .and_then(|s| s.parse::<u16>().ok())
                .unwrap_or(0);
            let city = parts.next().and_then(|s| s.parse::<i8>().ok());
            let loc_idx = parts.next().and_then(|s| s.parse::<i16>().ok());
            state.join_or_create_race_lobby(player_id, race_id, city, loc_idx);
        }
        "RACE_LEAVE" => {
            let race_id = arg
                .split_whitespace()
                .next()
                .and_then(|s| s.parse::<u16>().ok())
                .filter(|&v| v > 0);
            state.remove_player_from_race_lobbies(player_id, race_id);
        }
        "RACE_START" => {
            let race_id = arg
                .split_whitespace()
                .next()
                .and_then(|s| s.parse::<u16>().ok())
                .unwrap_or(0);
            state.start_race_lobby(player_id, race_id);
        }
        "RACE_END" => {
            state.end_player_active_race(player_id);
        }
        "CHAT" => {
            let msg = sanitize_token(arg, "", 160);
            if msg.is_empty() {
                return true;
            }
            let (raw_nick, room_id) = state
                .players
                .lock()
                .ok()
                .and_then(|p| p.get(&player_id).map(|pl| (pl.nickname.clone(), pl.room_id)))
                .unwrap_or_else(|| (format!("Player{player_id}"), None));
            let nick = crate::protocol::sanitize_chat_nick(&raw_nick, player_id);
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

/// Dead-peer cutoff. Idle but healthy clients (no bots/peers => no traffic) are kept alive by the
/// server's own 15 s WS ping (clients answer with a pong), so this only fires on truly dead sockets.
const IDLE_READ_TIMEOUT_SECS: u64 = 120;

pub(crate) fn run_ws_keepalive(state: Arc<ServerState>) {
    loop {
        std::thread::sleep(Duration::from_secs(15));
        if let Ok(players) = state.players.lock() {
            for p in players.values() {
                if p.transport == Transport::WebSocket {
                    if let Some(w) = p.writer.as_ref() {
                        w.send_ws_ping();
                    }
                }
            }
        }
    }
}

pub(crate) fn handle_client(stream: TcpStream, addr: SocketAddr, state: Arc<ServerState>) {
    let _ = stream.set_nodelay(true);
    let _ = stream.set_read_timeout(Some(Duration::from_secs(IDLE_READ_TIMEOUT_SECS)));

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

            if path == "/player_data/vehicle.json" || path.starts_with("/player_data/") {
                let mut key_opt: Option<String> = None;
                if path == "/player_data/vehicle.json" {
                    if let Some(qs) = raw_query {
                        for pair in qs.split('&') {
                            if let Some((k, v)) = pair.split_once('=') {
                                if k.eq_ignore_ascii_case("id") {
                                    key_opt = Some(crate::protocol::url_decode(v));
                                    break;
                                }
                            }
                        }
                    }
                } else if let Some(rest) = path.strip_prefix("/player_data/") {
                    if let Some(folder) = rest.strip_suffix("/vehicle.json") {
                        key_opt = Some(crate::protocol::url_decode(folder));
                    }
                }
                if let Some(key) = key_opt {
                    if let Some((rev, json_body)) = state.load_player_vehicle_json(&key) {
                        let resp_head = format!(
                            "HTTP/1.1 200 OK\r\nContent-Type: application/json; charset=utf-8\r\nETag: \"{rev}\"\r\n{rate_headers}Access-Control-Allow-Origin: *\r\nCache-Control: public, max-age=60\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                            json_body.len()
                        );
                        let _ = writer.write_all(resp_head.as_bytes());
                        if !method.eq_ignore_ascii_case("HEAD") {
                            let _ = writer.write_all(json_body.as_bytes());
                        }
                        return;
                    }
                }
                let not_found = "{\"error\":\"vehicle_not_found\"}\n";
                let resp_head = format!(
                    "HTTP/1.1 404 Not Found\r\nContent-Type: application/json; charset=utf-8\r\n{rate_headers}Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                    not_found.len()
                );
                let _ = writer.write_all(resp_head.as_bytes());
                if !method.eq_ignore_ascii_case("HEAD") {
                    let _ = writer.write_all(not_found.as_bytes());
                }
                return;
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
                    writer: Some(PeerWriter::spawn(writer, transport == Transport::WebSocket)),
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

pub(crate) fn run_udp_relay(bind_addr: String, state: Arc<ServerState>) {
    let socket = match UdpSocket::bind(&bind_addr) {
        Ok(s) => Arc::new(s),
        Err(e) => {
            eprintln!("[UDP] Failed to bind {bind_addr}: {e}");
            return;
        }
    };
    if let Ok(mut guard) = state.udp_socket.lock() {
        *guard = Some(Arc::clone(&socket));
    }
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

        // UDP side-channel registration & keepalive: `MC3H` + u32 player_id -> replies `MC3A` + u32 player_id.
        if len >= 8 && &buf[..4] == UDP_HELLO_MAGIC {
            let player_id = u32::from_le_bytes([buf[4], buf[5], buf[6], buf[7]]);
            let known = if let Ok(mut players) = state.players.lock() {
                if let Some(p) = players.get_mut(&player_id) {
                    p.udp_addr = Some(src);
                    true
                } else {
                    false
                }
            } else {
                false
            };
            if known {
                let mut ack = [0u8; 8];
                ack[..4].copy_from_slice(UDP_ACK_MAGIC);
                ack[4..8].copy_from_slice(&player_id.to_le_bytes());
                let _ = socket.send_to(&ack, src);
            }
            continue;
        }

        // Hybrid UDP/WSS pose envelope: `MC3U` + u32 room_id + u32 player_id + <inner MC3Q/MC3D pose>.
        // Relays over UDP to UDP-capable peers AND falls back transparently to WSS for WSS-only peers!
        if len >= 60 && &buf[..4] == UDP_RELAY_MAGIC {
            let player_id = u32::from_le_bytes([buf[8], buf[9], buf[10], buf[11]]);
            let inner = &buf[12..len];
            let valid_inner = (inner.len() >= 48 && &inner[..4] == COMPACT_POSE_MAGIC)
                || (inner.len() >= 64 && &inner[..4] == UDP_MAGIC);
            if valid_inner {
                let known = if let Ok(mut players) = state.players.lock() {
                    if let Some(p) = players.get_mut(&player_id) {
                        p.udp_addr = Some(src);
                        true
                    } else {
                        false
                    }
                } else {
                    false
                };
                if known {
                    state.broadcast_room_binary(player_id, inner);
                }
            }
            continue;
        }

        // Legacy raw UDP relay (`MC3D` + u32 room_id + u32 player_id + ...)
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
