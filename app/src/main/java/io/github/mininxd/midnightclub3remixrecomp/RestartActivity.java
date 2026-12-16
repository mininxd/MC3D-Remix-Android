package io.github.mininxd.midnightclub3remixrecomp;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;

// Runs in a dedicated :restart process so MC3DActivity (launchMode="singleInstance") can be
// terminated completely and relaunched in a brand-new OS process with the newly selected Vulkan driver.
public final class RestartActivity extends Activity {
    static final String EXTRA_PARENT_PID = "mc3dr.restart.parent_pid";
    static final String EXTRA_NEXT_INTENT = "mc3dr.restart.next_intent";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        int parentPid = getIntent().getIntExtra(EXTRA_PARENT_PID, -1);
        Intent next = getIntent().getParcelableExtra(EXTRA_NEXT_INTENT);
        if (next == null) {
            next = getPackageManager().getLaunchIntentForPackage(getPackageName());
        }
        if (parentPid > 0 && parentPid != Process.myPid()) {
            Process.killProcess(parentPid);
        }
        final Intent relaunch = next;
        new Handler(Looper.getMainLooper()).postDelayed(() -> {
            try {
                if (relaunch != null) {
                    relaunch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
                    startActivity(relaunch);
                }
            } finally {
                finish();
                Process.killProcess(Process.myPid());
            }
        }, 180);
    }
}
