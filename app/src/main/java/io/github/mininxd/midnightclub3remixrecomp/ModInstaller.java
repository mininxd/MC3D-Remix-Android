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
import java.io.ByteArrayOutputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.function.BooleanSupplier;
import java.util.UUID;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

// Local imports and Library downloads accept both flat and single-folder ZIPs.
final class ModInstaller {
    static final int REQUEST_PICK_MOD_ZIP = 0x8A13;
    private static final String TAG = "MC3DR_Mods";
    static final long MAX_EXTRACT_BYTES = 512L * 1024L * 1024L;
    static final long MAX_AUTO_PREVIEW_BYTES = 4L * 1024L * 1024L;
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

    static final class ArchiveFile {
        final String path;
        final long size;

        ArchiveFile(String path, long size) {
            this.path = path;
            this.size = size;
        }
    }

    static class Preview {
        final String name, author, description, version, folder;
        final String manifest;
        final List<ArchiveFile> files;
        final long unpackedBytes;

        private Preview(Archive archive, String displayName) throws Exception {
            manifest = archive.manifest();
            JSONObject json;
            try {
                json = new JSONObject(manifest);
            } catch (StackOverflowError e) {
                throw new IOException("metadata.json is nested too deeply.", e);
            }
            String entry = json.optString("entry", "main.lua");
            if (entry.startsWith("/") || entry.startsWith("\\") || entry.contains("..")
                    || entry.indexOf(':') >= 0 || entry.indexOf('\0') >= 0) {
                throw new IOException("Invalid entry path in metadata.json.");
            }
            String title = json.optString("mod_name", "").trim();
            String source = archive.rootName;
            if (source.isEmpty()) source = title.isEmpty() ? stripZipExtension(displayName) : title;
            folder = sanitizeFolderName(source);
            if (folder.isEmpty()) throw new IOException("Invalid mod folder name.");
            name = title.isEmpty() ? folder : title;
            author = json.optString("author", "").trim();
            description = json.optString("description", "").trim();
            String v = json.optString("version", "").trim();
            version = v.isEmpty() ? "1.0.0" : v;
            files = Collections.unmodifiableList(archive.files);
            unpackedBytes = archive.unpackedBytes;
        }

        Preview(String name, String author, String description, String version, String folder,
                String manifest, List<ArchiveFile> files, long unpackedBytes) {
            this.name = name;
            this.author = author;
            this.description = description;
            this.version = version;
            this.folder = folder;
            this.manifest = manifest;
            this.files = Collections.unmodifiableList(new ArrayList<>(files));
            this.unpackedBytes = unpackedBytes;
        }
    }

    static Preview inspect(InputStream stream, String displayName, BooleanSupplier cancelled) throws Exception {
        return new Preview(readZip(stream, null, MAX_EXTRACT_BYTES, cancelled), displayName);
    }

    static PreparedMod prepare(File modsRoot, InputStream stream, String displayName) throws Exception {
        return prepare(modsRoot, stream, displayName, () -> false);
    }

    // Keep the verified files hidden from both scanners until the player accepts the install.
    static PreparedMod prepare(File modsRoot, InputStream stream, String displayName,
                               BooleanSupplier cancelled) throws Exception {
        File staging = new File(modsRoot, ".tmp_install_" + UUID.randomUUID());
        if (!staging.mkdirs()) throw new IOException("Cannot create temporary staging folder.");
        try {
            Archive archive = readZip(stream, staging, MAX_EXTRACT_BYTES, cancelled);
            return new PreparedMod(staging, archive, displayName);
        } catch (Exception e) {
            deleteRecursive(staging);
            throw e;
        }
    }

    static final class PreparedMod extends Preview implements Closeable {
        private final File staging, root, destination;
        final boolean replacing;

        private PreparedMod(File staging, Archive archive, String displayName) throws Exception {
            super(archive, displayName);
            this.staging = staging;
            root = archive.rootName.isEmpty() ? staging : new File(staging, archive.rootName);
            destination = new File(staging.getParentFile(), folder);
            replacing = destination.exists();
        }

