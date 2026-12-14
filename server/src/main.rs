mod bots;
mod client;
mod config;
mod diagnostics;
mod peer_writer;
mod protocol;
mod rate_limit;
mod state;
mod tracks;

use std::net::{SocketAddr, TcpListener};
use std::sync::Arc;
use std::thread;

use crate::bots::run_bot_simulator;
use crate::client::{handle_client, run_udp_relay, run_ws_keepalive};
use crate::config::Config;
use crate::state::ServerState;

fn main() {
    let cfg = Config::from_args();
    let listen_addr = format!("{}:{}", cfg.host, cfg.port);
    let udp_addr = format!("{}:{}", cfg.host, cfg.udp_port);

    let listener = match TcpListener::bind(&listen_addr) {
        Ok(l) => l,
        Err(e) => {
            eprintln!("[ERR] Failed to bind {listen_addr}: {e}");
            std::process::exit(1);
        }
    };

    let state = Arc::new(ServerState::new(cfg.udp_port));

    let bot_mode = if cfg.autobot { "autobot (AI moving)" } else { "static (parked)" };
    println!("================================================");
    println!("  MC3D Remix Online Server (Rust Beta v0.3.0)");
    println!("  WebSocket / TCP : ws://{listen_addr}");
    println!("  UDP Relay       : {udp_addr}");
    println!("  Debug Bots      : {} per city | mode={bot_mode} | city={}", cfg.bots_per_city, cfg.bot_city);
    println!("================================================");

    if cfg.bots_per_city > 0 {
        state.spawn_debug_bots(cfg.bots_per_city, &cfg.bot_city, cfg.autobot);
    }

    {
        let bot_state = Arc::clone(&state);
        thread::spawn(move || run_bot_simulator(bot_state));
    }

    {
        let ka_state = Arc::clone(&state);
        thread::spawn(move || run_ws_keepalive(ka_state));
    }

    {
        let udp_state = Arc::clone(&state);
        thread::spawn(move || run_udp_relay(udp_addr, udp_state));
    }

    for incoming in listener.incoming() {
        match incoming {
            Ok(stream) => {
                let addr = stream
                    .peer_addr()
                    .unwrap_or_else(|_| SocketAddr::from(([0, 0, 0, 0], 0)));
                let client_state = Arc::clone(&state);
                thread::spawn(move || handle_client(stream, addr, client_state));
            }
            Err(e) => {
                eprintln!("[NET] Accept error: {e}");
            }
        }
    }
}

#[cfg(test)]
mod tests;
