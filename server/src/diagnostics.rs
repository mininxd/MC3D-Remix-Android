use std::io::Read;

use crate::config::MAX_DIAG_FILE_BYTES;
use crate::protocol::{json_escape, url_decode};

pub(crate) fn crc32_ieee(data: &[u8]) -> u32 {
    let mut crc: u32 = 0xFFFF_FFFF;
    for &b in data {
        crc ^= b as u32;
        for _ in 0..8 {
            let mask = (crc & 1).wrapping_neg();
            crc = (crc >> 1) ^ (0xEDB8_8320 & mask);
        }
    }
    !crc
}

// Build a standards-compliant PKZIP archive (STORED method 0, UTF-8 filenames, IEEE CRC-32)
// using pure Rust stdlib so the server stays zero-dependency.
pub(crate) fn build_zip_archive(entries: &[(String, Vec<u8>)]) -> Vec<u8> {
    let mut out = Vec::new();
    let mut central = Vec::new();

    for (name, data) in entries {
        let name_bytes = name.as_bytes();
        let crc = crc32_ieee(data);
        let size = data.len() as u32;
        let name_len = name_bytes.len() as u16;
        let local_offset = out.len() as u32;

        // Local file header (PK\x03\x04)
        out.extend_from_slice(&0x0403_4B50u32.to_le_bytes());
        out.extend_from_slice(&20u16.to_le_bytes()); // version needed to extract (2.0)
        out.extend_from_slice(&0x0800u16.to_le_bytes()); // general purpose bit flag (UTF-8)
        out.extend_from_slice(&0u16.to_le_bytes()); // compression method (0 = stored)
        out.extend_from_slice(&0u16.to_le_bytes()); // mod time
        out.extend_from_slice(&0x5C21u16.to_le_bytes()); // mod date (2026-01-01)
        out.extend_from_slice(&crc.to_le_bytes());
        out.extend_from_slice(&size.to_le_bytes());
        out.extend_from_slice(&size.to_le_bytes());
        out.extend_from_slice(&name_len.to_le_bytes());
        out.extend_from_slice(&0u16.to_le_bytes()); // extra field length
        out.extend_from_slice(name_bytes);
        out.extend_from_slice(data);

        // Central directory file header (PK\x01\x02)
        central.extend_from_slice(&0x0201_4B50u32.to_le_bytes());
        central.extend_from_slice(&20u16.to_le_bytes()); // version made by
        central.extend_from_slice(&20u16.to_le_bytes()); // version needed
        central.extend_from_slice(&0x0800u16.to_le_bytes()); // UTF-8 flag
        central.extend_from_slice(&0u16.to_le_bytes()); // compression method (stored)
        central.extend_from_slice(&0u16.to_le_bytes()); // mod time
        central.extend_from_slice(&0x5C21u16.to_le_bytes()); // mod date
        central.extend_from_slice(&crc.to_le_bytes());
        central.extend_from_slice(&size.to_le_bytes());
        central.extend_from_slice(&size.to_le_bytes());
        central.extend_from_slice(&name_len.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes()); // extra len
        central.extend_from_slice(&0u16.to_le_bytes()); // comment len
        central.extend_from_slice(&0u16.to_le_bytes()); // disk number start
        central.extend_from_slice(&0u16.to_le_bytes()); // internal attrs
        central.extend_from_slice(&0u32.to_le_bytes()); // external attrs
        central.extend_from_slice(&local_offset.to_le_bytes());
        central.extend_from_slice(name_bytes);
    }

    let central_offset = out.len() as u32;
    let central_size = central.len() as u32;
    let count = entries.len() as u16;
    out.extend_from_slice(&central);

    // End of central directory record (PK\x05\x06)
    out.extend_from_slice(&0x0605_4B50u32.to_le_bytes());
    out.extend_from_slice(&0u16.to_le_bytes()); // disk number
    out.extend_from_slice(&0u16.to_le_bytes()); // start disk
    out.extend_from_slice(&count.to_le_bytes()); // entries on this disk
    out.extend_from_slice(&count.to_le_bytes()); // total entries
    out.extend_from_slice(&central_size.to_le_bytes());
    out.extend_from_slice(&central_offset.to_le_bytes());
    out.extend_from_slice(&0u16.to_le_bytes()); // comment length
    out
}

