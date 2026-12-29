package io.github.mininxd.midnightclub3remixrecomp;

import android.Manifest;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.hardware.input.InputManager;
import android.media.AudioAttributes;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.provider.Settings;
import android.text.InputFilter;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import android.util.Log;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLControllerManager;

// SDL's activity running libmain.so. The game goes in the mc3dr folder on the phone's storage
// (/storage/emulated/0/Black) or at the top of an SD card. Reading it needs all files access, a special access Android grants on a settings page
// of its own, never among the app's ordinary permissions. This asks for it and says where the game goes, each time
// the app comes back without them; the game itself waits and starts as soon as it finds the files.
// At launch it also asks GitHub for a newer release (UpdateChecker) and tells of it once nothing else is asked.
public class MC3DActivity extends SDLActivity {
    static final String SHARED = "mc3dr";

    private AlertDialog dialog;  // the one up, at most one at a time
    private boolean notNow;      // the player turned the access down this run
    private boolean resumed;
    private UpdateChecker.Release update;  // a newer release not shown yet
    private final GameImporter importer = new GameImporter(this);
    private final S3GameDownloader s3Downloader = new S3GameDownloader();
    private final S3GameDownloader silentDownloader = new S3GameDownloader();
    private boolean importing;  // the file picker, extraction, or data download is up
    private boolean checking;   // a check asked from the menu is under way
    private View s3StartupOverlay;
    private final OnlineClient onlineClient = new OnlineClient();
    private AudioManager audioManager;
    private AudioFocusRequest audioFocusRequest;
    private AudioDeviceCallback audioDeviceCallback;
    private Handler audioHandler;
    private volatile boolean audioRouteCallbackReady;

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    public static native void nativeRecordCrash(String category, String details);
    public static native void nativeOnOnlineFieldEdited(int field, String value);
    public static native void nativeOnVerifyProgress(
            int state, int checkedFiles, int totalFiles, int missingFiles, int repairedFiles,
            long bytesDone, long bytesTotal, float speedMBps, boolean configured,
            String currentFile, String message);
    private static native void nativeSetAudioPaused(boolean paused);
    private static native void nativeOnAudioRouteChanged();
    private static native void nativeOnTrimMemory(int level);
    public static native void nativeSetDriverPaths(String filesDir, String cacheDir, String nativeLibDir);
    public static native void nativeOnCustomDriverImported(
            boolean ok, String driverDir, String sourceDir, String libraryName,
            String driverName, String driverVersion, String driverAuthor,
            String description, String zipName,
            String layerNames, String layerLibs, String layerEnvs, String nramvLib,
            String errorMsg);
    public static native String nativeGetDriverStatusJson();
    public static native void nativeSetPendingUseCustom(boolean useCustom);
    public static native void nativeClearCustomDriver();
    public static native boolean nativeSavePendingDriverConfig();
    public static native void nativeOnAdvancedOptionsClosed();
    public static native String nativeGetModsJson();
    public static native boolean nativeSetModEnabled(String folder, boolean enabled);
    public static native void nativeReloadMods();
    public static native void nativeMarkModsPendingRestart();

    private static void recordJavaCrash(Thread thread, Throwable throwable) {
        StringBuilder sb = new StringBuilder();
        sb.append("Uncaught Java Exception on thread: ").append(thread.getName())
          .append(" (id=").append(thread.getId()).append(")\n\n");
        sb.append("Exception: ").append(throwable.toString()).append("\n\n");
        sb.append("Stack Trace:\n");
        StringWriter sw = new StringWriter();
        PrintWriter pw = new PrintWriter(sw);
        throwable.printStackTrace(pw);
        sb.append(sw.toString());

        String details = sb.toString();
        Log.e("MC3DR_Crash", details);

        // 1. Pass to native crash reporter so it captures with in-memory execution logs
        try {
            nativeRecordCrash("Java Uncaught Exception", details);
        } catch (Throwable t) {
            Log.e("MC3DR_Crash", "Failed to forward crash to native logger: " + t);
        }

        // 2. Persist directly to external storage in case native code cannot be reached
        String[] paths = new String[] {
            "/storage/emulated/0/mc3dr/crash_log.txt",
            "/sdcard/mc3dr/crash_log.txt"
        };
        for (String p : paths) {
            try {
                File f = new File(p);
                File dir = f.getParentFile();
                if (dir != null && !dir.exists()) dir.mkdirs();
                try (FileOutputStream fos = new FileOutputStream(f)) {
                    fos.write(details.getBytes(StandardCharsets.UTF_8));
                    fos.flush();
                    fos.getFD().sync();
                }
            } catch (Throwable ignored) {
            }
        }
    }

