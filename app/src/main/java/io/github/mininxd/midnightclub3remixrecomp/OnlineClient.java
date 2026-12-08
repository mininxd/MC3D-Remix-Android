package io.github.mininxd.midnightclub3remixrecomp;

import android.util.Base64;
import android.util.Log;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Collections;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicInteger;

import javax.net.ssl.SNIHostName;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

// Standalone RFC 6455 WebSocket client supporting both ws:// and wss:// with automatic protocol detection.
// Uses only standard Android SDK sockets + system TLS store (zero external Gradle dependencies).
public final class OnlineClient {
    private static final String TAG = "MC3DR_Online";
    private static final String WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    private static final int STATE_OFFLINE = 0;
    private static final int STATE_CONNECTING = 1;
    private static final int STATE_CONNECTED = 2;
    private static final int STATE_ERROR = 3;

    public static native void nativeOnOnlineStatus(int state, String statusText, int playerId, int onlineCount);
    public static native void nativeOnOnlineLog(String level, String subsys, String message);
    public static native void nativeOnOnlineText(String line);
    public static native void nativeOnOnlineBinary(byte[] data);

    private static final class Endpoint {
        final boolean useTls;
        final boolean autoFallbackTls;
        final String host;
        final int port;
        final String path;

        Endpoint(boolean useTls, boolean autoFallbackTls, String host, int port, String path) {
            this.useTls = useTls;
            this.autoFallbackTls = autoFallbackTls;
            this.host = host;
            this.port = port;
            this.path = path;
        }
    }

    private final Object lock = new Object();
    private final Object writeLock = new Object();
    private final SecureRandom rng = new SecureRandom();
    private final AtomicInteger generation = new AtomicInteger(0);

    private volatile boolean active = false;
    private volatile Socket socket;
    private volatile OutputStream outStream;
    private volatile int playerId = 0;
    private volatile int onlineCount = 0;
    private volatile String userId = "";
    private Thread worker;

    public void setUserId(final String rawUid) {
        if (rawUid == null) {
            userId = "";
            return;
        }
        final String trimmed = rawUid.trim();
        if (trimmed.length() == 8 && trimmed.matches("\\d{8}")) {
            userId = trimmed;
        }
    }

    public void connect(final String rawUrl, final String rawUsername) {
        final int gen = generation.incrementAndGet();
        final String url = (rawUrl == null || rawUrl.trim().isEmpty()) ? "server-mc3dr.mininxd.tech" : rawUrl.trim();
        final String username = (rawUsername == null || rawUsername.trim().isEmpty()) ? "Player" : rawUsername.trim();

        synchronized (lock) {
            active = true;
            closeSocketQuietly();
            worker = new Thread(() -> runLoop(gen, url, username), "mc3dr-online");
            worker.setDaemon(true);
            worker.start();
        }
    }

    public void disconnect() {
        generation.incrementAndGet();
        synchronized (lock) {
            active = false;
            closeSocketQuietly();
        }
        playerId = 0;
        onlineCount = 0;
        notifyStatus(STATE_OFFLINE, "Offline", 0, 0);
    }

    public void sendText(String text) {
        if (text == null || !active) return;
        sendFrame(0x1, text.getBytes(StandardCharsets.UTF_8));
    }

    public void sendBinary(byte[] payload) {
        if (payload == null || payload.length == 0 || !active) return;
        sendFrame(0x2, payload);
    }

