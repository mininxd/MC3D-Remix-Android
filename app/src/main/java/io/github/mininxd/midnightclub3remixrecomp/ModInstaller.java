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
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

// Installs user-selected mod .zip packages into mc3dr/mods/<mod name>/ safely.
// Supports both flat zips (mod_data.json at root) and single-folder zips (<folder>/mod_data.json).
final class ModInstaller {
    static final int REQUEST_PICK_MOD_ZIP = 0x8A13;
    private static final String TAG = "MC3DR_Mods";
    private static final long MAX_EXTRACT_BYTES = 512L * 1024L * 1024L;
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
        final String displayName = queryDisplayName(activity, uri);
        new Thread(() -> {
            File stagingDir = null;
            try {
                File modsRoot = resolveModsRoot(activity);
                if (!modsRoot.exists() && !modsRoot.mkdirs()) {
                    throw new IOException("Cannot create mods folder: " + modsRoot.getAbsolutePath());
                }

                stagingDir = new File(modsRoot, ".tmp_install_" + System.currentTimeMillis());
                if (stagingDir.exists()) deleteRecursive(stagingDir);
                if (!stagingDir.mkdirs()) {
                    throw new IOException("Cannot create temporary staging folder.");
                }

                extractZipSafely(activity, uri, stagingDir);

                File modRoot = findModRoot(stagingDir);
                if (modRoot == null) {
                    throw new IOException("Invalid mod .zip: mod_data.json not found at root or inside a single top-level folder.");
                }

                File manifest = new File(modRoot, "mod_data.json");
                long manifestLen = manifest.length();
                if (manifestLen <= 0 || manifestLen > MAX_MANIFEST_BYTES) {
                    throw new IOException("Invalid mod_data.json size (" + manifestLen + " bytes).");
                }
                String manifestRaw = readUtf8(manifest);
                JSONObject json = new JSONObject(manifestRaw);

                String modName = json.optString("mod_name", "").trim();
                String version = json.optString("version", "1.0.0").trim();
                if (version.isEmpty()) version = "1.0.0";

                String rawFolder;
                if (!modRoot.equals(stagingDir)) {
                    rawFolder = modRoot.getName();
                } else if (!modName.isEmpty()) {
                    rawFolder = modName;
                } else {
                    rawFolder = stripZipExtension(displayName);
                }
                String targetFolder = sanitizeFolderName(rawFolder);
                if (targetFolder.isEmpty()) {
                    targetFolder = "mod_" + (System.currentTimeMillis() / 1000L);
                }

                File destDir = new File(modsRoot, targetFolder);
                if (destDir.exists()) {
                    deleteRecursive(destDir);
                }

                boolean moved = modRoot.renameTo(destDir);
                if (!moved) {
                    copyDirectory(modRoot, destDir);
                }

                // Clean up staging directory after moving/copying
                deleteRecursive(stagingDir);
                stagingDir = null;

                try {
                    MC3DActivity.nativeReloadMods();
                    MC3DActivity.nativeMarkModsPendingRestart();
                } catch (Throwable t) {
                    Log.w(TAG, "Native mod reload warning: " + t);
                }

                String label = modName.isEmpty() ? targetFolder : modName;
                String msg = "Installed \"" + label + "\" v" + version + " into mods/" + targetFolder + ". Tap Apply & Restart to activate.";
                Log.i(TAG, msg);
                finishOnUi(activity, callback, true, msg);
            } catch (Throwable t) {
                Log.e(TAG, "Mod install failed", t);
                String err = "Install failed: " + (t.getMessage() != null ? t.getMessage() : t.getClass().getSimpleName());
                finishOnUi(activity, callback, false, err);
            } finally {
                if (stagingDir != null && stagingDir.exists()) {
                    deleteRecursive(stagingDir);
                }
            }
        }, "MC3DR-ModInstall").start();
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

