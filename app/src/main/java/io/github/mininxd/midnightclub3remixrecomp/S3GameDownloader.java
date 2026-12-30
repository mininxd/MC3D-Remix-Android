package io.github.mininxd.midnightclub3remixrecomp;

import android.util.Log;
import android.util.Xml;

import org.xmlpull.v1.XmlPullParser;

import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URI;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Date;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TimeZone;
import java.util.TreeMap;
import java.util.concurrent.atomic.AtomicBoolean;

import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;

// Read-only S3 client for Verify Files and the mod Library. Each operation has its own instance.
// Supports paginated ListObjectsV2, size verification, automatic resume (skipping intact files),
// atomic .part writes, and ordering default.xbe last so the engine never boots partial data.
final class S3GameDownloader {
    private static final String TAG = "MC3DS3";
    private static final String USER_AGENT = "MC3DR-Android/1.3.2";
    private static final int CONNECT_TIMEOUT_MS = 15000;
    private static final int READ_TIMEOUT_MS = 30000;
    private static final int IO_BUFFER_BYTES = 256 * 1024;
    private static final int MAX_RETRIES = 3;
    private static final String MOD_BUCKET = "mc3dr-mod";

    static final int STATE_IDLE = 0;
    static final int STATE_LISTING = 1;
    static final int STATE_VERIFYING = 2;
    static final int STATE_DOWNLOADING = 3;
    static final int STATE_COMPLETE = 4;
    static final int STATE_ERROR = 5;

    static final class Progress {
        final int state;
        final int checkedFiles;
        final int totalFiles;
        final int missingFiles;
        final int repairedFiles;
        final long bytesDone;
        final long bytesTotal;
        final float speedMBps;
        final String currentFile;
        final String message;

        Progress(int state, int checkedFiles, int totalFiles, int missingFiles, int repairedFiles,
                 long bytesDone, long bytesTotal, float speedMBps, String currentFile, String message) {
            this.state = state;
            this.checkedFiles = checkedFiles;
            this.totalFiles = totalFiles;
            this.missingFiles = missingFiles;
            this.repairedFiles = repairedFiles;
            this.bytesDone = bytesDone;
            this.bytesTotal = bytesTotal;
            this.speedMBps = speedMBps;
            this.currentFile = currentFile != null ? currentFile : "";
            this.message = message != null ? message : "";
        }
    }

    interface Listener {
        void onProgress(Progress progress);
    }

    static final class RemoteObject {
        final String key;
        final long size;
        final String etag;
        final String lastModified;

        RemoteObject(String key, long size) {
            this(key, size, "", "");
        }

        RemoteObject(String key, long size, String etag, String lastModified) {
            this.key = key;
            this.size = size;
            this.etag = etag != null ? etag : "";
            this.lastModified = lastModified != null ? lastModified : "";
        }
    }

    private final AtomicBoolean running = new AtomicBoolean(false);
    private final AtomicBoolean cancelled = new AtomicBoolean(false);

    private static final Object INDEX_LOCK = new Object();
    private static volatile Map<String, RemoteObject> cachedGameIndex;
    private static volatile long indexRetryAfterMs = 0L;
    private static final Set<String> SILENT_NEGATIVE_CACHE = Collections.synchronizedSet(new HashSet<>());

    private static String normalizeAssetKey(String raw) {
        if (raw == null) return "";
        String s = raw.replace('\\', '/').trim();
        while (s.startsWith("/")) {
            s = s.substring(1);
        }
        return s.toLowerCase(Locale.US);
    }

    private static void updateCachedIndex(List<RemoteObject> objects) {
        Map<String, RemoteObject> map = new HashMap<>(objects.size() * 2);
        for (RemoteObject obj : objects) {
            if (!isExcludedUserFile(obj.key)) {
                map.put(normalizeAssetKey(obj.key), obj);
            }
        }
        cachedGameIndex = Collections.unmodifiableMap(map);
        indexRetryAfterMs = 0L;
    }

