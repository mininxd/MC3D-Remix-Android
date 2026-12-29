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

internal enum class SettingType {
    INT,
    BOOL,
    FOLDER,
}

@Immutable
internal data class SettingEntry(
    val key: String,
    val label: String,
    val type: SettingType = SettingType.INT,
    val value: Long = 0L,
    val min: Long = 0L,
    val max: Long = 999_999_999L,
    val currency: Boolean = false,
    val boolValue: Boolean = false,
    val stringValue: String = "",
    val description: String = "",
    val templates: Map<String, Long> = emptyMap(),
    val structured: Boolean = false,
)

@Immutable
internal data class SettingSavePayload(
    val intValues: Map<String, Long> = emptyMap(),
    val boolValues: Map<String, Boolean> = emptyMap(),
    val stringValues: Map<String, String> = emptyMap(),
)

@Immutable
internal data class ModCompatibility(
    val requiredSdk: String = "",
    val requiredApp: String = "",
    val sdkCompatible: Boolean = true,
    val appCompatible: Boolean = true,
) {
    val hasRequirements: Boolean get() = requiredSdk.isNotBlank() || requiredApp.isNotBlank()
    val isCompatible: Boolean get() = sdkCompatible && appCompatible

    fun summary(): String = when {
        !isCompatible -> buildList {
            if (!sdkCompatible) add("Requires SDK v$requiredSdk")
            if (!appCompatible) add("Requires App v$requiredApp")
        }.joinToString(" · ")
        hasRequirements -> buildList {
            if (requiredSdk.isNotBlank()) add("SDK v$requiredSdk")
            if (requiredApp.isNotBlank()) add("App v$requiredApp")
        }.joinToString(" · ") + " · Compatible"
        else -> "Compatible"
    }
}

@Immutable
internal data class InstalledMod(
    val folder: String,
    val path: String,
    val modId: String = "",
    val name: String,
    val description: String,
    val author: String,
    val version: String,
    val sdkVer: String = "",
    val appVer: String = "",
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
    val settingsEntries: List<SettingEntry> = emptyList(),
    val settingsButton: String = "",
    val settingsError: String?,
) {
    val compatibility: ModCompatibility get() = ModLibrary.checkCompatibility(sdkVer, appVer)
}

@Immutable
internal data class ModLibrarySnapshot(
    val modsDir: String = "/storage/emulated/0/mc3dr/mods",
    val mods: List<InstalledMod> = emptyList(),
)

internal object ModLibrary {
    private const val MAX_SETTING_VALUE = 999_999_999L
    private const val MAX_FOLDER_PATH_LEN = 512
    private const val MAX_SAVES_BYTES = 64 * 1024L
    private const val SAVES_FILE = "saves.dat"
    private val AUDIO_EXTENSIONS = setOf("mp3", "m4a", "aac", "ogg", "opus", "flac", "wav")

    private fun cleanVer(raw: String): String = raw.trim().removePrefix("v").removePrefix("V")

    private fun parseVerParts(raw: String, isSdk: Boolean): IntArray? {
        val clean = cleanVer(raw)
        if (clean.isEmpty()) return null
        val tokens = clean.split('.')
        if (tokens.size !in 2..3) return null
        val nums = IntArray(tokens.size)
        for (i in tokens.indices) {
            val n = tokens[i].toIntOrNull() ?: return null
            if (n < 0) return null
            nums[i] = n
        }
        // Support shorthand SDK notation such as "1.7" -> 0.1.17.
        if (isSdk && nums.size == 2 && nums[0] == 1 && nums[1] in 0..99) {
            return intArrayOf(0, 1, 10 + nums[1])
        }
        return intArrayOf(nums[0], nums[1], if (nums.size == 3) nums[2] else 0)
    }

    private fun compareParts(a: IntArray, b: IntArray): Int {
        for (i in 0..2) {
            val d = a[i].compareTo(b[i])
            if (d != 0) return d
        }
        return 0
    }

    fun hasUpdate(installed: String?, available: String?): Boolean {
        val local = parseVerParts(installed ?: return false, isSdk = false) ?: return false
        val remote = parseVerParts(available ?: return false, isSdk = false) ?: return false
        return compareParts(remote, local) > 0
    }