    private static void extractZipSafely(Activity activity, Uri uri, File stagingDir) throws IOException {
        String stagingCanonical = stagingDir.getCanonicalPath();
        String stagingPrefix = stagingCanonical.endsWith(File.separator)
                ? stagingCanonical
                : stagingCanonical + File.separator;

        int entries = 0;
        long totalBytes = 0L;
        byte[] buf = new byte[32 * 1024];

        try (InputStream raw = activity.getContentResolver().openInputStream(uri)) {
            if (raw == null) throw new IOException("Unable to open selected .zip file.");
            try (ZipInputStream zis = new ZipInputStream(new BufferedInputStream(raw, 65536))) {
                ZipEntry ze;
                while ((ze = zis.getNextEntry()) != null) {
                    try {
                        String name = ze.getName().replace('\\', '/');
                        if (name.isEmpty() || name.indexOf('\0') >= 0 || shouldSkipEntry(name)) {
                            continue;
                        }
                        if (name.startsWith("/") || name.contains("../") || name.equals("..")) {
                            throw new IOException("Blocked unsafe path in zip: " + name);
                        }
                        if (++entries > MAX_ENTRIES) {
                            throw new IOException("Mod .zip contains too many entries (limit " + MAX_ENTRIES + ").");
                        }

                        File out = new File(stagingDir, name);
                        String outCanonical = out.getCanonicalPath();
                        if (!outCanonical.startsWith(stagingPrefix) && !outCanonical.equals(stagingCanonical)) {
                            throw new IOException("Blocked zip slip entry: " + name);
                        }

                        if (ze.isDirectory()) {
                            if (!out.exists() && !out.mkdirs()) {
                                throw new IOException("Could not create directory: " + name);
                            }
                            continue;
                        }

                        File parent = out.getParentFile();
                        if (parent != null && !parent.exists() && !parent.mkdirs()) {
                            throw new IOException("Could not create parent directory for: " + name);
                        }

                        try (FileOutputStream fos = new FileOutputStream(out)) {
                            int n;
                            while ((n = zis.read(buf)) != -1) {
                                totalBytes += n;
                                if (totalBytes > MAX_EXTRACT_BYTES) {
                                    throw new IOException("Mod .zip exceeds maximum extracted size (512 MiB).");
                                }
                                fos.write(buf, 0, n);
                            }
                        }
                    } finally {
                        zis.closeEntry();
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
        File rootManifest = new File(stagingDir, "mod_data.json");
        if (rootManifest.isFile()) return stagingDir;

        File[] children = stagingDir.listFiles();
        if (children == null) return null;
        List<File> dirs = new ArrayList<>();
        for (File c : children) {
            if (c.isDirectory() && !c.getName().startsWith(".")) {
                dirs.add(c);
            }
        }
        if (dirs.size() == 1) {
            File nestedManifest = new File(dirs.get(0), "mod_data.json");
            if (nestedManifest.isFile()) return dirs.get(0);
        }
        // Fallback: if multiple entries exist, pick the single directory that contains mod_data.json
        File found = null;
        for (File d : dirs) {
            if (new File(d, "mod_data.json").isFile()) {
                if (found != null) return null; // ambiguous
                found = d;
            }
        }
        return found;
    }

    private static String sanitizeFolderName(String name) {
        if (name == null) return "";
        String cleaned = name.replaceAll("[/\\\\:*?\"<>|\\x00-\\x1F]", " ").trim();
        while (cleaned.startsWith(".") || cleaned.startsWith(" ")) {
            cleaned = cleaned.substring(1).trim();
        }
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

    private static void copyDirectory(File src, File dst) throws IOException {
        if (!dst.exists() && !dst.mkdirs()) {
            throw new IOException("Cannot create folder: " + dst.getAbsolutePath());
        }
        File[] children = src.listFiles();
        if (children == null) return;
        byte[] buf = new byte[32 * 1024];
        for (File c : children) {
            File target = new File(dst, c.getName());
            if (c.isDirectory()) {
                copyDirectory(c, target);
            } else {
                try (FileInputStream in = new FileInputStream(c);
                     FileOutputStream out = new FileOutputStream(target)) {
                    int n;
                    while ((n = in.read(buf)) != -1) out.write(buf, 0, n);
                }
            }
        }
    }

    private static void deleteRecursive(File f) {
        if (f == null || !f.exists()) return;
        if (f.isDirectory()) {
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
