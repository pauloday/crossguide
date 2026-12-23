package com.crossguide.simulator;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** The folder that stands in for the SD card. */
final class Card {
    static final String MUSIC = "music";
    static final String AUDIOBOOKS = "audiobooks";

    private static final String SAMPLE = "card.zip";
    private static final List<String> AUDIO = Arrays.asList("mp3", "flac", "m4a", "m4b");
    private static final List<String> CARD_FOLDERS = Arrays.asList(MUSIC, AUDIOBOOKS, "podcasts");

    private final Context context;
    private final File root;
    private final File resetMark;

    Card(Context context) {
        this.context = context;
        File files = context.getExternalFilesDir(null);
        root = new File(files, "sdcard");
        resetMark = new File(files, "reset");
    }

    File root() {
        return root;
    }

    /** The files are in use while the reader runs, so the next start does the work. */
    void markForReset() {
        try {
            new FileOutputStream(resetMark).close();
        } catch (IOException e) {
            throw new IllegalStateException(e);
        }
    }

    void fillIfNew() throws IOException {
        if (resetMark.exists()) {
            delete(root);
            if (!resetMark.delete()) throw new IOException("cannot finish the reset");
        }
        if (root.exists()) return;
        // Unpacked beside it first, so an interrupted first start is done again.
        File part = new File(root.getPath() + ".part");
        delete(part);
        try (InputStream in = context.getAssets().open(SAMPLE)) {
            unzip(in, part);
        }
        if (!part.renameTo(root)) throw new IOException("cannot create " + root);
    }

    /** Whether the person has to say if this is music or an audiobook. */
    boolean asksForAudioKind(Uri file) throws IOException {
        String name = nameOf(file);
        return isZip(name) ? looseAudio(file) : isAudio(name);
    }

    /**
     * Copies files to where the reader looks for them.
     *
     * @param audioFolder "music" or "audiobooks", for audio that does not say itself
     */
    void add(List<Uri> files, String audioFolder) throws IOException {
        List<String> audio = new ArrayList<>();
        for (Uri file : files) {
            String name = nameOf(file);
            if (isAudio(name)) audio.add(name);
        }
        // Several recordings added as an audiobook are its chapters, and a book of chapters is a folder.
        String recordings = audioFolder + "/";
        if (AUDIOBOOKS.equals(audioFolder) && audio.size() > 1) recordings += commonStart(audio) + "/";

        for (Uri file : files) {
            String name = nameOf(file);
            try (InputStream in = open(file)) {
                if (!isZip(name)) {
                    write(in, inside(root, (isAudio(name) ? recordings : folderFor(name)) + name));
                } else if (looseAudio(file)) {
                    unzip(in, inside(root, audioFolder + "/" + withoutExtension(name)));
                } else {
                    unzip(in, root);
                }
            }
        }
    }

    /** A zip of recordings, such as a LibriVox book, unlike one laid out as an SD card. */
    private boolean looseAudio(Uri file) throws IOException {
        boolean audio = false;
        try (ZipInputStream zip = new ZipInputStream(open(file))) {
            for (ZipEntry entry = zip.getNextEntry(); entry != null; entry = zip.getNextEntry()) {
                String name = entry.getName();
                if (CARD_FOLDERS.contains(name.split("/", 2)[0].toLowerCase(Locale.ROOT))) return false;
                audio |= isAudio(name);
            }
        }
        return audio;
    }

    private InputStream open(Uri file) throws IOException {
        InputStream in = context.getContentResolver().openInputStream(file);
        if (in == null) throw new IOException("cannot open " + file);
        return in;
    }

    private static String extension(String name) {
        return name.substring(name.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT);
    }

    private static String withoutExtension(String name) {
        int dot = name.lastIndexOf('.');
        return dot > 0 ? name.substring(0, dot) : name;
    }

    private static boolean isZip(String name) {
        return extension(name).equals("zip");
    }

    private static boolean isAudio(String name) {
        return AUDIO.contains(extension(name));
    }

    /** "Emma 01.mp3" and "Emma 02.mp3" give "Emma". */
    static String commonStart(List<String> names) {
        String start = withoutExtension(names.get(0));
        for (String name : names) {
            while (!name.startsWith(start)) start = start.substring(0, start.length() - 1);
        }
        start = start.replaceAll("[\\s\\d._-]+$", "");
        return start.isEmpty() ? "Audiobook" : start;
    }

    private static String folderFor(String name) {
        switch (extension(name)) {
            case "ttf":
            case "otf":
                return "fonts/";
            case "pwa":
                return "pocketwiki/";
            default:
                return "";
        }
    }

    private String nameOf(Uri file) {
        String name = null;
        String[] columns = {OpenableColumns.DISPLAY_NAME};
        try (Cursor cursor = context.getContentResolver().query(file, columns, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) name = cursor.getString(0);
        }
        if (name == null) name = file.getLastPathSegment();
        return name == null ? "file" : name.replace('/', '_');
    }

    private static void unzip(InputStream in, File folder) throws IOException {
        ZipInputStream zip = new ZipInputStream(in);
        for (ZipEntry entry = zip.getNextEntry(); entry != null; entry = zip.getNextEntry()) {
            File target = inside(folder, entry.getName());
            if (entry.isDirectory()) {
                target.mkdirs();
            } else {
                write(zip, target);
            }
        }
    }

    /** Refuses names that would leave the folder, such as "../x". */
    private static File inside(File folder, String name) throws IOException {
        File target = new File(folder, name).getCanonicalFile();
        if (!target.toPath().startsWith(folder.getCanonicalFile().toPath())) throw new IOException("bad name " + name);
        return target;
    }

    private static void write(InputStream in, File target) throws IOException {
        File parent = target.getParentFile();
        if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("cannot create " + parent);
        try (OutputStream out = new FileOutputStream(target)) {
            byte[] buffer = new byte[65536];
            for (int n = in.read(buffer); n > 0; n = in.read(buffer)) out.write(buffer, 0, n);
        }
    }

    private static void delete(File file) throws IOException {
        File[] children = file.listFiles();
        if (children != null) for (File child : children) delete(child);
        if (file.exists() && !file.delete()) throw new IOException("cannot delete " + file);
    }
}