    boolean downloadSingleMissingFile(File targetDir, String relativePath) {
        if (!isConfigured() || targetDir == null || relativePath == null) return false;
        if (relativePath.contains("..") || relativePath.indexOf('\0') >= 0 || relativePath.indexOf(':') >= 0) {
            return false;
        }
        if (isExcludedUserFile(relativePath)) return false;

        final String normKey = normalizeAssetKey(relativePath);
        if (normKey.isEmpty() || SILENT_NEGATIVE_CACHE.contains(normKey)) return false;

        Map<String, RemoteObject> index = cachedGameIndex;
        if (index == null) {
            synchronized (INDEX_LOCK) {
                index = cachedGameIndex;
                if (index == null) {
                    long now = System.currentTimeMillis();
                    if (now < indexRetryAfterMs) return false;
                    try {
                        List<RemoteObject> listed = listAllObjects(BuildConfig.S3_BUCKET);
                        updateCachedIndex(listed);
                        index = cachedGameIndex;
                    } catch (Throwable t) {
                        indexRetryAfterMs = now + 30_000L;
                        Log.w(TAG, "Silent asset index fetch failed: " + t.getMessage());
                        return false;
                    }
                }
            }
        }

        RemoteObject obj = index != null ? index.get(normKey) : null;
        if (obj == null) {
            SILENT_NEGATIVE_CACHE.add(normKey);
            return false;
        }

        File dst = safeResolve(targetDir, obj.key);
        if (dst == null) {
            SILENT_NEGATIVE_CACHE.add(normKey);
            return false;
        }
        if (dst.isFile() && dst.length() == obj.size) {
            return true;
        }

        File parent = dst.getParentFile();
        if (parent != null && !parent.exists() && !parent.mkdirs()) {
            SILENT_NEGATIVE_CACHE.add(normKey);
            return false;
        }

        try {
            downloadObjectWithRetry(BuildConfig.S3_BUCKET, obj, dst, new byte[64 * 1024], bytes -> {});
            Log.i(TAG, "Silently downloaded missing asset: " + obj.key);
            return dst.isFile() && dst.length() == obj.size;
        } catch (Throwable t) {
            SILENT_NEGATIVE_CACHE.add(normKey);
            Log.w(TAG, "Silent asset download failed for " + obj.key + ": " + t.getMessage());
            return false;
        }
    }

    static boolean isConfigured() {
        return isConfigured(BuildConfig.S3_BUCKET);
    }

    private static String accessKey(String bucket) {
        return MOD_BUCKET.equals(bucket) ? BuildConfig.S3_MOD_ACCESS_KEY : BuildConfig.S3_ACCESS_KEY;
    }

    private static String secretAccessKey(String bucket) {
        return MOD_BUCKET.equals(bucket) ? BuildConfig.S3_MOD_SECRET_ACCESS_KEY : BuildConfig.S3_SECRET_ACCESS_KEY;
    }

    private static boolean isConfigured(String bucket) {
        return !isEmpty(BuildConfig.S3_ENDPOINT)
                && !isEmpty(accessKey(bucket))
                && !isEmpty(secretAccessKey(bucket))
                && !isEmpty(bucket);
    }

    static final class RemoteMod {
        final String folder;
        final List<RemoteObject> files;
        final long totalSize;
        final RemoteObject metadataObject;
        final RemoteObject iconObject;

        RemoteMod(String folder, List<RemoteObject> files) {
            this.folder = folder;
            List<RemoteObject> sorted = new ArrayList<>(files);
            sorted.sort(Comparator.comparing(obj -> obj.key, String.CASE_INSENSITIVE_ORDER));
            this.files = Collections.unmodifiableList(sorted);
            long total = 0L;
            RemoteObject meta = null;
            RemoteObject icon = null;
            String prefix = folder + "/";
            for (RemoteObject obj : sorted) {
                total += obj.size;
                String rel = obj.key.substring(prefix.length());
                if (rel.equals("metadata.json")) meta = obj;
                else if (rel.equalsIgnoreCase("icon.png")) icon = obj;
            }
            this.totalSize = total;
            this.metadataObject = meta;
            this.iconObject = icon;
        }

        String relativePath(RemoteObject obj) {
            return obj.key.substring(folder.length() + 1);
        }

        String metadataSignature() {
            if (metadataObject == null) return folder;
            return metadataObject.key + "\u0000" + metadataObject.size + "\u0000"
                    + metadataObject.etag + "\u0000" + metadataObject.lastModified;
        }

        String iconSignature() {
            if (iconObject == null) return "";
            return iconObject.key + "\u0000" + iconObject.size + "\u0000"
                    + iconObject.etag + "\u0000" + iconObject.lastModified;
        }
    }

    static final class ModManifest {
        final String modId;
        final String name;
        final String author;
        final String description;
        final String version;
        final String entry;
        final String category;
        final String subCategory;
        final String sdkVer;
        final String appVer;
        final String rawJson;

        ModManifest(String modId, String name, String author, String description, String version,
                    String entry, String category, String subCategory, String sdkVer, String appVer,
                    String rawJson) {
            this.modId = modId != null ? modId : "";
            this.name = name != null ? name : "";
            this.author = author != null ? author : "";
            this.description = description != null ? description : "";
            this.version = version != null ? version : "1.0.0";
            this.entry = entry != null ? entry : "main.lua";
            this.category = category != null ? category : "";
            this.subCategory = subCategory != null ? subCategory : "";
            this.sdkVer = sdkVer != null ? sdkVer : "";
            this.appVer = appVer != null ? appVer : "";
            this.rawJson = rawJson != null ? rawJson : "";
        }