pub(crate) fn build_http_player_diagnostic_zip(
    query_id: Option<&str>,
) -> Result<(String, Vec<u8>), (u16, String)> {
    const MAX_TOTAL_ZIP_BYTES: u64 = 64 * 1024 * 1024;
    let raw_id = query_id.map(url_decode).unwrap_or_default();
    let trimmed = raw_id.trim();
    if trimmed.is_empty()
        || trimmed.len() > 64
        || trimmed.contains("..")
        || trimmed.contains('/')
        || trimmed.contains('\\')
        || !trimmed
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '@'))
    {
        return Err((
            400,
            "{\"error\":\"missing_or_invalid_id\",\"usage\":\"/player/diagnostic/?id=<userid>\"}\n"
                .to_string(),
        ));
    }

    let diag_root = std::path::Path::new("diagnostic_files");
    let read_root = match std::fs::read_dir(diag_root) {
        Ok(rd) => rd,
        Err(_) => {
            return Err((
                404,
                format!(
                    "{{\"error\":\"diagnostic_files_not_found\",\"id\":\"{}\"}}\n",
                    json_escape(trimmed)
                ),
            ));
        }
    };

    let mut matched_folders: Vec<(String, std::path::PathBuf)> = Vec::new();
    for entry in read_root.flatten() {
        let path = entry.path();
        if !path.is_dir() {
            continue;
        }
        let folder_name = match entry.file_name().into_string() {
            Ok(s) => s,
            Err(_) => continue,
        };
        let exact_match = folder_name.eq_ignore_ascii_case(trimmed);
        let userid_match = folder_name
            .rsplit_once('@')
            .map(|(_, uid)| uid.eq_ignore_ascii_case(trimmed))
            .unwrap_or(false);
        if exact_match || userid_match {
            matched_folders.push((folder_name, path));
        }
    }
    matched_folders.sort_by(|a, b| a.0.cmp(&b.0));

    let mut zip_entries: Vec<(String, Vec<u8>)> = Vec::new();
    let mut total_bytes: u64 = 0;

    for (folder_name, folder_path) in &matched_folders {
        let Ok(files) = std::fs::read_dir(folder_path) else {
            continue;
        };
        let mut txt_files: Vec<(String, std::path::PathBuf)> = Vec::new();
        for fentry in files.flatten() {
            let fpath = fentry.path();
            if !fpath.is_file() {
                continue;
            }
            let Ok(fname) = fentry.file_name().into_string() else {
                continue;
            };
            if fname.to_ascii_lowercase().ends_with(".txt") {
                txt_files.push((fname, fpath));
            }
        }
        txt_files.sort_by(|a, b| a.0.cmp(&b.0));

        for (fname, fpath) in txt_files {
            let Ok(meta) = std::fs::metadata(&fpath) else {
                continue;
            };
            let flen = meta.len();
            if flen > MAX_DIAG_FILE_BYTES || total_bytes.saturating_add(flen) > MAX_TOTAL_ZIP_BYTES {
                continue;
            }
            if let Ok(bytes) = std::fs::read(&fpath) {
                total_bytes = total_bytes.saturating_add(bytes.len() as u64);
                let archive_name = format!("{folder_name}/{fname}");
                zip_entries.push((archive_name, bytes));
            }
        }
    }

    if zip_entries.is_empty() {
        return Err((
            404,
            format!(
                "{{\"error\":\"diagnostic_files_not_found\",\"id\":\"{}\"}}\n",
                json_escape(trimmed)
            ),
        ));
    }

    let raw_label = if matched_folders.len() == 1 {
        matched_folders[0].0.as_str()
    } else {
        trimmed
    };
    let safe_zip_stem: String = raw_label
        .chars()
        .filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '@'))
        .take(64)
        .collect();
    let zip_filename = if safe_zip_stem.is_empty() {
        "diagnostic.zip".to_string()
    } else {
        format!("{safe_zip_stem}-diagnostic.zip")
    };

    Ok((zip_filename, build_zip_archive(&zip_entries)))
}

pub(crate) fn parse_csv_query_tokens(
    raw_param: Option<&str>,
    err_code: &str,
) -> Result<Vec<String>, (u16, String)> {
    let Some(raw) = raw_param else {
        return Ok(Vec::new());
    };
    let decoded = url_decode(raw);
    let mut tokens: Vec<String> = Vec::new();
    for part in decoded.split(',') {
        let mut tok = part.trim().to_ascii_lowercase();
        if tok.is_empty() {
            continue;
        }
        if let Some(inner) = tok.strip_prefix('[').and_then(|s| s.strip_suffix(']')) {
            let trimmed_inner = inner.trim();
            if trimmed_inner.is_empty() {
                return Err((
                    400,
                    format!(
                        "{{\"error\":\"{err_code}\",\"usage\":\"/download_log?type=crash,object,app,driver&filter=warn,error&c=9ec3167\"}}\n"
                    ),
                ));
            }
            tok = format!("[{trimmed_inner}]");
        }
        if tok.len() > 64
            || !tok
                .chars()
                .all(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '[' | ']'))
        {
            return Err((
                400,
                format!(
                    "{{\"error\":\"{err_code}\",\"usage\":\"/download_log?type=crash,object,app,driver&filter=warn,error&c=9ec3167\"}}\n"
                ),
            ));
        }
        if !tokens.contains(&tok) {
            tokens.push(tok);
            if tokens.len() > 16 {
                return Err((
                    400,
                    "{\"error\":\"too_many_query_tokens\",\"max\":16}\n".to_string(),
                ));
            }
        }
    }
    Ok(tokens)
}

