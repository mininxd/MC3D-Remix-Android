package io.github.mininxd.midnightclub3remixrecomp;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.provider.OpenableColumns;
import android.util.Log;
import android.widget.Toast;

import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.Closeable;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Locale;
import java.util.UUID;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

// Local imports and Library downloads accept both flat and single-folder ZIPs.
final class ModInstaller {
    static final int REQUEST_PICK_MOD_ZIP = 0x8A13;
    private static final String TAG = "MC3DR_Mods";
    static final long MAX_EXTRACT_BYTES = 512L * 1024L * 1024L;
    private static final int MAX_ENTRIES = 4096;
    private static final int MAX_MANIFEST_BYTES = 256 * 1024;

    interface Callback {
        void onFinished(boolean ok, String message);
    }

    private ModInstaller() {}

    static boolean pickModZip(Activity activity, Callback onError) {
        try {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[] {
                    "application/zip",
                    "application/x-zip-compressed",
                    "application/octet-stream",
                    "*/*"
            });
            activity.startActivityForResult(intent, REQUEST_PICK_MOD_ZIP);
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "Failed to open mod .zip picker", t);
            if (onError != null) {
                onError.onFinished(false, "Could not open file picker: " + t.getMessage());
            }
            return false;
        }
    }

    static void importFromUri(Activity activity, Uri uri, Callback callback) {
        new Thread(() -> {
            try (InputStream stream = activity.getContentResolver().openInputStream(uri);
                 PreparedMod mod = prepare(resolveModsRoot(activity), stream, queryDisplayName(activity, uri))) {
                mod.install();
                finishOnUi(activity, callback, true, mod.successMessage());
            } catch (Throwable t) {
                Log.e(TAG, "Mod install failed", t);
                String err = "Install failed: " + (t.getMessage() != null ? t.getMessage() : t.getClass().getSimpleName());
                finishOnUi(activity, callback, false, err);
            }
        }, "MC3DR-ModInstall").start();
    }

    // Keep the verified files hidden from both scanners until the player accepts the install.
    static PreparedMod prepare(File modsRoot, InputStream stream, String displayName) throws Exception {
        if (stream == null) throw new IOException("Unable to open selected .zip file.");
        File staging = new File(modsRoot, ".tmp_install_" + UUID.randomUUID());
        if (!staging.mkdirs()) throw new IOException("Cannot create temporary staging folder.");
        try {
            extractZipSafely(stream, staging);
            File root = findModRoot(staging);
            if (root == null) throw new IOException("The ZIP must contain one mod with metadata.json.");
            File manifest = new File(root, "metadata.json");
            if (manifest.length() <= 0 || manifest.length() > MAX_MANIFEST_BYTES) {
                throw new IOException("Invalid metadata.json size.");
            }
            JSONObject json = new JSONObject(readUtf8(manifest));
            String entry = json.optString("entry", "main.lua");
            if (entry.startsWith("/") || entry.startsWith("\\") || entry.contains("..")
                    || entry.indexOf(':') >= 0 || entry.indexOf('\0') >= 0) {
                throw new IOException("Invalid entry path in metadata.json.");
            }
            String name = json.optString("mod_name", "").trim();
            String rawFolder = root.equals(staging) ? (name.isEmpty() ? stripZipExtension(displayName) : name) : root.getName();
            String folder = sanitizeFolderName(rawFolder);
            if (folder.isEmpty()) throw new IOException("Invalid mod folder name.");
            return new PreparedMod(staging, root, new File(modsRoot, folder), name, json);
        } catch (Exception e) {
            deleteRecursive(staging);
            throw e;
        }
    }

    static final class PreparedMod implements Closeable {
        private final File staging, root, destination;
        final String name, author, description, version, folder;
        final boolean replacing;

        private PreparedMod(File staging, File root, File destination, String name, JSONObject json) {
            this.staging = staging;
            this.root = root;
            this.destination = destination;
            folder = destination.getName();
            this.name = name.isEmpty() ? folder : name;
            author = json.optString("author", "").trim();
            description = json.optString("description", "").trim();
            String v = json.optString("version", "").trim();
            version = v.isEmpty() ? "1.0.0" : v;
            replacing = destination.exists();
        }

        void install() throws IOException {
            synchronized (ModInstaller.class) {
                if (destination.exists() != replacing || Files.isSymbolicLink(destination.toPath())
                        || (replacing && !new File(destination, "metadata.json").isFile())) {
                    throw new IOException("Cannot replace the contents of mods/" + folder + ". Check the folder and retry.");
                }
                // The switch belongs to the player, even if a ZIP includes its own .disabled file.
                File marker = new File(root, ".disabled");
                if (marker.exists() && !marker.delete()) throw new IOException("Invalid .disabled marker.");
                if (new File(destination, ".disabled").exists() && !marker.createNewFile()) {
                    throw new IOException("Could not preserve the disabled setting.");
                }
                File save = new File(destination, "save.dat");
                if (save.exists()) {
                    if (!save.isFile() || Files.isSymbolicLink(save.toPath())) {
                        throw new IOException("Cannot preserve mods/" + folder + "/save.dat.");
                    }
                    Files.copy(save.toPath(), new File(root, "save.dat").toPath(), StandardCopyOption.REPLACE_EXISTING);
                }
                File backup = new File(staging.getParentFile(), ".backup_" + UUID.randomUUID());
                if (replacing && !destination.renameTo(backup)) throw new IOException("Cannot back up mods/" + folder);
                if (!root.renameTo(destination)) {
                    if (replacing && !backup.renameTo(destination)) {
                        throw new IOException("Could not restore the previous mod. Backup: " + backup.getAbsolutePath());
                    }
                    throw new IOException("Cannot install mods/" + folder);
                }
                if (replacing) deleteRecursive(backup);
            }
            try {
                MC3DActivity.nativeReloadMods();
                MC3DActivity.nativeMarkModsPendingRestart();
            } catch (Throwable t) {
                Log.w(TAG, "Native mod reload warning: " + t);
            }
        }

        String successMessage() {
            return "Installed \"" + name + "\" v" + version + " into mods/" + folder + ". Tap Launch to apply changes.";
        }

        @Override public void close() {
            deleteRecursive(staging);
        }
    }

    private static File resolveModsRoot(Activity activity) {
        try {
            String raw = MC3DActivity.nativeGetModsJson();
            if (raw != null && !raw.isEmpty()) {
                String dir = new JSONObject(raw).optString("modsDir", "").trim();
                if (!dir.isEmpty()) {
                    File f = new File(dir);
                    if (f.exists() || f.mkdirs()) return f;
                }
            }
        } catch (Throwable ignored) {
        }
        File ext = new File(Environment.getExternalStorageDirectory(), MC3DActivity.SHARED + "/mods");
        if ((ext.exists() || ext.mkdirs()) && ext.canWrite()) return ext;
        File sd = new File("/sdcard/" + MC3DActivity.SHARED + "/mods");
        if ((sd.exists() || sd.mkdirs()) && sd.canWrite()) return sd;
        File own = activity.getExternalFilesDir(null);
        if (own != null) {
            File f = new File(own, "mods");
            f.mkdirs();
            return f;
        }
        File internal = new File(activity.getFilesDir(), "mods");
        internal.mkdirs();
        return internal;
    }

    private static void extractZipSafely(InputStream raw, File stagingDir) throws IOException {
        String stagingCanonical = stagingDir.getCanonicalPath();
        String stagingPrefix = stagingCanonical.endsWith(File.separator)
                ? stagingCanonical
                : stagingCanonical + File.separator;

        int entries = 0;
        long totalBytes = 0L;
        byte[] buf = new byte[32 * 1024];

        try (ZipInputStream zis = new ZipInputStream(new BufferedInputStream(raw, 65536))) {
            ZipEntry ze;
            while ((ze = zis.getNextEntry()) != null) {
                if (++entries > MAX_ENTRIES) {
                    throw new IOException("Mod .zip contains too many entries (limit " + MAX_ENTRIES + ").");
                }
                String name = ze.getName().replace('\\', '/');
                if (name.isEmpty() || name.indexOf('\0') >= 0 || name.startsWith("/")
                        || name.contains("../") || name.equals("..") || name.endsWith("/..")) {
                    throw new IOException("Blocked unsafe path in zip: " + name);
                }
                File out = new File(stagingDir, name);
                if (!out.getCanonicalPath().startsWith(stagingPrefix)) {
                    throw new IOException("Blocked zip slip entry: " + name);
                }
                boolean skip = shouldSkipEntry(name);
                File directory = ze.isDirectory() ? out : out.getParentFile();
                if (!skip && !directory.isDirectory() && !directory.mkdirs()) {
                    throw new IOException("Could not create directory for: " + name);
                }
                // Count discarded entries too, and stop immediately when the limit is reached.
                try (FileOutputStream fos = skip || ze.isDirectory() ? null : new FileOutputStream(out)) {
                    int n;
                    while ((n = zis.read(buf)) != -1) {
                        totalBytes += n;
                        if (totalBytes > MAX_EXTRACT_BYTES) {
                            throw new IOException("Mod .zip exceeds maximum extracted size (512 MiB).");
                        }
                        if (fos != null) fos.write(buf, 0, n);
                    }
                }
            }
        }
        if (entries == 0) {
            throw new IOException("Selected file is empty or not a valid .zip archive.");
        }
    }

    private static boolean shouldSkipEntry(String normalizedName) {
        String lower = normalizedName.toLowerCase(Locale.ROOT);
        if (lower.startsWith("__macosx/") || lower.equals("__macosx")) return true;
        String base = normalizedName;
        int slash = base.lastIndexOf('/');
        if (slash >= 0) base = base.substring(slash + 1);
        String baseLower = base.toLowerCase(Locale.ROOT);
        return baseLower.equals(".ds_store") || baseLower.equals("thumbs.db");
    }

    private static File findModRoot(File stagingDir) {
        File rootManifest = new File(stagingDir, "metadata.json");
        if (rootManifest.isFile()) return stagingDir;

        File[] children = stagingDir.listFiles();
        if (children == null) return null;
        File found = null;
        for (File dir : children) {
            if (dir.getName().startsWith(".") || !new File(dir, "metadata.json").isFile()) continue;
            if (found != null) return null;
            found = dir;
        }
        return found;
    }

    private static String sanitizeFolderName(String name) {
        if (name == null) return "";
        String cleaned = name.replaceAll("[/\\\\:*?\"<>|\\x00-\\x1F]", " ").trim();
        cleaned = cleaned.replaceFirst("^[.\\s]+", "");
        cleaned = cleaned.replaceAll("\\s+", " ");
        if (cleaned.length() > 64) {
            cleaned = cleaned.substring(0, 64).trim();
        }
        if (cleaned.equals(".") || cleaned.equals("..")) return "";
        return cleaned;
    }

    private static String stripZipExtension(String name) {
        if (name == null) return "";
        if (name.toLowerCase(Locale.ROOT).endsWith(".zip")) {
            return name.substring(0, name.length() - 4);
        }
        return name;
    }

    private static String queryDisplayName(Activity activity, Uri uri) {
        try (Cursor c = activity.getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                int idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (idx >= 0) {
                    String s = c.getString(idx);
                    if (s != null) return s;
                }
            }
        } catch (Throwable ignored) {
        }
        String last = uri.getLastPathSegment();
        return last != null ? last : "mod.zip";
    }

    private static String readUtf8(File f) throws IOException {
        try (FileInputStream fis = new FileInputStream(f)) {
            byte[] data = new byte[(int) f.length()];
            int off = 0;
            while (off < data.length) {
                int n = fis.read(data, off, data.length - off);
                if (n < 0) break;
                off += n;
            }
            return new String(data, 0, off, StandardCharsets.UTF_8);
        }
    }

    private static void deleteRecursive(File f) {
        if (f == null || !f.exists()) return;
        if (f.isDirectory() && !Files.isSymbolicLink(f.toPath())) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File c : children) deleteRecursive(c);
            }
        }
        //noinspection ResultOfMethodCallIgnored
        f.delete();
    }

    private static void finishOnUi(Activity activity, Callback callback, boolean ok, String message) {
        activity.runOnUiThread(() -> {
            Toast.makeText(activity, message, ok ? Toast.LENGTH_SHORT : Toast.LENGTH_LONG).show();
            if (callback != null) {
                callback.onFinished(ok, message);
            }
        });
    }
}
