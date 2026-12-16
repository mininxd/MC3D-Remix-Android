package io.github.mininxd.midnightclub3remixrecomp;

import android.os.Looper;
import android.util.Base64;
import android.util.Log;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;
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
    private final AtomicBoolean diagUploadStarted = new AtomicBoolean(false);

    private volatile boolean active = false;
    private volatile Socket socket;
    private volatile OutputStream outStream;
    private volatile int playerId = 0;
    private volatile int onlineCount = 0;
    private volatile int udpPort = 0;
    private volatile int currentRoomId = 0;
    private volatile int currentGen = 0;
    private volatile String activeHost = "";
    private volatile String userId = "";
    private volatile String activeServerUrl = "server-mc3dr.mininxd.tech";
    private volatile DatagramSocket udpSocket;
    private volatile InetAddress udpHostAddr;
    private volatile long lastUdpAckMs = 0L;
    private final AtomicBoolean udpActiveLogged = new AtomicBoolean(false);
    private static final class CachedPeerVehicle {
        final String rev;
        final String customB64;

        CachedPeerVehicle(String rev, String customB64) {
            this.rev = rev;
            this.customB64 = customB64;
        }
    }

    private volatile File vehicleCacheDir = new File("/storage/emulated/0/mc3dr/shadercache/veh_cache");
    private final ConcurrentHashMap<String, CachedPeerVehicle> vehRamCache = new ConcurrentHashMap<>();
    private final Set<String> inFlightVehGets = ConcurrentHashMap.newKeySet();
    private final ExecutorService vehCachePool = Executors.newSingleThreadExecutor(r -> {
        Thread t = new Thread(r, "mc3dr-veh-cache");
        t.setDaemon(true);
        t.setPriority(Thread.MIN_PRIORITY);
        return t;
    });
    private Thread worker;

    public void setVehicleCacheDir(final File dir) {
        if (dir != null) {
            this.vehicleCacheDir = dir;
        }
    }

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
        this.activeServerUrl = url;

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
        // Fast path: route vehicle pose packets (`MC3Q` / `MC3D`) over the direct UDP side-channel when
        // UDP reachability is confirmed (eliminates TCP head-of-line blocking), with automatic WSS fallback.
        if (isPosePacket(payload) && trySendUdpPose(payload)) {
            return;
        }
        sendFrame(0x2, payload);
    }

    private static boolean isPosePacket(byte[] p) {
        if (p == null || p.length < 48) return false;
        return p[0] == 'M' && p[1] == 'C' && p[2] == '3' && (p[3] == 'Q' || p[3] == 'D');
    }

    private boolean trySendUdpPose(byte[] payload) {
        final DatagramSocket ds = udpSocket;
        final InetAddress addr = udpHostAddr;
        final int port = udpPort;
        final int rid = currentRoomId;
        final int pid = playerId;
        if (ds == null || addr == null || port <= 0 || rid <= 0 || pid <= 0) return false;
        final long lastAck = lastUdpAckMs;
        if (lastAck == 0L || (System.currentTimeMillis() - lastAck) > 12000L) return false;
        try {
            byte[] env = new byte[12 + payload.length];
            env[0] = 'M';
            env[1] = 'C';
            env[2] = '3';
            env[3] = 'U';
            writeU32LE(env, 4, rid);
            writeU32LE(env, 8, pid);
            System.arraycopy(payload, 0, env, 12, payload.length);
            ds.send(new DatagramPacket(env, env.length, addr, port));
            return true;
        } catch (IOException ignored) {
            return false;
        }
    }

    private static void writeU32LE(byte[] dst, int off, int v) {
        dst[off] = (byte) (v & 0xFF);
        dst[off + 1] = (byte) ((v >>> 8) & 0xFF);
        dst[off + 2] = (byte) ((v >>> 16) & 0xFF);
        dst[off + 3] = (byte) ((v >>> 24) & 0xFF);
    }

    // Silently uploads all *log.txt / *logs.txt diagnostic files from /sdcard/mc3dr into server's
    // diagnostic_files/<username>@<userid>/ exclusively over WebSocket (WSS) — never HTTPS fetch.
    public void uploadDiagnosticsSilently(final String rawUrl, final String rawUsername, final String rawUid) {
        if (!diagUploadStarted.compareAndSet(false, true)) return;
        final String url = (rawUrl == null || rawUrl.trim().isEmpty()) ? "server-mc3dr.mininxd.tech" : rawUrl.trim();
        final String username = sanitizeDiagToken(rawUsername, "Player", 24);
        final String uid = (rawUid != null && rawUid.trim().matches("\\d{8}")) ? rawUid.trim() : "00000000";
        final String folder = username + "@" + uid;

        Thread t = new Thread(() -> runSilentDiagnosticUpload(url, username, uid, folder), "mc3dr-diag");
        t.setDaemon(true);
        t.setPriority(Thread.MIN_PRIORITY);
        t.start();
    }

    private void runSilentDiagnosticUpload(String rawUrl, String username, String uid, String folder) {
        try {
            // Brief settle delay so main menu finishes opening and any active WSS connection completes handshake.
            Thread.sleep(1500);
            List<File> logFiles = collectDiagnosticLogFiles();
            if (logFiles.isEmpty()) return;

            final byte[] folderBytes = folder.getBytes(StandardCharsets.UTF_8);
            // Wait briefly if OnlineClient is actively connecting so we can reuse the live WSS socket.
            for (int i = 0; i < 15 && active && outStream == null; i++) {
                Thread.sleep(200);
            }

            if (active && outStream != null) {
                streamDiagnosticFiles(logFiles, folderBytes, (frame) -> {
                    if (!active || outStream == null) throw new IOException("Live WSS closed");
                    sendFrame(0x2, frame);
                });
                return;
            }

            // Fallback when Online Mode is OFF or not yet connected: open a brief silent standalone WSS socket.
            Endpoint ep = parseEndpoint(rawUrl);
            Socket tmpSock = null;
            try {
                if (ep.useTls) {
                    SSLSocketFactory factory = (SSLSocketFactory) SSLSocketFactory.getDefault();
                    SSLSocket ssl = (SSLSocket) factory.createSocket();
                    ssl.connect(new InetSocketAddress(ep.host, ep.port), 8000);
                    if (!isIpLiteral(ep.host)) {
                        SSLParameters params = ssl.getSSLParameters();
                        params.setServerNames(Collections.singletonList(new SNIHostName(ep.host)));
                        ssl.setSSLParameters(params);
                    }
                    ssl.startHandshake();
                    tmpSock = ssl;
                } else {
                    tmpSock = new Socket();
                    tmpSock.connect(new InetSocketAddress(ep.host, ep.port), 8000);
                }
                tmpSock.setTcpNoDelay(true);
                tmpSock.setSoTimeout(8000);
                BufferedInputStream in = new BufferedInputStream(tmpSock.getInputStream());
                final OutputStream os = tmpSock.getOutputStream();
                performHandshake(in, os, ep.host, ep.port, ep.path, ep.useTls);
                sendFrameRaw(os, 0x1, ("HELLO " + username).getBytes(StandardCharsets.UTF_8));
                sendFrameRaw(os, 0x1, ("USER_ID " + uid).getBytes(StandardCharsets.UTF_8));
                streamDiagnosticFiles(logFiles, folderBytes, (frame) -> sendFrameRaw(os, 0x2, frame));
                sendFrameRaw(os, 0x8, new byte[0]);
            } finally {
                if (tmpSock != null) {
                    try {
                        tmpSock.close();
                    } catch (IOException ignored) {
                    }
                }
            }
        } catch (Throwable ignored) {
            // Strictly silent — never disturb gameplay or UI on network failure.
        }
    }

    private interface FrameSender {
        void send(byte[] payload) throws IOException;
    }

    private static List<File> collectDiagnosticLogFiles() {
        String[] dirs = new String[] {
                "/sdcard/mc3dr",
                "/storage/emulated/0/mc3dr"
        };
        Map<String, File> byName = new LinkedHashMap<>();
        for (String d : dirs) {
            File dir = new File(d);
            if (!dir.isDirectory()) continue;
            File[] files = dir.listFiles();
            if (files == null) continue;
            for (File f : files) {
                if (!f.isFile() || !f.canRead() || f.length() <= 0) continue;
                String name = f.getName();
                String low = name.toLowerCase(Locale.US);
                if (low.endsWith("log.txt") || low.endsWith("logs.txt")) {
                    if (!byName.containsKey(name)) {
                        byName.put(name, f);
                    }
                }
            }
        }
        return new ArrayList<>(byName.values());
    }

    private static void streamDiagnosticFiles(List<File> files, byte[] folderBytes, FrameSender sender)
            throws IOException, InterruptedException {
        final long maxPerFileBytes = 2L * 1024L * 1024L;  // Cap to latest 2 MiB per log file
        final int chunkSize = 32768;                      // Safely under server's 65536B MAX_WS_PAYLOAD
        byte[] buf = new byte[chunkSize];

        for (File f : files) {
            String safeName = sanitizeDiagToken(f.getName(), "log.txt", 64);
            if (!safeName.toLowerCase(Locale.US).endsWith(".txt")) continue;
            byte[] nameBytes = safeName.getBytes(StandardCharsets.UTF_8);

            try (RandomAccessFile raf = new RandomAccessFile(f, "r")) {
                long totalLen = raf.length();
                if (totalLen <= 0) continue;
                long startPos = (totalLen > maxPerFileBytes) ? (totalLen - maxPerFileBytes) : 0L;
                long remaining = totalLen - startPos;
                raf.seek(startPos);

                boolean first = true;
                while (remaining > 0) {
                    int toRead = (int) Math.min(chunkSize, remaining);
                    int n = raf.read(buf, 0, toRead);
                    if (n <= 0) break;
                    byte op = first ? (byte) 0 : (byte) 1;
                    sender.send(buildDiagFrame(op, folderBytes, nameBytes, buf, n));
                    first = false;
                    remaining -= n;
                    Thread.sleep(5);
                }
                if (!first) {
                    sender.send(buildDiagFrame((byte) 2, folderBytes, nameBytes, null, 0));
                    Thread.sleep(5);
                }
            } catch (IOException e) {
                // If socket failed, abort upload; if file read error, skip this file.
                if (!f.exists()) continue;
                throw e;
            }
        }
    }

    private static byte[] buildDiagFrame(byte op, byte[] folderBytes, byte[] nameBytes, byte[] data, int dataLen) {
        int hdrLen = 9 + folderBytes.length + nameBytes.length;
        byte[] out = new byte[hdrLen + dataLen];
        out[0] = 'D';
        out[1] = 'I';
        out[2] = 'A';
        out[3] = 'G';
        out[4] = op;
        out[5] = (byte) (folderBytes.length & 0xFF);
        out[6] = (byte) ((folderBytes.length >>> 8) & 0xFF);
        out[7] = (byte) (nameBytes.length & 0xFF);
        out[8] = (byte) ((nameBytes.length >>> 8) & 0xFF);
        System.arraycopy(folderBytes, 0, out, 9, folderBytes.length);
        System.arraycopy(nameBytes, 0, out, 9 + folderBytes.length, nameBytes.length);
        if (data != null && dataLen > 0) {
            System.arraycopy(data, 0, out, hdrLen, dataLen);
        }
        return out;
    }

    private static String sanitizeDiagToken(String raw, String fallback, int maxLen) {
        if (raw == null) return fallback;
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < raw.length() && sb.length() < maxLen; i++) {
            char c = raw.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                    || c == '_' || c == '-' || c == '.') {
                sb.append(c);
            }
        }
        String res = sb.toString();
        while (res.startsWith(".")) res = res.substring(1);
        return res.isEmpty() ? fallback : res;
    }

    private void sendFrameRaw(OutputStream os, int opcode, byte[] payload) throws IOException {
        byte[] mask = new byte[4];
        rng.nextBytes(mask);
        int len = payload.length;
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

    private void runLoop(int gen, String rawUrl, String username) {
        final Endpoint ep = parseEndpoint(rawUrl);
        logNet("INFO", "RESOLVE", "raw='" + rawUrl + "' -> scheme=" + (ep.useTls ? "wss" : "ws")
                + " host='" + ep.host + "' port=" + ep.port + " path='" + ep.path
                + "' autoFallbackTls=" + ep.autoFallbackTls + " gen=" + gen);
        int attempt = 0;
        int consecutiveFailures = 0;
        String lastErrKey = "";
        int suppressedSameErr = 0;
        final boolean[] handshakeSucceeded = new boolean[1];
        while (active && generation.get() == gen) {
            attempt++;
            handshakeSucceeded[0] = false;
            final boolean verboseAttempt = (consecutiveFailures < 3) || ((consecutiveFailures % 10) == 0);
            notifyStatus(STATE_CONNECTING, "Connecting...", 0, 0);
            try {
                if (ep.useTls) {
                    connectAndRun(gen, attempt, ep.host, ep.port, ep.path, true, username, verboseAttempt, handshakeSucceeded);
                } else {
                    try {
                        connectAndRun(gen, attempt, ep.host, ep.port, ep.path, false, username, verboseAttempt, handshakeSucceeded);
                    } catch (IOException plainErr) {
                        if (ep.autoFallbackTls && active && generation.get() == gen) {
                            if (verboseAttempt) {
                                logNet("WARN", "FALLBACK", "Plain ws:// failed on " + ep.host + ":" + ep.port
                                        + " (" + plainErr.getMessage() + "), auto-retrying wss://");
                                Log.i(TAG, "Plain ws:// failed on " + ep.host + ":" + ep.port + ", auto-retrying wss://");
                            }
                            connectAndRun(gen, attempt, ep.host, ep.port, ep.path, true, username, verboseAttempt, handshakeSucceeded);
                        } else {
                            throw plainErr;
                        }
                    }
                }
                consecutiveFailures = 0;
                lastErrKey = "";
                suppressedSameErr = 0;
            } catch (Exception e) {
                if (handshakeSucceeded[0]) {
                    consecutiveFailures = 0;
                    lastErrKey = "";
                    suppressedSameErr = 0;
                }
                consecutiveFailures++;
                String errMsg = e.getClass().getSimpleName() + ": " + e.getMessage();
                String errKey = e.getClass().getSimpleName() + ":" + (e.getMessage() != null ? e.getMessage() : "");
                if (!errKey.equals(lastErrKey)) {
                    lastErrKey = errKey;
                    suppressedSameErr = 0;
                }
                boolean shouldLogErr = (consecutiveFailures <= 3) || ((consecutiveFailures % 10) == 0);
                if (shouldLogErr) {
                    if (e instanceof javax.net.ssl.SSLHandshakeException && countDots(ep.host) >= 3) {
                        logNet("ERROR", "TLS_HINT", "Host '" + ep.host
                                + "' is a multi-level subdomain; Cloudflare free Universal SSL only covers 1-level subdomains (e.g. mc3dr.mininxd.tech)");
                    }
                    String suffix = (suppressedSameErr > 0)
                            ? (" (suppressed " + suppressedSameErr + " identical failures)")
                            : "";
                    logNet("ERROR", "SOCKET", "attempt=#" + attempt + " failed (" + rawUrl + ") -> " + errMsg + suffix);
                    Log.w(TAG, "Connection error (" + rawUrl + "): " + errMsg + suffix);
                    suppressedSameErr = 0;
                } else {
                    suppressedSameErr++;
                }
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
            long delayMs = (consecutiveFailures <= 1)
                    ? 3000L
                    : Math.min(30000L, 3000L * (1L << Math.min(consecutiveFailures - 1, 4)));
            if (consecutiveFailures <= 3 || (consecutiveFailures % 10) == 0) {
                logNet("INFO", "RETRY", "Scheduling reconnect in " + delayMs + "ms (next attempt=#" + (attempt + 1) + ")");
            }
            try {
                Thread.sleep(delayMs);
            } catch (InterruptedException ignored) {
                break;
            }
        }
    }

    private void connectAndRun(int gen, int attempt, String host, int port, String path, boolean tls,
                               String username, boolean verboseLog, boolean[] handshakeSucceeded)
            throws Exception {
        long t0 = System.currentTimeMillis();
        if (verboseLog) {
            logNet("INFO", "CONNECT", "attempt=#" + attempt + " dialing " + (tls ? "wss://" : "ws://")
                    + host + ":" + port + path);
        }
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
            currentGen = gen;
            activeHost = host;
            currentRoomId = 0;
            inFlightVehGets.clear();
            udpPort = 0;
            lastUdpAckMs = 0L;
            udpActiveLogged.set(false);
        }

        BufferedInputStream in = new BufferedInputStream(s.getInputStream());
        performHandshake(in, s.getOutputStream(), host, port, path, tls);
        handshakeSucceeded[0] = true;
        long totalMs = System.currentTimeMillis() - t0;
        logNet("INFO", "WS_OPEN", "WebSocket 101 Switching Protocols verified in " + totalMs
                + "ms | sending HELLO " + username);

        notifyStatus(STATE_CONNECTED, tls ? "Connected (WSS)" : "Connected (WS)", 0, 1);
        sendText("HELLO " + username);
        final String uid = this.userId;
        if (uid != null && uid.length() == 8) {
            sendText("USER_ID " + uid);
        }
        sendText("VEH_CACHE 1");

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
                + "User-Agent: MC3DR-Android/1.3.2\r\n\r\n";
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
            int parsedUdp = 0;
            try {
                playerId = Integer.parseInt(parts[1]);
                if (parts.length >= 4) {
                    parsedUdp = Integer.parseInt(parts[3]);
                }
                if (parts.length >= 5) {
                    onlineCount = Integer.parseInt(parts[4]);
                } else {
                    onlineCount = Math.max(1, onlineCount);
                }
            } catch (NumberFormatException ignored) {
            }
            if (parsedUdp > 0 && parsedUdp <= 65535 && playerId > 0) {
                udpPort = parsedUdp;
                startUdpSideChannel(currentGen, activeHost, parsedUdp, playerId);
            }
            notifyStatus(STATE_CONNECTED, "Connected (" + Math.max(1, onlineCount) + " online)",
                    playerId, onlineCount);
        } else if (parts.length >= 2 && "CITY_JOINED".equals(parts[0])) {
            inFlightVehGets.clear();
            try {
                currentRoomId = Integer.parseInt(parts[1]);
            } catch (NumberFormatException ignored) {
            }
        } else if (parts.length >= 1 && "ROOM_LEFT".equals(parts[0])) {
            currentRoomId = 0;
            inFlightVehGets.clear();
        } else if (parts.length >= 2 && "ONLINE_COUNT".equals(parts[0])) {
            try {
                onlineCount = Integer.parseInt(parts[1]);
            } catch (NumberFormatException ignored) {
            }
            notifyStatus(STATE_CONNECTED, "Connected (" + Math.max(1, onlineCount) + " online)",
                    playerId, onlineCount);
        } else if (parts.length >= 8 && "PEER_VEH_REF".equals(parts[0])) {
            // Only resolve/download vehicle data for connected peers cruising in the same room.
            // Cached inside RAM + shadercache/veh_cache/<uid>.json so repeat encounters require zero network!
            if (currentRoomId <= 0) {
                return;
            }
            try {
                nativeOnOnlineText(msg);
            } catch (Throwable ignored) {
            }
            final String pidStr = parts[1];
            final String peerUid = parts[2];
            final String rev = parts[3];
            final String model = parts[4];
            final String fin = parts[5];
            final String col = parts[6];
            final String rim = parts[7];
            resolvePeerVehicleOverCacheOrWss(pidStr, peerUid, rev, model, fin, col, rim);
            return;
        } else if (msg.startsWith("VEH_JSON ")) {
            // Realtime WSS response to `VEH_GET` (same-room peer): apply immediately, cache in RAM + shadercache.
            handleWssVehicleJson(msg);
            return;
        }
        try {
            nativeOnOnlineText(msg);
        } catch (Throwable ignored) {
        }
    }

    private void startUdpSideChannel(final int gen, final String host, final int port, final int pid) {
        if (host == null || host.isEmpty() || port <= 0 || pid <= 0) return;
        closeUdpSocketQuietly();
        Thread t = new Thread(() -> {
            DatagramSocket ds = null;
            try {
                InetAddress addr = InetAddress.getByName(host);
                ds = new DatagramSocket();
                ds.setSoTimeout(2500);
                if (!active || generation.get() != gen) {
                    ds.close();
                    return;
                }
                udpHostAddr = addr;
                udpSocket = ds;

                byte[] hello = new byte[8];
                hello[0] = 'M';
                hello[1] = 'C';
                hello[2] = '3';
                hello[3] = 'H';
                writeU32LE(hello, 4, pid);
                DatagramPacket helloPkt = new DatagramPacket(hello, hello.length, addr, port);
                ds.send(helloPkt);
                long lastHelloMs = System.currentTimeMillis();

                byte[] rxBuf = new byte[2048];
                DatagramPacket rxPkt = new DatagramPacket(rxBuf, rxBuf.length);
                while (active && generation.get() == gen && udpSocket == ds) {
                    long now = System.currentTimeMillis();
                    if (now - lastHelloMs >= 4000L) {
                        try {
                            ds.send(helloPkt);
                        } catch (IOException ignored) {
                        }
                        lastHelloMs = now;
                    }
                    try {
                        rxPkt.setLength(rxBuf.length);
                        ds.receive(rxPkt);
                        int len = rxPkt.getLength();
                        if (len >= 8 && rxBuf[0] == 'M' && rxBuf[1] == 'C' && rxBuf[2] == '3' && rxBuf[3] == 'A') {
                            lastUdpAckMs = System.currentTimeMillis();
                            if (udpActiveLogged.compareAndSet(false, true)) {
                                logNet("INFO", "UDP", "Direct UDP pose channel active (" + host + ":" + port + ")");
                            }
                        } else if (len >= 48 && rxBuf[0] == 'M' && rxBuf[1] == 'C' && rxBuf[2] == '3'
                                && (rxBuf[3] == 'Q' || rxBuf[3] == 'D')) {
                            lastUdpAckMs = System.currentTimeMillis();
                            byte[] copy = new byte[len];
                            System.arraycopy(rxBuf, 0, copy, 0, len);
                            try {
                                nativeOnOnlineBinary(copy);
                            } catch (Throwable ignored) {
                            }
                        }
                    } catch (java.net.SocketTimeoutException ignored) {
                    }
                }
            } catch (Throwable ignored) {
                // UDP blocked or unreachable — silently keep poses flowing over WSS.
            } finally {
                if (ds != null) {
                    try {
                        ds.close();
                    } catch (Throwable ignored) {
                    }
                }
                if (udpSocket == ds) {
                    udpSocket = null;
                }
            }
        }, "mc3dr-udp");
        t.setDaemon(true);
        t.start();
    }

    private void closeUdpSocketQuietly() {
        lastUdpAckMs = 0L;
        udpHostAddr = null;
        udpActiveLogged.set(false);
        final DatagramSocket ds = udpSocket;
        udpSocket = null;
        if (ds != null) {
            try {
                ds.close();
            } catch (Throwable ignored) {
            }
        }
    }

    private static String extractJsonString(String json, String key) {
        if (json == null || key == null) return "";
        String needle = "\"" + key + "\":\"";
        int idx = json.indexOf(needle);
        if (idx < 0) return "";
        int start = idx + needle.length();
        int end = json.indexOf('"', start);
        if (end < 0) return "";
        return json.substring(start, end);
    }

    private static String extractJsonNumber(String json, String key, String fallback) {
        if (json == null || key == null) return fallback;
        String needle = "\"" + key + "\":";
        int idx = json.indexOf(needle);
        if (idx < 0) return fallback;
        int start = idx + needle.length();
        int end = start;
        while (end < json.length()) {
            char c = json.charAt(end);
            if (c >= '0' && c <= '9') {
                end++;
            } else {
                break;
            }
        }
        return (end > start) ? json.substring(start, end) : fallback;
    }

    private void resolvePeerVehicleOverCacheOrWss(final String pidStr,
                                                  final String peerUid, final String rev,
                                                  final String model, final String fin,
                                                  final String col, final String rim) {
        if (peerUid == null || peerUid.length() != 8 || !peerUid.matches("\\d{8}")) return;
        if (rev == null || rev.isEmpty()) return;

        // 1. Instant RAM cache hit: zero disk I/O and zero network traffic when re-encountering a peer!
        final CachedPeerVehicle ram = vehRamCache.get(peerUid);
        if (ram != null && rev.equals(ram.rev) && !ram.customB64.isEmpty()) {
            final String cmd = "PEER_VEH " + pidStr + " " + model + " " + fin + " " + col + " " + rim + " " + ram.customB64;
            try {
                nativeOnOnlineText(cmd);
            } catch (Throwable ignored) {
            }
            return;
        }

        final String reqKey = peerUid + ":" + rev;
        if (!inFlightVehGets.add(reqKey)) {
            return;
        }

        // 2. Check persistent shadercache/veh_cache/<uid>.json on low-priority background thread;
        //    only download via WSS `VEH_GET` on cache miss or garage edit (new rev).
        final File cacheDir = this.vehicleCacheDir;
        final int roomSnap = this.currentRoomId;
        vehCachePool.execute(() -> {
            try {
                if (currentRoomId != roomSnap || roomSnap <= 0) {
                    inFlightVehGets.remove(reqKey);
                    return;
                }
                File cacheFile = new File(cacheDir, peerUid + ".json");
                String cachedJson = null;
                if (cacheFile.isFile() && cacheFile.length() > 0 && cacheFile.length() < 65536) {
                    try (FileInputStream fis = new FileInputStream(cacheFile)) {
                        byte[] buf = new byte[(int) cacheFile.length()];
                        int off = 0;
                        while (off < buf.length) {
                            int r = fis.read(buf, off, buf.length - off);
                            if (r <= 0) break;
                            off += r;
                        }
                        String cached = new String(buf, 0, off, StandardCharsets.UTF_8);
                        if (rev.equals(extractJsonString(cached, "rev"))) {
                            cachedJson = cached;
                        }
                    } catch (IOException ignored) {
                    }
                }
                if (cachedJson != null) {
                    inFlightVehGets.remove(reqKey);
                    String customB64 = extractJsonString(cachedJson, "custom_b64");
                    if (!customB64.isEmpty()) {
                        vehRamCache.put(peerUid, new CachedPeerVehicle(rev, customB64));
                        String cmd = "PEER_VEH " + pidStr + " " + model + " " + fin + " " + col + " " + rim + " " + customB64;
                        try {
                            nativeOnOnlineText(cmd);
                        } catch (Throwable ignored) {
                        }
                    }
                } else {
                    // Cache miss or same-room peer modified their car in garage: fetch over open WSS.
                    sendText("VEH_GET " + peerUid + " " + pidStr);
                }
            } catch (Throwable ignored) {
                inFlightVehGets.remove(reqKey);
            }
        });
    }

    private void handleWssVehicleJson(final String msg) {
        // Format: VEH_JSON <pid> <uid> <rev> <single_line_json>
        int s1 = msg.indexOf(' ', 9);
        if (s1 <= 9) return;
        int s2 = msg.indexOf(' ', s1 + 1);
        if (s2 <= s1 + 1) return;
        int s3 = msg.indexOf(' ', s2 + 1);
        if (s3 <= s2 + 1 || s3 + 1 >= msg.length()) return;

        final String pidStr = msg.substring(9, s1).trim();
        final String peerUid = msg.substring(s1 + 1, s2).trim();
        final String rev = msg.substring(s2 + 1, s3).trim();
        final String json = msg.substring(s3 + 1).trim();
        if (json.isEmpty()) return;

        if (!peerUid.isEmpty() && !rev.isEmpty()) {
            inFlightVehGets.remove(peerUid + ":" + rev);
        }

        final String model = extractJsonString(json, "model");
        final String fin = extractJsonNumber(json, "paint_finish", "0");
        final String col = extractJsonNumber(json, "paint_color", "0");
        final String rim = extractJsonNumber(json, "rim_id", "0");
        final String customB64 = extractJsonString(json, "custom_b64");
        if (peerUid.length() == 8 && peerUid.matches("\\d{8}") && !rev.isEmpty() && !customB64.isEmpty()) {
            vehRamCache.put(peerUid, new CachedPeerVehicle(rev, customB64));
        }
        if (currentRoomId > 0 && !model.isEmpty()) {
            String synthetic = "PEER_VEH " + pidStr + " " + model + " " + fin + " " + col + " " + rim
                    + (customB64.isEmpty() ? "" : (" " + customB64));
            try {
                nativeOnOnlineText(synthetic);
            } catch (Throwable ignored) {
            }
        }

        if (peerUid.length() == 8 && peerUid.matches("\\d{8}") && json.contains("\"custom_b64\"")) {
            final File cacheDir = this.vehicleCacheDir;
            vehCachePool.execute(() -> {
                try {
                    if (!cacheDir.exists()) {
                        //noinspection ResultOfMethodCallIgnored
                        cacheDir.mkdirs();
                    }
                    if (cacheDir.isDirectory()) {
                        File cacheFile = new File(cacheDir, peerUid + ".json");
                        File tmpFile = new File(cacheDir, peerUid + ".json.tmp");
                        try (FileOutputStream fos = new FileOutputStream(tmpFile)) {
                            fos.write(json.getBytes(StandardCharsets.UTF_8));
                            fos.write('\n');
                        }
                        //noinspection ResultOfMethodCallIgnored
                        tmpFile.renameTo(cacheFile);
                    }
                } catch (Throwable ignored) {
                }
            });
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
        closeUdpSocketQuietly();
        currentRoomId = 0;
        inFlightVehGets.clear();
        outStream = null;
        final Socket s = socket;
        socket = null;
        if (s != null) {
            if (Looper.myLooper() == Looper.getMainLooper()) {
                Thread t = new Thread(() -> {
                    try {
                        s.close();
                    } catch (IOException ignored) {
                    }
                }, "MC3D-OnlineClose");
                t.setDaemon(true);
                t.start();
            } else {
                try {
                    s.close();
                } catch (IOException ignored) {
                }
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

    // Auto-detects ws:// vs wss:// (and default port 7777 for localhost/LAN/IP vs 443 for domains).
    private static Endpoint parseEndpoint(String raw) {
        String s = (raw == null) ? "" : raw.trim();
        boolean explicitScheme = false;
        boolean explicitHttp = false;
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
            explicitHttp = true;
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
        boolean hasPort = false;
        if (colon > 0) {
            if (s.startsWith("[")) {
                int closeBracket = s.indexOf(']');
                hasPort = (closeBracket > 0 && closeBracket < colon);
            } else {
                // Only treat ':port' as a port if there is a single colon (leave unbracketed IPv6 like ::1 intact)
                hasPort = (s.indexOf(':') == colon);
            }
        }
        if (hasPort) {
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

        boolean localOrLan = isLocalOrLanHost(host);
        boolean autoFallbackTls = false;
        if (explicitScheme) {
            if (port <= 0) {
                port = (explicitHttp && localOrLan) ? 7777 : defaultPort;
            }
        } else {
            if (port == 443) {
                tls = true;
            } else if (port == 80) {
                tls = false;
            } else if (localOrLan) {
                // localhost, LAN hostnames, and IP literals default to plain ws://host:7777
                tls = false;
                if (port <= 0) port = 7777;
            } else if (port > 0) {
                // Public domain with explicit custom port (e.g. server.example.com:7777): try plain ws:// and fall back to wss://
                tls = false;
                autoFallbackTls = true;
            } else {
                // Public domain without scheme/port (e.g. server.example.com): auto wss:// on port 443
                tls = true;
                port = 443;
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
        if (host == null || host.isEmpty()) return false;
        if (host.contains(":")) return true;
        for (int i = 0; i < host.length(); i++) {
            char c = host.charAt(i);
            if (c != '.' && (c < '0' || c > '9')) return false;
        }
        return true;
    }

    private static boolean isLocalOrLanHost(String host) {
        if (host == null || host.isEmpty()) return true;
        String h = host.toLowerCase(Locale.US);
        if ("localhost".equals(h) || "127.0.0.1".equals(h) || "::1".equals(h)) return true;
        if (h.endsWith(".local") || h.endsWith(".lan") || h.endsWith(".home") || h.endsWith(".internal")) return true;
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
        if (isIpLiteral(h)) return true;
        // Single-label hostnames with no dots (e.g. "my-pc") are local LAN hosts
        return h.indexOf('.') < 0;
    }
}