        static ModManifest parse(String folder, String rawJson) throws Exception {
            JSONObject json = new JSONObject(rawJson);
            String entry = json.optString("entry", "main.lua").trim();
            if (entry.isEmpty()) entry = "main.lua";
            if (entry.startsWith("/") || entry.startsWith("\\") || entry.contains("..")
                    || entry.indexOf(':') >= 0 || entry.indexOf('\0') >= 0) {
                throw new IOException("Invalid entry path in metadata.json.");
            }
            String name = json.optString("mod_name", folder).trim();
            if (name.isEmpty()) name = folder;
            String version = json.optString("version", "1.0.0").trim();
            if (version.isEmpty()) version = "1.0.0";
            String modId = json.optString("mod_id", "").trim();
            String author = json.optString("author", "").trim();
            String description = json.optString("description", "").trim();
            String category = json.optString("category", "").trim().toLowerCase(Locale.ROOT);
            String subCategory = json.optString("sub_category", "").trim().toLowerCase(Locale.ROOT);
            String sdkVer = json.optString("sdk_ver", "").trim();
            String appVer = json.optString("app_ver", "").trim();
            return new ModManifest(modId, name, author, description, version, entry, category, subCategory,
                    sdkVer, appVer, rawJson);
        }
    }

    interface ModProgressCallback {
        void onProgress(long bytesDone, long bytesTotal, String currentFile);
    }

    List<RemoteMod> listRemoteMods() throws Exception {
        if (!isConfigured(MOD_BUCKET)) {
            throw new IOException("The mod Library is not configured in this build.");
        }
        List<RemoteObject> objects = listAllObjects(MOD_BUCKET);
        Map<String, List<RemoteObject>> grouped = new LinkedHashMap<>();
        for (RemoteObject obj : objects) {
            if (!isSafeModObject(obj)) continue;
            int slash = obj.key.indexOf('/');
            if (slash <= 0) continue;
            String folder = obj.key.substring(0, slash);
            String rel = obj.key.substring(slash + 1);
            if (rel.equals(".disabled") || rel.equals("save.dat") || rel.equals("saves.dat")
                    || rel.matches("appearance-[0-9]{1,10}\\.dat")) continue;
            grouped.computeIfAbsent(folder, k -> new ArrayList<>()).add(obj);
        }
        List<RemoteMod> mods = new ArrayList<>();
        for (Map.Entry<String, List<RemoteObject>> entry : grouped.entrySet()) {
            RemoteMod mod = new RemoteMod(entry.getKey(), entry.getValue());
            if (mod.metadataObject != null
                    && mod.metadataObject.size > 0
                    && mod.metadataObject.size <= 256L * 1024L
                    && mod.totalSize <= ModInstaller.MAX_EXTRACT_BYTES) {
                mods.add(mod);
            }
        }
        mods.sort(Comparator.comparing(m -> m.folder, String.CASE_INSENSITIVE_ORDER));
        return mods;
    }

    private static boolean isSafeModObject(RemoteObject obj) {
        if (obj == null || obj.key == null || obj.size < 0 || obj.size > ModInstaller.MAX_EXTRACT_BYTES) {
            return false;
        }
        if (obj.key.isEmpty() || obj.key.endsWith("/") || obj.key.indexOf('\\') >= 0
                || obj.key.indexOf('\0') >= 0 || obj.key.startsWith("/")) {
            return false;
        }
        String[] parts = obj.key.split("/", -1);
        if (parts.length < 2) return false;
        for (String part : parts) {
            if (part.isEmpty() || part.equals(".") || part.equals("..")
                    || part.startsWith(".") || part.equalsIgnoreCase("__MACOSX")
                    || part.equalsIgnoreCase(".ds_store") || part.equalsIgnoreCase("thumbs.db")) {
                return false;
            }
        }
        return true;
    }

    ModManifest fetchModManifest(RemoteMod mod) throws Exception {
        if (!isConfigured(MOD_BUCKET) || mod.metadataObject == null) {
            throw new IOException("Missing metadata.json for " + mod.folder);
        }
        final int maxBytes = 256 * 1024;
        HttpURLConnection conn = openSignedGet(MOD_BUCKET, mod.metadataObject.key, Collections.emptyMap());
        try {
            int code = conn.getResponseCode();
            if (code != HttpURLConnection.HTTP_OK) {
                throw new IOException("HTTP " + code + " reading metadata for " + mod.folder);
            }
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            try (InputStream in = new BufferedInputStream(conn.getInputStream(), 16384)) {
                int n;
                while ((n = in.read(buf)) > 0) {
                    if (cancelled.get()) throw new IOException("Cancelled");
                    if (out.size() + n > maxBytes) {
                        throw new IOException("metadata.json is too large for " + mod.folder);
                    }
                    out.write(buf, 0, n);
                }
            }
            return ModManifest.parse(mod.folder, new String(out.toByteArray(), StandardCharsets.UTF_8));
        } finally {
            conn.disconnect();
        }
    }