    private void runLoop(int gen, String rawUrl, String username) {
        final Endpoint ep = parseEndpoint(rawUrl);
        logNet("INFO", "RESOLVE", "raw='" + rawUrl + "' -> scheme=" + (ep.useTls ? "wss" : "ws")
                + " host='" + ep.host + "' port=" + ep.port + " path='" + ep.path
                + "' autoFallbackTls=" + ep.autoFallbackTls + " gen=" + gen);
        int attempt = 0;
        while (active && generation.get() == gen) {
            attempt++;
            notifyStatus(STATE_CONNECTING, "Connecting...", 0, 0);
            try {
                if (ep.useTls) {
                    connectAndRun(gen, attempt, ep.host, ep.port, ep.path, true, username);
                } else {
                    try {
                        connectAndRun(gen, attempt, ep.host, ep.port, ep.path, false, username);
                    } catch (IOException plainErr) {
                        if (ep.autoFallbackTls && active && generation.get() == gen) {
                            logNet("WARN", "FALLBACK", "Plain ws:// failed on " + ep.host + ":" + ep.port
                                    + " (" + plainErr.getMessage() + "), auto-retrying wss://");
                            Log.i(TAG, "Plain ws:// failed on " + ep.host + ":" + ep.port + ", auto-retrying wss://");
                            connectAndRun(gen, attempt, ep.host, ep.port, ep.path, true, username);
                        } else {
                            throw plainErr;
                        }
                    }
                }
            } catch (Exception e) {
                String errMsg = e.getClass().getSimpleName() + ": " + e.getMessage();
                if (e instanceof javax.net.ssl.SSLHandshakeException && countDots(ep.host) >= 3) {
                    logNet("ERROR", "TLS_HINT", "Host '" + ep.host
                            + "' is a multi-level subdomain; Cloudflare free Universal SSL only covers 1-level subdomains (e.g. mc3dr.mininxd.tech)");
                }
                logNet("ERROR", "SOCKET", "attempt=#" + attempt + " failed (" + rawUrl + ") -> " + errMsg);
                Log.w(TAG, "Connection error (" + rawUrl + "): " + errMsg);
                if (active && generation.get() == gen) {
                    String statusLabel = (e instanceof javax.net.ssl.SSLHandshakeException) ? "SSL Error" : "Disconnected";
                    notifyStatus(STATE_ERROR, statusLabel, 0, 0);
                }
            } finally {
                closeSocketQuietly();
                playerId = 0;
                onlineCount = 0;
            }

            if (!active || generation.get() != gen) break;
            logNet("INFO", "RETRY", "Scheduling reconnect in 3000ms (next attempt=#" + (attempt + 1) + ")");
            try {
                Thread.sleep(3000);
            } catch (InterruptedException ignored) {
                break;
            }
        }
    }

    private void connectAndRun(int gen, int attempt, String host, int port, String path, boolean tls, String username)
            throws Exception {
        long t0 = System.currentTimeMillis();
        logNet("INFO", "CONNECT", "attempt=#" + attempt + " dialing " + (tls ? "wss://" : "ws://")
                + host + ":" + port + path);
        Socket s;
        if (tls) {
            SSLSocketFactory factory = (SSLSocketFactory) SSLSocketFactory.getDefault();
            SSLSocket ssl = (SSLSocket) factory.createSocket();
            ssl.connect(new InetSocketAddress(host, port), 8000);
            long tcpMs = System.currentTimeMillis() - t0;
            if (!isIpLiteral(host)) {
                SSLParameters params = ssl.getSSLParameters();
                params.setServerNames(Collections.singletonList(new SNIHostName(host)));
                ssl.setSSLParameters(params);
            }
            ssl.startHandshake();
            long tlsMs = System.currentTimeMillis() - t0;
            javax.net.ssl.SSLSession sess = ssl.getSession();
            logNet("INFO", "TLS", "Handshake OK in " + tlsMs + "ms (tcp=" + tcpMs + "ms) | protocol="
                    + sess.getProtocol() + " cipher=" + sess.getCipherSuite() + " sni=" + (!isIpLiteral(host)));
            s = ssl;
        } else {
            s = new Socket();
            s.connect(new InetSocketAddress(host, port), 8000);
            long tcpMs = System.currentTimeMillis() - t0;
            logNet("INFO", "TCP", "Connected to " + s.getRemoteSocketAddress() + " in " + tcpMs + "ms");
        }

        s.setTcpNoDelay(true);
        s.setSoTimeout(20000);
        synchronized (lock) {
            if (!active || generation.get() != gen) {
                s.close();
                return;
            }
            socket = s;
            outStream = s.getOutputStream();
        }

        BufferedInputStream in = new BufferedInputStream(s.getInputStream());
        performHandshake(in, s.getOutputStream(), host, port, path, tls);
        long totalMs = System.currentTimeMillis() - t0;
        logNet("INFO", "WS_OPEN", "WebSocket 101 Switching Protocols verified in " + totalMs
                + "ms | sending HELLO " + username);

        notifyStatus(STATE_CONNECTED, tls ? "Connected (WSS)" : "Connected (WS)", 0, 1);
        sendText("HELLO " + username);
        final String uid = this.userId;
        if (uid != null && uid.length() == 8) {
            sendText("USER_ID " + uid);
        }

        long lastPingMs = System.currentTimeMillis();
        while (active && generation.get() == gen) {
            try {
                readNextFrame(in);
            } catch (java.net.SocketTimeoutException timeout) {
                long now = System.currentTimeMillis();
                if (now - lastPingMs >= 15000) {
                    logNet("DEBUG", "KEEPALIVE", "Sending WS PING keepalive frame");
                    sendFrame(0x9, "ping".getBytes(StandardCharsets.UTF_8));
                    lastPingMs = now;
                }
            }
        }
    }

