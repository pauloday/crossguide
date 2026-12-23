package com.crossguide.simulator;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.io.InputStream;
import java.util.List;

/** Writes the firmware to a reader on the phone's USB port. Opens by itself when one is plugged in. */
public class FlashActivity extends Activity {
    private static final String TAG = "Crossguide";
    private static final int PICK_FILE = 1;
    private static final int LOOK_EVERY_MS = 1000;
    private static final int LARGEST_FILE = 0x1000000;

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Runnable look = this::look;
    private UsbReader reader;
    private TextView status;
    private ProgressBar progress;
    private Button flash;
    private Button choose;
    private boolean bundled;
    private boolean flashing;
    /** The last result stays until the reader is unplugged. */
    private boolean showsResult;
    private boolean writing;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.flash);
        reader = new UsbReader(this);
        status = findViewById(R.id.status);
        progress = findViewById(R.id.progress);
        flash = findViewById(R.id.flash);
        choose = findViewById(R.id.choose);
        try (InputStream in = getAssets().open("firmware.bin")) {
            bundled = in.read() >= 0;
        } catch (IOException e) {
            bundled = false;
        }
        flash.setVisibility(bundled ? View.VISIBLE : View.GONE);
        flash.setOnClickListener(view -> start(null));
        choose.setOnClickListener(view -> {
            Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            startActivityForResult(pick, PICK_FILE);
        });
    }

    @Override
    protected void onStart() {
        super.onStart();
        look();
    }

    @Override
    protected void onStop() {
        main.removeCallbacks(look);
        super.onStop();
    }

    /** Leaving would not stop the writing, but Android could then end the app halfway. */
    @Override
    public void onBackPressed() {
        if (!flashing) super.onBackPressed();
    }

    private void look() {
        main.removeCallbacks(look);
        if (flashing) return;
        boolean connected = reader.isConnected();
        flash.setEnabled(connected);
        choose.setEnabled(connected);
        if (!connected) showsResult = false;
        if (!showsResult) status.setText(connected ? R.string.flash_connected : R.string.flash_not_connected);
        main.postDelayed(look, LOOK_EVERY_MS);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request == PICK_FILE && result == RESULT_OK && data != null) start(data.getData());
    }

    /** Writes `file`, or the firmware that came with the app. */
    private void start(Uri file) {
        if (flashing) return;
        flashing = true;
        writing = false;
        main.removeCallbacks(look);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        flash.setEnabled(false);
        choose.setEnabled(false);
        status.setText(R.string.flash_connecting);
        progress.setProgress(0);
        progress.setIndeterminate(true);
        progress.setVisibility(View.VISIBLE);
        new Thread(() -> {
            String result;
            try {
                write(file);
                result = getString(R.string.flash_done);
            } catch (IOException | RuntimeException e) {
                Log.e(TAG, "Flashing failed", e);
                result = getString(writing ? R.string.flash_broken : R.string.flash_failed, e.getMessage());
            }
            String text = result;
            main.post(() -> finish(text));
        }).start();
    }

    private void write(Uri file) throws IOException {
        byte[] own = bundled ? readAll(getAssets().open("firmware.bin")) : null;
        List<Firmware.Part> parts =
                Firmware.read(file == null ? own : readAll(getContentResolver().openInputStream(file)), own);
        new EspFlasher(reader, FlasherStub.read(getAssets().open("flasher-stub.bin"))).flash(parts, (written, total) -> {
            writing = true;
            main.post(() -> {
                int percent = (int) (100L * written / total);
                progress.setIndeterminate(false);
                progress.setProgress(percent);
                status.setText(getString(R.string.flash_writing, percent));
            });
        });
    }

    private static byte[] readAll(InputStream from) throws IOException {
        if (from == null) throw new FileNotFoundException("the file cannot be opened");
        try (InputStream in = from) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buffer = new byte[65536];
            for (int n; (n = in.read(buffer)) > 0; ) {
                out.write(buffer, 0, n);
                if (out.size() > LARGEST_FILE) throw new IOException("the file is too large");
            }
            return out.toByteArray();
        }
    }

    private void finish(String result) {
        flashing = false;
        showsResult = true;
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        progress.setVisibility(View.INVISIBLE);
        status.setText(result);
        flash.setEnabled(true);
        choose.setEnabled(true);
        // The reader restarts, which can look like unplugging it, so the result gets some time.
        main.postDelayed(look, 20000);
    }
}
