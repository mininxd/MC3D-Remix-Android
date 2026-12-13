package io.github.mininxd.midnightclub3remixrecomp;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Blocking AudioTrack streaming output host driven by native SPSC ring buffer via a persistent DirectByteBuffer.
 * Avoids AAudio/Oboe callback stalls across Android HAL implementations while supporting route detection.
 */
public final class AudioTrackOutput {
    private static final String TAG = "MC3DR_Audio";
    private static final int MAX_DIRECT_PCM_BYTES = 16384;

    private final Context appContext;
    private final AudioManager audioManager;
    private final AudioDeviceCallback deviceCallback;
    private final Object stateLock = new Object();

    private volatile AudioTrack track;
    private ByteBuffer directBuffer;
    private int inWriteCount = 0;
    private int currentSampleRate = 48000;
    private int currentChannels = 2;
    private volatile boolean paused = false;
    private volatile boolean lastHasSurround = false;
    private volatile boolean lastHasExternal = false;
    private volatile boolean destroyed = false;

    public AudioTrackOutput(Context context) {
        this.appContext = context.getApplicationContext();
        this.audioManager = (AudioManager) appContext.getSystemService(Context.AUDIO_SERVICE);
        refreshRouteState(false);

        if (audioManager != null) {
            deviceCallback = new AudioDeviceCallback() {
                @Override
                public void onAudioDevicesAdded(AudioDeviceInfo[] addedDevices) {
                    refreshRouteState(true);
                }

                @Override
                public void onAudioDevicesRemoved(AudioDeviceInfo[] removedDevices) {
                    refreshRouteState(true);
                }
            };
            try {
                audioManager.registerAudioDeviceCallback(deviceCallback, new Handler(Looper.getMainLooper()));
            } catch (Throwable t) {
                Log.w(TAG, "AudioDeviceCallback registration failed: " + t.getMessage());
            }
        } else {
            deviceCallback = null;
        }
    }

    private void refreshRouteState(boolean notifyNative) {
        boolean surround = false;
        boolean external = false;
        if (audioManager != null) {
            try {
                AudioDeviceInfo[] outputs = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS);
                if (outputs != null) {
                    for (AudioDeviceInfo dev : outputs) {
                        if (dev == null) continue;
                        final int type = dev.getType();
                        if (isExternalRouteType(type)) {
                            external = true;
                        }
                        if (isSurroundDevice(dev, type)) {
                            surround = true;
                        }
                    }
                }
            } catch (Throwable t) {
                Log.w(TAG, "Audio route query failed: " + t.getMessage());
            }
        }