    private void performHandshake(InputStream in, OutputStream out, String host, int port, String path, boolean tls)
            throws Exception {
        byte[] keyBytes = new byte[16];
        rng.nextBytes(keyBytes);
        String key = Base64.encodeToString(keyBytes, Base64.NO_WRAP);

        String hostHeader = ((tls && port == 443) || (!tls && port == 80))
                ? host
                : (host + ":" + port);

        String req = "GET " + path + " HTTP/1.1\r\n"
                + "Host: " + hostHeader + "\r\n"
                + "Upgrade: websocket\r\n"
                + "Connection: Upgrade\r\n"
                + "Sec-WebSocket-Key: " + key + "\r\n"
                + "Sec-WebSocket-Version: 13\r\n"
                + "User-Agent: MC3DR-Android/1.2\r\n\r\n";
        out.write(req.getBytes(StandardCharsets.US_ASCII));
        out.flush();

        String statusLine = readHttpLine(in);
        if (statusLine == null || !statusLine.contains(" 101 ")) {
            throw new IOException("WebSocket upgrade rejected: " + statusLine);
        }

        String acceptHeader = null;
        while (true) {
            String line = readHttpLine(in);
            if (line == null || line.isEmpty()) break;
            int colon = line.indexOf(':');
            if (colon > 0) {
                String k = line.substring(0, colon).trim().toLowerCase(Locale.US);
                if ("sec-websocket-accept".equals(k)) {
                    acceptHeader = line.substring(colon + 1).trim();
                }
            }
        }

        MessageDigest sha1 = MessageDigest.getInstance("SHA-1");
        String expected = Base64.encodeToString(
                sha1.digest((key + WS_GUID).getBytes(StandardCharsets.US_ASCII)),
                Base64.NO_WRAP);
        if (!expected.equals(acceptHeader)) {
            throw new IOException("Invalid Sec-WebSocket-Accept");
        }
    }

    private String readHttpLine(InputStream in) throws IOException {
        ByteArrayOutputStream buf = new ByteArrayOutputStream(128);
        while (true) {
            int b = in.read();
            if (b < 0) return buf.size() == 0 ? null : buf.toString("ISO-8859-1");
            if (b == '\n') {
                byte[] raw = buf.toByteArray();
                int len = raw.length;
                if (len > 0 && raw[len - 1] == '\r') len--;
                return new String(raw, 0, len, StandardCharsets.ISO_8859_1);
            }
            buf.write(b);
            if (buf.size() > 8192) throw new IOException("HTTP header too long");
        }
    }

