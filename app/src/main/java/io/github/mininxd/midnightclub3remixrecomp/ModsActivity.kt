package io.github.mininxd.midnightclub3remixrecomp

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.DocumentsContract
import android.provider.Settings
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.mutableStateOf
import java.io.File
import java.util.concurrent.Executors

// Standalone "MC3DR Mods" launcher app (same APK, separate icon & taskAffinity).
class ModsActivity : ComponentActivity() {

    private val library = mutableStateOf(ModLibrarySnapshot())
    private val hasStorage = mutableStateOf(true)
    private val isImporting = mutableStateOf(false)
    private val pendingChanges = mutableStateOf(false)
    private val ioExecutor = Executors.newSingleThreadExecutor()
    private var pendingFolderCallback: ((String) -> Unit)? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            ModsAppearanceProvider { appearance, _ ->
                val zipPicker = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocument(),
                ) { uri: Uri? ->
                    if (uri == null) {
                        isImporting.value = false
                        return@rememberLauncherForActivityResult
                    }
                    isImporting.value = true
                    ModInstaller.importFromUri(this, uri) { ok, _ ->
                        isImporting.value = false
                        if (ok) pendingChanges.value = true
                        refresh()
                    }
                }
                val folderPicker = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocumentTree(),
                ) { uri: Uri? ->
                    val callback = pendingFolderCallback
                    pendingFolderCallback = null
                    if (uri == null || callback == null) return@rememberLauncherForActivityResult
                    val resolved = resolveTreeUriPath(uri)
                    if (resolved == null) {
                        Toast.makeText(
                            this,
                            "Select a local device or SD card folder (not a virtual drive).",
                            Toast.LENGTH_LONG,
                        ).show()
                        return@rememberLauncherForActivityResult
                    }
                    callback(resolved)
                }

                ModsMiuixScreen(
                    uiStyle = appearance.uiStyle,
                    snapshot = library.value,
                    hasStorage = hasStorage.value,
                    isImporting = isImporting.value,
                    pendingChanges = pendingChanges.value,
                    onGrantStorage = { openStorageSettings() },
                    onOptions = { startActivity(Intent(this, ModsOptionsActivity::class.java)) },
                    onInstalled = {
                        pendingChanges.value = true
                        refresh()
                    },
                    onImportZip = {
                        try {
                            zipPicker.launch(
                                arrayOf(
                                    "application/zip",
                                    "application/x-zip-compressed",
                                    "application/octet-stream",
                                    "*/*",
                                ),
                            )
                        } catch (t: Throwable) {
                            isImporting.value = false
                            Toast.makeText(
                                this,
                                "Could not open file picker: ${t.message}",
                                Toast.LENGTH_LONG,
                            ).show()
                        }
                    },
                    onRefresh = { refresh() },
                    onToggleMod = { folder, on ->
                        val modsDir = library.value.modsDir
                        ioExecutor.execute {
                            val changed = ModLibrary.setEnabled(modsDir, folder, on)
                            runOnUiThread {
                                if (changed) pendingChanges.value = true
                                refresh()
                            }
                        }
                    },
                    onSaveSettings = { folder, payload, complete ->
                        val modsDir = library.value.modsDir
                        ioExecutor.execute {
                            val error = ModLibrary.writeSettings(modsDir, folder, payload)
                            runOnUiThread {
                                if (error == null) {
                                    pendingChanges.value = true
                                    Toast.makeText(this, "Settings saved.", Toast.LENGTH_SHORT).show()
                                    refresh()
                                }
                                complete(error)
                            }
                        }
                    },
                    onPickFolder = { callback ->
                        pendingFolderCallback = callback
                        try {
                            folderPicker.launch(null)
                        } catch (t: Throwable) {
                            pendingFolderCallback = null
                            Toast.makeText(
                                this,
                                "Could not open folder picker: ${t.message}",
                                Toast.LENGTH_LONG,
                            ).show()
                        }
                    },
                    onDeleteMod = { mod ->
                        val modsDir = library.value.modsDir
                        ioExecutor.execute {
                            val ok = ModLibrary.delete(modsDir, mod.folder)
                            runOnUiThread {
                                Toast.makeText(
                                    this,
                                    if (ok) "Removed \"${mod.name}\"." else "Failed to remove \"${mod.name}\".",
                                    Toast.LENGTH_SHORT,
                                ).show()
                                if (ok) pendingChanges.value = true
                                refresh()
                            }
                        }
                    },
                    onLaunchGame = {
                        pendingChanges.value = false
                        startActivity(
                            Intent(this, MC3DActivity::class.java).apply {
                                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
                            },
                        )
                    },
                )
            }
        }
    }

    override fun onResume() {
        super.onResume()
        refresh()
    }

    override fun onDestroy() {
        ioExecutor.shutdown()
        super.onDestroy()
    }

    private fun resolveTreeUriPath(uri: Uri): String? {
        return try {
            val docId = DocumentsContract.getTreeDocumentId(uri) ?: return null
            val parts = docId.split(":", limit = 2)
            val volume = parts[0]
            val rel = parts.getOrElse(1) { "" }.trimStart('/')
            val base = when {
                volume.equals("primary", ignoreCase = true) ->
                    Environment.getExternalStorageDirectory().absolutePath.trimEnd('/')
                volume.equals("home", ignoreCase = true) ->
                    Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS).absolutePath.trimEnd('/')
                volume.isNotBlank() && !volume.contains('/') && !volume.contains("..") ->
                    "/storage/$volume"
                else -> return null
            }
            val resolved = if (rel.isEmpty()) base else "$base/$rel"
            resolved.takeIf { File(it).isDirectory }
        } catch (_: Throwable) {
            null
        }
    }

    private fun checkStorage(): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Environment.isExternalStorageManager()
        } else {
            checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
        }
    }

    private fun openStorageSettings() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                startActivity(
                    Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION).apply {
                        data = Uri.parse("package:$packageName")
                    },
                )
                return
            } catch (_: Throwable) {
            }
            try {
                startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
            } catch (_: Throwable) {
            }
        } else {
            requestPermissions(
                arrayOf(
                    Manifest.permission.READ_EXTERNAL_STORAGE,
                    Manifest.permission.WRITE_EXTERNAL_STORAGE,
                ),
                0x7103,
            )
        }
    }

    private fun refresh() {
        if (ioExecutor.isShutdown) return
        val storageOk = checkStorage()
        hasStorage.value = storageOk
        ioExecutor.execute {
            val scanned = ModLibrary.scan(this)
            runOnUiThread {
                library.value = scanned
            }
        }
    }
}