        void install() throws IOException {
            installPreparedDirectory(staging, root, folder, replacing);
        }

        String successMessage() {
            return "Installed \"" + name + "\" v" + version + " into mods/" + folder + ". Tap Launch to apply changes.";
        }

        @Override public void close() {
            deleteRecursive(staging);
        }
    }

    static void installPreparedDirectory(File staging, File root, String folder, boolean replacing)
            throws IOException {
        File destination = new File(staging.getParentFile(), folder);
        synchronized (ModInstaller.class) {
            if (destination.exists() != replacing || Files.isSymbolicLink(destination.toPath())
                    || (replacing && !new File(destination, "metadata.json").isFile())) {
                throw new IOException("Cannot replace the contents of mods/" + folder + ". Check the folder and retry.");
            }
            // The switch belongs to the player, even if a package includes its own .disabled file.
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
            File saves = new File(destination, "saves.dat");
            if (saves.exists()) {
                if (!saves.isFile() || Files.isSymbolicLink(saves.toPath())) {
                    throw new IOException("Cannot preserve mods/" + folder + "/saves.dat.");
                }
                Files.copy(saves.toPath(), new File(root, "saves.dat").toPath(), StandardCopyOption.REPLACE_EXISTING);
            }
            if (replacing) {
                File[] records = destination.listFiles((dir, name) -> name.matches("appearance-[0-9]{1,10}\\.dat"));
                if (records == null) throw new IOException("Cannot read saved vehicle appearances.");
                for (File record : records) {
                    if (Files.isSymbolicLink(record.toPath()) || !record.isFile() || record.length() > 16384) {
                        throw new IOException("Cannot preserve " + record.getName());
                    }
                    Files.copy(record.toPath(), new File(root, record.getName()).toPath(), StandardCopyOption.REPLACE_EXISTING);
                }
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

    private static final class Archive {
        final List<ArchiveFile> files = new ArrayList<>();
        long totalBytes;
        long unpackedBytes;
        String rootName;
        boolean multipleRoots;
        ByteArrayOutputStream metadata;

        // A flat manifest wins even if a bundled subdirectory also has metadata.json.
        boolean selectManifest(String path) {
            if (path.equals("metadata.json")) {
                rootName = "";
                multipleRoots = false;
            } else {
                int slash = path.indexOf('/');
                if (slash < 1 || path.startsWith(".") || !path.substring(slash + 1).equals("metadata.json")
                        || "".equals(rootName)) return false;
                if (rootName != null) {
                    multipleRoots = true;
                    return false;
                }
                rootName = path.substring(0, slash);
            }
            metadata = new ByteArrayOutputStream();
            return true;
        }

        String manifest() throws IOException {
            if (rootName == null || multipleRoots) {
                throw new IOException("The ZIP must contain one mod with metadata.json.");
            }
            if (metadata == null || metadata.size() == 0) throw new IOException("Invalid metadata.json size.");
            return new String(metadata.toByteArray(), StandardCharsets.UTF_8);
        }
    }

    // Both modes read the same local headers, verify CRCs and count actual decompressed bytes.
    // With no staging directory only the manifest and inventory are retained.
    private static Archive readZip(InputStream raw, File staging, long limit,
                                   BooleanSupplier cancelled) throws IOException {
        if (raw == null) throw new IOException("Unable to open selected .zip file.");
        String prefix = staging == null ? null : staging.getCanonicalPath() + File.separator;
        Archive archive = new Archive();
        Set<String> files = new HashSet<>();
        Set<String> directories = new HashSet<>();
        int entries = 0;
        int pathChars = 0;
        byte[] buf = new byte[32 * 1024];
        try (ZipInputStream zis = new ZipInputStream(new BufferedInputStream(raw, 65536))) {
            ZipEntry ze;
            while ((ze = zis.getNextEntry()) != null) {
                if (cancelled.getAsBoolean()) throw new IOException("Cancelled");
                if (++entries > MAX_ENTRIES) {
                    throw new IOException("Mod .zip contains too many entries (limit " + MAX_ENTRIES + ").");
                }
                String name = ze.getName().replace('\\', '/');
                pathChars += name.length();
                if (name.length() > 4096 || pathChars > 1024 * 1024) {
                    throw new IOException("Mod .zip contains excessively long file paths.");
                }
                if (name.isEmpty() || name.indexOf('\0') >= 0 || name.startsWith("/")
                        || name.contains("../") || name.equals("..") || name.endsWith("/..")) {
                    throw new IOException("Blocked unsafe path in zip: " + name);
                }
                String path = new File("/", name).toPath().normalize().toString().substring(1);
                if (path.isEmpty()) throw new IOException("Invalid ZIP path: " + name);
                boolean directory = name.endsWith("/");
                boolean skip = shouldSkipEntry(path);
                boolean capture = false;
                File output = null;
                if (!skip) {
                    if (files.contains(path) || (!directory && directories.contains(path))) {
                        throw new IOException("Conflicting ZIP entries: " + name);
                    }
                    int depth = 0;
                    for (int i = path.indexOf('/'); i >= 0; i = path.indexOf('/', i + 1)) {
                        if (++depth > 64) throw new IOException("ZIP folders are nested too deeply.");
                        String parent = path.substring(0, i);
                        if (files.contains(parent)) throw new IOException("Conflicting ZIP entries: " + name);
                        directories.add(parent);
                    }
                    if (directory) directories.add(path);
                    else {
                        files.add(path);
                        capture = archive.selectManifest(path);
                    }
                    if (staging != null) {
                        File out = new File(staging, path);
                        if (!out.getCanonicalPath().startsWith(prefix)) {
                            throw new IOException("Blocked zip slip entry: " + name);
                        }
                        File dir = directory ? out : out.getParentFile();
                        if (!dir.isDirectory() && !dir.mkdirs()) {
                            throw new IOException("Could not create directory for: " + name);
                        }
                        if (!directory) output = out;
                    }
                }
                long start = archive.totalBytes;
                try (FileOutputStream fos = output == null ? null : new FileOutputStream(output)) {
                    int n;
                    while ((n = zis.read(buf)) != -1) {
                        if (cancelled.getAsBoolean()) throw new IOException("Cancelled");
                        archive.totalBytes += n;
                        if (archive.totalBytes > limit) {
                            throw new IOException("Mod .zip exceeds maximum extracted size (512 MiB).");
                        }
                        if (capture && archive.metadata != null) {
                            if (archive.totalBytes - start > MAX_MANIFEST_BYTES) archive.metadata = null;
                            else archive.metadata.write(buf, 0, n);
                        }
                        if (fos != null) fos.write(buf, 0, n);
                    }
                }
                if (!skip && !directory) {
                    long entryBytes = archive.totalBytes - start;
                    archive.files.add(new ArchiveFile(path, entryBytes));
                    archive.unpackedBytes += entryBytes;
                }
            }
        }
        if (entries == 0) throw new IOException("Selected file is empty or not a valid .zip archive.");
        return archive;
    }

    private static boolean shouldSkipEntry(String normalizedName) {
        String lower = normalizedName.toLowerCase(Locale.ROOT);
        if (lower.startsWith("__macosx/") || lower.equals("__macosx")) return true;
        String base = normalizedName;
        int slash = base.lastIndexOf('/');
        if (slash >= 0) base = base.substring(slash + 1);
        String baseLower = base.toLowerCase(Locale.ROOT);
        return baseLower.equals(".ds_store") || baseLower.equals("thumbs.db")
                || baseLower.matches("appearance-[0-9]{1,10}\\.dat")
                || baseLower.matches("\\.appearance-[0-9]{1,10}\\.dat\\.tmp");
    }

    static String sanitizeFolderName(String name) {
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

    static void deleteRecursive(File f) {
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
