//! JSON bodies for the HTTP status endpoints.


use crate::protocol::{
    format_uptime_human, json_escape, slug_alnum_lower, url_decode, Transport,
};

use super::{PlayerRecord, ServerState};

impl ServerState {
    pub(crate) fn build_http_server_info_json(&self) -> String {
        let uptime_secs = self.started_at.elapsed().as_secs();
        let uptime_human = format_uptime_human(uptime_secs);
        let (total, humans, bots) = self
            .players
            .lock()
            .map(|players| {
                let mut h = 0usize;
                let mut b = 0usize;
                for p in players.values() {
                    if p.transport == Transport::Bot {
                        b += 1;
                    } else {
                        h += 1;
                    }
                }
                (players.len(), h, b)
            })
            .unwrap_or((0, 0, 0));

        let (mut sd, mut atl, mut det, mut tok) = (0usize, 0usize, 0usize, 0usize);
        let mut rooms_active = 0usize;
        if let Ok(rooms) = self.rooms.lock() {
            for r in rooms.values() {
                let n = r.members.len();
                if n == 0 {
                    continue;
                }
                rooms_active += 1;
                match r.city.to_ascii_lowercase().as_str() {
                    "sandiego" | "san_diego" => sd += n,
                    "atlanta" => atl += n,
                    "detroit" => det += n,
                    "tokyo" => tok += n,
                    _ => {}
                }
            }
        }
        let recent_count = self
            .player_history
            .lock()
            .map(|h| h.len().min(50))
            .unwrap_or(0);

        format!(
            "{{\"server\":\"mc3dr-server\",\"version\":\"0.3.0\",\"status\":\"online\",\"uptime_seconds\":{uptime_secs},\"uptime_human\":\"{}\",\"online_total\":{total},\"online_humans\":{humans},\"online_bots\":{bots},\"cities\":{{\"SanDiego\":{sd},\"Atlanta\":{atl},\"Detroit\":{det},\"Tokyo\":{tok}}},\"rooms_active\":{rooms_active},\"recent_players_count\":{recent_count}}}\n",
            json_escape(&uptime_human)
        )
    }

    pub(crate) fn build_http_players_json(&self, query_id: Option<&str>) -> (u16, String) {
        let records = self.collect_live_player_records();
        if let Some(raw_q) = query_id {
            let decoded = url_decode(raw_q).trim().to_string();
            let norm_q = slug_alnum_lower(&decoded);
            if norm_q.is_empty() {
                return (
                    400,
                    "{\"error\":\"empty_id_parameter\",\"usage\":\"/players?id=mininxd1234\"}\n".to_string(),
                );
            }
            let mut scored: Vec<(u8, u64, &PlayerRecord)> = Vec::new();
            for rec in &records {
                let full_handle = rec.handle();
                let short_handle = rec.short_handle();
                let uname = slug_alnum_lower(&rec.username);
                let uid = rec.user_id.as_str();
                let sid = rec.short_id();

                let rank = if norm_q == full_handle || (!uid.is_empty() && norm_q == uid) {
                    Some(0u8)
                } else if !short_handle.is_empty() && norm_q == short_handle {
                    Some(1u8)
                } else if norm_q == uname || (!sid.is_empty() && norm_q == sid) {
                    Some(2u8)
                } else if (!full_handle.is_empty() && full_handle.starts_with(&norm_q))
                    || (!uid.is_empty() && uid.starts_with(&norm_q))
                {
                    Some(3u8)
                } else {
                    None
                };
                if let Some(r) = rank {
                    scored.push((r, rec.last_seen_unix, rec));
                }
            }
            scored.sort_by(|a, b| {
                a.0.cmp(&b.0)
                    .then_with(|| b.2.online.cmp(&a.2.online))
                    .then_with(|| b.1.cmp(&a.1))
            });
            if let Some((_, _, best)) = scored.first() {
                let matches_count = scored.len();
                let body = format!(
                    "{{\"query\":\"{}\",\"matches_count\":{matches_count},\"player\":{}}}\n",
                    json_escape(&decoded),
                    best.to_json()
                );
                return (200, body);
            }
            return (
                404,
                format!(
                    "{{\"error\":\"player_not_found\",\"query\":\"{}\"}}\n",
                    json_escape(&decoded)
                ),
            );
        }

        let online_humans = records.iter().filter(|r| r.online).count();
        let top50: Vec<String> = records.iter().take(50).map(|r| r.to_json()).collect();
        let body = format!(
            "{{\"count\":{},\"limit\":50,\"online_humans\":{online_humans},\"players\":[{}]}}\n",
            top50.len(),
            top50.join(",")
        );
        (200, body)
    }
}