    private void readNextFrame(InputStream in) throws IOException {
        int b0 = in.read();
        if (b0 < 0) throw new EOFException("Server closed connection");
        int b1 = in.read();
        if (b1 < 0) throw new EOFException("Truncated frame header");

        int opcode = b0 & 0x0F;
        boolean masked = (b1 & 0x80) != 0;
        long len = b1 & 0x7F;
        if (len == 126) {
            byte[] ext = readExact(in, 2);
            len = ((ext[0] & 0xFF) << 8) | (ext[1] & 0xFF);
        } else if (len == 127) {
            byte[] ext = readExact(in, 8);
            len = 0;
            for (int i = 0; i < 8; i++) {
                len = (len << 8) | (ext[i] & 0xFFL);
            }
        }
        if (len < 0 || len > 65536) throw new IOException("Frame too large: " + len);

        byte[] mask = masked ? readExact(in, 4) : null;
        byte[] payload = readExact(in, (int) len);
        if (mask != null) {
            for (int i = 0; i < payload.length; i++) {
                payload[i] ^= mask[i & 3];
            }
        }

        switch (opcode) {
            case 0x1: {
                String msg = new String(payload, StandardCharsets.UTF_8).trim();
                handleServerText(msg);
                break;
            }
            case 0x2: {
                try {
                    nativeOnOnlineBinary(payload);
                } catch (Throwable ignored) {
                }
                break;
            }
            case 0x8:
                throw new EOFException("WebSocket close frame");
            case 0x9:
                sendFrame(0xA, payload);
                break;
            default:
                break;
        }
    }

    private void handleServerText(String msg) {
        if (msg.isEmpty()) return;
        String[] parts = msg.split("\\s+");
        if (parts.length >= 2 && "WELCOME".equals(parts[0])) {
            try {
                playerId = Integer.parseInt(parts[1]);
                if (parts.length >= 5) {
                    onlineCount = Integer.parseInt(parts[4]);
                } else {
                    onlineCount = Math.max(1, onlineCount);
                }
            } catch (NumberFormatException ignored) {
            }
            notifyStatus(STATE_CONNECTED, "Connected (" + Math.max(1, onlineCount) + " online)",
                    playerId, onlineCount);
        } else if (parts.length >= 2 && "ONLINE_COUNT".equals(parts[0])) {
            try {
                onlineCount = Integer.parseInt(parts[1]);
            } catch (NumberFormatException ignored) {
            }
            notifyStatus(STATE_CONNECTED, "Connected (" + Math.max(1, onlineCount) + " online)",
                    playerId, onlineCount);
        }
        try {
            nativeOnOnlineText(msg);
        } catch (Throwable ignored) {
        }
    }

    private void sendFrame(int opcode, byte[] payload) {
        OutputStream os = outStream;
        if (os == null) return;
        byte[] mask = new byte[4];
        rng.nextBytes(mask);
        int len = payload.length;
        try {
            synchronized (writeLock) {
                os.write(0x80 | (opcode & 0x0F));
                if (len <= 125) {
                    os.write(0x80 | len);
                } else if (len <= 65535) {
                    os.write(0x80 | 126);
                    os.write((len >> 8) & 0xFF);
                    os.write(len & 0xFF);
                } else {
                    os.write(0x80 | 127);
                    for (int i = 7; i >= 0; i--) {
                        os.write((int) ((len >>> (i * 8)) & 0xFF));
                    }
                }
                os.write(mask);
                byte[] masked = new byte[len];
                for (int i = 0; i < len; i++) {
                    masked[i] = (byte) (payload[i] ^ mask[i & 3]);
                }
                os.write(masked);
                os.flush();
            }
        } catch (IOException ignored) {
            closeSocketQuietly();
        }
    }

    private static byte[] readExact(InputStream in, int count) throws IOException {
        byte[] out = new byte[count];
        int off = 0;
        while (off < count) {
            int n = in.read(out, off, count - off);
            if (n < 0) throw new EOFException("Unexpected EOF");
            off += n;
        }
        return out;
    }

    private void closeSocketQuietly() {
        outStream = null;
        Socket s = socket;
        socket = null;
        if (s != null) {
            try {
                s.close();
            } catch (IOException ignored) {
            }
        }
    }

