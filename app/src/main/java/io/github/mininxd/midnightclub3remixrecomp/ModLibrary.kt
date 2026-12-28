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
import java.nio.file.Files
import java.nio.file.StandardCopyOption

@Immutable
internal data class SettingFieldSchema(
    val label: String = "",
    val description: String = "",
    val min: Long = 0L,
    val max: Long = 999_999_999L,
    val currency: Boolean = false,
    val presets: List<Long> = emptyList(),
)

@Immutable
internal data class InstalledMod(
    val folder: String,
    val path: String,
    val modId: String = "",
    val name: String,
    val description: String,
    val author: String,
    val version: String,
    val category: String = "",
    val subCategory: String = "",
    val entry: String,
    val loadOrder: Int,
    val enabled: Boolean,
    val hasScript: Boolean,
    val overrideCount: Int,
    val iconPath: String,
    val hasSettings: Boolean,
    val settingsValues: Map<String, Long>,
    val settingsSchema: Map<String, SettingFieldSchema> = emptyMap(),
    val settingsError: String?,
)

@Immutable
internal data class ModLibrarySnapshot(
    val modsDir: String = "/storage/emulated/0/mc3dr/mods",
    val mods: List<InstalledMod> = emptyList(),
)

internal object ModLibrary {
    private const val MAX_SETTING_VALUE = 999_999_999L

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
            val settings = readSettings(dir)