        final boolean changed = (surround != lastHasSurround) || (external != lastHasExternal);
        lastHasSurround = surround;
        lastHasExternal = external;
        if (notifyNative && changed && !destroyed) {
            try {
                MC3DActivity.nativeOnAudioRouteChanged(surround, external);
            } catch (UnsatisfiedLinkError ignored) {
            }
        }
    }

    private static boolean isExternalRouteType(int type) {
        if (type == AudioDeviceInfo.TYPE_WIRED_HEADSET
                || type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES
                || type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP
                || type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO
                || type == AudioDeviceInfo.TYPE_USB_HEADSET
                || type == AudioDeviceInfo.TYPE_USB_DEVICE
                || type == AudioDeviceInfo.TYPE_USB_ACCESSORY
                || type == AudioDeviceInfo.TYPE_HDMI
                || type == AudioDeviceInfo.TYPE_HDMI_ARC
                || type == AudioDeviceInfo.TYPE_LINE_DIGITAL) {
            return true;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            return type == AudioDeviceInfo.TYPE_BLE_HEADSET
                    || type == AudioDeviceInfo.TYPE_BLE_SPEAKER
                    || type == AudioDeviceInfo.TYPE_HDMI_EARC;
        }
        return false;
    }

    private static boolean isSurroundDevice(AudioDeviceInfo dev, int type) {
        final boolean hdmiOrDigital = (type == AudioDeviceInfo.TYPE_HDMI
                || type == AudioDeviceInfo.TYPE_HDMI_ARC
                || type == AudioDeviceInfo.TYPE_LINE_DIGITAL
                || (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && type == AudioDeviceInfo.TYPE_HDMI_EARC));
        if (!hdmiOrDigital) return false;
        final int[] counts = dev.getChannelCounts();
        if (counts == null) return false;
        for (int c : counts) {
            if (c >= 6) return true;
        }
        return false;
    }

    public boolean hasSurroundRoute() {
        return lastHasSurround;
    }

    public boolean hasExternalRoute() {
        return lastHasExternal;
    }

    public ByteBuffer getDirectBuffer() {
        if (directBuffer == null) {
            directBuffer = ByteBuffer.allocateDirect(MAX_DIRECT_PCM_BYTES).order(ByteOrder.nativeOrder());
        }
        return directBuffer;
    }

    public boolean open(int sampleRate, int channels, int desiredBufferFrames) {
        close();
        if (destroyed) return false;

        final int ch = (channels == 6) ? 6 : 2;
        final int channelMask = (ch == 6) ? AudioFormat.CHANNEL_OUT_5POINT1 : AudioFormat.CHANNEL_OUT_STEREO;
        final int frameBytes = ch * 2;
        final int minBufBytes = AudioTrack.getMinBufferSize(sampleRate, channelMask, AudioFormat.ENCODING_PCM_16BIT);
        if (minBufBytes <= 0) {
            Log.w(TAG, "AudioTrack.getMinBufferSize failed ch=" + ch + " rate=" + sampleRate + " rc=" + minBufBytes);
            return false;
        }

        int bufBytes = Math.max(minBufBytes, desiredBufferFrames * frameBytes);
        bufBytes = ((bufBytes + frameBytes - 1) / frameBytes) * frameBytes;

        try {
            AudioAttributes attrs = new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                    .build();
            AudioFormat format = new AudioFormat.Builder()
                    .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setSampleRate(sampleRate)
                    .setChannelMask(channelMask)
                    .build();
            AudioTrack candidate = new AudioTrack.Builder()
                    .setAudioAttributes(attrs)
                    .setAudioFormat(format)
                    .setTransferMode(AudioTrack.MODE_STREAM)
                    .setBufferSizeInBytes(bufBytes)
                    .build();
            if (candidate.getState() != AudioTrack.STATE_INITIALIZED) {
                Log.w(TAG, "AudioTrack did not reach STATE_INITIALIZED");
                candidate.release();
                return false;
            }
            if (directBuffer == null || directBuffer.capacity() < MAX_DIRECT_PCM_BYTES) {
                directBuffer = ByteBuffer.allocateDirect(MAX_DIRECT_PCM_BYTES).order(ByteOrder.nativeOrder());
            }
            synchronized (stateLock) {
                if (destroyed) {
                    candidate.release();
                    return false;
                }
                currentSampleRate = sampleRate;
                currentChannels = ch;
                paused = false;
                track = candidate;
            }
            candidate.play();
            Log.i(TAG, "Opened blocking AudioTrack rate=" + sampleRate + " ch=" + ch + " bufBytes=" + bufBytes);
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "Failed to open AudioTrack ch=" + ch + ": " + t.getMessage());
            return false;
        }
    }

    public int writeBlocking(int numBytes) {
        final AudioTrack t;
        final ByteBuffer buf;
        synchronized (stateLock) {
            t = track;
            buf = directBuffer;
            if (t == null || buf == null || destroyed || paused || numBytes <= 0 || numBytes > buf.capacity()) {
                return (paused || destroyed) ? 0 : -1;
            }
            inWriteCount++;
        }

        try {
            buf.position(0);
            buf.limit(numBytes);

            int writtenTotal = 0;
            while (writtenTotal < numBytes && !paused && !destroyed) {
                final int rc = t.write(buf, numBytes - writtenTotal, AudioTrack.WRITE_BLOCKING);
                if (rc < 0) {
                    return rc;
                }
                if (rc == 0) {
                    break;
                }
                writtenTotal += rc;
            }
            return writtenTotal;
        } finally {
            synchronized (stateLock) {
                inWriteCount--;
                if (inWriteCount == 0) {
                    stateLock.notifyAll();
                }
            }
        }
    }

    public void setPaused(boolean pause) {
        paused = pause;
        final AudioTrack t = track;
        if (t == null) return;
        try {
            if (pause) {
                t.pause();
                t.flush();
            } else {
                t.play();
            }
        } catch (IllegalStateException ignored) {
        }
    }

    public int getUnderrunCount() {
        final AudioTrack t = track;
        if (t == null) return 0;
        try {
            return t.getUnderrunCount();
        } catch (Throwable ignored) {
            return 0;
        }
    }

    public void close() {
        final AudioTrack t;
        synchronized (stateLock) {
            paused = true;
            t = track;
            if (t != null) {
                try {
                    t.pause();
                    t.flush();
                } catch (IllegalStateException ignored) {
                }
            }
            while (inWriteCount > 0) {
                try {
                    stateLock.wait(250);
                } catch (InterruptedException ignored) {
                    break;
                }
            }
            track = null;
        }
        if (t != null) {
            try {
                t.stop();
            } catch (IllegalStateException ignored) {
            }
            try {
                t.release();
            } catch (Throwable ignored) {
            }
        }
    }

    public void destroy() {
        destroyed = true;
        paused = true;
        close();
        if (audioManager != null && deviceCallback != null) {
            try {
                audioManager.unregisterAudioDeviceCallback(deviceCallback);
            } catch (Throwable ignored) {
            }
        }
    }
}