pub(crate) fn matches_diagnostic_log_type(fname: &str, types: &[String]) -> bool {
    if types.is_empty() {
        return true;
    }
    let low = fname.to_ascii_lowercase();
    for t in types {
        let matched = match t.as_str() {
            "all" => true,
            "app" => low == "log.txt" || low == "logs.txt" || low.contains("app"),
            "crash" => low.contains("crash"),
            "object" | "objects" => low.contains("object"),
            "driver" | "drivers" | "vulkan" => low.contains("driver"),
            "network" | "net" | "online" => low.contains("network") || low.contains("online"),
            other => low.contains(other),
        };
        if matched {
            return true;
        }
    }
    false
}

pub(crate) fn canonical_log_level(tok: &str) -> Option<&'static str> {
    let inner = tok
        .strip_prefix('[')
        .and_then(|s| s.strip_suffix(']'))
        .unwrap_or(tok)
        .trim();
    match inner {
        "debug" | "dbg" => Some("debug"),
        "info" => Some("info"),
        "ok" => Some("ok"),
        "warn" | "warning" => Some("warn"),
        "error" | "err" => Some("error"),
        "danger" => Some("danger"),
        "fatal" | "crit" | "critical" => Some("fatal"),
        "report" => Some("report"),
        _ => None,
    }
}

pub(crate) fn line_has_log_level(line: &str, target_level: &str) -> bool {
    let mut rest = line.trim_start();
    let mut tag_count = 0usize;
    while rest.starts_with('[') && tag_count < 6 {
        let Some(end) = rest.find(']') else {
            break;
        };
        let tag_lower = rest[1..end].trim().to_ascii_lowercase();
        if canonical_log_level(&tag_lower) == Some(target_level) {
            return true;
        }
        rest = rest[end + 1..].trim_start();
        tag_count += 1;
    }
    false
}

pub(crate) fn line_matches_filter_token(line: &str, tok: &str) -> bool {
    if let Some(target_level) = canonical_log_level(tok) {
        return line_has_log_level(line, target_level);
    }

    let trimmed = line.trim_start();
    if trimmed.starts_with('#') {
        return false;
    }

    if let Some(target_tag) = tok.strip_prefix('[').and_then(|s| s.strip_suffix(']')) {
        let mut rest = trimmed;
        let mut tag_count = 0usize;
        while rest.starts_with('[') && tag_count < 6 {
            let Some(end) = rest.find(']') else {
                break;
            };
            if rest[1..end].trim().eq_ignore_ascii_case(target_tag) {
                return true;
            }
            rest = rest[end + 1..].trim_start();
            tag_count += 1;
        }
        return false;
    }

    line.to_ascii_lowercase().contains(tok)
}

pub(crate) fn filter_diagnostic_log_bytes(bytes: &[u8], filters: &[String]) -> Vec<u8> {
    if filters.is_empty() {
        return bytes.to_vec();
    }
    let text = String::from_utf8_lossy(bytes);
    let mut out = String::new();
    for line in text.lines() {
        if filters
            .iter()
            .any(|tok| line_matches_filter_token(line, tok.as_str()))
        {
            out.push_str(line);
            out.push('\n');
        }
    }
    out.into_bytes()
}

pub(crate) fn extract_build_commit_from_file(path: &std::path::Path) -> Option<String> {
    let mut file = std::fs::File::open(path).ok()?;
    let mut buf = [0u8; 4096];
    let n = file.read(&mut buf).ok()?;
    if n == 0 {
        return None;
    }
    let header = String::from_utf8_lossy(&buf[..n]);
    for line in header.lines() {
        let trimmed = line.trim();
        if let Some((k, v)) = trimmed.split_once(':') {
            if k.trim().eq_ignore_ascii_case("build commit") {
                let commit = v.trim().to_ascii_lowercase();
                if !commit.is_empty() {
                    return Some(commit);
                }
            }
        }
    }
    None
}

pub(crate) fn folder_matches_build_commit(folder_path: &std::path::Path, commits: &[String]) -> bool {
    if commits.is_empty() {
        return true;
    }
    let commit = extract_build_commit_from_file(&folder_path.join("app_logs.txt"))
        .or_else(|| extract_build_commit_from_file(&folder_path.join("crash_log.txt")))
        .or_else(|| extract_build_commit_from_file(&folder_path.join("driver_log.txt")));
    let Some(commit) = commit else {
        return false;
    };
    commits
        .iter()
        .any(|c| commit == c.as_str() || commit.starts_with(c.as_str()))
}

