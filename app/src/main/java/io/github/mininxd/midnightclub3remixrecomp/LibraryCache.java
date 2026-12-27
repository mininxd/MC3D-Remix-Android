package io.github.mininxd.midnightclub3remixrecomp;

import android.content.Context;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

final class LibraryCache {
    private static final String TAG = "MC3DLibraryCache";
    private static final int VERSION = 1;
    private static final int MAX_LISTING_BYTES = 4 * 1024 * 1024;
    private static final int MAX_PREVIEW_BYTES = 8 * 1024 * 1024;
    private static final int MAX_CACHED_PACKAGES = 20000;
    private static final int MAX_CACHED_FILES = 4096;

    private final File root;
    private final File previews;

    LibraryCache(Context context) {
        root = new File(context.getFilesDir(), "library");
        previews = new File(root, "previews");
    }

    List<S3GameDownloader.RemoteObject> loadListing() {
        File file = new File(root, "listing.json");
        try {
            JSONObject data = readObject(file, MAX_LISTING_BYTES);
            if (data.optInt("version", -1) != VERSION) return null;
            JSONArray values = data.optJSONArray("objects");
            if (values == null || values.length() > MAX_CACHED_PACKAGES) return null;
            List<S3GameDownloader.RemoteObject> result = new ArrayList<>(values.length());
            for (int i = 0; i < values.length(); i++) {
                JSONObject value = values.optJSONObject(i);
                if (value == null) return null;
                String key = value.optString("key", "");
                long size = value.optLong("size", -1);
                if (!validKey(key) || size <= 0 || size > ModInstaller.MAX_EXTRACT_BYTES) return null;
                result.add(new S3GameDownloader.RemoteObject(
                        key, size, value.optString("etag", ""), value.optString("lastModified", "")));
            }
            return result;
        } catch (Exception e) {
            Log.w(TAG, "Ignoring invalid cached Library listing: " + e.getMessage());
            return null;
        }
    }

    void saveListing(List<S3GameDownloader.RemoteObject> objects) {
        try {
            JSONObject data = new JSONObject();
            data.put("version", VERSION);
            JSONArray values = new JSONArray();
            for (S3GameDownloader.RemoteObject object : objects) {
                JSONObject value = new JSONObject();
                value.put("key", object.key);
                value.put("size", object.size);
                value.put("etag", object.etag);
                value.put("lastModified", object.lastModified);
                values.put(value);
            }
            writeAtomic(new File(root, "listing.json"), data.put("objects", values).toString(),
                    MAX_LISTING_BYTES);
        } catch (Exception e) {
            Log.w(TAG, "Could not save Library listing: " + e.getMessage());
        }
    }

    ModInstaller.Preview loadPreview(S3GameDownloader.RemoteObject remote) {
        File file = previewFile(remote);
        try {
            JSONObject data = readObject(file, MAX_PREVIEW_BYTES);
            if (data.optInt("version", -1) != VERSION ||
                    !identity(remote).equals(data.optString("signature", ""))) return null;
            String name = data.optString("name", "");
            String author = data.optString("author", "");
            String description = data.optString("description", "");
            String version = data.optString("modVersion", "");
            String folder = data.optString("folder", "");
            String manifest = data.optString("manifest", "");
            long unpackedBytes = data.optLong("unpackedBytes", -1);
            JSONArray fileValues = data.optJSONArray("files");
            if (name.trim().isEmpty() || folder.trim().isEmpty() ||
                    version.trim().isEmpty() || manifest.trim().isEmpty()
                    || manifest.getBytes(StandardCharsets.UTF_8).length > 256 * 1024
                    || unpackedBytes < 0 || unpackedBytes > ModInstaller.MAX_EXTRACT_BYTES
                    || fileValues == null || fileValues.length() > MAX_CACHED_FILES) return null;
            List<ModInstaller.ArchiveFile> files = new ArrayList<>(fileValues.length());
            long total = 0;
            Set<String> paths = new HashSet<>();
            for (int i = 0; i < fileValues.length(); i++) {
                JSONObject item = fileValues.optJSONObject(i);
                if (item == null) return null;
                String path = item.optString("path", "");
                long size = item.optLong("size", -1);
                if (!validArchivePath(path) || size < 0 || !paths.add(path)) return null;
                total += size;
                if (total > ModInstaller.MAX_EXTRACT_BYTES) return null;
                files.add(new ModInstaller.ArchiveFile(path, size));
            }
            if (total != unpackedBytes) return null;
            return new ModInstaller.Preview(name, author, description, version, folder,
                    manifest, files, unpackedBytes);
        } catch (Exception e) {
            Log.w(TAG, "Ignoring invalid cached preview for " + remote.key + ": " + e.getMessage());
            return null;
        }
    }