    boolean downloadModIcon(RemoteMod mod, File destination) throws Exception {
        if (!isConfigured(MOD_BUCKET) || mod.iconObject == null) return false;
        if (mod.iconObject.size <= 0 || mod.iconObject.size > 8L * 1024L * 1024L) return false;
        File parent = destination.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) return false;
        downloadObjectWithRetry(MOD_BUCKET, mod.iconObject, destination, new byte[64 * 1024], bytes -> {});
        return destination.isFile() && destination.length() > 0;
    }

    Map<String, String> downloadRemoteMod(RemoteMod mod, File destRoot,
                                          Map<String, String> existingEtags, File existingModDir,
                                          ModProgressCallback cb) throws Exception {
        if (!isConfigured(MOD_BUCKET)) {
            throw new IOException("The mod Library is not configured in this build.");
        }
        String rootCanonical = destRoot.getCanonicalPath() + File.separator;
        byte[] buf = new byte[IO_BUFFER_BYTES];
        long completedBytes = 0L;
        Map<String, String> newEtags = new LinkedHashMap<>();

        for (RemoteObject obj : mod.files) {
            if (cancelled.get()) throw new IOException("Cancelled");
            String rel = mod.relativePath(obj);
            File target = new File(destRoot, rel);
            if (!target.getCanonicalPath().startsWith(rootCanonical)) {
                throw new IOException("Blocked unsafe path: " + rel);
            }
            File parent = target.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                throw new IOException("Cannot create folder for " + rel);
            }

            boolean reused = false;
            if (existingModDir != null && existingEtags != null && !obj.etag.isEmpty()
                    && obj.etag.equals(existingEtags.get(rel))) {
                File prev = new File(existingModDir, rel);
                if (prev.isFile() && !Files.isSymbolicLink(prev.toPath()) && prev.length() == obj.size) {
                    Files.copy(prev.toPath(), target.toPath(), StandardCopyOption.REPLACE_EXISTING);
                    reused = true;
                }
            }
            if (!reused) {
                final long baseBytes = completedBytes;
                downloadObjectWithRetry(MOD_BUCKET, obj, target, buf,
                        bytes -> cb.onProgress(baseBytes + bytes, mod.totalSize, rel));
            }
            completedBytes += obj.size;
            if (!obj.etag.isEmpty()) newEtags.put(rel, obj.etag);
            cb.onProgress(completedBytes, mod.totalSize, rel);
        }
        return newEtags;
    }

    boolean isRunning() {
        return running.get();
    }

    void cancel() {
        cancelled.set(true);
    }

    void verifyAndRepair(final File targetDir, final Listener listener) {
        if (!running.compareAndSet(false, true)) {
            return;
        }
        cancelled.set(false);
        Thread worker = new Thread(() -> {
            try {
                runInternal(targetDir, listener);
            } catch (Throwable t) {
                Log.e(TAG, "S3 verify/download failed", t);
                String msg = t.getMessage();
                if (msg == null || msg.trim().isEmpty()) {
                    msg = t.getClass().getSimpleName();
                }
                emit(listener, new Progress(STATE_ERROR, 0, 0, 0, 0, 0L, 0L, 0f, "", msg));
            } finally {
                running.set(false);
            }
        }, "MC3D-S3-Verify");
        worker.setDaemon(true);
        worker.start();
    }

    private void runInternal(File targetDir, Listener listener) throws Exception {
        if (!isConfigured()) {
            emit(listener, new Progress(STATE_ERROR, 0, 0, 0, 0, 0L, 0L, 0f, "",
                    "Game server is not configured in this build"));
            return;
        }
        if (targetDir == null) {
            emit(listener, new Progress(STATE_ERROR, 0, 0, 0, 0, 0L, 0L, 0f, "",
                    "No writable game folder available"));
            return;
        }
        if (!targetDir.exists() && !targetDir.mkdirs()) {
            throw new IOException("Cannot create folder: " + targetDir.getAbsolutePath());
        }

        emit(listener, new Progress(STATE_LISTING, 0, 0, 0, 0, 0L, 0L, 0f, "",
                "FETCHING FILE MANIFEST..."));

        List<RemoteObject> rawObjects = listAllObjects(BuildConfig.S3_BUCKET);
        if (cancelled.get()) {
            emit(listener, new Progress(STATE_ERROR, 0, rawObjects.size(), 0, 0, 0L, 0L, 0f, "", "CANCELLED"));
            return;
        }
        updateCachedIndex(rawObjects);
        List<RemoteObject> objects = new ArrayList<>(rawObjects.size());
        for (RemoteObject obj : rawObjects) {
            if (!isExcludedUserFile(obj.key)) {
                objects.add(obj);
            }
        }
        if (objects.isEmpty()) {
            throw new IOException("Server returned 0 game files");
        }

        final int totalFiles = objects.size();
        List<RemoteObject> missing = new ArrayList<>();
        long bytesTotal = 0L;
        long lastEmitMs = 0L;
        int checked = 0;

        for (RemoteObject obj : objects) {
            if (cancelled.get()) {
                emit(listener, new Progress(STATE_ERROR, checked, totalFiles, missing.size(), 0,
                        0L, bytesTotal, 0f, obj.key, "CANCELLED"));
                return;
            }
            File local = safeResolve(targetDir, obj.key);
            if (local != null) {
                boolean intact = local.isFile() && local.length() == obj.size;
                if (!intact) {
                    missing.add(obj);
                    bytesTotal += Math.max(0L, obj.size);
                }
            }
            checked++;
            long now = System.currentTimeMillis();
            if (now - lastEmitMs >= 60L || checked == totalFiles) {
                lastEmitMs = now;
                emit(listener, new Progress(STATE_VERIFYING, checked, totalFiles, missing.size(), 0,
                        0L, bytesTotal, 0f, obj.key,
                        "VERIFYING " + checked + " / " + totalFiles + " FILES"));
            }
        }

        if (missing.isEmpty()) {
            emit(listener, new Progress(STATE_COMPLETE, totalFiles, totalFiles, 0, 0,
                    0L, 0L, 0f, "", "ALL " + totalFiles + " FILES VERIFIED OK"));
            return;
        }

        // Order default.xbe LAST so native/game_files.cpp never boots before all assets are downloaded.
        Collections.sort(missing, Comparator.comparing((RemoteObject o) ->
                "default.xbe".equalsIgnoreCase(o.key) ? 1 : 0).thenComparing(o -> o.key));

        final int missingCount = missing.size();
        final long totalBytesToDownload = bytesTotal;
        int repaired = 0;
        long bytesDone = 0L;
        long startNs = System.nanoTime();
        long speedSampleNs = startNs;
        long speedSampleBytes = 0L;
        float speedMBps = 0f;
        byte[] buf = new byte[IO_BUFFER_BYTES];

        for (RemoteObject obj : missing) {
            if (cancelled.get()) {
                emit(listener, new Progress(STATE_ERROR, totalFiles, totalFiles, missingCount, repaired,
                        bytesDone, totalBytesToDownload, 0f, obj.key, "CANCELLED"));
                return;
            }
            File dst = safeResolve(targetDir, obj.key);
            if (dst == null) continue;
            File parent = dst.getParentFile();
            if (parent != null && !parent.exists() && !parent.mkdirs()) {
                throw new IOException("Cannot create directory: " + parent.getAbsolutePath());
            }

            final long baseBytesDone = bytesDone;
            final int curRepaired = repaired;
            final long[] lastFileEmit = {0L};
            final long[] speedNsRef = {speedSampleNs};
            final long[] speedBytesRef = {speedSampleBytes};
            final float[] speedRef = {speedMBps};

            long written = downloadObjectWithRetry(BuildConfig.S3_BUCKET, obj, dst, buf, fileBytes -> {
                long curTotalDone = baseBytesDone + fileBytes;
                long nowMs = System.currentTimeMillis();
                if (nowMs - lastFileEmit[0] >= 100L) {
                    lastFileEmit[0] = nowMs;
                    long nowNs = System.nanoTime();
                    long dtNs = nowNs - speedNsRef[0];
                    if (dtNs >= 350_000_000L) {
                        long dBytes = curTotalDone - speedBytesRef[0];
                        speedRef[0] = (float) ((dBytes / (1024.0 * 1024.0)) / (dtNs / 1_000_000_000.0));
                        speedNsRef[0] = nowNs;
                        speedBytesRef[0] = curTotalDone;
                    }
                    int pct = totalBytesToDownload > 0L ? (int) Math.min(100L, (curTotalDone * 100L) / totalBytesToDownload) : 0;
                    emit(listener, new Progress(STATE_DOWNLOADING, totalFiles, totalFiles, missingCount, curRepaired,
                            curTotalDone, totalBytesToDownload, speedRef[0], obj.key,
                            "DOWNLOADING " + pct + "% (" + (curRepaired + 1) + "/" + missingCount + ")"));
                }
            });

            speedSampleNs = speedNsRef[0];
            speedSampleBytes = speedBytesRef[0];
            speedMBps = speedRef[0];
            bytesDone += written;
            repaired++;

            int pct = totalBytesToDownload > 0L ? (int) Math.min(100L, (bytesDone * 100L) / totalBytesToDownload) : 100;
            emit(listener, new Progress(STATE_DOWNLOADING, totalFiles, totalFiles, missingCount, repaired,
                    bytesDone, totalBytesToDownload, speedMBps, obj.key,
                    "DOWNLOADING " + pct + "% (" + repaired + "/" + missingCount + ")"));
        }

        emit(listener, new Progress(STATE_COMPLETE, totalFiles, totalFiles, missingCount, repaired,
                bytesDone, bytesTotal, 0f, "",
                "DOWNLOADED " + repaired + " MISSING FILES OK"));
    }

    interface BytesCallback {
        void onBytes(long fileBytesSoFar);
    }

    private long downloadObjectWithRetry(String bucket, RemoteObject obj, File dst, byte[] buf, BytesCallback cb) throws Exception {
        IOException lastErr = null;
        for (int attempt = 1; attempt <= MAX_RETRIES; attempt++) {
            if (cancelled.get()) {
                throw new IOException("Cancelled");
            }
            File part = new File(dst.getParentFile(), dst.getName() + ".part");
            try {
                long written = downloadObjectOnce(bucket, obj, part, buf, cb);
                if (obj.size >= 0L && written != obj.size) {
                    throw new IOException("Size mismatch for " + obj.key + ": got " + written + ", expected " + obj.size);
                }
                if (dst.exists() && !dst.delete()) {
                    Log.w(TAG, "Failed to delete existing file before rename: " + dst.getAbsolutePath());
                }
                if (!part.renameTo(dst)) {
                    throw new IOException("Rename failed for " + dst.getAbsolutePath());
                }
                return written;
            } catch (IOException e) {
                lastErr = e;
                //noinspection ResultOfMethodCallIgnored
                part.delete();
                if (cancelled.get() || attempt >= MAX_RETRIES) {
                    throw e;
                }
                Log.w(TAG, "Retry " + attempt + "/" + MAX_RETRIES + " for " + obj.key + ": " + e.getMessage());
                try {
                    Thread.sleep(attempt == 1 ? 500L : 1500L);
                } catch (InterruptedException ie) {
                    Thread.currentThread().interrupt();
                    throw new IOException("Interrupted", ie);
                }
            }
        }
        throw lastErr != null ? lastErr : new IOException("Download failed: " + obj.key);
    }

    private long downloadObjectOnce(String bucket, RemoteObject obj, File partFile, byte[] buf, BytesCallback cb) throws Exception {
        HttpURLConnection conn = openSignedGet(bucket, obj.key, Collections.emptyMap());
        try {
            int code = conn.getResponseCode();
            if (code != HttpURLConnection.HTTP_OK) {
                throw new IOException("HTTP " + code + " downloading " + obj.key);
            }
            long total = 0L;
            try (InputStream in = new BufferedInputStream(conn.getInputStream(), IO_BUFFER_BYTES);
                 FileOutputStream out = new FileOutputStream(partFile)) {
                int n;
                while ((n = in.read(buf)) > 0) {
                    if (cancelled.get()) {
                        throw new IOException("Cancelled");
                    }
                    total += n;
                    if (obj.size >= 0 && total > obj.size) throw new IOException("File exceeds listed size: " + obj.key);
                    out.write(buf, 0, n);
                    cb.onBytes(total);
                }
                out.flush();
            }
            return total;
        } finally {
            conn.disconnect();
        }
    }

    private List<RemoteObject> listAllObjects(String bucket) throws Exception {
        List<RemoteObject> out = new ArrayList<>(1024);
        String token = null;
        while (!cancelled.get()) {
            Map<String, String> query = new TreeMap<>();
            query.put("list-type", "2");
            if (token != null && !token.isEmpty()) {
                query.put("continuation-token", token);
            }
            HttpURLConnection conn = openSignedGet(bucket, "", query);
            try {
                int code = conn.getResponseCode();
                if (code != HttpURLConnection.HTTP_OK) {
                    throw new IOException("HTTP " + code + " connecting to server");
                }
                try (InputStream in = new BufferedInputStream(conn.getInputStream(), 65536)) {
                    token = parseListObjectsXml(in, out);
                }
            } finally {
                conn.disconnect();
            }
            if (token == null || token.isEmpty()) {
                break;
            }
        }
        return out;
    }

    private static String parseListObjectsXml(InputStream in, List<RemoteObject> out) throws Exception {
        XmlPullParser p = Xml.newPullParser();
        p.setFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES, false);
        p.setInput(in, "UTF-8");

        boolean inContents = false;
        boolean truncated = false;
        String nextToken = null;
        String key = null;
        long size = -1L;
        String etag = "";
        String lastModified = "";
        String tag = null;

        int ev = p.getEventType();
        while (ev != XmlPullParser.END_DOCUMENT) {
            if (ev == XmlPullParser.START_TAG) {
                tag = p.getName();
                if ("Contents".equals(tag)) {
                    inContents = true;
                    key = null;
                    size = -1L;
                    etag = "";
                    lastModified = "";
                }
            } else if (ev == XmlPullParser.TEXT) {
                String text = p.getText();
                if (text != null && tag != null) {
                    if (inContents) {
                        if ("Key".equals(tag)) {
                            key = (key == null) ? text : (key + text);
                        } else if ("Size".equals(tag)) {
                            try {
                                size = Long.parseLong(text.trim());
                            } catch (NumberFormatException ignored) {
                            }
                        } else if ("ETag".equals(tag)) {
                            etag += text;
                        } else if ("LastModified".equals(tag)) {
                            lastModified += text;
                        }
                    } else {
                        if ("IsTruncated".equals(tag)) {
                            truncated = "true".equalsIgnoreCase(text.trim());
                        } else if ("NextContinuationToken".equals(tag)) {
                            nextToken = (nextToken == null) ? text : (nextToken + text);
                        }
                    }
                }
            } else if (ev == XmlPullParser.END_TAG) {
                String endTag = p.getName();
                if ("Contents".equals(endTag)) {
                    if (key != null && !key.isEmpty() && !key.endsWith("/") && size >= 0L) {
                        out.add(new RemoteObject(key, size, etag.trim(), lastModified.trim()));
                    }
                    inContents = false;
                }
                tag = null;
            }
            ev = p.next();
        }
        return truncated ? nextToken : null;
    }

    private static HttpURLConnection openSignedGet(String bucket, String objectKey, Map<String, String> queryParams) throws Exception {
        String endpoint = BuildConfig.S3_ENDPOINT.trim();
        while (endpoint.endsWith("/")) {
            endpoint = endpoint.substring(0, endpoint.length() - 1);
        }
        URI uri = new URI(endpoint);
        String host = uri.getHost();
        if (uri.getPort() > 0 && uri.getPort() != 80 && uri.getPort() != 443) {
            host = host + ":" + uri.getPort();
        }
        String region = isEmpty(BuildConfig.S3_REGION) ? "auto" : BuildConfig.S3_REGION.trim();
        String canonicalUri = "/" + encodeRfc3986(bucket.trim());
        if (objectKey != null && !objectKey.isEmpty()) {
            canonicalUri = canonicalUri + "/" + encodeKeyPath(objectKey);
        }

        StringBuilder canonicalQuery = new StringBuilder();
        if (queryParams != null && !queryParams.isEmpty()) {
            TreeMap<String, String> sorted = new TreeMap<>(queryParams);
            boolean first = true;
            for (Map.Entry<String, String> e : sorted.entrySet()) {
                if (!first) canonicalQuery.append('&');
                first = false;
                canonicalQuery.append(encodeRfc3986(e.getKey()))
                        .append('=')
                        .append(encodeRfc3986(e.getValue() != null ? e.getValue() : ""));
            }
        }

        Date now = new Date();
        SimpleDateFormat amzFmt = new SimpleDateFormat("yyyyMMdd'T'HHmmss'Z'", Locale.US);
        amzFmt.setTimeZone(TimeZone.getTimeZone("UTC"));
        SimpleDateFormat dateFmt = new SimpleDateFormat("yyyyMMdd", Locale.US);
        dateFmt.setTimeZone(TimeZone.getTimeZone("UTC"));
        String amzDate = amzFmt.format(now);
        String dateStamp = dateFmt.format(now);

        final String payloadHash = "UNSIGNED-PAYLOAD";
        String canonicalHeaders = "host:" + host + "\n"
                + "x-amz-content-sha256:" + payloadHash + "\n"
                + "x-amz-date:" + amzDate + "\n";
        final String signedHeaders = "host;x-amz-content-sha256;x-amz-date";

        String canonicalRequest = "GET\n"
                + canonicalUri + "\n"
                + canonicalQuery + "\n"
                + canonicalHeaders + "\n"
                + signedHeaders + "\n"
                + payloadHash;

        String credentialScope = dateStamp + "/" + region + "/s3/aws4_request";
        String stringToSign = "AWS4-HMAC-SHA256\n"
                + amzDate + "\n"
                + credentialScope + "\n"
                + sha256Hex(canonicalRequest.getBytes(StandardCharsets.UTF_8));

        byte[] signingKey = getSignatureKey(secretAccessKey(bucket), dateStamp, region, "s3");
        String signature = hexLower(hmacSha256(signingKey, stringToSign));

        String authorization = "AWS4-HMAC-SHA256 Credential=" + accessKey(bucket) + "/" + credentialScope
                + ", SignedHeaders=" + signedHeaders
                + ", Signature=" + signature;

        String fullUrl = endpoint + canonicalUri + (canonicalQuery.length() > 0 ? "?" + canonicalQuery : "");
        HttpURLConnection conn = (HttpURLConnection) new URL(fullUrl).openConnection();
        conn.setRequestMethod("GET");
        conn.setConnectTimeout(CONNECT_TIMEOUT_MS);
        conn.setReadTimeout(READ_TIMEOUT_MS);
        conn.setRequestProperty("User-Agent", USER_AGENT);
        conn.setRequestProperty("Host", host);
        conn.setRequestProperty("x-amz-date", amzDate);
        conn.setRequestProperty("x-amz-content-sha256", payloadHash);
        conn.setRequestProperty("Authorization", authorization);
        return conn;
    }

    private static boolean isExcludedUserFile(String key) {
        if (key == null || key.isEmpty()) return true;
        String norm = key.replace('\\', '/').trim();
        while (norm.startsWith("/")) {
            norm = norm.substring(1);
        }
        if (norm.isEmpty()) return true;
        String lower = norm.toLowerCase(Locale.US);
        String baseName = lower;
        int slash = lower.lastIndexOf('/');
        if (slash >= 0) {
            baseName = lower.substring(slash + 1);
        }
        // Exclude user options, controller bindings, saves, shader caches, and runtime logs so Verify Files
        // never checks or overwrites local settings/progress.
        if (baseName.equals("mc3dr.toml")
                || baseName.equals("options.toml")
                || baseName.equals("options.cfg")
                || baseName.equals("options.ini")
                || baseName.equals("settings.toml")
                || baseName.equals("settings.cfg")
                || baseName.equals("settings.ini")
                || baseName.equals("adjustable.cfg")
                || baseName.equals("controller_map.bin")
                || baseName.equals("app_logs.txt")
                || baseName.equals("network_log.txt")
                || baseName.equals("object_logs.txt")
                || baseName.equals("crash_log.txt")
                || baseName.equals("driver_log.txt")
                || baseName.startsWith(".")
                || baseName.endsWith(".toml")
                || baseName.endsWith(".log")
                || baseName.endsWith("_log.txt")
                || baseName.endsWith("_logs.txt")
                || baseName.endsWith(".flag")
                || baseName.endsWith(".part")
                || baseName.endsWith(".tmp")
                || baseName.endsWith(".bak")) {
            return true;
        }
        if (lower.startsWith("hdd/")
                || lower.startsWith("shadercache/")
                || lower.startsWith("veh_cache/")
                || lower.startsWith("drivers/")
                || lower.startsWith("dev/")
                || lower.startsWith("saves/")
                || lower.startsWith("config/")) {
            return true;
        }
        return false;
    }

    private static File safeResolve(File root, String key) {
        if (key == null || key.isEmpty() || key.startsWith("/") || key.contains("..")) {
            return null;
        }
        String rel = key.replace('\\', '/');
        File out = new File(root, rel);
        try {
            String rootCanon = root.getCanonicalPath();
            String outCanon = out.getCanonicalPath();
            if (!outCanon.startsWith(rootCanon + File.separator) && !outCanon.equals(rootCanon)) {
                return null;
            }
        } catch (IOException ignored) {
        }
        return out;
    }

    private static void emit(Listener listener, Progress p) {
        if (listener != null) {
            listener.onProgress(p);
        }
    }

    private static boolean isEmpty(String s) {
        return s == null || s.trim().isEmpty();
    }

    private static String encodeKeyPath(String key) {
        String[] parts = key.split("/", -1);
        StringBuilder sb = new StringBuilder(key.length() + 16);
        for (int i = 0; i < parts.length; i++) {
            if (i > 0) sb.append('/');
            sb.append(encodeRfc3986(parts[i]));
        }
        return sb.toString();
    }

    private static String encodeRfc3986(String input) {
        byte[] bytes = input.getBytes(StandardCharsets.UTF_8);
        StringBuilder sb = new StringBuilder(bytes.length + 8);
        final char[] hex = "0123456789ABCDEF".toCharArray();
        for (byte b : bytes) {
            int c = b & 0xFF;
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                    || c == '-' || c == '_' || c == '.' || c == '~') {
                sb.append((char) c);
            } else {
                sb.append('%').append(hex[c >>> 4]).append(hex[c & 0x0F]);
            }
        }
        return sb.toString();
    }

    private static byte[] hmacSha256(byte[] key, String data) throws Exception {
        Mac mac = Mac.getInstance("HmacSHA256");
        mac.init(new SecretKeySpec(key, "HmacSHA256"));
        return mac.doFinal(data.getBytes(StandardCharsets.UTF_8));
    }

    private static byte[] getSignatureKey(String secret, String dateStamp, String region, String service) throws Exception {
        byte[] kSecret = ("AWS4" + secret).getBytes(StandardCharsets.UTF_8);
        byte[] kDate = hmacSha256(kSecret, dateStamp);
        byte[] kRegion = hmacSha256(kDate, region);
        byte[] kService = hmacSha256(kRegion, service);
        return hmacSha256(kService, "aws4_request");
    }

    private static String sha256Hex(byte[] data) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        return hexLower(md.digest(data));
    }

    private static String hexLower(byte[] bytes) {
        final char[] hex = "0123456789abcdef".toCharArray();
        char[] out = new char[bytes.length * 2];
        for (int i = 0; i < bytes.length; i++) {
            int v = bytes[i] & 0xFF;
            out[i * 2] = hex[v >>> 4];
            out[i * 2 + 1] = hex[v & 0x0F];
        }
        return new String(out);
    }
}
