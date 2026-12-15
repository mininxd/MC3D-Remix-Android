//! Per-client bounded, non-blocking outbound writer queue.
//!
//! Decouples `state.players` broadcasts from slow or stalled mobile TCP/WebSocket sockets:
//! - Reliable control/text/pong frames have a dedicated bounded queue (`MAX_CONTROL_QUEUE`)
//!   and are always flushed ahead of binary state frames.
//! - High-frequency 30 Hz binary vehicle-state frames use a separate bounded queue
//!   (`MAX_BINARY_QUEUE`); when a lagging peer fills its binary queue, the oldest stale
//!   frame is dropped in favor of the latest snapshot so the server never stalls or bloats RAM.

use std::collections::VecDeque;
use std::io::Write;
use std::net::TcpStream;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Condvar, Mutex};
use std::thread;
use std::time::Duration;

use crate::protocol::write_ws_frame;

pub const MAX_CONTROL_QUEUE: usize = 128;
pub const MAX_BINARY_QUEUE: usize = 32;
const SOCKET_WRITE_TIMEOUT: Duration = Duration::from_secs(5);

#[derive(Debug, Clone, PartialEq, Eq)]
enum OutboundFrame {
    RawText(String),
    WsText(String),
    WsBinary(Vec<u8>),
    WsPong(Vec<u8>),
    WsPing,
}

struct QueueState {
    control: VecDeque<OutboundFrame>,
    binary: VecDeque<Vec<u8>>,
    closed: bool,
}

impl QueueState {
    fn new() -> Self {
        Self {
            control: VecDeque::with_capacity(16),
            binary: VecDeque::with_capacity(MAX_BINARY_QUEUE),
            closed: false,
        }
    }

    fn push_control(&mut self, frame: OutboundFrame) -> bool {
        if self.closed {
            return false;
        }
        if self.control.len() >= MAX_CONTROL_QUEUE {
            // Drop oldest control message only under extreme pathology so memory stays bounded.
            self.control.pop_front();
        }
        self.control.push_back(frame);
        true
    }

    /// Returns `true` if a stale binary frame had to be evicted/coalesced to make room.
    fn push_binary(&mut self, data: Vec<u8>) -> Option<bool> {
        if self.closed {
            return None;
        }
        // Coalesce queued vehicle-state frames per sender player_id ("MC3U" + u32 pid) so a slower mobile
        // socket ALWAYS receives the freshest car position instead of draining seconds of stale positions!
        if data.len() >= 8 && &data[0..4] == b"MC3U" {
            let sender_pid = &data[4..8];
            for existing in self.binary.iter_mut() {
                if existing.len() >= 8 && &existing[0..4] == b"MC3U" && &existing[4..8] == sender_pid {
                    *existing = data;
                    return Some(true);
                }
            }
        }
        let mut evicted = false;
        if self.binary.len() >= MAX_BINARY_QUEUE {
            self.binary.pop_front();
            evicted = true;
        }
        self.binary.push_back(data);
        Some(evicted)
    }

    fn pop_next(&mut self) -> Option<OutboundFrame> {
        if let Some(ctrl) = self.control.pop_front() {
            return Some(ctrl);
        }
        self.binary.pop_front().map(OutboundFrame::WsBinary)
    }
}

struct Shared {
    state: Mutex<QueueState>,
    cv: Condvar,
    dropped_binary: AtomicU64,
}

pub struct PeerWriter {
    shared: Arc<Shared>,
    is_websocket: bool,
}

impl PeerWriter {
    pub fn spawn(stream: TcpStream, is_websocket: bool) -> Self {
        let _ = stream.set_nodelay(true);
        let _ = stream.set_write_timeout(Some(SOCKET_WRITE_TIMEOUT));

        let shared = Arc::new(Shared {
            state: Mutex::new(QueueState::new()),
            cv: Condvar::new(),
            dropped_binary: AtomicU64::new(0),
        });
        let bg = Arc::clone(&shared);
        let _ = thread::Builder::new()
            .name("mc3dr-peer-tx".to_string())
            .spawn(move || writer_loop(stream, bg));

        Self {
            shared,
            is_websocket,
        }
    }