    void savePreview(S3GameDownloader.RemoteObject remote, ModInstaller.Preview preview) {
        try {
            JSONObject data = new JSONObject();
            data.put("version", VERSION);
            data.put("signature", identity(remote));
            data.put("name", preview.name);
            data.put("author", preview.author);
            data.put("description", preview.description);
            data.put("modVersion", preview.version);
            data.put("folder", preview.folder);
            data.put("manifest", preview.manifest);
            data.put("unpackedBytes", preview.unpackedBytes);
            JSONArray files = new JSONArray();
            for (ModInstaller.ArchiveFile entry : preview.files) {
                JSONObject item = new JSONObject();
                item.put("path", entry.path);
                item.put("size", entry.size);
                files.put(item);
            }
            data.put("files", files);
            writeAtomic(previewFile(remote), data.toString(), MAX_PREVIEW_BYTES);
        } catch (Exception e) {
            Log.w(TAG, "Could not save preview for " + remote.key + ": " + e.getMessage());
        }
    }

    void prunePreviews(List<S3GameDownloader.RemoteObject> objects) {
        if (!previews.isDirectory()) return;
        Set<String> keep = new HashSet<>();
        for (S3GameDownloader.RemoteObject object : objects) keep.add(previewFile(object).getName());
        File[] files = previews.listFiles();
        if (files == null) return;
        for (File file : files) {
            if (file.isFile() && !keep.contains(file.getName())) {
                //noinspection ResultOfMethodCallIgnored
                file.delete();
            }
        }
    }

    private File previewFile(S3GameDownloader.RemoteObject remote) {
        return new File(previews, digest(identity(remote)) + ".json");
    }

    String identity(S3GameDownloader.RemoteObject remote) {
        return remote.key + "\u0000" + remote.size + "\u0000" + remote.etag + "\u0000" + remote.lastModified;
    }

    private static boolean validKey(String key) {
        if (key.isEmpty() || key.startsWith("/") || key.indexOf('\\') >= 0 || key.contains("..")) return false;
        for (String part : key.split("/", -1)) if (part.isEmpty()) return false;
        return key.toLowerCase(java.util.Locale.ROOT).endsWith(".zip");
    }

    private static boolean validArchivePath(String path) {
        if (path.isEmpty() || path.startsWith("/") || path.indexOf('\\') >= 0 ||
                path.indexOf('\0') >= 0 || path.contains("../") || path.equals("..")) return false;
        return !path.endsWith("/..");
    }

    private static JSONObject readObject(File file, int maxBytes) throws Exception {
        if (!file.isFile() || file.length() <= 0 || file.length() > maxBytes) {
            throw new IOException("cache file size is invalid");
        }
        byte[] bytes;
        try (FileInputStream input = new FileInputStream(file)) {
            ByteArrayOutputStream buffer = new ByteArrayOutputStream((int) Math.min(file.length(), 65536));
            byte[] chunk = new byte[16384];
            int total = 0;
            int count;
            while ((count = input.read(chunk)) != -1) {
                total += count;
                if (total > maxBytes) throw new IOException("cache file is too large");
                buffer.write(chunk, 0, count);
            }
            bytes = buffer.toByteArray();
        }
        if (bytes.length > maxBytes) throw new IOException("cache file is too large");
        return new JSONObject(new String(bytes, StandardCharsets.UTF_8));
    }

    private void writeAtomic(File destination, String value, int maxBytes) throws Exception {
        byte[] bytes = value.getBytes(StandardCharsets.UTF_8);
        if (bytes.length > maxBytes) throw new IOException("cache record is too large");
        File parent = destination.getParentFile();
        if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("cache folder is unavailable");
        File temporary = File.createTempFile(destination.getName(), ".tmp", parent);
        boolean moved = false;
        try {
            try (FileOutputStream output = new FileOutputStream(temporary)) {
                output.write(bytes);
                output.flush();
                output.getFD().sync();
            }
            try {
                Files.move(temporary.toPath(), destination.toPath(),
                        StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            } catch (java.nio.file.AtomicMoveNotSupportedException e) {
                Files.move(temporary.toPath(), destination.toPath(), StandardCopyOption.REPLACE_EXISTING);
            }
            moved = true;
        } finally {
            if (!moved) {
                //noinspection ResultOfMethodCallIgnored
                temporary.delete();
            }
        }
    }

    private static String digest(String value) {
        try {
            byte[] hash = MessageDigest.getInstance("SHA-256").digest(value.getBytes(StandardCharsets.UTF_8));
            StringBuilder result = new StringBuilder(hash.length * 2);
            for (byte b : hash) result.append(String.format(java.util.Locale.ROOT, "%02x", b & 0xff));
            return result.toString();
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }
}