pub(crate) fn build_http_all_diagnostics_zip_from_dir(
    diag_root: &std::path::Path,
    query_type: Option<&str>,
    query_filter: Option<&str>,
    query_commit: Option<&str>,
) -> Result<(String, Vec<u8>), (u16, String)> {
    const MAX_TOTAL_ZIP_BYTES: u64 = 128 * 1024 * 1024;
    let types = parse_csv_query_tokens(query_type, "invalid_type")?;
    let filters = parse_csv_query_tokens(query_filter, "invalid_filter")?;
    let commits = parse_csv_query_tokens(query_commit, "invalid_commit")?;

    let read_root = match std::fs::read_dir(diag_root) {
        Ok(rd) => rd,
        Err(_) => {
            return Err((
                404,
                "{\"error\":\"diagnostic_files_not_found\"}\n".to_string(),
            ));
        }
    };

    let mut folders: Vec<(String, std::path::PathBuf)> = Vec::new();
    for entry in read_root.flatten() {
        let path = entry.path();
        if !path.is_dir() {
            continue;
        }
        let Ok(folder_name) = entry.file_name().into_string() else {
            continue;
        };
        folders.push((folder_name, path));
    }
    folders.sort_by(|a, b| a.0.cmp(&b.0));

    let mut zip_entries: Vec<(String, Vec<u8>)> = Vec::new();
    let mut total_bytes: u64 = 0;

    for (folder_name, folder_path) in &folders {
        if !folder_matches_build_commit(folder_path, &commits) {
            continue;
        }
        let Ok(files) = std::fs::read_dir(folder_path) else {
            continue;
        };
        let mut txt_files: Vec<(String, std::path::PathBuf)> = Vec::new();
        for fentry in files.flatten() {
            let fpath = fentry.path();
            if !fpath.is_file() {
                continue;
            }
            let Ok(fname) = fentry.file_name().into_string() else {
                continue;
            };
            if fname.to_ascii_lowercase().ends_with(".txt")
                && matches_diagnostic_log_type(&fname, &types)
            {
                txt_files.push((fname, fpath));
            }
        }
        txt_files.sort_by(|a, b| a.0.cmp(&b.0));

        for (fname, fpath) in txt_files {
            let Ok(meta) = std::fs::metadata(&fpath) else {
                continue;
            };
            if meta.len() > MAX_DIAG_FILE_BYTES {
                continue;
            }
            let Ok(raw_bytes) = std::fs::read(&fpath) else {
                continue;
            };
            let filtered = filter_diagnostic_log_bytes(&raw_bytes, &filters);
            if !filters.is_empty() && filtered.is_empty() {
                continue;
            }
            let flen = filtered.len() as u64;
            if total_bytes.saturating_add(flen) > MAX_TOTAL_ZIP_BYTES {
                continue;
            }
            total_bytes = total_bytes.saturating_add(flen);
            zip_entries.push((format!("{folder_name}/{fname}"), filtered));
        }
    }

    if zip_entries.is_empty() {
        let type_label = types.join(",");
        let filter_label = filters.join(",");
        let commit_label = commits.join(",");
        return Err((
            404,
            format!(
                "{{\"error\":\"no_matching_diagnostic_logs\",\"type\":\"{}\",\"filter\":\"{}\",\"c\":\"{}\"}}\n",
                json_escape(&type_label),
                json_escape(&filter_label),
                json_escape(&commit_label)
            ),
        ));
    }

    let sanitize_stem = |parts: &[String]| -> String {
        parts
            .join("_")
            .chars()
            .filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-'))
            .take(32)
            .collect()
    };
    let mut zip_name = "all-player-logs".to_string();
    if !types.is_empty() {
        let st = sanitize_stem(&types);
        if !st.is_empty() {
            zip_name.push('-');
            zip_name.push_str(&st);
        }
    }
    if !filters.is_empty() {
        let sf = sanitize_stem(&filters);
        if !sf.is_empty() {
            zip_name.push('-');
            zip_name.push_str(&sf);
        }
    }
    if !commits.is_empty() {
        let sc = sanitize_stem(&commits);
        if !sc.is_empty() {
            zip_name.push_str("-c_");
            zip_name.push_str(&sc);
        }
    }
    zip_name.push_str(".zip");

    Ok((zip_name, build_zip_archive(&zip_entries)))
}

pub(crate) fn build_http_all_diagnostics_zip(
    query_type: Option<&str>,
    query_filter: Option<&str>,
    query_commit: Option<&str>,
) -> Result<(String, Vec<u8>), (u16, String)> {
    build_http_all_diagnostics_zip_from_dir(
        std::path::Path::new("diagnostic_files"),
        query_type,
        query_filter,
        query_commit,
    )
}
