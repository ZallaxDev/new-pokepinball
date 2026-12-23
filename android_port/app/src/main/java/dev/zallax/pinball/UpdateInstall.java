package dev.zallax.pinball;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentSender;
import android.content.pm.PackageInstaller;
import android.os.Build;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.lang.ref.WeakReference;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

/**
 * A new version of the game handed to Android's installer, for
 * switch_port/src/nx_update.c (android_platform.c calls it). Android asks the
 * player, refuses an APK that is not signed with this one's key, and closes
 * the game as it installs. What is installed is checked again as it is read:
 * on old systems other apps can write where it was downloaded.
 */
public final class UpdateInstall implements Runnable {
    private static final String TAG = "new-pokepinball";

    /** 0: on its way, or waiting for the player; -1: not installed. */
    private static volatile int answer;
    /** Which try the answer is of, and its session: one given up answers too. */
    private static volatile int turn;
    private static volatile int current = -1;
    private static WeakReference<Activity> asker = new WeakReference<>(null);

    private final Activity activity;
    private final String path;
    private final String sha256;
    private final int mine;

    private UpdateInstall(Activity activity, String path, String sha256) {
        this.activity = activity;
        this.path = path;
        this.sha256 = sha256;
        this.mine = turn;
    }

    static void start(Activity activity, String path, String sha256) {
        turn++;
        current = -1;
        answer = 0;
        asker = new WeakReference<>(activity);
        new Thread(new UpdateInstall(activity, path, sha256), "update-install").start();
    }

    static int answer() {
        return answer;
    }

    @Override
    public void run() {
        PackageInstaller installer = activity.getPackageManager().getPackageInstaller();
        int id = -1;
        try {
            for (PackageInstaller.SessionInfo old : installer.getMySessions()) {
                installer.abandonSession(old.getSessionId());
            }
            PackageInstaller.SessionParams params =
                    new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            params.setAppPackageName(activity.getPackageName());
            params.setSize(new File(path).length());
            id = installer.createSession(params);
            try (PackageInstaller.Session session = installer.openSession(id)) {
                copy(session);
                if (mine != turn) {
                    throw new IOException("asked again meanwhile");
                }
                current = id;
                session.commit(answerTo(id));
            }
        } catch (IOException | RuntimeException | NoSuchAlgorithmException e) {
            Log.i(TAG, "update: " + e);
            if (id >= 0) {
                try {
                    installer.abandonSession(id);
                } catch (RuntimeException gone) {
                    // It is over already.
                }
            }
            if (mine == turn) {
                answer = -1;
            }
        }
    }

    private void copy(PackageInstaller.Session session) throws IOException, NoSuchAlgorithmException {
        MessageDigest sum = MessageDigest.getInstance("SHA-256");
        try (InputStream in = new FileInputStream(path);
             OutputStream out = session.openWrite("base.apk", 0, new File(path).length())) {
            byte[] block = new byte[64 * 1024];
            int n;
            while ((n = in.read(block)) > 0) {
                sum.update(block, 0, n);
                out.write(block, 0, n);
            }
            session.fsync(out);
        }
        StringBuilder hex = new StringBuilder();
        for (byte b : sum.digest()) {
            hex.append(String.format("%02x", b));
        }
        if (!hex.toString().equals(sha256)) {
            throw new IOException("the APK is not the one that was checked");
        }
    }

    /** The installer fills in its answer, so it must be changeable; the
     *  receiver is named and not open to other apps. */
    private IntentSender answerTo(int id) {
        int flags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            flags |= PendingIntent.FLAG_MUTABLE;
        }
        return PendingIntent.getBroadcast(activity, id, new Intent(activity, Answer.class), flags).getIntentSender();
    }

    /** What the installer says (AndroidManifest.xml: not exported). */
    public static final class Answer extends BroadcastReceiver {
        @Override
        @SuppressWarnings("deprecation")
        public void onReceive(Context context, Intent intent) {
            if (intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1) != current) {
                return;
            }
            int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
            if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                Intent question = intent.getParcelableExtra(Intent.EXTRA_INTENT);
                Activity activity = asker.get();
                if (question != null && activity != null) {
                    // In a task of its own (the game is singleInstance): one left there
                    // by the last try, on the permission's page, would come up instead.
                    question.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
                    try {
                        activity.startActivity(question);
                        return;
                    } catch (RuntimeException e) {
                        Log.i(TAG, "update: " + e);
                    }
                }
                answer = -1;
            } else if (status != PackageInstaller.STATUS_SUCCESS) {
                Log.i(TAG, "update: not installed (" + status + "): "
                        + intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
                answer = -1;
            }
        }
    }
}
