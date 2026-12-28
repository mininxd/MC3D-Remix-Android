package io.github.mininxd.midnightclub3remixrecomp

import android.content.Context
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import java.io.File
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.Executors

@Immutable
internal sealed interface LibraryDownloadState {
    data class Downloading(
        val progress: Float,
        val bytesDone: Long,
        val bytesTotal: Long,
        val currentFile: String,
    ) : LibraryDownloadState

    data object Installing : LibraryDownloadState
    data class Failed(val message: String) : LibraryDownloadState
}

@Immutable
internal data class LibraryNotice(
    val id: Long,
    val message: String,
    val showLaunch: Boolean = false,
)

// Process-scoped download manager so switching tabs or scrolling never interrupts active installs.
internal object LibraryDownloadManager {
    private val mainHandler = Handler(Looper.getMainLooper())
    private val executor = Executors.newFixedThreadPool(2)
    private val activeClients = ConcurrentHashMap<String, S3GameDownloader>()
    private var nextNoticeId = 1L

    val states = mutableStateMapOf<String, LibraryDownloadState>()
    val notice = mutableStateOf<LibraryNotice?>(null)

    fun start(
        context: Context,
        mod: S3GameDownloader.RemoteMod,
        manifest: S3GameDownloader.ModManifest?,
        existingFolder: String?,
        onInstalled: (String) -> Unit,
    ) {
        val key = mod.folder
        val current = states[key]
        if (current is LibraryDownloadState.Downloading || current is LibraryDownloadState.Installing) {
            return
        }
        val appContext = context.applicationContext
        val client = S3GameDownloader()
        activeClients[key] = client
        states[key] = LibraryDownloadState.Downloading(0f, 0L, mod.totalSize, "")

        val displayName = manifest?.name?.ifBlank { mod.folder } ?: mod.folder
        val targetFolder = existingFolder?.takeIf { it.isNotBlank() } ?: ModInstaller.sanitizeFolderName(mod.folder)

        executor.execute {
            val cache = LibraryCache(appContext)
            var staging: File? = null
            try {
                if (targetFolder.isEmpty()) {
                    throw IllegalStateException("Invalid mod folder name.")
                }
                val modsRoot = ModLibrary.resolveModsDir(appContext)
                if (!modsRoot.isDirectory && !modsRoot.mkdirs()) {
                    throw IllegalStateException("Cannot access mods folder.")
                }
                val tmp = File(modsRoot, ".tmp_install_${UUID.randomUUID()}")
                staging = tmp
                val destRoot = File(tmp, targetFolder)
                if (!destRoot.mkdirs()) {
                    throw IllegalStateException("Cannot create temporary staging folder.")
                }

                val existingDir = File(modsRoot, targetFolder)
                val replacing = existingDir.exists()
                val existingEtags = if (replacing) cache.loadInstalledEtags(targetFolder) else emptyMap()
                val newEtags = client.downloadRemoteMod(
                    mod,
                    destRoot,
                    existingEtags,
                    if (replacing) existingDir else null,
                ) { done, total, currentFile ->
                    val frac = if (total > 0L) (done.toFloat() / total.toFloat()).coerceIn(0f, 1f) else 0f
                    mainHandler.post {
                        if (activeClients[key] === client) {
                            states[key] = LibraryDownloadState.Downloading(frac, done, total, currentFile)
                        }
                    }
                }

                if (activeClients[key] !== client) return@execute
                mainHandler.post {
                    if (activeClients[key] === client) {
                        states[key] = LibraryDownloadState.Installing
                    }
                }

                ModInstaller.installPreparedDirectory(tmp, destRoot, targetFolder, replacing)
                cache.saveInstalledEtags(targetFolder, newEtags)

                val message = if (replacing) {
                    "Updated \"$displayName\""
                } else {
                    "Installed \"$displayName\""
                }
                mainHandler.post {
                    if (activeClients[key] === client) {
                        activeClients.remove(key)
                        states.remove(key)
                    }
                    notice.value = LibraryNotice(id = nextNoticeId++, message = message, showLaunch = true)
                    onInstalled(message)
                }
            } catch (e: Exception) {
                val cancelled = e.message == "Cancelled" || activeClients[key] !== client
                mainHandler.post {
                    if (activeClients[key] === client) {
                        activeClients.remove(key)
                    }
                    if (cancelled) {
                        states.remove(key)
                    } else {
                        val msg = e.message?.take(160)?.ifBlank { null } ?: "Download failed. Try again."
                        states[key] = LibraryDownloadState.Failed(msg)
                    }
                }
            } finally {
                client.cancel()
                staging?.let { ModInstaller.deleteRecursive(it) }
            }
        }
    }

    fun cancel(folder: String) {
        activeClients.remove(folder)?.cancel()
        states.remove(folder)
    }

    fun dismissNotice(id: Long) {
        if (notice.value?.id == id) {
            notice.value = null
        }
    }
}