    private void notifyStatus(int state, String text, int pid, int count) {
        try {
            nativeOnOnlineStatus(state, text, pid, count);
        } catch (Throwable ignored) {
        }
    }

    private void logNet(String level, String subsys, String message) {
        try {
            nativeOnOnlineLog(level, subsys, message);
        } catch (Throwable ignored) {
        }
    }

    // Auto-detects ws:// vs wss:// from explicit scheme, port, or public domain name.
    private static Endpoint parseEndpoint(String raw) {
        String s = raw.trim();
        boolean explicitScheme = false;
        boolean tls = false;
        int defaultPort = 7777;

        String low = s.toLowerCase(Locale.US);
        if (low.startsWith("wss://")) {
            explicitScheme = true;
            tls = true;
            defaultPort = 443;
            s = s.substring(6);
        } else if (low.startsWith("https://")) {
            explicitScheme = true;
            tls = true;
            defaultPort = 443;
            s = s.substring(8);
        } else if (low.startsWith("ws://")) {
            explicitScheme = true;
            tls = false;
            defaultPort = 7777;
            s = s.substring(5);
        } else if (low.startsWith("udp://")) {
            explicitScheme = true;
            tls = false;
            defaultPort = 7777;
            s = s.substring(6);
        } else if (low.startsWith("http://")) {
            explicitScheme = true;
            tls = false;
            defaultPort = 80;
            s = s.substring(7);
        }

        String path = "/";
        int slash = s.indexOf('/');
        if (slash >= 0) {
            path = s.substring(slash);
            s = s.substring(0, slash);
        }

        String host = s;
        int port = -1;
        int colon = s.lastIndexOf(':');
        if (colon > 0 && s.indexOf(']') < colon) {
            host = s.substring(0, colon);
            try {
                port = Integer.parseInt(s.substring(colon + 1));
            } catch (NumberFormatException ignored) {
                port = -1;
            }
        }
        if (host.startsWith("[") && host.endsWith("]") && host.length() > 2) {
            host = host.substring(1, host.length() - 1);
        }
        if (host.isEmpty()) host = "localhost";

        boolean autoFallbackTls = false;
        if (explicitScheme) {
            if (port <= 0) port = defaultPort;
        } else {
            boolean rawIpOrLocalhost = isIpLiteral(host) || "localhost".equalsIgnoreCase(host);
            if (port == 443) {
                tls = true;
            } else if (rawIpOrLocalhost) {
                // Raw IP addresses and localhost stay plain ws:// unless https:// or wss:// is explicitly given
                tls = false;
                if (port <= 0) port = 7777;
            } else {
                // Any domain name automatically uses wss:// (TLS/HTTPS tunnel) without typing https:// or wss://
                tls = true;
                if (port <= 0) port = 443;
            }
        }

        return new Endpoint(tls, autoFallbackTls, host, port, path);
    }

    private static int countDots(String s) {
        int n = 0;
        if (s != null) {
            for (int i = 0; i < s.length(); i++) {
                if (s.charAt(i) == '.') n++;
            }
        }
        return n;
    }

    private static boolean isIpLiteral(String host) {
        if (host.contains(":")) return true;
        for (int i = 0; i < host.length(); i++) {
            char c = host.charAt(i);
            if (c != '.' && (c < '0' || c > '9')) return false;
        }
        return !host.isEmpty();
    }

    private static boolean isLocalOrLanHost(String host) {
        String h = host.toLowerCase(Locale.US);
        if ("localhost".equals(h) || "127.0.0.1".equals(h) || "::1".equals(h)) return true;
        if (h.startsWith("127.") || h.startsWith("10.") || h.startsWith("192.168.")) return true;
        if (h.startsWith("172.")) {
            int dot = h.indexOf('.', 4);
            if (dot > 4) {
                try {
                    int second = Integer.parseInt(h.substring(4, dot));
                    if (second >= 16 && second <= 31) return true;
                } catch (NumberFormatException ignored) {
                }
            }
        }
        return isIpLiteral(h);
    }
}
