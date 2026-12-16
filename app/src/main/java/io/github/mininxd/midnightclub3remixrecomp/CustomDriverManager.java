package io.github.mininxd.midnightclub3remixrecomp;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.OpenableColumns;
import android.util.Log;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

// Imports custom Vulkan driver .zip packages (Turnip, PanVK, MdiEx Vortek, Layer-only) into
// the user-visible game folder (/storage/emulated/0/mc3dr/drivers/<pkg>/) AND stages an
// executable copy in private internal storage (filesDir/custom_drivers/active/) for SELinux/dlopen.
// Deleting the driver from mc3dr/drivers automatically reverts back to the System Driver on boot.
final class CustomDriverManager {
    static final int REQUEST_PICK_ZIP = 0x8A12;
    private static final String TAG = "MC3DR_Driver";
    private static final long MAX_EXTRACT_BYTES = 256L * 1024L * 1024L;

    private CustomDriverManager() {}

    static File resolveUserDriversRoot(Activity activity) {
        File ext = new File(Environment.getExternalStorageDirectory(), MC3DActivity.SHARED + "/drivers");
        if (ext.exists() || ext.mkdirs()) {
            if (ext.canWrite()) return ext;
        }
        File sd = new File("/sdcard/" + MC3DActivity.SHARED + "/drivers");
        if (sd.exists() || sd.mkdirs()) {
            if (sd.canWrite()) return sd;
        }
        File own = activity.getExternalFilesDir(null);
        if (own != null) {
            File fallback = new File(own, "drivers");
            fallback.mkdirs();
            return fallback;
        }
        File internal = new File(activity.getFilesDir(), "drivers");
        internal.mkdirs();
        return internal;
    }

