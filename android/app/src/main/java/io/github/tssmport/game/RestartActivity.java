package io.github.tssmport.game;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Process;

/**
 * Ends the app's process and opens the app again. The game reads its files'
 * folder once, as it starts, so a new folder needs a new process. This activity
 * runs in a process of its own (the manifest's ":restart"), which outlives the
 * one it ends.
 */
public class RestartActivity extends Activity {

    private static final String EXTRA_PID = "pid";

    /** Ends this process; then the import screen opens if `choose`, else the game. */
    static void restart(Activity from, boolean choose) {
        from.startActivity(new Intent(from, RestartActivity.class)
                .putExtra(EXTRA_PID, Process.myPid())
                .putExtra(LauncherActivity.EXTRA_IMPORT, choose));
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        int pid = getIntent().getIntExtra(EXTRA_PID, 0);
        if (savedInstanceState == null && pid != 0 && pid != Process.myPid()) {
            Process.killProcess(pid);
            startActivity(new Intent(this, LauncherActivity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK)
                    .putExtra(LauncherActivity.EXTRA_IMPORT,
                            getIntent().getBooleanExtra(LauncherActivity.EXTRA_IMPORT, false)));
        }
        finish();
        Runtime.getRuntime().exit(0);
    }
}
