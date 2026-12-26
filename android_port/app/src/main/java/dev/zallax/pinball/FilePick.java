package dev.zallax.pinball;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * The player's ROM, chosen in the system's own list of files: no permission is
 * asked for, the game sees that file alone. It is not a path, so it is copied
 * to the cache, for switch_port/src/nx_rom.c to read, and removed after that
 * (android_platform.c asks and is answered, on the game's thread).
 */
final class FilePick {
    static final int REQUEST = 7301;
    /**
     * Room for the 8 MiB ROM plus ZIP container/extra-file overhead (a Stored
     * 8 MiB ROM inside a .zip is slightly larger than 8 MiB + 1 byte).
     */
    private static final int MOST = 16 * 1024 * 1024;

    private static final String PREFIX = "picked.gba";

    private static final int WAITING = 0;
    private static final int CHOSEN = 1;
    private static final int NOTHING = -1;

    private final Activity activity;
    private int state = NOTHING;
    private String name = "";
    private File copy;
    /** Which of the answers is waited for: one that comes late is not taken. */
    private int turn;

    FilePick(Activity activity) {
        this.activity = activity;
        File[] left = activity.getCacheDir().listFiles((folder, file) -> file.startsWith(PREFIX));
        for (File file : left != null ? left : new File[0]) {
            remove(file); // (by a game closed half way)
        }
        copy = new File(activity.getCacheDir(), PREFIX);
    }

    private static void remove(File file) {
        if (file.exists() && !file.delete()) {
            Log.w("new-pokepinball", "the copy of the chosen file stays");
        }
    }

    private synchronized void end(int of, int how, File file, String called) {
        if (of != turn) {
            if (file != null) {
                remove(file);
            }
            return;
        }
        if (file != null) {
            copy = file;
            name = called;
        }
        state = how;
    }

    synchronized void cancel() {
        turn++;
        state = NOTHING;
    }

    synchronized void open() {
        int of = ++turn;
        state = WAITING;
        activity.runOnUiThread(() -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*"); // a .gba has no type of its own
            // (Where it most likely is. A system without it starts elsewhere.)
            intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI, DocumentsContract.buildDocumentUri(
                    "com.android.providers.downloads.documents", "downloads"));
            try {
                activity.startActivityForResult(intent, REQUEST);
            } catch (ActivityNotFoundException e) {
                Log.w("new-pokepinball", "no list of files: " + e);
                end(of, CHOSEN, new File(activity.getCacheDir(), PREFIX + of), ""); // "cannot be opened"
            }
        });
    }

    void answer(int result, Intent data) {
        Uri uri = result == Activity.RESULT_OK && data != null ? data.getData() : null;
        int of;
        synchronized (this) {
            of = turn;
        }
        if (uri == null) {
            end(of, NOTHING, null, "");
            return;
        }
        // (It may have to come from the network.)
        new Thread(() -> {
            File file = new File(activity.getCacheDir(), PREFIX + of);
            try {
                copy(uri, file);
            } catch (IOException | RuntimeException e) {
                // Without the copy, the game says that it cannot be opened.
                Log.w("new-pokepinball", "the chosen file: " + e);
                remove(file);
            }
            end(of, CHOSEN, file, nameOf(uri));
        }, "pick").start();
    }

    private void copy(Uri uri, File file) throws IOException {
        try (InputStream in = activity.getContentResolver().openInputStream(uri);
                OutputStream out = new FileOutputStream(file)) {
            if (in == null) {
                throw new IOException("nothing to read");
            }
            byte[] block = new byte[64 * 1024];
            int left = MOST;
            int n;
            while (left > 0 && (n = in.read(block, 0, Math.min(block.length, left))) >= 0) {
                out.write(block, 0, n);
                left -= n;
            }
        }
    }

    private String nameOf(Uri uri) {
        String[] columns = {OpenableColumns.DISPLAY_NAME};
        try (Cursor cursor = activity.getContentResolver().query(uri, columns, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && cursor.getString(0) != null) {
                return cursor.getString(0);
            }
        } catch (RuntimeException e) {
            Log.w("new-pokepinball", "the chosen file's name: " + e);
        }
        return "";
    }

    /** A chosen file is said once. */
    synchronized int state() {
        int now = state;
        if (now == CHOSEN) {
            state = NOTHING;
        }
        return now;
    }

    synchronized String path() {
        return copy.getPath();
    }

    synchronized String name() {
        return name;
    }
}
