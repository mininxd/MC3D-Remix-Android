package io.github.mininxd.midnightclub3remixrecomp

import android.content.Context
import android.graphics.BitmapFactory
import android.os.Environment
import androidx.compose.runtime.Immutable
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import org.json.JSONObject
import java.io.File
import java.nio.charset.StandardCharsets

@Immutable
internal data class InstalledMod(
    val folder: String,
    val path: String,
    val name: String,
    val description: String,
    val author: String,
    val version: String,
    val entry: String,
    val loadOrder: Int,
    val enabled: Boolean,
    val hasScript: Boolean,
    val overrideCount: Int,
    val iconPath: String,
)

@Immutable
internal data class ModLibrarySnapshot(
    val modsDir: String = "/storage/emulated/0/mc3dr/mods",
    val mods: List<InstalledMod> = emptyList(),
)

internal object ModLibrary {
    fun resolveModsDir(context: Context): File {
        val ext = File(Environment.getExternalStorageDirectory(), "${MC3DActivity.SHARED}/mods")
        if ((ext.exists() || ext.mkdirs()) && ext.canRead()) return ext
        val sd = File("/sdcard/${MC3DActivity.SHARED}/mods")
        if ((sd.exists() || sd.mkdirs()) && sd.canRead()) return sd
        val own = context.getExternalFilesDir(null)
        if (own != null) return File(own, "mods").apply { mkdirs() }
        return File(context.filesDir, "mods").apply { mkdirs() }
    }

    fun scan(context: Context): ModLibrarySnapshot {
        val root = resolveModsDir(context)
        if (!root.exists()) root.mkdirs()

        val found = ArrayList<InstalledMod>()
        val folders = root.listFiles()?.filter { it.isDirectory && !it.name.startsWith(".") } ?: emptyList()

        for (dir in folders) {
            val manifest = File(dir, "metadata.json")
            if (!manifest.isFile || manifest.length() <= 0L || manifest.length() > 256 * 1024L) continue
            val obj = try {
                JSONObject(manifest.readText(StandardCharsets.UTF_8))
            } catch (_: Throwable) {
                continue
            }

            val rawEntry = obj.optString("entry", "main.lua").ifBlank { "main.lua" }
            val entry = if (!rawEntry.contains("..") && !rawEntry.startsWith("/") && !rawEntry.contains(":")) {
                rawEntry
            } else {
                "main.lua"
            }

            val icon = File(dir, "icon.png")
            val script = File(dir, entry)
            val disabled = File(dir, ".disabled")

            found.add(
                InstalledMod(
                    folder = dir.name,
                    path = dir.absolutePath,
                    name = obj.optString("mod_name", dir.name).ifBlank { dir.name },
                    description = obj.optString("description", ""),
                    author = obj.optString("author", "Unknown").ifBlank { "Unknown" },
                    version = obj.optString("version", "1.0.0").ifBlank { "1.0.0" },
                    entry = entry,
                    loadOrder = obj.optInt("load_order", 100),
                    enabled = !disabled.exists(),
                    hasScript = script.isFile,
                    overrideCount = countFiles(File(dir, "override")),
                    iconPath = if (icon.isFile) icon.absolutePath else "",
                ),
            )
        }

        found.sortWith(compareBy<InstalledMod> { it.loadOrder }.thenBy { it.name.lowercase() })
        return ModLibrarySnapshot(modsDir = root.absolutePath, mods = found)
    }

    fun setEnabled(modsDir: String, folder: String, enabled: Boolean): Boolean {
        if (!isSafeFolder(folder)) return false
        val dir = File(modsDir, folder)
        if (!dir.isDirectory) return false
        val marker = File(dir, ".disabled")
        return try {
            if (enabled) {
                if (marker.exists()) marker.delete() else true
            } else {
                marker.writeText("disabled\n", StandardCharsets.UTF_8)
                true
            }
        } catch (_: Throwable) {
            false
        }
    }

    fun setAllEnabled(snapshot: ModLibrarySnapshot, enabled: Boolean): Boolean {
        var changed = false
        for (mod in snapshot.mods) {
            if (mod.enabled != enabled && setEnabled(snapshot.modsDir, mod.folder, enabled)) {
                changed = true
            }
        }
        return changed
    }

    fun delete(modsDir: String, folder: String): Boolean {
        if (!isSafeFolder(folder)) return false
        val dir = File(modsDir, folder)
        return if (dir.isDirectory) dir.deleteRecursively() else false
    }

    fun decodeIcon(path: String): ImageBitmap? {
        if (path.isBlank()) return null
        return try {
            val file = File(path)
            if (!file.isFile || !file.canRead() || file.length() <= 0L) return null
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeFile(file.absolutePath, bounds)
            val maxDim = maxOf(bounds.outWidth, bounds.outHeight)
            if (maxDim <= 0) return null
            var sample = 1
            while (maxDim / sample > 192) sample *= 2
            val opts = BitmapFactory.Options().apply { inSampleSize = sample }
            BitmapFactory.decodeFile(file.absolutePath, opts)?.asImageBitmap()
        } catch (_: Throwable) {
            null
        }
    }

    private fun countFiles(dir: File): Int {
        if (!dir.isDirectory) return 0
        var total = 0
        dir.walkTopDown().forEach { if (it.isFile) total++ }
        return total
    }

    private fun isSafeFolder(name: String): Boolean {
        return name.isNotBlank() &&
            !name.contains("/") &&
            !name.contains("\\") &&
            name != "." &&
            name != ".."
    }
}
