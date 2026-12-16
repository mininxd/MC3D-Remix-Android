//! Unit tests spanning several server modules.

use std::net::{IpAddr, SocketAddr};
use std::time::{Duration, Instant};

use crate::bots::{BotInfo, RoomAnchor};
use crate::config::{
    Config, Rng, DEFAULT_AUTOBOTS_PER_CITY, HTTP_RATE_LIMIT_MAX_REQUESTS,
    HTTP_RATE_LIMIT_WINDOW_SECS,
};
use crate::diagnostics::{
    build_http_all_diagnostics_zip_from_dir, build_zip_archive, crc32_ieee,
    filter_diagnostic_log_bytes, parse_csv_query_tokens,
};
use crate::protocol::{format_peer_veh, sanitize_custom_b64, should_forward_spatial, Transport};
use crate::rate_limit::{extract_http_client_ip, HttpRateLimiter};
use crate::state::{Player, Room, ServerState};
use crate::tracks::{load_tracks_file, save_tracks_file, TrackStore, MIN_COMMIT_POSES};

#[test]
fn crc32_ieee_matches_standard_vector() {
    assert_eq!(crc32_ieee(b"123456789"), 0xCBF4_3926);
    assert_eq!(crc32_ieee(b""), 0x0000_0000);
}

#[test]
fn zip_archive_contains_valid_headers_and_entries() {
    let entries = vec![
        ("mininxd@12345678/log.txt".to_string(), b"hello world\n".to_vec()),
        ("mininxd@12345678/network_log.txt".to_string(), b"connected ok\n".to_vec()),
    ];
    let zip = build_zip_archive(&entries);
    assert_eq!(&zip[0..4], b"PK\x03\x04");
    let eocd = zip.len() - 22;
    assert_eq!(&zip[eocd..eocd + 4], b"PK\x05\x06");
    assert_eq!(u16::from_le_bytes([zip[eocd + 10], zip[eocd + 11]]), 2);
}

#[test]
fn spatial_interest_management_filters_far_peers_and_keeps_fx_edges() {
    let now = Instant::now();
    // Near peers (< 1200m) always forward immediately
    let (allow, far) = should_forward_spatial(Some([0.0, 0.0, 0.0]), Some([100.0, 0.0, 50.0]), false, Some(now), now);
    assert!(allow && !far);

    // Far peers (> 1200m) throttle inside 125ms window
    let (allow_first, far_first) = should_forward_spatial(Some([0.0, 0.0, 0.0]), Some([1500.0, 0.0, 0.0]), false, None, now);
    assert!(allow_first && far_first);
    let (allow_mid, far_mid) = should_forward_spatial(
        Some([0.0, 0.0, 0.0]),
        Some([1500.0, 0.0, 0.0]),
        false,
        Some(now),
        now + Duration::from_millis(60),
    );
    assert!(!allow_mid && far_mid);
    let (allow_after, far_after) = should_forward_spatial(
        Some([0.0, 0.0, 0.0]),
        Some([1500.0, 0.0, 0.0]),
        false,
        Some(now),
        now + Duration::from_millis(140),
    );
    assert!(allow_after && far_after);

    // Discrete FX edge (e.g., Ghost Mode / siren / horn) bypasses far throttle immediately
    let (allow_fx, _) = should_forward_spatial(
        Some([0.0, 0.0, 0.0]),
        Some([1500.0, 0.0, 0.0]),
        true,
        Some(now),
        now + Duration::from_millis(20),
    );
    assert!(allow_fx);
}

#[test]
fn peer_veh_preserves_optional_custom_blob() {
    assert_eq!(
        format_peer_veh(7, "vp_is300_04", 2, 11, 45, ""),
        "PEER_VEH 7 vp_is300_04 2 11 45"
    );
    let clean = sanitize_custom_b64("QUJD+/01=!\n ");
    assert_eq!(clean, "QUJD+/01=");
    assert_eq!(
        format_peer_veh(7, "vp_is300_04", 2, 11, 45, &clean),
        "PEER_VEH 7 vp_is300_04 2 11 45 QUJD+/01="
    );
}