    pub fn send_text(&self, line: &str) {
        let frame = if self.is_websocket {
            OutboundFrame::WsText(line.to_string())
        } else {
            OutboundFrame::RawText(line.to_string())
        };
        if let Ok(mut q) = self.shared.state.lock() {
            if q.push_control(frame) {
                self.shared.cv.notify_one();
            }
        }
    }

    pub fn send_binary(&self, data: &[u8]) {
        if !self.is_websocket {
            return;
        }
        if let Ok(mut q) = self.shared.state.lock() {
            if let Some(evicted) = q.push_binary(data.to_vec()) {
                if evicted {
                    self.shared.dropped_binary.fetch_add(1, Ordering::Relaxed);
                }
                self.shared.cv.notify_one();
            }
        }
    }

    pub fn send_ws_ping(&self) {
        if !self.is_websocket {
            return;
        }
        if let Ok(mut q) = self.shared.state.lock() {
            if q.push_control(OutboundFrame::WsPing) {
                self.shared.cv.notify_one();
            }
        }
    }

    pub fn send_ws_pong(&self, data: &[u8]) {
        if !self.is_websocket {
            return;
        }
        if let Ok(mut q) = self.shared.state.lock() {
            if q.push_control(OutboundFrame::WsPong(data.to_vec())) {
                self.shared.cv.notify_one();
            }
        }
    }

    pub fn close(&self) {
        if let Ok(mut q) = self.shared.state.lock() {
            q.closed = true;
            q.control.clear();
            q.binary.clear();
            self.shared.cv.notify_all();
        }
    }

    #[allow(dead_code)]
    pub fn dropped_binary_count(&self) -> u64 {
        self.shared.dropped_binary.load(Ordering::Relaxed)
    }
}

impl Drop for PeerWriter {
    fn drop(&mut self) {
        self.close();
    }
}

fn writer_loop(mut stream: TcpStream, shared: Arc<Shared>) {
    loop {
        let frame = {
            let mut q = match shared.state.lock() {
                Ok(guard) => guard,
                Err(_) => return,
            };
            while q.control.is_empty() && q.binary.is_empty() && !q.closed {
                q = match shared.cv.wait(q) {
                    Ok(guard) => guard,
                    Err(_) => return,
                };
            }
            if q.closed && q.control.is_empty() {
                return;
            }
            match q.pop_next() {
                Some(f) => f,
                None => continue,
            }
        };

        let res = match frame {
            OutboundFrame::RawText(line) => stream
                .write_all(line.as_bytes())
                .and_then(|_| stream.write_all(b"\n")),
            OutboundFrame::WsText(line) => write_ws_frame(&mut stream, 0x1, line.as_bytes()),
            OutboundFrame::WsBinary(data) => write_ws_frame(&mut stream, 0x2, &data),
            OutboundFrame::WsPong(data) => write_ws_frame(&mut stream, 0xA, &data),
            OutboundFrame::WsPing => write_ws_frame(&mut stream, 0x9, b"mc3dr"),
        };

        if res.is_err() {
            if let Ok(mut q) = shared.state.lock() {
                q.closed = true;
                q.control.clear();
                q.binary.clear();
            }
            return;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn binary_overflow_drops_oldest_and_keeps_control_priority() {
        let mut q = QueueState::new();
        for i in 0..(MAX_BINARY_QUEUE + 5) {
            let evicted = q.push_binary(vec![i as u8]).unwrap();
            assert_eq!(evicted, i >= MAX_BINARY_QUEUE);
        }
        assert_eq!(q.binary.len(), MAX_BINARY_QUEUE);
        // Oldest 5 (0..5) were evicted; next binary frame should be 5
        assert_eq!(q.binary.front().unwrap(), &vec![5u8]);

        // Control frame always dequeues ahead of binary frames
        assert!(q.push_control(OutboundFrame::WsText("PEER_VEH 1 rx7".into())));
        assert_eq!(
            q.pop_next(),
            Some(OutboundFrame::WsText("PEER_VEH 1 rx7".into()))
        );
        assert_eq!(q.pop_next(), Some(OutboundFrame::WsBinary(vec![5u8])));
    }

    #[test]
    fn closed_queue_rejects_new_frames() {
        let mut q = QueueState::new();
        q.closed = true;
        assert!(!q.push_control(OutboundFrame::RawText("HI".into())));
        assert_eq!(q.push_binary(vec![1, 2, 3]), None);
    }
}