    fun checkCompatibility(requiredSdk: String, requiredApp: String): ModCompatibility {
        val reqSdkClean = cleanVer(requiredSdk)
        val reqAppClean = cleanVer(requiredApp)
        val curSdk = parseVerParts(BuildConfig.MOD_SDK_VERSION, isSdk = true)
        val reqSdk = parseVerParts(reqSdkClean, isSdk = true)
        val curApp = parseVerParts(BuildConfig.VERSION_NAME, isSdk = false)
        val reqApp = parseVerParts(reqAppClean, isSdk = false)
        val sdkOk = reqSdk == null || curSdk == null || compareParts(curSdk, reqSdk) >= 0
        val appOk = reqApp == null || curApp == null || compareParts(curApp, reqApp) >= 0
        return ModCompatibility(
            requiredSdk = reqSdkClean,
            requiredApp = reqAppClean,
            sdkCompatible = sdkOk,
            appCompatible = appOk,
        )
    }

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
                    sdkVer = obj.optString("sdk_ver", "").trim(),
                    appVer = obj.optString("app_ver", "").trim(),
                    category = obj.optString("category", "").trim().lowercase(),
                    subCategory = obj.optString("sub_category", "").trim().lowercase(),
                    entry = entry,
                    loadOrder = obj.optInt("load_order", 100),
                    enabled = !disabled.exists(),
                    hasScript = script.isFile,
                    overrideCount = countFiles(File(dir, "override")),
                    iconPath = if (icon.isFile) icon.absolutePath else "",
                    hasSettings = settings.present,
                    settingsValues = settings.entries.associate { it.key to it.value },
                    settingsEntries = settings.entries,
                    settingsButton = settings.button,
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

