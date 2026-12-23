package com.crossguide.simulator;

import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ContentValues;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.provider.MediaStore;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.util.Log;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.RelativeLayout;
import android.widget.Toast;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileDescriptor;
import java.io.IOException;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

/** The reader: its screen, with the device's buttons in a bar below it. */
public class ReaderActivity extends SDLActivity {
    static final String EXTRA_WAKE = "wake";
    static final String EXTRA_SCRIPT = "script";

    private static final String TAG = "Crossguide";
    private static final int PICK_FILES = 1;
    private static final int PANEL_WIDTH = 684;
    private static final int PANEL_HEIGHT = 1216;

    private Card card;

    private static native int[] panelPixels();

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL2", "main"};
    }

    @Override
    protected void onCreate(Bundle state) {
        card = new Card(this);
        try {
            card.fillIfNew();
            prepareProcess();
        } catch (IOException | ErrnoException e) {
            Log.e(TAG, "Cannot prepare the SD card folder", e);
            Toast.makeText(this, "Cannot prepare the SD card: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
        super.onCreate(state);
        if (mSurface != null) addButtons();
    }

    /** The simulator reads its settings from the environment, before the libraries load. */
    private void prepareProcess() throws ErrnoException {
        Os.setenv("CROSSPOINT_SIM_SD", card.root().getPath(), true);
        Os.setenv("TMPDIR", getCacheDir().getPath(), true);
        String wake = getIntent().getStringExtra(EXTRA_WAKE);
        if (wake != null) Os.setenv("CROSSPOINT_SIM_WAKE_REASON", wake, true);
        // The simulator's input script, to drive the app from adb in tests.
        String script = getIntent().getStringExtra(EXTRA_SCRIPT);
        if (script != null) Os.setenv("CROSSPOINT_SIM_INPUT_SCRIPT", script, true);

        // The firmware's serial log.
        File log = new File(getExternalFilesDir(null), "log.txt");
        FileDescriptor fd = Os.open(log.getPath(),
                OsConstants.O_WRONLY | OsConstants.O_CREAT | OsConstants.O_TRUNC, 0600);
        Os.dup2(fd, 1);
        Os.dup2(fd, 2);
    }

    // Screen and buttons

    private void addButtons() {
        LinearLayout bar = new LinearLayout(this);
        bar.setId(View.generateViewId());
        bar.setBackgroundColor(Color.rgb(32, 32, 32));
        addKey(bar, "Prev", KeyEvent.KEYCODE_PAGE_UP);
        addKey(bar, "Home", KeyEvent.KEYCODE_H);
        addKey(bar, "Next", KeyEvent.KEYCODE_PAGE_DOWN);
        addKey(bar, "OK", KeyEvent.KEYCODE_ENTER);
        addKey(bar, "Power", KeyEvent.KEYCODE_P);
        addButton(bar, "More").setOnClickListener(this::showMenu);

        RelativeLayout.LayoutParams bottom = new RelativeLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        bottom.addRule(RelativeLayout.ALIGN_PARENT_BOTTOM);
        mLayout.addView(bar, bottom);

        RelativeLayout.LayoutParams above = new RelativeLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        above.addRule(RelativeLayout.ABOVE, bar.getId());
        mSurface.setLayoutParams(above);
    }

    private Button addButton(LinearLayout bar, String label) {
        Button button = new Button(this, null, android.R.attr.borderlessButtonStyle);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextColor(Color.WHITE);
        button.setTextSize(13);
        button.setMaxLines(1);
        button.setPadding(0, 0, 0, 0);
        button.setMinWidth(0);
        button.setMinimumWidth(0);
        button.setFocusable(false);
        bar.addView(button, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        return button;
    }

    /** Down and up reach the firmware as they happen, so long presses work. */
    private void addKey(LinearLayout bar, String label, int keyCode) {
        addButton(bar, label).setOnTouchListener((view, event) -> {
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) {
                view.setPressed(true);
                onNativeKeyDown(keyCode);
            } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                view.setPressed(false);
                onNativeKeyUp(keyCode);
            }
            return true;
        });
    }

    /** The phone's volume keys are the reader's volume keys. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        int code = event.getKeyCode();
        if (code != KeyEvent.KEYCODE_VOLUME_UP && code != KeyEvent.KEYCODE_VOLUME_DOWN) {
            return super.dispatchKeyEvent(event);
        }
        int key = code == KeyEvent.KEYCODE_VOLUME_UP ? KeyEvent.KEYCODE_DPAD_UP : KeyEvent.KEYCODE_DPAD_DOWN;
        if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) onNativeKeyDown(key);
        if (event.getAction() == KeyEvent.ACTION_UP) onNativeKeyUp(key);
        return true;
    }

    /** The reader has no Back key, so Android's leaves the app as Home does. */
    @Override
    public void onBackPressed() {
        moveTaskToBack(true);
    }

    // Menu

    private void showMenu(View anchor) {
        PopupMenu menu = new PopupMenu(this, anchor);
        menu.getMenu().add("Add files").setOnMenuItemClickListener(item -> {
            pickFiles();
            return true;
        });
        menu.getMenu().add("Share screenshot").setOnMenuItemClickListener(item -> {
            shareScreenshot();
            return true;
        });
        menu.getMenu().add("Flash a reader").setOnMenuItemClickListener(item -> {
            startActivity(new Intent(this, FlashActivity.class));
            return true;
        });
        menu.getMenu().add("Restart reader").setOnMenuItemClickListener(item -> {
            restart(null);
            return true;
        });
        menu.getMenu().add("Reset SD card").setOnMenuItemClickListener(item -> {
            confirmReset();
            return true;
        });
        menu.show();
    }

    private void pickFiles() {
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        pick.addCategory(Intent.CATEGORY_OPENABLE);
        pick.setType("*/*");
        pick.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        startActivityForResult(pick, PICK_FILES);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_FILES || result != RESULT_OK || data == null) return;
        List<Uri> files = new ArrayList<>();
        ClipData many = data.getClipData();
        if (many == null) {
            files.add(data.getData());
        } else {
            for (int i = 0; i < many.getItemCount(); i++) files.add(many.getItemAt(i).getUri());
        }
        inBackground(() -> {
            boolean ask = false;
            for (Uri file : files) ask |= card.asksForAudioKind(file);
            if (ask) {
                runOnUiThread(() -> askForAudioKind(files));
            } else {
                copy(files, Card.MUSIC);
            }
        });
    }

    private void askForAudioKind(List<Uri> files) {
        String[] labels = {"Music", "Audiobook"};
        String[] folders = {Card.MUSIC, Card.AUDIOBOOKS};
        new AlertDialog.Builder(this)
                .setTitle("Add the recordings as")
                .setItems(labels, (dialog, which) -> inBackground(() -> copy(files, folders[which])))
                .show();
    }

    private void copy(List<Uri> files, String audioFolder) throws IOException {
        runOnUiThread(() -> Toast.makeText(this, "Copying to the SD card", Toast.LENGTH_SHORT).show());
        card.add(files, audioFolder);
        // The firmware looks for new files when it starts.
        runOnUiThread(() -> restart(null));
    }

    private interface FileWork {
        void run() throws IOException;
    }

    private void inBackground(FileWork work) {
        new Thread(() -> {
            try {
                work.run();
            } catch (IOException | RuntimeException e) {
                Log.e(TAG, "Cannot add files", e);
                runOnUiThread(() -> Toast.makeText(this, "Cannot add the files: " + e.getMessage(),
                        Toast.LENGTH_LONG).show());
            }
        }).start();
    }

    private void shareScreenshot() {
        int[] pixels = panelPixels();
        Bitmap picture = Bitmap.createBitmap(pixels, PANEL_WIDTH, PANEL_HEIGHT, Bitmap.Config.ARGB_8888);
        ContentValues values = new ContentValues();
        values.put(MediaStore.Images.Media.DISPLAY_NAME, "crossguide-" + System.currentTimeMillis() + ".png");
        values.put(MediaStore.Images.Media.MIME_TYPE, "image/png");
        values.put(MediaStore.Images.Media.RELATIVE_PATH, Environment.DIRECTORY_PICTURES + "/Crossguide");
        Uri uri = getContentResolver().insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
        try (OutputStream out = uri == null ? null : getContentResolver().openOutputStream(uri)) {
            if (out == null) throw new IOException("no place to save it");
            picture.compress(Bitmap.CompressFormat.PNG, 100, out);
        } catch (IOException e) {
            Toast.makeText(this, "Cannot save the screenshot: " + e.getMessage(), Toast.LENGTH_LONG).show();
            return;
        }
        Intent send = new Intent(Intent.ACTION_SEND).setType("image/png").putExtra(Intent.EXTRA_STREAM, uri);
        send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        startActivity(Intent.createChooser(send, "Share screenshot"));
    }

    private void confirmReset() {
        new AlertDialog.Builder(this)
                .setTitle("Reset SD card?")
                .setMessage("This deletes the books and settings in this app and puts the sample files back.")
                .setPositiveButton("Reset", (dialog, which) -> {
                    card.markForReset();
                    restart(null);
                })
                .setNegativeButton("Cancel", null)
                .show();
    }

    /** Ends this process and starts a new one. Also called from native code when the reader wakes. */
    void restart(String wakeReason) {
        Intent again = new Intent(this, RestartActivity.class);
        again.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION);
        if (wakeReason != null) again.putExtra(EXTRA_WAKE, wakeReason);
        again.putExtra(RestartActivity.EXTRA_PID, android.os.Process.myPid());
        startActivity(again);
        Runtime.getRuntime().halt(0);
    }
}
