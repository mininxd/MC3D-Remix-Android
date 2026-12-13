//! Persistent player movement recordings for authentic on-road `--bot` / `--autobot` playback.

use std::collections::HashMap;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

pub(crate) const TRACKS_FILE_MAGIC: &[u8; 8] = b"MC3TRK01";
pub(crate) const DEFAULT_TRACKS_FILE: &str = "player_movement_records.bin";
pub(crate) const MAX_TRACKS_PER_CITY: usize = 24;
pub(crate) const MAX_POSES_PER_TRACK: usize = 360;
pub(crate) const MIN_COMMIT_POSES: usize = 20;
const SAMPLE_MIN_DIST_SQ: f32 = 5.5 * 5.5;
const TELEPORT_BREAK_DIST_SQ: f32 = 55.0 * 55.0;
const STALE_BREAK_TIME: Duration = Duration::from_secs(5);
const SAVE_MIN_INTERVAL: Duration = Duration::from_secs(10);

#[derive(Clone, Copy)]
pub(crate) struct RecordedPose {
    pub(crate) mat34: [f32; 12],
    pub(crate) speed: f32,
}

pub(crate) struct ActivePlayerTrack {
    pub(crate) city_id: u32,
    pub(crate) poses: Vec<RecordedPose>,
    pub(crate) committed_slot: Option<usize>,
    pub(crate) last_update: Instant,
}

pub(crate) struct TrackStore {
    pub(crate) city_tracks: HashMap<u32, Vec<Vec<RecordedPose>>>,
    pub(crate) active: HashMap<u32, ActivePlayerTrack>,
    pub(crate) file_path: Option<PathBuf>,
    pub(crate) last_save: Instant,
    pub(crate) dirty: bool,
}

impl TrackStore {
    pub(crate) fn new(file_path: Option<PathBuf>) -> Self {
        let mut city_tracks = HashMap::new();
        if let Some(ref p) = file_path {
            if let Ok(loaded) = load_tracks_file(p) {
                let total_tracks: usize = loaded.values().map(|v| v.len()).sum();
                if total_tracks > 0 {
                    println!(
                        "[BOT:TRACKS] Loaded {total_tracks} recorded player tracks across {} cities from {}",
                        loaded.len(),
                        p.display()
                    );
                }
                city_tracks = loaded;
            }
        }
        Self {
            city_tracks,
            active: HashMap::new(),
            file_path,
            last_save: Instant::now() - SAVE_MIN_INTERVAL,
            dirty: false,
        }
    }

    pub(crate) fn has_tracks(&self, city_id: u32) -> bool {
        self.city_tracks
            .get(&city_id)
            .map(|ts| ts.iter().any(|t| t.len() >= 2))
            .unwrap_or(false)
    }

    /// Record a live human driving frame. Returns Some(true) if a city just gained its first playable track.
    pub(crate) fn record_human_pose(
        &mut self,
        player_id: u32,
        city_id: u32,
        mat34: [f32; 12],
        speed: f32,
        now: Instant,
    ) -> bool {
        if !is_valid_road_pose(&mat34, speed) {
            return false;
        }
        let pose = RecordedPose { mat34, speed };
        let had_before = self.has_tracks(city_id);

        let should_break = match self.active.get(&player_id) {
            Some(cur) => {
                if cur.city_id != city_id || now.saturating_duration_since(cur.last_update) > STALE_BREAK_TIME {
                    true
                } else if let Some(last) = cur.poses.last() {
                    pose_dist_sq(last, &pose) > TELEPORT_BREAK_DIST_SQ
                } else {
                    false
                }
            }
            None => false,
        };

        if should_break {
            self.finalize_player(player_id, false);
        }

        let commit_now = {
            let entry = self.active.entry(player_id).or_insert_with(|| ActivePlayerTrack {
                city_id,
                poses: Vec::with_capacity(64),
                committed_slot: None,
                last_update: now,
            });
            entry.last_update = now;
            let append = match entry.poses.last() {
                None => true,
                Some(last) => pose_dist_sq(last, &pose) >= SAMPLE_MIN_DIST_SQ,
            };
            if append {
                if entry.poses.len() >= MAX_POSES_PER_TRACK {
                    true
                } else {
                    entry.poses.push(pose);
                    entry.poses.len() >= MIN_COMMIT_POSES && entry.poses.len() % 20 == 0
                }
            } else {
                false
            }
        };

        if commit_now {
            self.commit_active_snapshot(player_id);
            if let Some(cur) = self.active.get(&player_id) {
                if cur.poses.len() >= MAX_POSES_PER_TRACK {
                    // Start a fresh overlapping segment seeded from the tail pose so continuous highway drives split cleanly.
                    let tail = *cur.poses.last().unwrap();
                    self.active.insert(
                        player_id,
                        ActivePlayerTrack {
                            city_id,
                            poses: vec![tail, pose],
                            committed_slot: None,
                            last_update: now,
                        },
                    );
                }
            }
            self.maybe_save(false);
        }

        !had_before && self.has_tracks(city_id)
    }