    fun writeSettings(modsDir: String, folder: String, payload: SettingSavePayload): String? {
        if (!isSafeFolder(folder)) return "Invalid mod folder."
        val dir = File(modsDir, folder)
        if (!dir.isDirectory) return "Mod folder was not found."
        val current = readSettings(dir)
        if (!current.present) return "This mod has no settings.json file."
        current.error?.let { return it }
        val currentEntries = current.entries.associateBy { it.key }
        val providedKeys = payload.intValues.keys + payload.boolValues.keys + payload.stringValues.keys
        if (providedKeys != currentEntries.keys) return "The settings changed. Close and reopen this editor."

        for (entry in current.entries) {
            when (entry.type) {
                SettingType.INT -> {
                    val value = payload.intValues[entry.key]
                        ?: return "Missing numeric value for ${entry.label}."
                    if (value < entry.min || value > entry.max) {
                        return "${entry.label} must be between ${entry.min} and ${entry.max}."
                    }
                }
                SettingType.BOOL -> {
                    if (!payload.boolValues.containsKey(entry.key)) {
                        return "Missing toggle value for ${entry.label}."
                    }
                }
                SettingType.FOLDER -> {
                    val path = payload.stringValues[entry.key]
                        ?: return "Missing folder path for ${entry.label}."
                    if (path.length > MAX_FOLDER_PATH_LEN || path.contains("..") || path.contains('\u0000')) {
                        return "${entry.label} path is invalid."
                    }
                }
            }
        }

        val contentBytes = try {
            val saved = JSONObject()
            for (entry in current.entries) {
                val updatedVal: Any = when (entry.type) {
                    SettingType.INT -> payload.intValues.getValue(entry.key)
                    SettingType.BOOL -> payload.boolValues.getValue(entry.key)
                    SettingType.FOLDER -> payload.stringValues.getValue(entry.key).trim()
                }
                saved.put(entry.key, updatedVal)
            }
            (saved.toString(2) + "\n").toByteArray(StandardCharsets.UTF_8)
        } catch (t: Throwable) {
            return t.message ?: "Could not encode saves.dat."
        }
        if (contentBytes.size > MAX_SAVES_BYTES) {
            return "saves.dat exceeds the 64 KiB limit."
        }

        val destination = File(dir, SAVES_FILE)
        val temporary = File(dir, ".$SAVES_FILE.tmp")
        return try {
            temporary.outputStream().use { stream ->
                stream.write(contentBytes)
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
            t.message ?: "Could not save saves.dat."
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

    fun countAudioFiles(folderPath: String): Int {
        if (folderPath.isBlank()) return 0
        return try {
            val dir = File(folderPath)
            if (!dir.isDirectory || !dir.canRead()) return 0
            dir.listFiles()?.count { file ->
                file.isFile && file.extension.lowercase() in AUDIO_EXTENSIONS
            } ?: 0
        } catch (_: Throwable) {
            0
        }
    }

    fun summarizeSingleSetting(entry: SettingEntry): String = when (entry.type) {
        SettingType.INT -> "Current: ${formatSettingValue(entry.value, entry.currency)}"
        SettingType.BOOL -> if (entry.boolValue) "Enabled" else "Disabled"
        SettingType.FOLDER -> {
            if (entry.stringValue.isBlank()) {
                "Tap to choose folder"
            } else {
                val dir = File(entry.stringValue)
                val folderName = dir.name.ifBlank { entry.stringValue }
                if (!dir.isDirectory) {
                    "$folderName · Not found"
                } else {
                    val count = countAudioFiles(entry.stringValue)
                    "$folderName · $count track${if (count == 1) "" else "s"}"
                }
            }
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
        val entries: List<SettingEntry> = emptyList(),
        val button: String = "",
        val error: String? = null,
    )

    private fun parseTemplatesMap(tplObj: JSONObject?, min: Long, max: Long): Map<String, Long> {
        val out = linkedMapOf<String, Long>()
        if (tplObj == null) return out
        val tkeys = tplObj.keys()
        var count = 0
        while (tkeys.hasNext() && count < 12) {
            val label = tkeys.next().trim()
            val rawVal = tplObj.opt(label)
            if (label.isNotEmpty() && label.length <= 32 && rawVal is Number) {
                val num = rawVal.toDouble()
                val lv = rawVal.toLong()
                if (num.isFinite() && num == lv.toDouble() && lv in min..max) {
                    out[label] = lv
                    count++
                }
            }
        }
        return out
    }

    private fun readSettings(dir: File): SettingsRead {
        val file = File(dir, "settings.json")
        if (!file.exists()) return SettingsRead(present = false)
        if (!file.isFile || file.length() <= 0L || file.length() > 64 * 1024L) {
            return SettingsRead(true, error = "settings.json is empty or larger than 64 KiB.")
        }
        return try {
            val json = JSONObject(file.readText(StandardCharsets.UTF_8))
            if (json.length() == 0) return SettingsRead(true, error = "settings.json has no editable settings.")
            if (json.length() > 32) return SettingsRead(true, error = "settings.json has more than 32 settings.")

            val entries = ArrayList<SettingEntry>()
            var button = ""
            val sharedTemplates = parseTemplatesMap(json.optJSONObject("templates"), 0L, MAX_SETTING_VALUE)
            val keys = json.keys()
            while (keys.hasNext()) {
                val key = keys.next()
                if (key == "button") {
                    val rawBtn = json.opt(key)
                    if (rawBtn is String) button = rawBtn.trim().take(48)
                    continue
                }
                if (key == "templates") continue
                if (!key.matches(Regex("[A-Za-z][A-Za-z0-9_]{0,39}"))) {
                    return SettingsRead(true, error = "Setting names must use letters, numbers, and underscores.")
                }
                val raw = json.get(key)
                if (raw is JSONObject) {
                    val name = raw.optString("name", "").trim().take(48)
                    val desc = raw.optString("description", "").trim().take(160)
                    val rawType = raw.optString("type", "").trim().lowercase()
                    val rawVal = raw.opt("value")

                    when {
                        rawType == "folder" -> {
                            val folderPath = when (rawVal) {
                                null, JSONObject.NULL -> ""
                                is String -> rawVal.trim().take(MAX_FOLDER_PATH_LEN)
                                else -> return SettingsRead(true, error = "Setting '$key' folder value must be a path string.")
                            }
                            if (folderPath.contains("..") || folderPath.contains('\u0000')) {
                                return SettingsRead(true, error = "Setting '$key' contains an unsafe folder path.")
                            }
                            entries.add(
                                SettingEntry(
                                    key = key,
                                    label = name.ifBlank { settingLabel(key) },
                                    type = SettingType.FOLDER,
                                    stringValue = folderPath,
                                    description = desc,
                                    structured = true,
                                ),
                            )
                        }
                        rawType == "bool" || rawType == "boolean" || (rawType.isEmpty() && rawVal is Boolean) -> {
                            if (rawVal !is Boolean) {
                                return SettingsRead(true, error = "Setting '$key' must contain a boolean 'value'.")
                            }
                            entries.add(
                                SettingEntry(
                                    key = key,
                                    label = name.ifBlank { settingLabel(key) },
                                    type = SettingType.BOOL,
                                    boolValue = rawVal,
                                    description = desc,
                                    structured = true,
                                ),
                            )
                        }
                        rawType == "" || rawType == "int" || rawType == "integer" -> {
                            if (rawVal !is Number) {
                                return SettingsRead(true, error = "Setting '$key' must contain a numeric 'value'.")
                            }
                            val number = rawVal.toDouble()
                            val value = rawVal.toLong()
                            val min = raw.optLong("min", 0L).coerceIn(0L, MAX_SETTING_VALUE)
                            val max = raw.optLong("max", MAX_SETTING_VALUE).coerceIn(min, MAX_SETTING_VALUE)
                            if (!number.isFinite() || number != value.toDouble() || value < min || value > max) {
                                return SettingsRead(true, error = "Setting '$key' value must be a whole number from $min to $max.")
                            }
                            val currency = raw.optString("format", "").trim().equals("currency", ignoreCase = true)
                            val ownTemplates = parseTemplatesMap(raw.optJSONObject("templates"), min, max)
                            entries.add(
                                SettingEntry(
                                    key = key,
                                    label = name.ifBlank { settingLabel(key) },
                                    type = SettingType.INT,
                                    value = value,
                                    min = min,
                                    max = max,
                                    currency = currency,
                                    description = desc,
                                    templates = if (ownTemplates.isNotEmpty()) ownTemplates else sharedTemplates.filterValues { it in min..max },
                                    structured = true,
                                ),
                            )
                        }
                        else -> return SettingsRead(true, error = "Unsupported setting type '$rawType' on '$key'.")
                    }
                } else if (raw is Boolean) {
                    entries.add(
                        SettingEntry(
                            key = key,
                            label = settingLabel(key),
                            type = SettingType.BOOL,
                            boolValue = raw,
                            structured = false,
                        ),
                    )
                } else if (raw is Number) {
                    val number = raw.toDouble()
                    val value = raw.toLong()
                    if (!number.isFinite() || number != value.toDouble() || value < 0L || value > MAX_SETTING_VALUE) {
                        return SettingsRead(true, error = "Settings must be whole numbers from 0 to 999999999.")
                    }
                    entries.add(
                        SettingEntry(
                            key = key,
                            label = settingLabel(key),
                            type = SettingType.INT,
                            value = value,
                            templates = sharedTemplates,
                            structured = false,
                        ),
                    )
                } else {
                    return SettingsRead(true, error = "Only integer, boolean, folder, or object settings can be edited.")
                }
            }
            if (entries.isEmpty()) {
                return SettingsRead(true, error = "settings.json has no editable settings.")
            }
            SettingsRead(true, overlaySavedOptions(entries, readSavedOptions(dir)), button)
        } catch (_: Throwable) {
            SettingsRead(true, error = "settings.json is not a valid JSON object.")
        }
    }

    private fun readSavedOptions(dir: File): JSONObject? {
        val file = File(dir, SAVES_FILE)
        if (!file.isFile || Files.isSymbolicLink(file.toPath())) return null
        if (file.length() <= 0L || file.length() > MAX_SAVES_BYTES) return null
        return try {
            JSONObject(file.readText(StandardCharsets.UTF_8))
        } catch (_: Throwable) {
            null
        }
    }

    private fun overlaySavedOptions(entries: List<SettingEntry>, saved: JSONObject?): List<SettingEntry> {
        if (saved == null || saved.length() == 0) return entries
        return entries.map { entry ->
            if (!saved.has(entry.key) || saved.isNull(entry.key)) return@map entry
            val raw = saved.opt(entry.key) ?: return@map entry
            when (entry.type) {
                SettingType.INT -> {
                    if (raw !is Number) return@map entry
                    val number = raw.toDouble()
                    val value = raw.toLong()
                    if (!number.isFinite() || number != value.toDouble() || value !in entry.min..entry.max) {
                        entry
                    } else {
                        entry.copy(value = value)
                    }
                }
                SettingType.BOOL -> if (raw is Boolean) entry.copy(boolValue = raw) else entry
                SettingType.FOLDER -> {
                    if (raw !is String) return@map entry
                    val trimmed = raw.trim()
                    if (trimmed.length > MAX_FOLDER_PATH_LEN || trimmed.contains("..") || trimmed.contains('\u0000')) {
                        entry
                    } else {
                        entry.copy(stringValue = trimmed)
                    }
                }
            }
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
