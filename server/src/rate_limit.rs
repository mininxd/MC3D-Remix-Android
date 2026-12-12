use std::collections::{HashMap, VecDeque};
use std::net::IpAddr;
use std::time::{Duration, Instant};

pub(crate) struct HttpRateLimitDecision {
    pub(crate) allowed: bool,
    pub(crate) limit: usize,
    pub(crate) remaining: usize,
    pub(crate) reset_secs: u64,
    pub(crate) retry_after_secs: u64,
}

pub(crate) struct HttpRateLimiter {
    pub(crate) limit: usize,
    pub(crate) window: Duration,
    pub(crate) max_ips: usize,
    pub(crate) buckets: HashMap<IpAddr, VecDeque<Instant>>,
    pub(crate) last_prune: Instant,
}

impl HttpRateLimiter {
    pub(crate) fn new(limit: usize, window: Duration, max_ips: usize, now: Instant) -> Self {
        Self {
            limit,
            window,
            max_ips: max_ips.max(1),
            buckets: HashMap::new(),
            last_prune: now,
        }
    }

    pub(crate) fn prune(&mut self, now: Instant) {
        self.buckets.retain(|_, q| {
            while q
                .front()
                .is_some_and(|&t| now.saturating_duration_since(t) >= self.window)
            {
                q.pop_front();
            }
            !q.is_empty()
        });
        self.last_prune = now;
    }

    pub(crate) fn check_at(&mut self, ip: IpAddr, now: Instant) -> HttpRateLimitDecision {
        if now.saturating_duration_since(self.last_prune) >= self.window
            || self.buckets.len() >= self.max_ips
        {
            self.prune(now);
        }

        if !self.buckets.contains_key(&ip) && self.buckets.len() >= self.max_ips {
            if let Some(oldest_ip) = self
                .buckets
                .iter()
                .min_by_key(|(_, q)| q.back().copied().unwrap_or(now))
                .map(|(&k, _)| k)
            {
                self.buckets.remove(&oldest_ip);
            }
        }

        let queue = self.buckets.entry(ip).or_default();
        while queue
            .front()
            .is_some_and(|&t| now.saturating_duration_since(t) >= self.window)
        {
            queue.pop_front();
        }

        if queue.len() >= self.limit {
            let oldest = *queue.front().unwrap_or(&now);
            let wait_dur = self
                .window
                .saturating_sub(now.saturating_duration_since(oldest));
            let retry_after_secs = ((wait_dur.as_millis() + 999) / 1000).max(1) as u64;
            return HttpRateLimitDecision {
                allowed: false,
                limit: self.limit,
                remaining: 0,
                reset_secs: retry_after_secs,
                retry_after_secs,
            };
        }

        queue.push_back(now);
        let remaining = self.limit.saturating_sub(queue.len());
        let oldest = *queue.front().unwrap_or(&now);
        let reset_dur = self
            .window
            .saturating_sub(now.saturating_duration_since(oldest));
        let reset_secs = ((reset_dur.as_millis() + 999) / 1000).max(1) as u64;
        HttpRateLimitDecision {
            allowed: true,
            limit: self.limit,
            remaining,
            reset_secs,
            retry_after_secs: 0,
        }
    }
}

pub(crate) fn canonicalize_ip(ip: IpAddr) -> IpAddr {
    match ip {
        IpAddr::V6(v6) => v6.to_ipv4_mapped().map(IpAddr::V4).unwrap_or(IpAddr::V6(v6)),
        IpAddr::V4(v4) => IpAddr::V4(v4),
    }
}

pub(crate) fn extract_http_client_ip(
    peer_ip: IpAddr,
    cf_connecting_ip: Option<&str>,
    x_real_ip: Option<&str>,
    x_forwarded_for: Option<&str>,
) -> IpAddr {
    let canon_peer = canonicalize_ip(peer_ip);
    if !canon_peer.is_loopback() {
        return canon_peer;
    }
    let candidates = [
        cf_connecting_ip,
        x_real_ip,
        x_forwarded_for.and_then(|s| s.split(',').next()),
    ];
    for cand in candidates.into_iter().flatten() {
        if let Ok(parsed) = cand.trim().parse::<IpAddr>() {
            return canonicalize_ip(parsed);
        }
    }
    canon_peer
}