    @Override
    public void setRequestedOrientation(int requestedOrientation) {
        // Always honor sensorLandscape so both normal & flipped landscape work via accelerometer
        // (SDL3's setOrientationBis otherwise locks non-resizable fullscreen windows to reverseLandscape).
        super.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (!mBrokenLibraries) {
            try {
                String filesDir = getFilesDir() != null ? getFilesDir().getAbsolutePath() : "";
                String cacheDir = getCacheDir() != null ? getCacheDir().getAbsolutePath() : "";
                String nativeLibDir = getApplicationInfo() != null && getApplicationInfo().nativeLibraryDir != null
                        ? getApplicationInfo().nativeLibraryDir : "";
                nativeSetDriverPaths(filesDir, cacheDir, nativeLibDir);
            } catch (Throwable t) {
                Log.w("MC3DR_Driver", "nativeSetDriverPaths failed: " + t);
            }
        }
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        setVolumeControlStream(AudioManager.STREAM_MUSIC);
        setupAudioRoutingAndFocus();
        if (!mBrokenLibraries) getSystemService(InputManager.class).registerInputDeviceListener(padListener, null);

        final Thread.UncaughtExceptionHandler defaultHandler = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, throwable) -> {
            try {
                recordJavaCrash(thread, throwable);
            } catch (Throwable ignored) {
            }
            if (defaultHandler != null) {
                defaultHandler.uncaughtException(thread, throwable);
            }
        });

        try {
            for (View v : new View[] {mSurface, mLayout})
                if (v != null) v.setOnCapturedPointerListener(MC3DActivity::onCapturedPointer);
        } catch (Throwable ignored) {
        }
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN
                | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
        hideSoftKeyboard();
        File own = getExternalFilesDir(null);
        if (own != null) new File(own, "assets").mkdirs();
        // every launch unless turned off: a newer release is shown once nothing else is asked
        if (UpdateChecker.startupCheck(this)) {
            UpdateChecker.check(this, false, (r, failed) -> {
                if (r == null) return;
                update = r;
                tellOfUpdate();
            });
        }
    }

    // STARTUP UPDATE CHECK in the options menu, from the game's thread
    public boolean isStartupCheckEnabled() {
        return UpdateChecker.startupCheck(this);
    }

    public void setStartupCheckEnabled(boolean on) {
        UpdateChecker.setStartupCheck(this, on);
    }

    // Opens the standalone "mc3dr mods" launcher activity if invoked via JNI
    public void openAdvancedOptions() {
        runOnUiThread(() -> {
            try {
                if (!mBrokenLibraries) {
                    try {
                        nativeLooseRelease();
                        nativeOnAdvancedOptionsClosed();
                    } catch (Throwable ignored) {
                    }
                }
                Intent intent = new Intent(this, ModsActivity.class);
                intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                startActivity(intent);
            } catch (Throwable t) {
                Log.w("MC3DR_Mods", "Failed to open ModsActivity: " + t);
            }
        });
    }

    // Called via JNI from a mod's Main Menu button (e.g. "Hello World")
    public void showModDialog(String title, String message) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            try {
                if (!mBrokenLibraries) {
                    try {
                        nativeLooseRelease();
                    } catch (Throwable ignored) {
                    }
                }
                new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                        .setTitle(title != null && !title.isEmpty() ? title : "Mod")
                        .setMessage(message != null ? message : "")
                        .setPositiveButton("OK", null)
                        .show();
            } catch (Throwable t) {
                Log.w("MC3DR_Mods", "showModDialog failed: " + t);
            }
        });
    }

    // Called via JNI from a Lua mod calling mc3.ui.toast(message)
    public void showModToast(String message) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            try {
                Toast.makeText(this, message != null ? message : "", Toast.LENGTH_SHORT).show();
            } catch (Throwable t) {
                Log.w("MC3DR_Mods", "showModToast failed: " + t);
            }
        });
    }

    // Called by AdvancedOptionsOverlay when dismissed so SDL surface reclaims focus cleanly
    // and no controller/virtual button stays latched.
    public void onAdvancedOptionsOverlayDismissed() {
        if (!mBrokenLibraries) {
            try {
                nativeLooseRelease();
            } catch (Throwable ignored) {
            }
            try {
                nativeOnAdvancedOptionsClosed();
            } catch (Throwable ignored) {
            }
        }
        if (mSurface != null) {
            mSurface.setFocusableInTouchMode(true);
            mSurface.requestFocus();
        }
    }

    // Called by MC3DActivity if driver zip import is triggered via JNI
    public void pickCustomDriverZip() {
        runOnUiThread(() -> importing = CustomDriverManager.pickDriverZip(this));
    }

    // Called if mod zip import is triggered directly from MC3DActivity
    public void pickModZip() {
        runOnUiThread(() -> importing = ModInstaller.pickModZip(this, null));
    }

    public static void triggerAppRestart(android.app.Activity activity) {
        activity.runOnUiThread(() -> {
            Intent launch = activity.getPackageManager().getLaunchIntentForPackage(activity.getPackageName());
            if (launch != null) {
                launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
            }
            Intent restart = new Intent(activity, RestartActivity.class);
            restart.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            restart.putExtra(RestartActivity.EXTRA_PARENT_PID, android.os.Process.myPid());
            restart.putExtra(RestartActivity.EXTRA_NEXT_INTENT, launch);
            activity.startActivity(restart);
            activity.finishAffinity();
        });
    }

    // Called via JNI ("Apply & Restart" button)
    public void restartAppForDriver() {
        triggerAppRestart(this);
    }

    // A controller some phones' game services pass on as a virtual device (MIUI's took a DualShock 4 on a Redmi Note
    // 8 Pro): SDL sees no controller in it and drops its input. Its buttons and sticks go to the game as port 0's
    // here (native/input.cpp); a controller SDL has goes its own way as before.
    private static native long nativePadIdentity(int vendor, int product, String descriptor);
    private static native boolean nativeLooseKey(int device, long identity, int code, boolean down, boolean repeat);
    private static native boolean nativeLooseAxes(int device, long identity, float lx, float ly, float rx, float ry,
                                                  float lt, float rt, float hx, float hy);
    private static native void nativeLooseRemove(int device);
    private static native void nativeLooseRelease();

    private final android.util.SparseLongArray padIdentities = new android.util.SparseLongArray();
    private final InputManager.InputDeviceListener padListener = new InputManager.InputDeviceListener() {
        public void onInputDeviceAdded(int id) { padIdentities.delete(id); }
        public void onInputDeviceChanged(int id) { padIdentities.delete(id); }
        public void onInputDeviceRemoved(int id) {
            padIdentities.delete(id);
            nativeLooseRemove(id);
        }
    };

    private long padIdentity(int id) {
        long identity = padIdentities.get(id);
        if (identity != 0 || id < 0) return identity;
        InputDevice device = InputDevice.getDevice(id);
        if (device == null) return 0;
        String descriptor = device.getDescriptor();
        if (descriptor == null || descriptor.isEmpty()) descriptor = device.getName();
        identity = nativePadIdentity(device.getVendorId(), device.getProductId(), descriptor);
        padIdentities.put(id, identity);
        return identity;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int code = e.getKeyCode();
        boolean button = KeyEvent.isGamepadButton(code);
        boolean dpad = code >= KeyEvent.KEYCODE_DPAD_UP && code <= KeyEvent.KEYCODE_DPAD_RIGHT;
        boolean up = e.getAction() == KeyEvent.ACTION_UP;
        if (!mBrokenLibraries && (up || ((button || dpad) && e.getAction() == KeyEvent.ACTION_DOWN))) {
            int id = e.getDeviceId();
            boolean sdl = SDLControllerManager.isDeviceSDLJoystick(id);
            boolean focused = mSurface != null && mSurface.hasFocus();
            if ((button || dpad) && (up || (focused && (button || sdl
                    || e.isFromSource(InputDevice.SOURCE_GAMEPAD) || e.isFromSource(InputDevice.SOURCE_DPAD))))
                    && nativeLooseKey(id, padIdentity(id), code, !up, e.getRepeatCount() != 0)) return true;
            if (up && sdl && mSurface != null && !focused) {
                SDLControllerManager.onNativePadUp(id, code, e.getScanCode());
            }
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (!mBrokenLibraries && mSurface != null && mSurface.hasFocus() && e.getActionMasked() == MotionEvent.ACTION_MOVE
                && (e.getSource() & InputDevice.SOURCE_CLASS_JOYSTICK) != 0) {
            InputDevice dev = e.getDevice();
            boolean useRx = dev != null && dev.getMotionRange(MotionEvent.AXIS_Z) == null
                    && dev.getMotionRange(MotionEvent.AXIS_RX) != null;
            if (nativeLooseAxes(e.getDeviceId(), padIdentity(e.getDeviceId()),
                    e.getAxisValue(MotionEvent.AXIS_X), e.getAxisValue(MotionEvent.AXIS_Y),
                    e.getAxisValue(useRx ? MotionEvent.AXIS_RX : MotionEvent.AXIS_Z),
                    e.getAxisValue(useRx ? MotionEvent.AXIS_RY : MotionEvent.AXIS_RZ),
                    Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)),
                    Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS)),
                    e.getAxisValue(MotionEvent.AXIS_HAT_X), e.getAxisValue(MotionEvent.AXIS_HAT_Y))) return true;
        }
        return super.dispatchGenericMotionEvent(e);
    }

    // The mouse while the game holds it (SDL's relative mode, Android's pointer capture). SDL's own handler passes on
    // only moves with no button held and the wheel: clicks and the moves while firing were lost. Each sample of a
    // batch is a move of its own, as SDL's C side takes them.
    private static boolean onCapturedPointer(View view, MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_MOVE:
            case MotionEvent.ACTION_HOVER_MOVE:
                for (int h = 0; h < e.getHistorySize(); h++)
                    onNativeMouse(0, MotionEvent.ACTION_MOVE, e.getHistoricalX(h), e.getHistoricalY(h), true);
                onNativeMouse(0, MotionEvent.ACTION_MOVE, e.getX(), e.getY(), true);
                return true;
            case MotionEvent.ACTION_BUTTON_PRESS:
                onNativeMouse(e.getButtonState(), MotionEvent.ACTION_DOWN, 0, 0, true);
                return true;
            case MotionEvent.ACTION_BUTTON_RELEASE:
                onNativeMouse(e.getButtonState(), MotionEvent.ACTION_UP, 0, 0, true);
                return true;
            case MotionEvent.ACTION_SCROLL:
                onNativeMouse(0, MotionEvent.ACTION_SCROLL, e.getAxisValue(MotionEvent.AXIS_HSCROLL),
                        e.getAxisValue(MotionEvent.AXIS_VSCROLL), false);
                return true;
            default:
                // the down and up a press brings with it: the button events above carry it
                return true;
        }
    }

    // CHECK FOR UPDATES in the options menu, from the game's thread: the answer always shows, up to date or offline
    public void checkForUpdates() {
        runOnUiThread(() -> {
            if (checking) return;
            checking = true;
            Toast.makeText(this, "Checking for updates…", Toast.LENGTH_SHORT).show();
            UpdateChecker.check(this, true, (r, failed) -> {
                checking = false;
                if (r != null) {
                    update = r;
                    tellOfUpdate();
                    return;
                }
                if (isFinishing() || (dialog != null && dialog.isShowing())) return;
                String msg = failed ? "Couldn't reach GitHub. Check your internet connection and try again."
                                    : "You have the latest version (" + UpdateChecker.installedVersion(this) + ").";
                dialog = new AlertDialog.Builder(this)
                        .setTitle(failed ? "Update check failed" : "No update")
                        .setMessage(msg)
                        .setPositiveButton("OK", null)
                        .show();
            });
        });
    }

    // Native Networking menu text prompts (Nickname / Online Server), called from the game thread.
    public void promptOnlineField(final int field, final String title, final String current,
                                  final String hint, final int maxLen) {
        runOnUiThread(() -> {
            if (isFinishing()) return;
            if (dialog != null && dialog.isShowing()) {
                dialog.dismiss();
            }
            final EditText input = new EditText(this);
            input.setSingleLine(true);
            input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
            input.setFilters(new InputFilter[] { new InputFilter.LengthFilter(Math.max(1, maxLen)) });
            input.setHint(hint != null ? hint : "");
            if (current != null) {
                input.setText(current);
                input.setSelection(current.length());
            }

            final float density = getResources().getDisplayMetrics().density;
            final int padH = Math.round(20 * density);
            final int padV = Math.round(8 * density);
            final FrameLayout container = new FrameLayout(this);
            container.setPadding(padH, padV, padH, padV);
            container.addView(input);

            AlertDialog.Builder builder = new AlertDialog.Builder(this)
                    .setTitle(title != null ? title : "")
                    .setView(container)
                    .setPositiveButton("Save", (d, w) -> {
                        String val = input.getText() != null ? input.getText().toString() : "";
                        nativeOnOnlineFieldEdited(field, val);
                    })
                    .setNegativeButton("Cancel", null)
                    .setOnDismissListener(d -> {
                        hideSoftKeyboard();
                        if (mSurface != null) {
                            mSurface.setFocusableInTouchMode(true);
                            mSurface.requestFocus();
                        }
                    });
            if (field == 1) {
                builder.setNeutralButton("Use Default", (d, w) -> nativeOnOnlineFieldEdited(1, ""));
            }
            dialog = builder.create();
            if (dialog.getWindow() != null) {
                dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
            }
            dialog.show();
            input.requestFocus();
        });
    }

    private void setupAudioRoutingAndFocus() {
        try {
            audioManager = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
            if (audioManager == null) return;
            audioHandler = new Handler(Looper.getMainLooper());
            AudioAttributes attrs = new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                    .build();
            audioFocusRequest = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                    .setAudioAttributes(attrs)
                    .setAcceptsDelayedFocusGain(true)
                    .setOnAudioFocusChangeListener(focusChange -> {
                        if (mBrokenLibraries) return;
                        try {
                            if (focusChange == AudioManager.AUDIOFOCUS_LOSS ||
                                    focusChange == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
                                nativeSetAudioPaused(true);
                            } else if (focusChange == AudioManager.AUDIOFOCUS_GAIN && resumed) {
                                nativeSetAudioPaused(false);
                                nativeOnAudioRouteChanged();
                            }
                        } catch (UnsatisfiedLinkError ignored) {
                        }
                    }, audioHandler)
                    .build();
            audioDeviceCallback = new AudioDeviceCallback() {
                private void notifyIfOutputSink(AudioDeviceInfo[] devices) {
                    if (!audioRouteCallbackReady || !resumed || mBrokenLibraries || devices == null) return;
                    for (AudioDeviceInfo d : devices) {
                        if (d != null && d.isSink()) {
                            try {
                                nativeOnAudioRouteChanged();
                            } catch (UnsatisfiedLinkError ignored) {
                            }
                            return;
                        }
                    }
                }

                @Override
                public void onAudioDevicesAdded(AudioDeviceInfo[] addedDevices) {
                    notifyIfOutputSink(addedDevices);
                }

                @Override
                public void onAudioDevicesRemoved(AudioDeviceInfo[] removedDevices) {
                    notifyIfOutputSink(removedDevices);
                }
            };
            audioManager.registerAudioDeviceCallback(audioDeviceCallback, audioHandler);
            audioHandler.postDelayed(() -> audioRouteCallbackReady = true, 600);
        } catch (Throwable ignored) {
        }
    }

    private void requestGameAudioFocus() {
        try {
            if (audioManager != null && audioFocusRequest != null) {
                audioManager.requestAudioFocus(audioFocusRequest);
            }
        } catch (Throwable ignored) {
        }
    }

    private void abandonGameAudioFocus() {
        try {
            if (audioManager != null && audioFocusRequest != null) {
                audioManager.abandonAudioFocusRequest(audioFocusRequest);
            }
        } catch (Throwable ignored) {
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
    }

    @Override
    protected void onResume() {
        super.onResume();
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        resumed = true;
        requestGameAudioFocus();
        if (!mBrokenLibraries) {
            try {
                nativeSetAudioPaused(false);
            } catch (UnsatisfiedLinkError ignored) {
            }
        }
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN
                | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
        hideSoftKeyboard();
        askForGame();
        tellOfUpdate();
    }

    public void onlineSetUserId(final String uid) {
        onlineClient.setUserId(uid);
    }

    public void onlineConnect(final String url, final String username) {
        onlineClient.setVehicleCacheDir(new File(new File(resolveActiveGameDir(), "shadercache"), "veh_cache"));
        onlineClient.connect(url, username);
    }

    public void onlineDisconnect() {
        onlineClient.disconnect();
    }

    public void onlineSendText(final String msg) {
        onlineClient.sendText(msg);
    }

    public void onlineSendBinary(final byte[] data) {
        onlineClient.sendBinary(data);
    }

    public void onlineUploadDiagnostics(final String url, final String username, final String uid) {
        onlineClient.uploadDiagnosticsSilently(url, username, uid);
    }

    public void copyToClipboard(final String label, final String text) {
        if (text == null || text.isEmpty()) return;
        runOnUiThread(() -> {
            try {
                ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
                if (cm != null) {
                    cm.setPrimaryClip(ClipData.newPlainText(label != null ? label : "MC3DR", text));
                    Toast.makeText(MC3DActivity.this, "Copied User ID: " + text, Toast.LENGTH_SHORT).show();
                }
            } catch (Exception ignored) {
            }
        });
    }

    // Resolve the active game directory for Options -> Verify Files
    private File resolveActiveGameDir() {
        File shared = new File(Environment.getExternalStorageDirectory(), SHARED);
        if (isGameExtracted(shared)) return shared;
        if (isGameExtracted(new File(shared, "assets"))) return new File(shared, "assets");
        for (File card : cardFolders()) {
            if (isGameExtracted(card)) return card;
            if (isGameExtracted(new File(card, "assets"))) return new File(card, "assets");
        }
        File own = getExternalFilesDir(null);
        if (own != null && isGameExtracted(new File(own, "assets"))) return new File(own, "assets");
        return hasStorageAccess() ? shared : (own != null ? new File(own, "assets") : shared);
    }

    private void forwardVerifyProgress(S3GameDownloader.Progress p) {
        if (mBrokenLibraries) return;
        try {
            nativeOnVerifyProgress(
                    p.state, p.checkedFiles, p.totalFiles, p.missingFiles, p.repairedFiles,
                    p.bytesDone, p.bytesTotal, p.speedMBps, S3GameDownloader.isConfigured(),
                    p.currentFile, p.message);
        } catch (UnsatisfiedLinkError ignored) {
        }
    }

    // Called from native Options -> Verify Files on the game thread
    public void verifyGameFiles() {
        if (s3Downloader.isRunning()) return;
        File dir = resolveActiveGameDir();
        s3Downloader.verifyAndRepair(dir, this::forwardVerifyProgress);
    }

    public void cancelVerifyGameFiles() {
        s3Downloader.cancel();
    }

    // Called silently from native NtCreateFile when a game asset is missing locally.
    public boolean downloadMissingGameFile(String relPath) {
        if (mBrokenLibraries || s3Downloader.isRunning() || !S3GameDownloader.isConfigured()) {
            return false;
        }
        try {
            File dir = resolveActiveGameDir();
            return silentDownloader.downloadSingleMissingFile(dir, relPath);
        } catch (Throwable t) {
            Log.w("MC3DR", "Silent asset fetch failed for " + relPath + ": " + t.getMessage());
            return false;
        }
    }

    @Override
    protected void onDestroy() {
        if (!mBrokenLibraries) getSystemService(InputManager.class).unregisterInputDeviceListener(padListener);
        if (audioManager != null && audioDeviceCallback != null) {
            try {
                audioManager.unregisterAudioDeviceCallback(audioDeviceCallback);
            } catch (Throwable ignored) {
            }
            audioDeviceCallback = null;
        }
        abandonGameAudioFocus();
        s3Downloader.cancel();
        onlineClient.disconnect();
        super.onDestroy();
    }

    @Override
    protected void onPause() {
        resumed = false;
        if (!mBrokenLibraries) nativeLooseRelease();
        if (!mBrokenLibraries) {
            try {
                nativeSetAudioPaused(true);
            } catch (UnsatisfiedLinkError ignored) {
            }
        }
        abandonGameAudioFocus();
        super.onPause();
    }

    @Override
    protected void onStop() {
        if (!mBrokenLibraries) {
            try {
                nativeSetAudioPaused(true);
            } catch (UnsatisfiedLinkError ignored) {
            }
        }
        super.onStop();
    }

    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        if (!mBrokenLibraries && level >= TRIM_MEMORY_RUNNING_CRITICAL) {
            try {
                nativeOnTrimMemory(level);
            } catch (UnsatisfiedLinkError ignored) {
            }
        }
    }

    @Override
    public void onLowMemory() {
        super.onLowMemory();
        if (!mBrokenLibraries) {
            try {
                nativeOnTrimMemory(TRIM_MEMORY_RUNNING_CRITICAL);
            } catch (UnsatisfiedLinkError ignored) {
            }
        }
    }

    // SDL's older immersive flags don't always come back after a dialog (MIUI on Android 11 kept the status bar):
    // the bars are hidden again each time the game has the focus, a swipe shows them for a moment
    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            hideSystemBars();
            getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN
                | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
        hideSoftKeyboard();
        } else if (!mBrokenLibraries) {
            nativeLooseRelease();  // its ups go elsewhere while the game is not in front
        }
    }

    private void hideSoftKeyboard() {
        Runnable hideNow = () -> {
            try {
                if (mTextEdit != null) {
                    mTextEdit.setVisibility(View.GONE);
                    mTextEdit.setFocusable(false);
                    mTextEdit.setFocusableInTouchMode(false);
                    mTextEdit.clearFocus();
                }
                if (Build.VERSION.SDK_INT >= 30) {
                    WindowInsetsController c = getWindow().getInsetsController();
                    if (c != null) c.hide(WindowInsets.Type.ime());
                }
                InputMethodManager imm = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
                View focusView = getCurrentFocus();
                if (focusView == null) focusView = mSurface != null ? mSurface : getWindow().getDecorView();
                if (imm != null && focusView != null && focusView.getWindowToken() != null) {
                    imm.hideSoftInputFromWindow(focusView.getWindowToken(), 0);
                }
                if (mSurface != null) {
                    mSurface.setFocusable(true);
                    mSurface.setFocusableInTouchMode(true);
                    mSurface.requestFocus();
                }
            } catch (Throwable ignored) {
            }
        };
        hideNow.run();
        View decor = getWindow() != null ? getWindow().getDecorView() : null;
        if (decor != null) {
            decor.post(hideNow);
            decor.postDelayed(hideNow, 250);
        }
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        if (Build.VERSION.SDK_INT < 30) {
            // Android 10: the older immersive flags
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
            return;
        }
        WindowInsetsController c = getWindow().getInsetsController();
        if (c == null) return;
        c.hide(WindowInsets.Type.systemBars() | WindowInsets.Type.ime());
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    // Android 11 on has all files access, a page of its own in the settings; Android 10 the storage permission, with
    // the legacy storage the manifest asks for
    private static final boolean ALL_FILES_ACCESS = Build.VERSION.SDK_INT >= 30;
    private static final int STORAGE_REQUEST = 0x426C;
    private boolean storageAsked;  // the permission was asked for this run

    private boolean hasStorageAccess() {
        if (ALL_FILES_ACCESS) return Environment.isExternalStorageManager();
        return checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
                && checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    public boolean isExtracting() {
        return importing;
    }

    // checks whether Midnight Club 3 is extracted (default.xbe and assets_x.dat exist)
    private static boolean isGameExtracted(File dir) {
        if (dir == null || !dir.exists()) return false;
        return new File(dir, "default.xbe").exists() && new File(dir, "assets_x.dat").exists();
    }

    private void askForGame() {
        if (importing || (dialog != null && dialog.isShowing())) return;

        // 1. Detect whether storage permission is allowed
        if (!hasStorageAccess()) {
            if (!notNow) askStoragePermission();
            return;
        }

        // 2. Storage is allowed: check shared storage /storage/emulated/0/mc3dr
        File shared = new File(Environment.getExternalStorageDirectory(), SHARED);
        if (!shared.exists()) {
            shared.mkdirs();
        }

        // Check if game is already extracted
        if (isGameExtracted(shared) || isGameExtracted(new File(shared, "assets"))) return;
        for (File card : cardFolders()) {
            if (isGameExtracted(card) || isGameExtracted(new File(card, "assets"))) return;
        }
        File own = getExternalFilesDir(null);
        if (own != null && isGameExtracted(new File(own, "assets"))) return;

        // 3. Game is not extracted: check if an .iso / .xiso exists in mc3dr
        File[] isos = shared.listFiles((d, name) -> GameImporter.isDiscImageName(name));
        if (isos != null && isos.length > 0) {
            File isoToExtract = isos[0];
            for (File f : isos) {
                if (f.getName().toLowerCase().contains("midnight") || f.getName().toLowerCase().contains("mc3")) {
                    isoToExtract = f;
                    break;
                }
            }
            startExtraction(isoToExtract, shared);
            return;
        }

        // 4. mc3dr folder or game does not exist: let the user choose "Download Data" or "Import .ISO"
        promptPickIso();
    }

    private static String formatSize(long bytes) {
        if (bytes >= (1024L * 1024L * 1024L)) {
            return String.format(Locale.US, "%.2f GB", bytes / (1024.0 * 1024.0 * 1024.0));
        }
        return String.format(Locale.US, "%.1f MB", bytes / (1024.0 * 1024.0));
    }

    private void dismissS3StartupOverlay() {
        runOnUiThread(() -> {
            if (s3StartupOverlay != null && s3StartupOverlay.getParent() instanceof ViewGroup) {
                ((ViewGroup) s3StartupOverlay.getParent()).removeView(s3StartupOverlay);
            }
            s3StartupOverlay = null;
        });
    }

    // Clean fullscreen native-style stats screen during startup auto-download (no AlertDialog popup)
    private void startS3AutoDownload(final File targetDir) {
        if (isFinishing() || mLayout == null) {
            promptPickIso();
            return;
        }
        importing = true;
        runOnUiThread(() -> {
            if (isFinishing() || mLayout == null) {
                importing = false;
                return;
            }
            if (s3StartupOverlay != null && s3StartupOverlay.getParent() instanceof ViewGroup) {
                ((ViewGroup) s3StartupOverlay.getParent()).removeView(s3StartupOverlay);
            }
            final float d = getResources().getDisplayMetrics().density;
            final FrameLayout root = new FrameLayout(this);
            root.setBackgroundColor(Color.rgb(10, 12, 16));
            root.setClickable(true);
            root.setFocusable(true);

            final LinearLayout card = new LinearLayout(this);
            card.setOrientation(LinearLayout.VERTICAL);
            int padH = Math.round(32 * d);
            int padV = Math.round(24 * d);
            card.setPadding(padH, padV, padH, padV);

            Typeface bold = Typeface.create("sans-serif-condensed", Typeface.BOLD);
            Typeface reg = Typeface.create("sans-serif", Typeface.NORMAL);

            TextView title = new TextView(this);
            title.setText("GAME FILES MISSING - AUTO DOWNLOAD");
            title.setTypeface(bold);
            title.setTextColor(Color.rgb(245, 247, 255));
            title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20f);
            title.setGravity(Gravity.CENTER_HORIZONTAL);
            card.addView(title);

            View divider = new View(this);
            divider.setBackgroundColor(Color.argb(60, 255, 255, 255));
            LinearLayout.LayoutParams divLp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, Math.max(1, Math.round(d)));
            divLp.topMargin = Math.round(10 * d);
            divLp.bottomMargin = Math.round(14 * d);
            card.addView(divider, divLp);

            final TextView statusVal = addStatRow(card, "STATUS", "CONNECTING TO SERVER...", bold, reg, d);
            final TextView filesVal = addStatRow(card, "FILES", "0 / 0", bold, reg, d);
            final TextView bytesVal = addStatRow(card, "DOWNLOADED", "--", bold, reg, d);
            final TextView speedVal = addStatRow(card, "SPEED", "--", bold, reg, d);
            final TextView fileVal = addStatRow(card, "CURRENT FILE", "--", bold, reg, d);

            final ProgressBar bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
            bar.setMax(1000);
            bar.setIndeterminate(true);
            LinearLayout.LayoutParams barLp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, Math.round(8 * d));
            barLp.topMargin = Math.round(14 * d);
            barLp.bottomMargin = Math.round(10 * d);
            card.addView(bar, barLp);

            final TextView msgView = new TextView(this);
            msgView.setText("DOWNLOADING INTO /storage/emulated/0/" + SHARED);
            msgView.setTypeface(reg);
            msgView.setTextColor(Color.rgb(160, 176, 196));
            msgView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
            msgView.setGravity(Gravity.CENTER_HORIZONTAL);
            card.addView(msgView);

            final LinearLayout btnRow = new LinearLayout(this);
            btnRow.setOrientation(LinearLayout.HORIZONTAL);
            btnRow.setGravity(Gravity.CENTER_HORIZONTAL);
            LinearLayout.LayoutParams btnRowLp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            btnRowLp.topMargin = Math.round(16 * d);

            final Button retryBtn = new Button(this);
            retryBtn.setText("RETRY");
            retryBtn.setVisibility(View.GONE);
            retryBtn.setOnClickListener(v -> {
                retryBtn.setVisibility(View.GONE);
                bar.setIndeterminate(true);
                statusVal.setText("CONNECTING TO SERVER...");
                statusVal.setTextColor(Color.rgb(250, 210, 92));
                msgView.setText("RECONNECTING...");
                launchS3StartupWorker(targetDir, statusVal, filesVal, bytesVal, speedVal, fileVal, bar, msgView, retryBtn);
            });
            btnRow.addView(retryBtn);

            final Button isoBtn = new Button(this);
            isoBtn.setText("IMPORT .ISO INSTEAD");
            isoBtn.setOnClickListener(v -> {
                s3Downloader.cancel();
                dismissS3StartupOverlay();
                importing = false;
                promptPickIso();
            });
            btnRow.addView(isoBtn);
            card.addView(btnRow, btnRowLp);

            FrameLayout.LayoutParams cardLp = new FrameLayout.LayoutParams(
                    Math.round(540 * d), ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER);
            root.addView(card, cardLp);
            mLayout.addView(root, new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            s3StartupOverlay = root;

            launchS3StartupWorker(targetDir, statusVal, filesVal, bytesVal, speedVal, fileVal, bar, msgView, retryBtn);
        });
    }

    private TextView addStatRow(LinearLayout parent, String label, String initial,
                                Typeface bold, Typeface reg, float d) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams rowLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        rowLp.bottomMargin = Math.round(6 * d);

        TextView left = new TextView(this);
        left.setText(label);
        left.setTypeface(bold);
        left.setTextColor(Color.rgb(172, 186, 206));
        left.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        row.addView(left, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView right = new TextView(this);
        right.setText(initial);
        right.setTypeface(reg);
        right.setTextColor(Color.rgb(242, 246, 255));
        right.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        right.setGravity(Gravity.END);
        right.setSingleLine(true);
        row.addView(right, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.4f));

        parent.addView(row, rowLp);
        return right;
    }

    private void launchS3StartupWorker(final File targetDir,
                                       final TextView statusVal, final TextView filesVal,
                                       final TextView bytesVal, final TextView speedVal,
                                       final TextView fileVal, final ProgressBar bar,
                                       final TextView msgView, final Button retryBtn) {
        s3Downloader.verifyAndRepair(targetDir, p -> {
            forwardVerifyProgress(p);
            runOnUiThread(() -> {
                if (s3StartupOverlay == null) return;
                if (p.state == S3GameDownloader.STATE_LISTING) {
                    statusVal.setText("CONNECTING TO SERVER");
                    statusVal.setTextColor(Color.rgb(250, 210, 92));
                    bar.setIndeterminate(true);
                } else if (p.state == S3GameDownloader.STATE_VERIFYING) {
                    statusVal.setText("VERIFYING FILES");
                    statusVal.setTextColor(Color.rgb(128, 214, 255));
                    filesVal.setText(p.checkedFiles + " / " + p.totalFiles);
                    bar.setIndeterminate(false);
                    bar.setProgress(p.totalFiles > 0 ? (int) ((p.checkedFiles * 1000L) / p.totalFiles) : 0);
                } else if (p.state == S3GameDownloader.STATE_DOWNLOADING) {
                    statusVal.setText("DOWNLOADING MISSING");
                    statusVal.setTextColor(Color.rgb(108, 245, 165));
                    filesVal.setText(p.repairedFiles + " / " + p.missingFiles + " MISSING");
                    if (p.bytesTotal > 0L) {
                        int pct = (int) Math.min(100L, (p.bytesDone * 100L) / p.bytesTotal);
                        bytesVal.setText(formatSize(p.bytesDone) + " / " + formatSize(p.bytesTotal) + " (" + pct + "%)");
                        bar.setIndeterminate(false);
                        bar.setProgress((int) Math.min(1000L, (p.bytesDone * 1000L) / p.bytesTotal));
                    }
                    speedVal.setText(p.speedMBps > 0.01f
                            ? String.format(Locale.US, "%.1f MB/S", p.speedMBps)
                            : "--");
                } else if (p.state == S3GameDownloader.STATE_COMPLETE) {
                    statusVal.setText("READY - STARTING GAME");
                    statusVal.setTextColor(Color.rgb(108, 245, 165));
                    bar.setIndeterminate(false);
                    bar.setProgress(1000);
                    msgView.setText(p.message);
                    dismissS3StartupOverlay();
                    importing = false;
                    tellOfUpdate();
                    return;
                } else if (p.state == S3GameDownloader.STATE_ERROR) {
                    statusVal.setText("DOWNLOAD FAILED");
                    statusVal.setTextColor(Color.rgb(250, 112, 112));
                    bar.setIndeterminate(false);
                    retryBtn.setVisibility(View.VISIBLE);
                }
                if (p.currentFile != null && !p.currentFile.isEmpty()) {
                    String cf = p.currentFile.length() > 32
                            ? "..." + p.currentFile.substring(p.currentFile.length() - 29)
                            : p.currentFile;
                    fileVal.setText(cf);
                }
                if (p.message != null && !p.message.isEmpty()) {
                    msgView.setText(p.message);
                }
            });
        });
    }

    // the mc3dr folder on each SD card or USB stick mounted, as native/game_files.cpp looks in them
    private List<File> cardFolders() {
        List<File> out = new ArrayList<>();
        if (!ALL_FILES_ACCESS) {
            // Android 10: each card's root above the app's own folder on it, <root>/Android/data/<package>/files
            File[] own = getExternalFilesDirs(null);
            for (int i = 1; i < own.length; i++) {
                File root = own[i];
                for (int up = 0; root != null && up < 4; up++) root = root.getParentFile();
                if (root != null) out.add(new File(root, SHARED));
            }
            return out;
        }
        StorageManager sm = getSystemService(StorageManager.class);
        if (sm == null) return out;
        for (StorageVolume v : sm.getStorageVolumes()) {
            File root = v.getDirectory();
            if (v.isPrimary() || root == null || !Environment.MEDIA_MOUNTED.equals(v.getState())) continue;
            out.add(new File(root, SHARED));
        }
        return out;
    }

    // the same folders for native/game_files.cpp, from the game's thread: some phones (a Sony on Android 11) don't let
    // the app list /storage, though each card's folder opens
    public String[] cardFolderPaths() {
        List<File> cards = cardFolders();
        String[] out = new String[cards.size()];
        for (int i = 0; i < out.length; i++) out[i] = cards.get(i).getPath();
        return out;
    }

    // the newer release, once the app is in front with no other dialog up; shown once a run
    private void tellOfUpdate() {
        if (update == null || importing || !resumed || isFinishing() || (dialog != null && dialog.isShowing())) return;
        UpdateChecker.Release r = update;
        update = null;
        String installed = "";
        try {
            installed = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception e) {
            // only for the message
        }
        StringBuilder msg = new StringBuilder(r.name + " is available");
        if (!installed.isEmpty()) msg.append(" (you have ").append(installed).append(")");
        msg.append('.');
        if (!r.changes.isEmpty()) msg.append("\n\nWhat's new:\n").append(r.changes);
        dialog = new AlertDialog.Builder(this)
                .setTitle("Update available " + r.tag)
                .setMessage(msg)
                .setPositiveButton("Update", (d, w) -> open(r.apk != null ? r.apk : r.page))
                .setNegativeButton("Don't show again", (d, w) -> UpdateChecker.skip(this, r.tag))
                .show();
    }

    private void open(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (ActivityNotFoundException e) {
            // no browser: nothing to open it with
        }
    }

    private void askStoragePermission() {
        if (!ALL_FILES_ACCESS) {
            boolean ask = !storageAsked || shouldShowRequestPermissionRationale(Manifest.permission.READ_EXTERNAL_STORAGE);
            if (ask) {
                storageAsked = true;
                requestPermissions(new String[] {
                        Manifest.permission.READ_EXTERNAL_STORAGE,
                        Manifest.permission.WRITE_EXTERNAL_STORAGE
                }, STORAGE_REQUEST);
            } else {
                startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                        Uri.parse("package:" + getPackageName())));
            }
            return;
        }
        dialog = new AlertDialog.Builder(this)
                .setTitle("Storage Permission Required")
                .setMessage("MC3D Remix requires storage access to extract and run the game files in /storage/emulated/0/" + SHARED + ".\n\n"
                        + "Please turn on \"Allow access to manage all files\" on the next screen.")
                .setCancelable(false)
                .setPositiveButton("Allow Access", (d, w) -> openAccessSettings())
                .setNegativeButton("Not Now", (d, w) -> notNow = true)
                .setOnDismissListener(d -> tellOfUpdate())
                .show();
    }

    private void promptPickIso() {
        final boolean canDownload = S3GameDownloader.isConfigured();
        AlertDialog.Builder b = new AlertDialog.Builder(this)
                .setCancelable(false)
                .setNegativeButton("Exit", (d, w) -> {
                    finishAffinity();
                    System.exit(0);
                })
                .setOnDismissListener(d -> tellOfUpdate());
        if (canDownload) {
            b.setTitle("Game Data Required")
                    .setMessage("Midnight Club 3: DUB Edition Remix game files were not found in /storage/emulated/0/"
                            + SHARED + ".\n\nChoose how you want to set up the game:")
                    .setPositiveButton("Download Data", (d, w) -> {
                        File target = hasStorageAccess()
                                ? new File(Environment.getExternalStorageDirectory(), SHARED)
                                : new File(getExternalFilesDir(null), "assets");
                        startS3AutoDownload(target);
                    })
                    .setNeutralButton("Import .ISO", (d, w) -> startImport());
        } else {
            b.setTitle("Import Game ISO")
                    .setMessage("Please select your Midnight Club 3: DUB Edition Remix (.iso) disc image to extract and install the game.")
                    .setPositiveButton("Import .ISO", (d, w) -> startImport());
        }
        dialog = b.show();
    }

    private void startImport() {
        importing = importer.pick();
    }

    private void startExtraction(File isoFile, File targetDir) {
        importing = true;
        importer.extract(isoFile, targetDir, ok -> {
            importing = false;
            if (!ok) {
                askForGame();
            } else {
                Toast.makeText(this, "Game extracted successfully! Starting...", Toast.LENGTH_SHORT).show();
            }
            tellOfUpdate();
        });
    }

    private void startExtraction(Uri uri, File targetDir) {
        importing = true;
        importer.extract(uri, targetDir, ok -> {
            importing = false;
            if (!ok) {
                askForGame();
            } else {
                Toast.makeText(this, "Game extracted successfully! Starting...", Toast.LENGTH_SHORT).show();
            }
            tellOfUpdate();
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == CustomDriverManager.REQUEST_PICK_ZIP) {
            importing = false;
            Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
            if (uri != null) {
                CustomDriverManager.importFromUri(this, uri, null);
            }
            return;
        }
        if (requestCode == ModInstaller.REQUEST_PICK_MOD_ZIP) {
            importing = false;
            Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
            if (uri != null) {
                ModInstaller.importFromUri(this, uri, null);
            }
            return;
        }
        if (requestCode != GameImporter.REQUEST) {
            super.onActivityResult(requestCode, resultCode, data);
            return;
        }
        Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
        if (uri == null) {
            importing = false;
            askForGame();
            return;
        }
        File target = hasStorageAccess()
                ? new File(Environment.getExternalStorageDirectory(), SHARED)
                : new File(getExternalFilesDir(null), "assets");
        startExtraction(uri, target);
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == STORAGE_REQUEST) {
            if (hasStorageAccess()) {
                notNow = false;
                askForGame();
            }
        }
    }

    // the app's own page of the access, or the list of every app's where a phone has no such page. Android 10 asks
    // for the storage permission, or opens the app's details once the player has turned it down for good
    private void openAccessSettings() {
        if (!ALL_FILES_ACCESS) {
            boolean ask = !storageAsked || shouldShowRequestPermissionRationale(Manifest.permission.READ_EXTERNAL_STORAGE);
            if (ask) {
                storageAsked = true;
                requestPermissions(new String[] {Manifest.permission.READ_EXTERNAL_STORAGE,
                        Manifest.permission.WRITE_EXTERNAL_STORAGE}, STORAGE_REQUEST);
            } else {
                startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                        Uri.parse("package:" + getPackageName())));
            }
            return;
        }
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + getPackageName())));
        } catch (ActivityNotFoundException e) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            } catch (ActivityNotFoundException e2) {
                startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                        Uri.parse("package:" + getPackageName())));
            }
        }
    }
}