            found.add(
                InstalledMod(
                    folder = dir.name,
                    path = dir.absolutePath,
                    modId = obj.optString("mod_id", "").trim(),
                    name = obj.optString("mod_name", dir.name).ifBlank { dir.name },
                    description = obj.optString("description", ""),
                    author = obj.optString("author", "Unknown").ifBlank { "Unknown" },
                    version = obj.optString("version", "1.0.0").ifBlank { "1.0.0" },
                    category = obj.optString("category", "").trim().lowercase(),
                    subCategory = obj.optString("sub_category", "").trim().lowercase(),
                    entry = entry,
                    loadOrder = obj.optInt("load_order", 100),
                    enabled = !disabled.exists(),
                    hasScript = script.isFile,
                    overrideCount = countFiles(File(dir, "override")),
                    iconPath = if (icon.isFile) icon.absolutePath else "",
                    hasSettings = settings.present,
                    settingsValues = settings.values,
                    settingsSchema = settings.schema,
                    settingsError = settings.error,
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

    fun writeSettings(modsDir: String, folder: String, values: Map<String, Long>): String? {
        if (!isSafeFolder(folder)) return "Invalid mod folder."
        val dir = File(modsDir, folder)
        if (!dir.isDirectory) return "Mod folder was not found."
        val current = readSettings(dir)
        if (!current.present) return "This mod has no settings.json file."
        current.error?.let { return it }
        if (values.keys != current.values.keys) return "The settings changed. Close and reopen this editor."
        for ((key, value) in values) {
            val schema = current.schema[key]
            val min = schema?.min ?: 0L
            val max = schema?.max ?: MAX_SETTING_VALUE
            if (value < min || value > max) {
                val label = schema?.label?.ifBlank { key } ?: key
                return "$label must be between $min and $max."
            }
        }

        val content = try {
            JSONObject().apply {
                for (key in current.values.keys.sorted()) put(key, values.getValue(key))
            }.toString(2) + "\n"
        } catch (t: Throwable) {
            return t.message ?: "Could not encode settings.json."
        }

        val destination = File(dir, "settings.json")
        val temporary = File(dir, ".settings.json.tmp")
        return try {
            temporary.outputStream().use { stream ->
                stream.write(content.toByteArray(StandardCharsets.UTF_8))
                stream.fd.sync()
            }
            try {
                Files.move(
                    temporary.toPath(),
                    destination.toPath(),
                    StandardCopyOption.REPLACE_EXISTING,
                    StandardCopyOption.ATOMIC_MOVE,
                )
            } catch (_: java.nio.file.AtomicMoveNotSupportedException) {
                Files.move(temporary.toPath(), destination.toPath(), StandardCopyOption.REPLACE_EXISTING)
            }
            null
        } catch (t: Throwable) {
            temporary.delete()
            t.message ?: "Could not save settings.json."
        }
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

    private data class SettingsRead(
        val present: Boolean,
        val values: Map<String, Long> = emptyMap(),
        val schema: Map<String, SettingFieldSchema> = emptyMap(),
        val error: String? = null,
    )

    private fun readSettingsSchema(dir: File): Map<String, SettingFieldSchema> {
        val schemaFile = File(dir, "settings.schema.json")
        if (!schemaFile.isFile || schemaFile.length() <= 0L || schemaFile.length() > 64 * 1024L) {
            return emptyMap()
        }
        return try {
            val root = JSONObject(schemaFile.readText(StandardCharsets.UTF_8))
            val out = linkedMapOf<String, SettingFieldSchema>()
            val keys = root.keys()
            while (keys.hasNext()) {
                val key = keys.next()
                val obj = root.optJSONObject(key) ?: continue
                val min = obj.optLong("min", 0L).coerceIn(0L, MAX_SETTING_VALUE)
                val max = obj.optLong("max", MAX_SETTING_VALUE).coerceIn(min, MAX_SETTING_VALUE)
                val presetsArr = obj.optJSONArray("presets")
                val presets = ArrayList<Long>()
                if (presetsArr != null) {
                    for (i in 0 until minOf(presetsArr.length(), 8)) {
                        val pv = presetsArr.optLong(i, -1L)
                        if (pv in min..max) presets.add(pv)
                    }
                }
                val fmt = obj.optString("format", "").trim().lowercase()
                out[key] = SettingFieldSchema(
                    label = obj.optString("label", "").trim(),
                    description = obj.optString("description", "").trim(),
                    min = min,
                    max = max,
                    currency = fmt == "currency",
                    presets = presets,
                )
            }
            out
        } catch (_: Throwable) {
            emptyMap()
        }
    }

    private fun readSettings(dir: File): SettingsRead {
        val file = File(dir, "settings.json")
        if (!file.exists()) return SettingsRead(present = false)
        if (!file.isFile || file.length() <= 0L || file.length() > 64 * 1024L) {
            return SettingsRead(true, error = "settings.json is empty or larger than 64 KiB.")
        }
        val schema = readSettingsSchema(dir)
        return try {
            val json = JSONObject(file.readText(StandardCharsets.UTF_8))
            if (json.length() == 0) return SettingsRead(true, error = "settings.json has no numeric settings.")
            if (json.length() > 32) return SettingsRead(true, error = "settings.json has more than 32 settings.")

            val values = linkedMapOf<String, Long>()
            val keys = json.keys()
            while (keys.hasNext()) {
                val key = keys.next()
                if (!key.matches(Regex("[A-Za-z][A-Za-z0-9_]{0,39}"))) {
                    return SettingsRead(true, error = "Setting names must use letters, numbers, and underscores.")
                }
                val raw = json.get(key)
                if (raw !is Number) return SettingsRead(true, error = "Only integer settings can be edited.")
                val number = raw.toDouble()
                val value = raw.toLong()
                if (!number.isFinite() || number != value.toDouble() || value < 0L || value > MAX_SETTING_VALUE) {
                    return SettingsRead(true, error = "Settings must be whole numbers from 0 to 999999999.")
                }
                values[key] = value
            }
            SettingsRead(true, values, schema)
        } catch (_: Throwable) {
            SettingsRead(true, error = "settings.json is not a valid JSON object.")
        }
    }

    private fun isSafeFolder(name: String): Boolean {
        return name.isNotBlank() &&
            !name.contains("/") &&
            !name.contains("\\") &&
            name != "." &&
            name != ".."
    }
}
