//! Unit tests spanning several server modules.

use std::net::IpAddr;
use std::time::{Duration, Instant};

use crate::bots::BotInfo;
use crate::config::{
    Config, Rng, DEFAULT_AUTOBOTS_PER_CITY, HTTP_RATE_LIMIT_MAX_REQUESTS,
    HTTP_RATE_LIMIT_WINDOW_SECS,
};
use crate::diagnostics::{
    build_http_all_diagnostics_zip_from_dir, build_zip_archive, crc32_ieee,
    filter_diagnostic_log_bytes, parse_csv_query_tokens,
};
use crate::protocol::{format_peer_veh, sanitize_custom_b64, should_forward_spatial};
use crate::rate_limit::{extract_http_client_ip, HttpRateLimiter};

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
    // Near peers (< 420m) always forward immediately
    let (allow, far) = should_forward_spatial(Some([0.0, 0.0, 0.0]), Some([100.0, 0.0, 50.0]), false, Some(now), now);
    assert!(allow && !far);

    // Far peers (> 420m) throttle inside 500ms window
    let (allow_first, far_first) = should_forward_spatial(Some([0.0, 0.0, 0.0]), Some([900.0, 0.0, 0.0]), false, None, now);
    assert!(allow_first && far_first);
    let (allow_mid, far_mid) = should_forward_spatial(
        Some([0.0, 0.0, 0.0]),
        Some([900.0, 0.0, 0.0]),
        false,
        Some(now),
        now + Duration::from_millis(120),
    );
    assert!(!allow_mid && far_mid);
    let (allow_after, far_after) = should_forward_spatial(
        Some([0.0, 0.0, 0.0]),
        Some([900.0, 0.0, 0.0]),
        false,
        Some(now),
        now + Duration::from_millis(550),
    );
    assert!(allow_after && far_after);

    // Discrete FX edge (e.g., Ghost Mode / siren / horn) bypasses far throttle immediately
    let (allow_fx, _) = should_forward_spatial(
        Some([0.0, 0.0, 0.0]),
        Some([900.0, 0.0, 0.0]),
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

    // Unfiltered download includes all 5 files across both players
    let (all_name, all_zip) =
        build_http_all_diagnostics_zip_from_dir(&tmp, None, None, None).unwrap();
    assert_eq!(all_name, "all-player-logs.zip");
    let all_eocd = all_zip.len() - 22;
    assert_eq!(u16::from_le_bytes([all_zip[all_eocd + 10], all_zip[all_eocd + 11]]), 5);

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