    pub(crate) fn finalize_player(&mut self, player_id: u32, force_save: bool) -> bool {
        let Some(track) = self.active.remove(&player_id) else {
            return false;
        };
        if track.poses.len() < MIN_COMMIT_POSES {
            return false;
        }
        let had_before = self.has_tracks(track.city_id);
        Self::upsert_city_track(
            self.city_tracks.entry(track.city_id).or_default(),
            track.committed_slot,
            track.poses,
        );
        self.dirty = true;
        self.maybe_save(force_save);
        !had_before
    }

    fn commit_active_snapshot(&mut self, player_id: u32) {
        let Some(track) = self.active.get_mut(&player_id) else {
            return;
        };
        if track.poses.len() < MIN_COMMIT_POSES {
            return;
        }
        let list = self.city_tracks.entry(track.city_id).or_default();
        let slot = Self::upsert_city_track(list, track.committed_slot, track.poses.clone());
        track.committed_slot = Some(slot);
        self.dirty = true;
    }

    fn upsert_city_track(
        list: &mut Vec<Vec<RecordedPose>>,
        committed_slot: Option<usize>,
        poses: Vec<RecordedPose>,
    ) -> usize {
        if let Some(idx) = committed_slot {
            if idx < list.len() {
                list[idx] = poses;
                return idx;
            }
        }
        if list.len() < MAX_TRACKS_PER_CITY {
            list.push(poses);
            return list.len() - 1;
        }
        // Replace the shortest stored route when full so long city loops survive.
        let mut worst_idx = 0usize;
        let mut worst_len = list[0].len();
        for (i, t) in list.iter().enumerate().skip(1) {
            if t.len() < worst_len {
                worst_len = t.len();
                worst_idx = i;
            }
        }
        list[worst_idx] = poses;
        worst_idx
    }

    fn maybe_save(&mut self, force: bool) {
        if !self.dirty {
            return;
        }
        let Some(ref path) = self.file_path else {
            return;
        };
        if !force && self.last_save.elapsed() < SAVE_MIN_INTERVAL {
            return;
        }
        if save_tracks_file(path, &self.city_tracks).is_ok() {
            self.last_save = Instant::now();
            self.dirty = false;
        }
    }
}

pub(crate) fn is_valid_road_pose(mat34: &[f32; 12], speed: f32) -> bool {
    if !speed.is_finite() || !(2.0..=115.0).contains(&speed) {
        return false;
    }
    if !mat34.iter().all(|v| v.is_finite()) {
        return false;
    }
    // Ground Y range and upright chassis up-vector check (reject sky spawns & mid-air flips).
    mat34[10].abs() <= 95.0 && mat34[4] >= 0.45
}

pub(crate) fn pose_dist_sq(a: &RecordedPose, b: &RecordedPose) -> f32 {
    let dx = a.mat34[9] - b.mat34[9];
    let dy = a.mat34[10] - b.mat34[10];
    let dz = a.mat34[11] - b.mat34[11];
    dx * dx + dy * dy + dz * dz
}