#[test]
fn autobot_flag_defaults_bots_when_count_omitted_and_moves_ai() {
    let standalone = Config::from_args_with_env(
        &["mc3dr-server".into(), "--autobot".into()],
        None, None, None, None, None, None,
    );
    assert!(standalone.autobot);
    assert_eq!(standalone.bots_per_city, DEFAULT_AUTOBOTS_PER_CITY);

    let zero_override = Config::from_args_with_env(
        &["mc3dr-server".into(), "--bot".into(), "0".into(), "--autobot".into()],
        None, None, None, None, None, None,
    );
    assert!(zero_override.autobot);
    assert_eq!(zero_override.bots_per_city, 0);

    let mut bot = BotInfo {
        player_id: 42,
        room_id: 1,
        city_id: 0,
        local_slot: 0,
        min_x: -750.0,
        max_x: 750.0,
        min_z: -750.0,
        max_z: 750.0,
        x: 0.0,
        y: 2.0,
        z: 0.0,
        yaw: 0.0,
        speed: 20.0,
        cruise_speed: 24.0,
        wp_x: 150.0,
        wp_z: 150.0,
        autobot: true,
        rng: Rng::from_seed(12345),
        seeded_near_player: true,
        mat34: [-1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 2.0, 0.0],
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
    let t0 = Instant::now();
    // Stalled client BOTS packets at 0 speed must suppress duplicate broadcasts while recent,
    // then automatically recover back to server road-grid AI once stalled > 2.5s.
    let parked = bot.mat34;
    assert!(bot.sync_from_client(parked, 0.0, t0));
    assert!(bot.tick_broadcast(0.05, true, None, t0 + Duration::from_millis(100)).is_none());
    // Host keeps streaming the same parked frame (native AI never drove the car).
    let mut t = t0;
    while t < t0 + Duration::from_secs(5) {
        t += Duration::from_millis(50);
        bot.sync_from_client(parked, 0.0, t);
        bot.tick_broadcast(0.05, true, None, t);
    }
    assert!(bot.host_stalled);
    assert!(bot.host_stall_pending);
    assert!(!bot.has_real_mat);

    // Further parked host frames must NOT yank the bot back; server AI keeps it moving.
    for _ in 0..40 {
        t += Duration::from_millis(50);
        assert!(!bot.sync_from_client(parked, 0.0, t));
        assert!(bot.tick_broadcast(0.05, true, None, t).is_some());
    }
    assert!(bot.speed >= 4.0);
    assert!(bot.x.abs() + bot.z.abs() > 10.0);
}

#[test]
fn http_rate_limiter_enforces_30_req_per_minute_per_ip() {
    let t0 = Instant::now();
    let mut limiter = HttpRateLimiter::new(
        HTTP_RATE_LIMIT_MAX_REQUESTS,
        Duration::from_secs(HTTP_RATE_LIMIT_WINDOW_SECS),
        16,
        t0,
    );
    let ip_a: IpAddr = "203.0.113.10".parse().unwrap();
    let ip_b: IpAddr = "203.0.113.11".parse().unwrap();

    for i in 0..HTTP_RATE_LIMIT_MAX_REQUESTS {
        let d = limiter.check_at(ip_a, t0 + Duration::from_millis(i as u64 * 100));
        assert!(d.allowed);
        assert_eq!(d.limit, 30);
        assert_eq!(d.remaining, HTTP_RATE_LIMIT_MAX_REQUESTS - 1 - i);
    }

    // 31st request within 60s from the same IP is rejected with 429 retry_after
    let blocked = limiter.check_at(ip_a, t0 + Duration::from_secs(5));
    assert!(!blocked.allowed);
    assert_eq!(blocked.remaining, 0);
    assert!(blocked.retry_after_secs >= 1 && blocked.retry_after_secs <= 60);

    // Separate client IP keeps its own independent 30 req/min quota
    let other = limiter.check_at(ip_b, t0 + Duration::from_secs(5));
    assert!(other.allowed);
    assert_eq!(other.remaining, 29);

    // Once the oldest timestamp expires at 60s, exactly 1 slot opens (the newer 29 remain active)
    let one_slot = limiter.check_at(ip_a, t0 + Duration::from_secs(60));
    assert!(one_slot.allowed);
    assert_eq!(one_slot.remaining, 0);
    assert!(!limiter.check_at(ip_a, t0 + Duration::from_secs(60)).allowed);

    // Once the full window past the initial burst (2.9s + 60s) elapses, only one_slot (at 60s) remains active
    let recovered = limiter.check_at(ip_a, t0 + Duration::from_secs(63));
    assert!(recovered.allowed);
    assert_eq!(recovered.remaining, 28);

    // Once 60s passes past all previous requests, a fresh request starts at full quota (29 remaining)
    let fresh = limiter.check_at(ip_a, t0 + Duration::from_secs(124));
    assert!(fresh.allowed);
    assert_eq!(fresh.remaining, 29);

    // Loopback proxies honor forwarded headers, while direct public peers cannot spoof them
    let loopback: IpAddr = "127.0.0.1".parse().unwrap();
    assert_eq!(
        extract_http_client_ip(loopback, Some("198.51.100.7"), None, Some("1.1.1.1")),
        "198.51.100.7".parse::<IpAddr>().unwrap()
    );
    assert_eq!(
        extract_http_client_ip(ip_a, Some("198.51.100.7"), None, Some("1.1.1.1")),
        ip_a
    );
}

#[test]
fn download_log_filters_and_zips_all_players() {
    let tmp = std::env::temp_dir().join(format!(
        "mc3dr_diag_test_{}",
        std::process::id()
    ));
    let _ = std::fs::remove_dir_all(&tmp);
    let p1 = tmp.join("alice@11111111");
    let p2 = tmp.join("bob@22222222");
    std::fs::create_dir_all(&p1).unwrap();
    std::fs::create_dir_all(&p2).unwrap();
    std::fs::write(
        p1.join("object_logs.txt"),
        "[  1.0] [INFO ] normal\n[  2.0] [WARN ] [AUDIO_SUMMARY] underrun=1\n[  3.0] [ERROR] fatal\n",
    )
    .unwrap();
    std::fs::write(p1.join("crash_log.txt"), "Signal: 6\n[ERROR] guest trap\n").unwrap();
    std::fs::write(p1.join("log.txt"), "[  1.0] [WARN ] app warning\n").unwrap();
    std::fs::write(p1.join("network_log.txt"), "[  1.0] [ERROR] ws closed\n").unwrap();
    std::fs::write(
        p1.join("driver_log.txt"),
        " Build Commit : dae7867\n[01:02:03.004] [OK] [CUSTOM] Turnip loaded\n[01:02:03.050] [WARN] [LAYER] skipped\n",
    )
    .unwrap();
    std::fs::write(p2.join("object_logs.txt"), "[  1.0] [INFO ] all good\n").unwrap();

    // Filtered by type=crash,object,app + filter=warn,error (excludes network_log.txt and bob's info-only log)
    let (fname, zip) = build_http_all_diagnostics_zip_from_dir(
        &tmp,
        Some("crash,object,app"),
        Some("warn,error"),
        None,
    )
    .unwrap();
    assert_eq!(fname, "all-player-logs-crash_object_app-warn_error.zip");
    assert_eq!(&zip[0..4], b"PK\x03\x04");
    let eocd = zip.len() - 22;
    assert_eq!(u16::from_le_bytes([zip[eocd + 10], zip[eocd + 11]]), 3);
    let zip_text = String::from_utf8_lossy(&zip);
    assert!(zip_text.contains("[WARN ] [AUDIO_SUMMARY]"));
    assert!(zip_text.contains("[ERROR] guest trap"));
    assert!(zip_text.contains("[WARN ] app warning"));
    assert!(!zip_text.contains("network_log.txt"));
    assert!(!zip_text.contains("[INFO ] normal"));
    assert!(!zip_text.contains("bob@22222222"));

    // Filtered by type=crash only (unfiltered lines)
    let (crash_name, crash_zip) =
        build_http_all_diagnostics_zip_from_dir(&tmp, Some("crash"), None, None).unwrap();
    assert_eq!(crash_name, "all-player-logs-crash.zip");
    let crash_eocd = crash_zip.len() - 22;
    assert_eq!(u16::from_le_bytes([crash_zip[crash_eocd + 10], crash_zip[crash_eocd + 11]]), 1);
    assert!(String::from_utf8_lossy(&crash_zip).contains("Signal: 6"));

    // Filtered by type=driver only
    let (drv_name, drv_zip) =
        build_http_all_diagnostics_zip_from_dir(&tmp, Some("driver"), None, None).unwrap();
    assert_eq!(drv_name, "all-player-logs-driver.zip");
    let drv_eocd = drv_zip.len() - 22;
    assert_eq!(u16::from_le_bytes([drv_zip[drv_eocd + 10], drv_zip[drv_eocd + 11]]), 1);
    let drv_text = String::from_utf8_lossy(&drv_zip);
    assert!(drv_text.contains("Turnip loaded"));
    assert!(!drv_text.contains("Signal: 6"));

    // Filtered by type=driver + filter=warn + commit=dae7867
    let (drv_f_name, drv_f_zip) =
        build_http_all_diagnostics_zip_from_dir(&tmp, Some("driver"), Some("warn"), Some("dae7867")).unwrap();
    assert_eq!(drv_f_name, "all-player-logs-driver-warn-c_dae7867.zip");
    let drv_f_text = String::from_utf8_lossy(&drv_f_zip);
    assert!(drv_f_text.contains("[WARN] [LAYER] skipped"));
    assert!(!drv_f_text.contains("Turnip loaded"));

    // Unfiltered download includes all 6 files across both players
    let (all_name, all_zip) =
        build_http_all_diagnostics_zip_from_dir(&tmp, None, None, None).unwrap();
    assert_eq!(all_name, "all-player-logs.zip");
    let all_eocd = all_zip.len() - 22;
    assert_eq!(u16::from_le_bytes([all_zip[all_eocd + 10], all_zip[all_eocd + 11]]), 6);

    // Invalid filter / type / branch returns 400
    let err = build_http_all_diagnostics_zip_from_dir(&tmp, None, Some("warn;rm -rf"), None).unwrap_err();
    assert_eq!(err.0, 400);
    let err2 = build_http_all_diagnostics_zip_from_dir(&tmp, Some("../etc"), None, None).unwrap_err();
    assert_eq!(err2.0, 400);
    let err3 = build_http_all_diagnostics_zip_from_dir(&tmp, None, None, Some("9ec3167;id")).unwrap_err();
    assert_eq!(err3.0, 400);

    let _ = std::fs::remove_dir_all(&tmp);
}

#[test]
fn download_log_commit_query_filters_by_app_logs_build_commit() {
    let tmp = std::env::temp_dir().join(format!(
        "mc3dr_diag_commit_test_{}",
        std::process::id()
    ));
    let _ = std::fs::remove_dir_all(&tmp);
    let p1 = tmp.join("alice@11111111");
    let p2 = tmp.join("bob@22222222");
    let p3 = tmp.join("charlie@33333333");
    std::fs::create_dir_all(&p1).unwrap();
    std::fs::create_dir_all(&p2).unwrap();
    std::fs::create_dir_all(&p3).unwrap();

    std::fs::write(
        p1.join("app_logs.txt"),
        "Session Started: 2026-12-09 16:00:00 UTC\nBuild Commit:    9ec3167\n[    1.000] [warn  ] [t0001] alice warn\n",
    )
    .unwrap();
    std::fs::write(
        p1.join("object_logs.txt"),
        "[    2.000] [WARN  ] [OBJ3D] alice obj warn\n",
    )
    .unwrap();
    std::fs::write(
        p2.join("app_logs.txt"),
        "Session Started: 2026-12-09 16:00:00 UTC\nBuild Commit:    ede9d85\n[    1.000] [warn  ] [t0002] bob warn\n",
    )
    .unwrap();
    std::fs::write(
        p3.join("crash_log.txt"),
        "Build Commit: 9ec3167-dirty\n[    3.000] [error ] [t0003] charlie crash\n",
    )
    .unwrap();

    // ?c=9ec3167 includes alice (exact match via app_logs.txt) + charlie (prefix match via crash_log.txt), excludes bob
    let (fname, zip) = build_http_all_diagnostics_zip_from_dir(
        &tmp,
        None,
        Some("warn,error"),
        Some("9ec3167"),
    )
    .unwrap();
    assert_eq!(fname, "all-player-logs-warn_error-c_9ec3167.zip");
    let eocd = zip.len() - 22;
    assert_eq!(u16::from_le_bytes([zip[eocd + 10], zip[eocd + 11]]), 3);
    let zip_text = String::from_utf8_lossy(&zip);
    assert!(zip_text.contains("alice@11111111/app_logs.txt"));
    assert!(zip_text.contains("alice@11111111/object_logs.txt"));
    assert!(zip_text.contains("charlie@33333333/crash_log.txt"));
    assert!(!zip_text.contains("bob@22222222"));

    // Non-matching branch returns 404
    let not_found = build_http_all_diagnostics_zip_from_dir(&tmp, None, None, Some("deadbeef"))
        .unwrap_err();
    assert_eq!(not_found.0, 404);

    let _ = std::fs::remove_dir_all(&tmp);
}

#[test]
fn download_log_level_filter_matches_only_exact_severity_tags() {
    let object_log = concat!(
        "=== MC3D-Remix Android 3D Object Log ===\n",
        "# Levels: [INFO  ] asset/summary  [OK    ] clean draw  [WARN  ] minor  [ERROR ] broken draw  [DANGER] critical\n",
        "# Sections: [OBJ3D] [AUDIO_WARN] [ONLINE_WARN] [SUMMARY]\n",
        "# Filter examples: grep '\\[WARN'\n",
        "[   10.000] [INFO  ] [SUMMARY] swap=100 draws=500 ok=490(+10) warn=0(+0) error=0(+0) danger=0(+0)\n",
        "[   11.000] [OK    ] [OBJ3D] mesh=car warn=0\n",
        "[   12.000] [WARN  ] [AUDIO_WARN] underrun=1\n",
        "[   13.000] [ERROR ] [OBJ3D] unbound_tex=1 warn=0\n",
    );
    let app_log = concat!(
        "[   10.000] [info  ] [t04a1] audio: warning threshold = 10\n",
        "[   11.000] [info  ] [t04a1] [OK] touch: loaded font\n",
        "[   12.000] [report] [t04a1] [OK] vulkan: RAM 8192 MB\n",
        "[   13.000] [warn  ] [t04a1] audio(oboe): stream closed\n",
        "[   14.000] [report] [t04a1] [WARN] vulkan: low-memory trim\n",
        "[   15.000] [error ] [t04a1] vulkan: device lost\n",
    );

    let warn_filters = parse_csv_query_tokens(Some("warn"), "invalid_filter").unwrap();
    let obj_filtered = String::from_utf8(filter_diagnostic_log_bytes(
        object_log.as_bytes(),
        &warn_filters,
    ))
    .unwrap();
    assert_eq!(obj_filtered, "[   12.000] [WARN  ] [AUDIO_WARN] underrun=1\n");

    let app_filtered = String::from_utf8(filter_diagnostic_log_bytes(
        app_log.as_bytes(),
        &warn_filters,
    ))
    .unwrap();
    assert_eq!(
        app_filtered,
        concat!(
            "[   13.000] [warn  ] [t04a1] audio(oboe): stream closed\n",
            "[   14.000] [report] [t04a1] [WARN] vulkan: low-memory trim\n",
        )
    );

    // Bracketed level token with padding spaces (`[warn ]`) works identically
    let bracketed = parse_csv_query_tokens(Some("%5Bwarn%20%5D"), "invalid_filter").unwrap();
    let obj_filtered_bracketed = String::from_utf8(filter_diagnostic_log_bytes(
        object_log.as_bytes(),
        &bracketed,
    ))
    .unwrap();
    assert_eq!(obj_filtered_bracketed, obj_filtered);

    // Non-level section filter skips `#` header comment lines
    let section_filters =
        parse_csv_query_tokens(Some("audio_warn"), "invalid_filter").unwrap();
    let section_filtered = String::from_utf8(filter_diagnostic_log_bytes(
        object_log.as_bytes(),
        &section_filters,
    ))
    .unwrap();
    assert_eq!(
        section_filtered,
        "[   12.000] [WARN  ] [AUDIO_WARN] underrun=1\n"
    );
}

#[test]
fn autobot_follows_recorded_road_breadcrumbs_with_gravity() {
    let state = ServerState::new(0);
    // Reject out-of-range sky/hidden positions when recording city road breadcrumbs
    state.record_city_road(3, 12.0, 499.7, 13.0, 0.0);
    state.record_city_road(3, 0.0, -500.0, 0.0, 0.0);
    assert!(state.city_roads.lock().unwrap().get(&3).is_none());

    // Record real Tokyo street nodes spaced >= 20m apart
    state.record_city_road(3, 0.0, 1.5, 40.0, 0.0);
    state.record_city_road(3, 0.0, 1.8, 90.0, 0.0);
    state.record_city_road(3, 25.0, 2.0, 140.0, 0.4);
    let roads = state.city_roads.lock().unwrap().get(&3).cloned().unwrap();
    assert_eq!(roads.len(), 3);

    let mut bot = BotInfo {
        player_id: 99,
        room_id: 4,
        city_id: 3,
        local_slot: 0,
        min_x: -750.0,
        max_x: 750.0,
        min_z: -750.0,
        max_z: 750.0,
        x: 0.0,
        y: 35.0, // airborne above street
        z: 10.0,
        yaw: 0.0,
        speed: 18.0,
        cruise_speed: 22.0,
        wp_x: 0.0,
        wp_z: 15.0,
        autobot: true,
        rng: Rng::from_seed(7),
        seeded_near_player: true,
        mat34: [-1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 35.0, 10.0],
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

    // High anchor (sky spawn) must not keep bot floating: gravity pulls bot down toward recorded street (~1.5..2.0m)
    let sky_anchor = Some(RoomAnchor {
        x: 0.0,
        y: 499.7,
        z: 0.0,
        updated_at: Instant::now(),
    });
    for _ in 0..80 {
        bot.step_ai_with_roads(0.05, sky_anchor, &roads);
    }
    assert!(
        bot.y < 3.5 && bot.y > 0.5,
        "expected gravity to ground bot onto street level (~1.5-2.0m), got y={}",
        bot.y
    );
    // Waypoint selected along recorded RoadNodes
    assert!(roads.iter().any(|r| (r.x - bot.wp_x).abs() < 0.01 && (r.z - bot.wp_z).abs() < 0.01));
}

#[test]
fn bot_auth_revocation_recovers_on_host_change_or_leave() {
    let state = ServerState::new(0);
    let make_human = |id: u32, rid: u32| Player {
        id,
        nickname: format!("P{id}"),
        user_id: String::new(),
        addr: SocketAddr::from(([127, 0, 0, 1], 10000 + id as u16)),
        udp_addr: None,
        room_id: Some(rid),
        transport: Transport::WebSocket,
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
    };

    state.players.lock().unwrap().insert(10, make_human(10, 4));
    state.players.lock().unwrap().insert(11, make_human(11, 4));
    state.rooms.lock().unwrap().insert(
        4,
        Room {
            id: 4,
            name: "cruise_tokyo".into(),
            city: "Tokyo".into(),
            persistent_city: true,
            host_id: 10,
            max_players: 16,
            members: vec![10, 11],
        },
    );

    // Revoking stalls host #10 specifically
    state.revoke_bot_authority(4);
    assert_eq!(state.bot_auth_revoked.lock().unwrap().get(&4).copied(), Some(10));

    // When stalled host #10 leaves, room #4 clears the revocation so new host #11 gets BOT_AUTH 1
    assert_eq!(state.leave_room(10), Some(4));
    assert!(state.bot_auth_revoked.lock().unwrap().get(&4).is_none());
}

#[test]
fn player_movement_records_persist_and_drive_bots_on_roads() {
    let tmp_path = std::env::temp_dir().join(format!("mc3dr_tracks_test_{}.bin", std::process::id()));
    let _ = std::fs::remove_file(&tmp_path);

    let mut store = TrackStore::new(Some(tmp_path.clone()));
    let mut t = Instant::now();
    // Feed a real smooth straight + right-turn street trajectory spaced 6m apart
    for step in 0..=MIN_COMMIT_POSES + 5 {
        let z = step as f32 * 6.0;
        let mat34 = [
            -1.0, 0.0, 0.0,
            0.0, 1.0, 0.0,
            0.0, 0.0, -1.0,
            10.0, 2.2, z,
        ];
        t += Duration::from_millis(250);
        store.record_human_pose(77, 3, mat34, 24.0, t);
    }
    // Reject airborne sky spawns cleanly
    let sky = [-1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 499.7, 0.0];
    assert!(!store.record_human_pose(77, 3, sky, 10.0, t + Duration::from_millis(50)));

    store.finalize_player(77, true);
    assert!(store.has_tracks(3));
    save_tracks_file(&tmp_path, &store.city_tracks).unwrap();

    let reloaded = load_tracks_file(&tmp_path).unwrap();
    let tracks = reloaded.get(&3).unwrap();
    assert!(!tracks.is_empty());

    // Verify stationary --bot (autobot=false) plays back recorded player road movement when tracks exist
    let mut bot = BotInfo {
        player_id: 55,
        room_id: 4,
        city_id: 3,
        local_slot: 0,
        min_x: -750.0,
        max_x: 750.0,
        min_z: -750.0,
        max_z: 750.0,
        x: 0.0,
        y: 50.0,
        z: 0.0,
        yaw: 0.0,
        speed: 0.0,
        cruise_speed: 20.0,
        wp_x: 0.0,
        wp_z: 0.0,
        autobot: false,
        rng: Rng::from_seed(9),
        seeded_near_player: false,
        mat34: [-1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 50.0, 0.0],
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

    for i in 0..40 {
        let pkt = bot.tick_broadcast_with_roads(0.05, true, None, &[], tracks, t + Duration::from_millis((i + 1) * 50));
        assert!(pkt.is_some());
    }
    assert!(bot.speed > 5.0);
    assert!((bot.y - 2.2).abs() < 0.05, "expected bot pinned to recorded road elevation 2.2, got {}", bot.y);
    assert!(bot.z > 5.0);

    let _ = std::fs::remove_file(&tmp_path);
}

#[test]
fn optional_race_lobby_create_join_host_transfer_and_start() {
    let state = ServerState::new(0);
    let addr: std::net::SocketAddr = "127.0.0.1:40000".parse().unwrap();
    let now = Instant::now();
    let p1 = 101u32;
    let p2 = 102u32;
    {
        let mut players = state.players.lock().unwrap();
        for (pid, name) in [(p1, "HostOne"), (p2, "GuestTwo")] {
            players.insert(
                pid,
                crate::state::Player {
                    id: pid,
                    nickname: name.to_string(),
                    user_id: format!("{pid:08}"),
                    addr,
                    udp_addr: None,
                    room_id: None,
                    transport: Transport::RawTcp,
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
                    connected_at: now,
                    top_speed_kmh: 0.0,
                    last_speed_kmh: 0.0,
                    packets_sent: 0,
                },
            );
        }
    }

    state.join_city(p1, "SAN_DIEGO");
    state.join_city(p2, "SAN_DIEGO");
    let room_id = state.players.lock().unwrap().get(&p1).unwrap().room_id.unwrap();
    assert_eq!(
        state.players.lock().unwrap().get(&p2).unwrap().room_id,
        Some(room_id)
    );

    // Host creates lobby for optional race 105 with city/loc metadata
    state.join_or_create_race_lobby(p1, 105, Some(0), Some(19));
    {
        let lobbies = state.race_lobbies.lock().unwrap();
        let l = lobbies.get(&(room_id, 105)).unwrap();
        assert_eq!(l.host_id, p1);
        assert_eq!(l.members, vec![p1]);
        assert_eq!(l.city, Some(0));
        assert_eq!(l.loc_idx, Some(19));
    }

    // Guest joins existing lobby 105
    state.join_or_create_race_lobby(p2, 105, None, None);
    {
        let lobbies = state.race_lobbies.lock().unwrap();
        let l = lobbies.get(&(room_id, 105)).unwrap();
        assert_eq!(l.host_id, p1);
        assert_eq!(l.members, vec![p1, p2]);
        assert_eq!(l.city, Some(0));
        assert_eq!(l.loc_idx, Some(19));
    }

    // Non-host start must NOT close the lobby
    state.start_race_lobby(p2, 105);
    assert!(state.race_lobbies.lock().unwrap().contains_key(&(room_id, 105)));

    // Host leaving transfers host to p2
    state.remove_player_from_race_lobbies(p1, None);
    {
        let lobbies = state.race_lobbies.lock().unwrap();
        let l = lobbies.get(&(room_id, 105)).unwrap();
        assert_eq!(l.host_id, p2);
        assert_eq!(l.members, vec![p2]);
    }

    // Rejoin p1 and let new host p2 start the race (closes lobby cleanly & registers active race)
    state.join_or_create_race_lobby(p1, 105, Some(0), Some(19));
    state.start_race_lobby(p2, 105);
    assert!(!state.race_lobbies.lock().unwrap().contains_key(&(room_id, 105)));
    {
        let active = state.active_race_players.lock().unwrap();
        assert_eq!(active.get(&p1).copied(), Some((room_id, 105)));
        assert_eq!(active.get(&p2).copied(), Some((room_id, 105)));
    }
    state.end_player_active_race(p1);
    assert!(!state.active_race_players.lock().unwrap().contains_key(&p1));
}

#[test]
fn structured_vehicle_json_and_compact_mc3q_pose_roundtrip() {
    use crate::config::COMPACT_POSE_MAGIC;
    use crate::protocol::{base64_decode, base64_encode};

    // Build a synthetic 234-byte v2 mcVehicleData blob (+0x08..+0xE2 + +0xF9..+0x107)
    let mut raw = vec![0u8; 234];
    raw[0x24 - 0x08] = 3; // front bumper
    raw[0x25 - 0x08] = 5; // rear bumper
    raw[0x33 - 0x08] = 2; // vinyl_type
    raw[0x3F - 0x08] = 1; // paint_finish
    raw[0x40 - 0x08] = 4; // paint_color
    raw[0x78 - 0x08] = 0x12;
    raw[0x79 - 0x08] = 0x00; // front rim = 18
    raw[0x7A - 0x08] = 0x22;
    raw[0x7B - 0x08] = 0x00; // rear rim = 34
    raw[0xA1 - 0x08] = 7; // tint/neon
    let b64 = base64_encode(&raw);
    assert_eq!(base64_decode(&b64).unwrap(), raw);

    let state = ServerState::new(0);
    let addr: SocketAddr = "127.0.0.1:41000".parse().unwrap();
    let now = Instant::now();
    {
        let mut players = state.players.lock().unwrap();
        players.insert(
            201,
            crate::state::Player {
                id: 201,
                nickname: "TunerOne".to_string(),
                user_id: "12345678".to_string(),
                addr,
                udp_addr: None,
                room_id: None,
                transport: Transport::WebSocket,
                writer: None,
                veh_model: "vp_rx7_95".to_string(),
                paint_finish: 1,
                paint_color: 4,
                rim_id: 18,
                veh_custom: b64.clone(),
                veh_rev: crate::state::compute_vehicle_rev("vp_rx7_95", 1, 4, 18, &b64),
                veh_cache_capable: true,
                pos: [0.0; 3],
                has_pos: false,
                last_visual_flags: 0,
                connected_at: now,
                top_speed_kmh: 0.0,
                last_speed_kmh: 0.0,
                packets_sent: 0,
            },
        );
    }
    state.save_player_vehicle_data(201);
    let (rev, json) = state
        .load_player_vehicle_json("12345678")
        .expect("saved vehicle json must load from cache");
    assert_eq!(rev.len(), 16);
    assert!(json.contains("\"rear_rim_id\":34"));
    assert!(json.contains("\"body_aero\":[3,5,"));
    assert!(json.contains("\"vinyl_type\":2"));
    assert!(json.contains("\"neon_tint_plate\":[7,"));

    // Verify compact 48-byte MC3Q pose updates player position, speed, and visual_flags
    state.join_city(201, "SanDiego");
    let mut pkt = [0u8; 48];
    pkt[0..4].copy_from_slice(COMPACT_POSE_MAGIC);
    pkt[4..8].copy_from_slice(&201u32.to_le_bytes());
    pkt[8] = 0; // SanDiego
    pkt[9] = 0; // steer
    pkt[10..12].copy_from_slice(&2500i16.to_le_bytes()); // 25.0 m/s = 90.0 km/h
    pkt[12..16].copy_from_slice(&123.5f32.to_le_bytes());
    pkt[16..20].copy_from_slice(&4.25f32.to_le_bytes());
    pkt[20..24].copy_from_slice(&(-88.0f32).to_le_bytes());
    // Identity quaternion (0, 0, 0, 1)
    pkt[30..32].copy_from_slice(&32767i16.to_le_bytes());
    pkt[40..44].copy_from_slice(&(1u32 << 2).to_le_bytes()); // NOS flag
    pkt[44..48].copy_from_slice(&1u32.to_le_bytes()); // seq = 1
    state.broadcast_room_binary(201, &pkt);

    let players = state.players.lock().unwrap();
    let p = players.get(&201).unwrap();
    assert!(p.has_pos);
    assert!((p.pos[0] - 123.5).abs() < 1e-3);
    assert!((p.pos[1] - 4.25).abs() < 1e-3);
    assert!((p.pos[2] + 88.0).abs() < 1e-3);
    assert!((p.last_speed_kmh - 90.0).abs() < 0.2);
    assert_eq!(p.last_visual_flags, 1u32 << 2);
}

#[test]
fn same_room_veh_get_and_veh_info_dedup() {
    use std::io::Read;
    use std::net::{TcpListener, TcpStream};

    use crate::client::dispatch_text_command;
    use crate::peer_writer::PeerWriter;
    use crate::protocol::base64_encode;

    let make_socket_pair = || -> (PeerWriter, TcpStream) {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let client = TcpStream::connect(addr).unwrap();
        let (server_side, _) = listener.accept().unwrap();
        client
            .set_read_timeout(Some(Duration::from_millis(120)))
            .unwrap();
        (PeerWriter::spawn(server_side, false), client)
    };

    let drain_lines = |stream: &mut TcpStream| -> String {
        let mut out = Vec::new();
        let mut buf = [0u8; 4096];
        loop {
            match stream.read(&mut buf) {
                Ok(0) => break,
                Ok(n) => out.extend_from_slice(&buf[..n]),
                Err(_) => break,
            }
        }
        String::from_utf8_lossy(&out).into_owned()
    };

    let state = ServerState::new(0);
    let addr: SocketAddr = "127.0.0.1:42000".parse().unwrap();
    let now = Instant::now();
    let b64_v1 = base64_encode(&[1u8; 234]);
    let b64_v2 = base64_encode(&[2u8; 234]);

    let (w1, mut r1) = make_socket_pair();
    let (w2, _r2) = make_socket_pair();
    let (w3, _r3) = make_socket_pair();

    {
        let mut players = state.players.lock().unwrap();
        for (pid, nick, uid, writer) in [
            (301u32, "Alice", "11112222", w1),
            (302u32, "Bob", "33334444", w2),
            (303u32, "Carol", "55556666", w3),
        ] {
            players.insert(
                pid,
                Player {
                    id: pid,
                    nickname: nick.to_string(),
                    user_id: uid.to_string(),
                    addr,
                    udp_addr: None,
                    room_id: None,
                    transport: Transport::RawTcp,
                    writer: Some(writer),
                    veh_model: String::new(),
                    paint_finish: 0,
                    paint_color: 0,
                    rim_id: 0,
                    veh_custom: String::new(),
                    veh_rev: String::new(),
                    veh_cache_capable: true,
                    pos: [0.0; 3],
                    has_pos: false,
                    last_visual_flags: 0,
                    connected_at: now,
                    top_speed_kmh: 0.0,
                    last_speed_kmh: 0.0,
                    packets_sent: 0,
                },
            );
        }
    }

    // Bob (302) joins SanDiego; Carol (303) joins Atlanta; Alice (301) is NOT in any room yet.
    dispatch_text_command(&state, 302, "TEST", "JOIN_CITY SanDiego");
    dispatch_text_command(&state, 302, "TEST", &format!("VEH_INFO vp_rx7_95 1 2 18 {b64_v1}"));
    dispatch_text_command(&state, 303, "TEST", "JOIN_CITY Atlanta");
    dispatch_text_command(&state, 303, "TEST", &format!("VEH_INFO vp_is300_04 0 3 12 {b64_v1}"));

    // 1. Out-of-room Alice cannot fetch Bob or Carol via VEH_GET, and ROOM_MODELS returns empty.
    dispatch_text_command(&state, 301, "TEST", "VEH_GET 33334444 302");
    dispatch_text_command(&state, 301, "TEST", "VEH_GET 55556666 303");
    dispatch_text_command(&state, 301, "TEST", "ROOM_MODELS SanDiego");
    let out_not_in_room = drain_lines(&mut r1);
    assert!(!out_not_in_room.contains("VEH_JSON"), "out-of-room VEH_GET leaked: {out_not_in_room}");
    assert!(!out_not_in_room.contains("ROOM_MODEL_REF"), "ROOM_MODELS leaked: {out_not_in_room}");
    assert!(out_not_in_room.contains("ROOM_MODELS_BEGIN SanDiego"));
    assert!(out_not_in_room.contains("ROOM_MODELS_END SanDiego"));

    // 2. Alice joins SanDiego (same room as Bob, different room from Carol).
    dispatch_text_command(&state, 301, "TEST", "JOIN_CITY SanDiego");
    let out_join = drain_lines(&mut r1);
    assert!(out_join.contains("PEER_VEH_REF 302 33334444 "), "expected Bob PEER_VEH_REF on join: {out_join}");

    // 3. Same-room VEH_GET for Bob succeeds; cross-room VEH_GET for Carol is blocked.
    dispatch_text_command(&state, 301, "TEST", "VEH_GET 33334444 302");
    dispatch_text_command(&state, 301, "TEST", "VEH_GET 55556666 303");
    let out_gets = drain_lines(&mut r1);
    assert!(out_gets.contains("VEH_JSON 302 33334444 "), "same-room VEH_GET failed: {out_gets}");
    assert!(!out_gets.contains("55556666"), "cross-room VEH_GET leaked Carol: {out_gets}");

    // 4. Duplicate VEH_INFO from Bob with identical rev does NOT re-broadcast PEER_VEH_REF.
    dispatch_text_command(&state, 302, "TEST", &format!("VEH_INFO vp_rx7_95 1 2 18 {b64_v1}"));
    let out_dup = drain_lines(&mut r1);
    assert!(!out_dup.contains("PEER_VEH_REF"), "duplicate VEH_INFO rebroadcasted: {out_dup}");

    // 5. Updated VEH_INFO from Bob (garage edit -> new rev) DOES broadcast new PEER_VEH_REF.
    dispatch_text_command(&state, 302, "TEST", &format!("VEH_INFO vp_rx7_95 1 2 18 {b64_v2}"));
    let out_edit = drain_lines(&mut r1);
    assert!(out_edit.contains("PEER_VEH_REF 302 33334444 "), "updated VEH_INFO missing broadcast: {out_edit}");
}
