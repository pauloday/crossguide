package com.crossguide.simulator;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Process;

/**
 * Starts the reader again. The firmware keeps its state in globals, so a restart needs a new
 * process; this activity runs in a process of its own to outlive the old one.
 */
public class RestartActivity extends Activity {
    static final String EXTRA_PID = "pid";

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Process.killProcess(getIntent().getIntExtra(EXTRA_PID, 0));
        Intent reader = new Intent(this, ReaderActivity.class);
        reader.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK
                | Intent.FLAG_ACTIVITY_NO_ANIMATION);
        String wake = getIntent().getStringExtra(ReaderActivity.EXTRA_WAKE);
        if (wake != null) reader.putExtra(ReaderActivity.EXTRA_WAKE, wake);
        startActivity(reader);
        finish();
        Runtime.getRuntime().exit(0);
    }
}