pub(crate) fn save_tracks_file(
    path: &Path,
    city_tracks: &HashMap<u32, Vec<Vec<RecordedPose>>>,
) -> std::io::Result<()> {
    let mut buf = Vec::with_capacity(4096);
    buf.extend_from_slice(TRACKS_FILE_MAGIC);
    let mut city_ids: Vec<u32> = city_tracks.keys().copied().collect();
    city_ids.sort_unstable();
    buf.extend_from_slice(&(city_ids.len() as u32).to_le_bytes());
    for cid in city_ids {
        let tracks = &city_tracks[&cid];
        buf.extend_from_slice(&cid.to_le_bytes());
        buf.extend_from_slice(&(tracks.len() as u32).to_le_bytes());
        for track in tracks {
            buf.extend_from_slice(&(track.len() as u32).to_le_bytes());
            for p in track {
                for &v in &p.mat34 {
                    buf.extend_from_slice(&v.to_le_bytes());
                }
                buf.extend_from_slice(&p.speed.to_le_bytes());
            }
        }
    }

    if let Some(parent) = path.parent().filter(|p| !p.as_os_str().is_empty()) {
        let _ = std::fs::create_dir_all(parent);
    }
    let tmp_path = path.with_extension("bin.tmp");
    {
        let mut f = std::fs::OpenOptions::new()
            .create(true)
            .write(true)
            .truncate(true)
            .open(&tmp_path)?;
        f.write_all(&buf)?;
    }
    std::fs::rename(&tmp_path, path)?;
    Ok(())
}

pub(crate) fn load_tracks_file(path: &Path) -> std::io::Result<HashMap<u32, Vec<Vec<RecordedPose>>>> {
    let data = std::fs::read(path)?;
    if data.len() < 12 || &data[0..8] != TRACKS_FILE_MAGIC {
        return Err(std::io::Error::new(
            std::io::ErrorKind::InvalidData,
            "invalid track file header",
        ));
    }
    let mut off = 8usize;
    let read_u32 = |off: &mut usize| -> Option<u32> {
        let slice = data.get(*off..*off + 4)?;
        *off += 4;
        Some(u32::from_le_bytes([slice[0], slice[1], slice[2], slice[3]]))
    };
    let read_f32 = |off: &mut usize| -> Option<f32> {
        let slice = data.get(*off..*off + 4)?;
        *off += 4;
        Some(f32::from_le_bytes([slice[0], slice[1], slice[2], slice[3]]))
    };

    let city_count = (read_u32(&mut off).ok_or(std::io::ErrorKind::UnexpectedEof)? as usize).min(16);
    let mut out = HashMap::new();
    for _ in 0..city_count {
        let cid = read_u32(&mut off).ok_or(std::io::ErrorKind::UnexpectedEof)?;
        let track_count = (read_u32(&mut off).ok_or(std::io::ErrorKind::UnexpectedEof)? as usize)
            .min(MAX_TRACKS_PER_CITY);
        let mut tracks = Vec::with_capacity(track_count);
        for _ in 0..track_count {
            let pose_count = (read_u32(&mut off).ok_or(std::io::ErrorKind::UnexpectedEof)? as usize)
                .min(MAX_POSES_PER_TRACK);
            let mut poses = Vec::with_capacity(pose_count);
            let mut valid_track = true;
            for _ in 0..pose_count {
                let mut mat34 = [0.0f32; 12];
                for m in &mut mat34 {
                    *m = read_f32(&mut off).ok_or(std::io::ErrorKind::UnexpectedEof)?;
                }
                let speed = read_f32(&mut off).ok_or(std::io::ErrorKind::UnexpectedEof)?;
                if is_valid_road_pose(&mat34, speed) {
                    poses.push(RecordedPose { mat34, speed });
                } else {
                    valid_track = false;
                }
            }
            if valid_track && poses.len() >= 2 {
                tracks.push(poses);
            }
        }
        if !tracks.is_empty() {
            out.insert(cid, tracks);
        }
    }
    Ok(out)
}