    static boolean pickDriverZip(Activity activity) {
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
            activity.startActivityForResult(intent, REQUEST_PICK_ZIP);
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "Failed to open driver .zip picker", t);
            notifyNativeError(activity, "Could not open file picker: " + t.getMessage());
            return false;
        }
    }

    static void importFromUri(Activity activity, Uri uri) {
        importFromUri(activity, uri, null);
    }

    static void importFromUri(Activity activity, Uri uri, Runnable onFinished) {
        final String zipName = queryDisplayName(activity, uri);
        new Thread(() -> {
            try {
                doImport(activity, uri, zipName);
            } finally {
                if (onFinished != null) {
                    activity.runOnUiThread(onFinished);
                }
            }
        }, "mc3dr-driver-import").start();
    }

    private static void doImport(Activity activity, Uri uri, String zipName) {
        File internalBase = new File(activity.getFilesDir(), "custom_drivers");
        File stagingDir = new File(internalBase, "staging");
        File execDir = new File(internalBase, "active");

        deleteRecursive(stagingDir);
        if (!stagingDir.mkdirs()) {
            notifyNativeError(activity, "Failed to create staging directory");
            return;
        }

        try {
            extractZipSafely(activity, uri, stagingDir);

            File metaFile = findFileByName(stagingDir, "meta.json");
            String name = "";
            String description = "";
            String author = "";
            String driverVersion = "";
            String libraryName = "";
            String nramvLib = "";
            int minApi = 0;

            Set<String> layerNames = new LinkedHashSet<>();
            Set<String> layerLibs = new LinkedHashSet<>();
            Map<String, String> layerEnvs = new LinkedHashMap<>();

            if (metaFile != null && metaFile.isFile()) {
                String jsonText = readUtf8File(metaFile);
                JSONObject meta = new JSONObject(jsonText);
                name = meta.optString("name", "").trim();
                description = meta.optString("description", "").trim();
                author = meta.optString("author", "").trim();
                driverVersion = meta.optString("driverVersion", "").trim();
                libraryName = meta.optString("libraryName", "").trim();
                minApi = meta.optInt("minApi", 0);

                JSONObject nramvObj = meta.optJSONObject("nramv");
                if (nramvObj != null && nramvObj.optBoolean("enabled", false)) {
                    nramvLib = nramvObj.optString("libraryName", "").trim();
                }

                JSONArray layersArr = meta.optJSONArray("layers");
                if (layersArr != null) {
                    for (int i = 0; i < layersArr.length(); i++) {
                        JSONObject lo = layersArr.optJSONObject(i);
                        if (lo == null || !lo.optBoolean("enabled", true)) continue;
                        String lname = lo.optString("name", "").trim();
                        String llib = lo.optString("libraryName", "").trim();
                        if (!lname.isEmpty()) layerNames.add(lname);
                        if (!llib.isEmpty()) layerLibs.add(llib);
                    }
                }
            }

            if (minApi > 0 && Build.VERSION.SDK_INT < minApi) {
                throw new IOException("Driver requires Android API " + minApi + "+ (device is API " + Build.VERSION.SDK_INT + ")");
            }

            // Discover any VkLayer*.json manifests (e.g. VkLayer_vortek_xclipse.json, VkLayer_helix.json)
            List<File> allJson = new ArrayList<>();
            collectFilesByExt(stagingDir, ".json", allJson);
            for (File jf : allJson) {
                if (jf.getName().equalsIgnoreCase("meta.json")) continue;
                try {
                    JSONObject obj = new JSONObject(readUtf8File(jf));
                    JSONObject layer = obj.optJSONObject("layer");
                    if (layer == null) continue;
                    String lname = layer.optString("name", "").trim();
                    String lpath = layer.optString("library_path", "").trim();
                    if (!lname.isEmpty()) layerNames.add(lname);
                    if (!lpath.isEmpty()) {
                        int slash = lpath.lastIndexOf('/');
                        layerLibs.add(slash >= 0 ? lpath.substring(slash + 1) : lpath);
                    }
                    JSONObject enableEnv = layer.optJSONObject("enable_environment");
                    if (enableEnv != null) {
                        Iterator<String> keys = enableEnv.keys();
                        while (keys.hasNext()) {
                            String k = keys.next();
                            String v = enableEnv.optString(k, "").trim();
                            if (k != null && !k.trim().isEmpty() && !v.isEmpty()) {
                                layerEnvs.put(k.trim(), v);
                            }
                        }
                    }
                } catch (Throwable ignored) {
                }
            }

            List<File> allSo = new ArrayList<>();
            collectFilesByExt(stagingDir, ".so", allSo);
            if (allSo.isEmpty()) {
                throw new IOException("No .so Vulkan driver or layer library found inside .zip");
            }

            // Validate ELF64 AArch64 on every .so packaged inside the archive
            for (File so : allSo) {
                validateElf64Aarch64(so);
            }

            // Resolve primary ICD .so if present (may be empty for layer-only packages like MdiEx Nativo)
            File primarySo = null;
            if (!libraryName.isEmpty()) {
                if (metaFile != null && metaFile.getParentFile() != null) {
                    File beside = new File(metaFile.getParentFile(), libraryName);
                    if (beside.isFile()) primarySo = beside;
                }
                if (primarySo == null) {
                    for (File f : allSo) {
                        if (f.getName().equals(libraryName)) {
                            primarySo = f;
                            break;
                        }
                    }
                }
                if (primarySo == null) {
                    throw new IOException("meta.json libraryName '" + libraryName + "' not found in .zip");
                }
            } else if (layerNames.isEmpty()) {
                for (File f : allSo) {
                    String lower = f.getName().toLowerCase(Locale.ROOT);
                    if (lower.contains("vulkan") && !lower.contains("layer") && lower.endsWith(".so")) {
                        primarySo = f;
                        break;
                    }
                }
                if (primarySo == null && allSo.size() == 1) {
                    primarySo = allSo.get(0);
                }
                if (primarySo == null) {
                    throw new IOException("Could not determine main Vulkan .so (missing meta.json)");
                }
                libraryName = primarySo.getName();
            }

            if (name.isEmpty()) {
                name = stripZipExtension(zipName);
                if (name.isEmpty()) name = !libraryName.isEmpty() ? libraryName : "Custom Vulkan Package";
            }

            // 1. Save user-visible driver package into mc3dr/drivers/<folder>/ (so deleting it reverts to System Driver!)
            File userDriversRoot = resolveUserDriversRoot(activity);
            String folderSlug = sanitizeFolderSlug(stripZipExtension(zipName));
            if (folderSlug.isEmpty()) folderSlug = sanitizeFolderSlug(name);
            if (folderSlug.isEmpty()) folderSlug = "custom_driver";
            File userPkgDir = new File(userDriversRoot, folderSlug);

            // Keep mc3dr/drivers clean: remove previously installed driver folders before installing the new one
            File[] existing = userDriversRoot.listFiles();
            if (existing != null) {
                for (File f : existing) {
                    if (f.isDirectory()) deleteRecursive(f);
                }
            }
            if (!userPkgDir.mkdirs()) {
                throw new IOException("Failed to create driver folder in mc3dr/drivers/" + folderSlug);
            }

            File srcRoot = (primarySo != null && primarySo.getParentFile() != null)
                    ? primarySo.getParentFile()
                    : ((metaFile != null && metaFile.getParentFile() != null)
                        ? metaFile.getParentFile()
                        : allSo.get(0).getParentFile());

            if (srcRoot != null && srcRoot.isDirectory()) {
                copyDirectoryContents(srcRoot, userPkgDir, false);
            } else {
                for (File f : allSo) {
                    copyFile(f, new File(userPkgDir, f.getName()));
                }
            }
            if (metaFile != null && metaFile.isFile()) {
                File dstMeta = new File(userPkgDir, "meta.json");
                if (!dstMeta.exists()) copyFile(metaFile, dstMeta);
            }

            // 2. Stage executable copy in private internal storage (required by Android SELinux W^X for dlopen)
            deleteRecursive(execDir);
            if (!execDir.mkdirs()) {
                throw new IOException("Failed to create internal driver cache directory");
            }
            copyDirectoryContents(userPkgDir, execDir, true);

            if (!libraryName.isEmpty()) {
                File installedPrimary = new File(execDir, libraryName);
                if (!installedPrimary.isFile()) {
                    throw new IOException("Installed driver library missing after copy: " + libraryName);
                }
                installedPrimary.setReadable(true, false);
                installedPrimary.setExecutable(true, false);
            }

            String execDirWithSlash = execDir.getAbsolutePath();
            if (!execDirWithSlash.endsWith("/")) execDirWithSlash += "/";
            String sourceDirWithSlash = userPkgDir.getAbsolutePath();
            if (!sourceDirWithSlash.endsWith("/")) sourceDirWithSlash += "/";

            String layerNamesCsv = joinCsv(layerNames);
            String layerLibsCsv = joinCsv(layerLibs);
            String layerEnvsStr = joinEnvPairs(layerEnvs);

            Log.i(TAG, "Imported custom driver into " + sourceDirWithSlash + ": name=" + name
                    + " ver=" + driverVersion + " lib=" + libraryName
                    + " layers=" + layerNamesCsv + " nramv=" + nramvLib);

            final String fExecDir = execDirWithSlash;
            final String fSourceDir = sourceDirWithSlash;
            final String fLib = libraryName;
            final String fName = name;
            final String fVer = driverVersion;
            final String fAuth = author;
            final String fDesc = description;
            final String fZip = zipName;
            final String fLayerNames = layerNamesCsv;
            final String fLayerLibs = layerLibsCsv;
            final String fLayerEnvs = layerEnvsStr;
            final String fNramv = nramvLib;

            // Only notify native UI state — NEVER auto-restart; user explicitly taps Apply & Restart.
            try {
                MC3DActivity.nativeOnCustomDriverImported(
                        true, fExecDir, fSourceDir, fLib, fName, fVer, fAuth, fDesc, fZip,
                        fLayerNames, fLayerLibs, fLayerEnvs, fNramv, "");
            } catch (Throwable t) {
                Log.e(TAG, "nativeOnCustomDriverImported failed", t);
            }

            final String fSlug = folderSlug;
            activity.runOnUiThread(() -> Toast.makeText(
                    activity,
                    "Saved to mc3dr/drivers/" + fSlug + " — tap Apply & Restart",
                    Toast.LENGTH_LONG).show());
        } catch (Throwable t) {
            Log.e(TAG, "Driver import failed", t);
            String msg = t.getMessage();
            if (msg == null || msg.trim().isEmpty()) msg = t.getClass().getSimpleName();
            notifyNativeError(activity, msg);
        } finally {
            deleteRecursive(stagingDir);
        }
    }

    private static void notifyNativeError(Activity activity, String msg) {
        try {
            MC3DActivity.nativeOnCustomDriverImported(
                    false, "", "", "", "", "", "", "", "", "", "", "", "", msg);
        } catch (Throwable ignored) {
        }
        activity.runOnUiThread(() -> Toast.makeText(
                activity, "Driver import failed: " + msg, Toast.LENGTH_LONG).show());
    }

    private static String sanitizeFolderSlug(String raw) {
        if (raw == null) return "";
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < raw.length() && sb.length() < 48; i++) {
            char c = raw.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
                sb.append(c);
            } else if (c == ' ') {
                sb.append('_');
            }
        }
        String res = sb.toString().replace("..", "_");
        while (res.startsWith(".")) res = res.substring(1);
        return res;
    }

    private static String joinCsv(Set<String> items) {
        StringBuilder sb = new StringBuilder();
        for (String s : items) {
            if (s == null || s.isEmpty()) continue;
            if (sb.length() > 0) sb.append(',');
            sb.append(s);
        }
        return sb.toString();
    }

    private static String joinEnvPairs(Map<String, String> env) {
        StringBuilder sb = new StringBuilder();
        for (Map.Entry<String, String> e : env.entrySet()) {
            if (sb.length() > 0) sb.append(';');
            sb.append(e.getKey()).append('=').append(e.getValue());
        }
        return sb.toString();
    }

    private static void extractZipSafely(Activity activity, Uri uri, File dstDir) throws IOException {
        String dstCanonical = dstDir.getCanonicalPath() + File.separator;
        long totalBytes = 0;
        int entryCount = 0;
        byte[] buf = new byte[32768];
        try (InputStream raw = activity.getContentResolver().openInputStream(uri)) {
            if (raw == null) throw new IOException("Unable to open selected .zip file");
            try (ZipInputStream zis = new ZipInputStream(new BufferedInputStream(raw, 65536))) {
                ZipEntry entry;
                while ((entry = zis.getNextEntry()) != null) {
                    String entryName = entry.getName();
                    if (entryName == null || entryName.isEmpty()) continue;
                    File outFile = new File(dstDir, entryName);
                    String outCanonical = outFile.getCanonicalPath();
                    if (!outCanonical.startsWith(dstCanonical)) {
                        throw new IOException("Unsafe path in .zip archive: " + entryName);
                    }
                    if (entry.isDirectory()) {
                        outFile.mkdirs();
                        continue;
                    }
                    File parent = outFile.getParentFile();
                    if (parent != null && !parent.exists()) parent.mkdirs();
                    try (FileOutputStream fos = new FileOutputStream(outFile)) {
                        int n;
                        while ((n = zis.read(buf)) > 0) {
                            totalBytes += n;
                            if (totalBytes > MAX_EXTRACT_BYTES) {
                                throw new IOException("Driver .zip exceeds 256 MB safety limit");
                            }
                            fos.write(buf, 0, n);
                        }
                    }
                    entryCount++;
                    zis.closeEntry();
                }
            }
        }
        if (entryCount == 0) {
            throw new IOException("Selected file is not a valid .zip archive");
        }
    }

    private static void validateElf64Aarch64(File soFile) throws IOException {
        byte[] hdr = new byte[20];
        try (FileInputStream fis = new FileInputStream(soFile)) {
            int read = fis.read(hdr);
            if (read < 20) throw new IOException("Driver .so is truncated or invalid: " + soFile.getName());
        }
        if (hdr[0] != 0x7F || hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F') {
            throw new IOException(soFile.getName() + " is not a valid ELF binary");
        }
        if (hdr[4] != 2) {
            throw new IOException(soFile.getName() + " is not 64-bit ELF (arm64-v8a required)");
        }
        int eMachine = (hdr[18] & 0xFF) | ((hdr[19] & 0xFF) << 8);
        if (eMachine != 183) {
            throw new IOException(soFile.getName() + " is not arm64-v8a (ELF machine=" + eMachine + ")");
        }
    }

    private static File findFileByName(File dir, String targetName) {
        File[] children = dir.listFiles();
        if (children == null) return null;
        for (File f : children) {
            if (f.isFile() && f.getName().equalsIgnoreCase(targetName)) return f;
        }
        for (File f : children) {
            if (f.isDirectory()) {
                File found = findFileByName(f, targetName);
                if (found != null) return found;
            }
        }
        return null;
    }

    private static void collectFilesByExt(File dir, String extLower, List<File> out) {
        File[] children = dir.listFiles();
        if (children == null) return;
        for (File f : children) {
            if (f.isFile() && f.getName().toLowerCase(Locale.ROOT).endsWith(extLower)) {
                out.add(f);
            } else if (f.isDirectory()) {
                collectFilesByExt(f, extLower, out);
            }
        }
    }

    private static void copyDirectoryContents(File srcDir, File dstDir, boolean markExec) throws IOException {
        File[] children = srcDir.listFiles();
        if (children == null) return;
        for (File f : children) {
            File target = new File(dstDir, f.getName());
            if (f.isDirectory()) {
                target.mkdirs();
                copyDirectoryContents(f, target, markExec);
            } else if (f.isFile()) {
                copyFile(f, target);
                if (markExec && f.getName().endsWith(".so")) {
                    target.setReadable(true, false);
                    target.setExecutable(true, false);
                }
            }
        }
    }

    private static void copyFile(File src, File dst) throws IOException {
        byte[] buf = new byte[32768];
        try (FileInputStream fis = new FileInputStream(src);
             FileOutputStream fos = new FileOutputStream(dst)) {
            int n;
            while ((n = fis.read(buf)) > 0) {
                fos.write(buf, 0, n);
            }
            fos.flush();
        }
    }

    private static String readUtf8File(File file) throws IOException {
        ByteArrayOutputStream baos = new ByteArrayOutputStream();
        byte[] buf = new byte[4096];
        try (FileInputStream fis = new FileInputStream(file)) {
            int n;
            while ((n = fis.read(buf)) > 0) baos.write(buf, 0, n);
        }
        return new String(baos.toByteArray(), StandardCharsets.UTF_8);
    }

    private static void deleteRecursive(File f) {
        if (f == null || !f.exists()) return;
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File c : children) deleteRecursive(c);
            }
        }
        f.delete();
    }

    private static String queryDisplayName(Activity activity, Uri uri) {
        try (Cursor c = activity.getContentResolver().query(
                uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                String n = c.getString(0);
                if (n != null && !n.trim().isEmpty()) return n.trim();
            }
        } catch (Throwable ignored) {
        }
        String last = uri.getLastPathSegment();
        return last != null ? last : "custom_driver.zip";
    }

    private static String stripZipExtension(String filename) {
        if (filename == null) return "";
        String s = filename.trim();
        if (s.toLowerCase(Locale.ROOT).endsWith(".zip")) {
            s = s.substring(0, s.length() - 4);
        }
        return s;
    }
}
