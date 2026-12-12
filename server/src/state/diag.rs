//! Diagnostic log uploads received as "DIAG" binary frames.

use std::io::Write;

use crate::config::{
    DIAG_MAGIC, MAX_DIAG_FILE_BYTES,
};

use super::ServerState;

impl ServerState {
    pub(crate) fn handle_diag_binary(&self, sender_id: u32, payload: &[u8]) {
        if payload.len() < 9 || &payload[0..4] != DIAG_MAGIC {
            return;
        }
        let op = payload[4];
        let folder_len = u16::from_le_bytes([payload[5], payload[6]]) as usize;
        let name_len = u16::from_le_bytes([payload[7], payload[8]]) as usize;
        if folder_len == 0 || folder_len > 64 || name_len == 0 || name_len > 64 {
            return;
        }
        let hdr_len = 9 + folder_len + name_len;
        if payload.len() < hdr_len {
            return;
        }
        let raw_folder = String::from_utf8_lossy(&payload[9..9 + folder_len]);
        let raw_name = String::from_utf8_lossy(&payload[9 + folder_len..hdr_len]);
        let data = &payload[hdr_len..];

        // Strictly sanitize folder ("username@userid") and filename ("*log.txt") against path traversal.
        let safe_folder: String = raw_folder
            .chars()
            .filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '@'))
            .take(64)
            .collect();
        let safe_folder = safe_folder.trim_start_matches('.').to_string();
        if safe_folder.is_empty() || safe_folder.contains("..") {
            return;
        }

        let safe_name: String = raw_name
            .chars()
            .filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.'))
            .take(64)
            .collect();
        let safe_name = safe_name.trim_start_matches('.').to_string();
        if safe_name.is_empty()
            || safe_name.contains("..")
            || !safe_name.to_ascii_lowercase().ends_with(".txt")
        {
            return;
        }

        let dir_path = std::path::Path::new("diagnostic_files").join(&safe_folder);
        if std::fs::create_dir_all(&dir_path).is_err() {
            return;
        }
        let file_path = dir_path.join(&safe_name);

        match op {
            0 => {
                if (data.len() as u64) > MAX_DIAG_FILE_BYTES {
                    return;
                }
                if let Ok(mut f) = std::fs::OpenOptions::new()
                    .create(true)
                    .write(true)
                    .truncate(true)
                    .open(&file_path)
                {
                    let _ = f.write_all(data);
                }
            }
            1 => {
                if data.is_empty() {
                    return;
                }
                let cur_len = std::fs::metadata(&file_path).map(|m| m.len()).unwrap_or(0);
                if cur_len.saturating_add(data.len() as u64) > MAX_DIAG_FILE_BYTES {
                    return;
                }
                if let Ok(mut f) = std::fs::OpenOptions::new()
                    .create(true)
                    .append(true)
                    .open(&file_path)
                {
                    let _ = f.write_all(data);
                }
            }
            2 => {
                let final_len = std::fs::metadata(&file_path).map(|m| m.len()).unwrap_or(0);
                println!(
                    "[DIAG] Saved {} ({} B) from Player #{}",
                    file_path.display(),
                    final_len,
                    sender_id
                );
            }
            _ => {}
        }
    }
}
