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
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

final class LibraryCache {
    private static final String TAG = "MC3DLibraryCache";
    private static final int VERSION = 2;
    private static final int MAX_LISTING_BYTES = 4 * 1024 * 1024;
    private static final int MAX_MANIFEST_BYTES = 512 * 1024;
    private static final int MAX_CACHED_MODS = 4096;
    private static final int MAX_CACHED_FILES = 4096;

    private final File root;
    private final File manifests;
    private final File icons;
    private final File etags;

    LibraryCache(Context context) {
        root = new File(context.getFilesDir(), "library");
        manifests = new File(root, "manifests");
        icons = new File(root, "icons");
        etags = new File(root, "etags");
    }

    List<S3GameDownloader.RemoteMod> loadListing() {
        File file = new File(root, "listing.json");
        try {
            JSONObject data = readObject(file, MAX_LISTING_BYTES);
            if (data.optInt("version", -1) != VERSION) return null;
            JSONArray modValues = data.optJSONArray("mods");
            if (modValues == null || modValues.length() > MAX_CACHED_MODS) return null;
            List<S3GameDownloader.RemoteMod> result = new ArrayList<>(modValues.length());
            for (int i = 0; i < modValues.length(); i++) {
                JSONObject modObj = modValues.optJSONObject(i);
                if (modObj == null) return null;
                String folder = modObj.optString("folder", "");
                JSONArray fileValues = modObj.optJSONArray("files");
                if (!validFolder(folder) || fileValues == null || fileValues.length() > MAX_CACHED_FILES) return null;
                List<S3GameDownloader.RemoteObject> files = new ArrayList<>(fileValues.length());
                for (int j = 0; j < fileValues.length(); j++) {
                    JSONObject fv = fileValues.optJSONObject(j);
                    if (fv == null) return null;
                    String key = fv.optString("key", "");
                    long size = fv.optLong("size", -1);
                    if (!key.startsWith(folder + "/") || size < 0 || size > ModInstaller.MAX_EXTRACT_BYTES) {
                        return null;
                    }
                    files.add(new S3GameDownloader.RemoteObject(
                            key, size, fv.optString("etag", ""), fv.optString("lastModified", "")));
                }
                S3GameDownloader.RemoteMod mod = new S3GameDownloader.RemoteMod(folder, files);
                if (mod.metadataObject != null) result.add(mod);
            }
            return result;
        } catch (Exception e) {
            Log.w(TAG, "Ignoring invalid cached Library listing: " + e.getMessage());
            return null;
        }
    }

    void saveListing(List<S3GameDownloader.RemoteMod> mods) {
        try {
            JSONObject data = new JSONObject();
            data.put("version", VERSION);
            JSONArray modValues = new JSONArray();
            for (S3GameDownloader.RemoteMod mod : mods) {
                JSONObject modObj = new JSONObject();
                modObj.put("folder", mod.folder);
                JSONArray files = new JSONArray();
                for (S3GameDownloader.RemoteObject obj : mod.files) {
                    JSONObject fv = new JSONObject();
                    fv.put("key", obj.key);
                    fv.put("size", obj.size);
                    fv.put("etag", obj.etag);
                    fv.put("lastModified", obj.lastModified);
                    files.put(fv);
                }
                modObj.put("files", files);
                modValues.put(modObj);
            }
            writeAtomic(new File(root, "listing.json"), data.put("mods", modValues).toString(), MAX_LISTING_BYTES);
        } catch (Exception e) {
            Log.w(TAG, "Could not save Library listing: " + e.getMessage());
        }
    }

    S3GameDownloader.ModManifest loadManifest(S3GameDownloader.RemoteMod mod) {
        File file = manifestFile(mod);
        try {
            JSONObject data = readObject(file, MAX_MANIFEST_BYTES);
            if (data.optInt("version", -1) != VERSION
                    || !mod.metadataSignature().equals(data.optString("signature", ""))) {
                return null;
            }
            String rawJson = data.optString("rawJson", "");
            if (rawJson.trim().isEmpty()) return null;
            return S3GameDownloader.ModManifest.parse(mod.folder, rawJson);
        } catch (Exception e) {
            return null;
        }
    }

    void saveManifest(S3GameDownloader.RemoteMod mod, S3GameDownloader.ModManifest manifest) {
        try {
            JSONObject data = new JSONObject();
            data.put("version", VERSION);
            data.put("signature", mod.metadataSignature());
            data.put("rawJson", manifest.rawJson);
            writeAtomic(manifestFile(mod), data.toString(), MAX_MANIFEST_BYTES);
        } catch (Exception e) {
            Log.w(TAG, "Could not save manifest for " + mod.folder + ": " + e.getMessage());
        }
    }

    File iconFile(S3GameDownloader.RemoteMod mod) {
        String sig = mod.iconSignature();
        if (sig.isEmpty()) return null;
        return new File(icons, digest(sig) + ".png");
    }

    Map<String, String> loadInstalledEtags(String folder) {
        Map<String, String> out = new HashMap<>();
        File file = etagFile(folder);
        try {
            JSONObject data = readObject(file, MAX_LISTING_BYTES);
            JSONObject map = data.optJSONObject("files");
            if (map == null) return out;
            Iterator<String> keys = map.keys();
            while (keys.hasNext()) {
                String k = keys.next();
                String v = map.optString(k, "");
                if (!v.isEmpty()) out.put(k, v);
            }
        } catch (Exception ignored) {
        }
        return out;
    }

    void saveInstalledEtags(String folder, Map<String, String> files) {
        try {
            JSONObject map = new JSONObject();
            for (Map.Entry<String, String> e : files.entrySet()) {
                if (!e.getValue().isEmpty()) map.put(e.getKey(), e.getValue());
            }
            JSONObject data = new JSONObject();
            data.put("version", VERSION);
            data.put("files", map);
            writeAtomic(etagFile(folder), data.toString(), MAX_LISTING_BYTES);
        } catch (Exception e) {
            Log.w(TAG, "Could not save ETag map for " + folder + ": " + e.getMessage());
        }
    }

    void prune(List<S3GameDownloader.RemoteMod> mods) {
        Set<String> keepManifests = new HashSet<>();
        Set<String> keepIcons = new HashSet<>();
        for (S3GameDownloader.RemoteMod mod : mods) {
            keepManifests.add(manifestFile(mod).getName());
            File ic = iconFile(mod);
            if (ic != null) keepIcons.add(ic.getName());
        }
        pruneDir(manifests, keepManifests);
        pruneDir(icons, keepIcons);
    }

    private static void pruneDir(File dir, Set<String> keep) {
        if (!dir.isDirectory()) return;
        File[] files = dir.listFiles();
        if (files == null) return;
        for (File f : files) {
            if (f.isFile() && !keep.contains(f.getName())) {
                //noinspection ResultOfMethodCallIgnored
                f.delete();
            }
        }
    }

    private File manifestFile(S3GameDownloader.RemoteMod mod) {
        return new File(manifests, digest(mod.metadataSignature()) + ".json");
    }

    private File etagFile(String folder) {
        return new File(etags, digest(folder.toLowerCase(Locale.ROOT)) + ".json");
    }

    private static boolean validFolder(String folder) {
        return !folder.isEmpty() && !folder.startsWith(".") && folder.indexOf('/') < 0
                && folder.indexOf('\\') < 0 && !folder.equals("..");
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
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
            throw new IOException("cache folder is unavailable");
        }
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
            for (byte b : hash) result.append(String.format(Locale.ROOT, "%02x", b & 0xff));
            return result.toString();
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }
}
