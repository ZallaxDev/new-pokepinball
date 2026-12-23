package dev.zallax.pinball;

import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.os.Bundle;
import android.os.Process;
import android.view.Display;
import android.view.InputDevice;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

/**
 * SDL2's activity with the game's libmain.so. What it adds: the screen kept
 * on while playing, and a 60 Hz display mode where the screen offers one
 * (the game runs at 60 frames a second; on a 90 or 120 Hz screen frames
 * would alternate in length).
 */
public class PinballActivity extends SDLActivity {
    private FilePick pick;

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL2", "main"};
    }

    /**
     * Test runs (debug builds only): the game's options from the launching
     * intent, as on the other platforms' command lines:
     * adb shell am start -n dev.zallax.newpokepinball/dev.zallax.pinball.PinballActivity --es args "script=@soak_ruby exit=3600"
     */
    @Override
    protected String[] getArguments() {
        String args = getIntent().getStringExtra("args");
        boolean debuggable = (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        if (!debuggable || args == null || args.trim().isEmpty()) {
            return new String[0];
        }
        return args.trim().split("\\s+");
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        pick = new FilePick(this);
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        preferSixtyHertz();
    }

    /** For the native side, whose threads cannot look classes up by name. */
    public ModelsDownload openDownload(String url, long from, boolean test) {
        return new ModelsDownload(url, from, test);
    }

    /** A new version of the game (UpdateInstall), for the native side too. */
    public void installUpdate(String path, String sha256) {
        UpdateInstall.start(this, path, sha256);
    }

    public int installAnswer() {
        return UpdateInstall.answer();
    }

    /**
     * Controllers connected now, for the native side: what the game is
     * played with changes as soon as one comes or the last one goes.
     * Keyboards do not count, though Android gives those with arrow keys a
     * D-pad source and SDL may open them as controllers.
     */
    public int controllers() {
        int count = 0;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice device = InputDevice.getDevice(id);
            if (device == null || device.isVirtual()
                    || device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC) {
                continue;
            }
            int sources = device.getSources();
            if ((sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) {
                count++;
            }
        }
        return count;
    }

    /** The player's ROM (FilePick), for the native side too. */
    public void pickFile() {
        pick.open();
    }

    public void pickCancel() {
        pick.cancel();
    }

    /** 1 chosen, -1 nothing after all, 0 not yet. */
    public int picked() {
        return pick.state();
    }

    public String pickedPath() {
        return pick.path();
    }

    public String pickedName() {
        return pick.name();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == FilePick.REQUEST) {
            pick.answer(result, data);
        }
    }

    /** The game starts once in a process: the next time it needs a new one. */
    @Override
    protected void onDestroy() {
        boolean over = isFinishing();
        super.onDestroy();
        if (over) {
            Process.killProcess(Process.myPid());
        }
    }

    /* ── Rumble: the phone's vibrator (Rumble.java), for the native side ── */

    private Rumble rumble;

    private Rumble rumble() {
        if (rumble == null) {
            rumble = new Rumble(this);
        }
        return rumble;
    }

    /** Rumble.NONE, ON_OFF, AMPLITUDE or PRIMITIVE. */
    public int rumbleKind() {
        return rumble().kind();
    }

    public void rumbleStart(int ms, int strength, int level) {
        rumble().start(ms, strength, level);
    }

    public void rumbleEnd() {
        rumble().end();
    }

    public void rumbleStop() {
        rumble().stop();
    }

    /** Away from the game, the vibrator stops at once. */
    @Override
    protected void onPause() {
        if (rumble != null) {
            rumble.stop();
        }
        super.onPause();
    }

    private void preferSixtyHertz() {
        Display display = getWindowManager().getDefaultDisplay();
        Display.Mode current = display.getMode();
        Display.Mode best = null;
        for (Display.Mode mode : display.getSupportedModes()) {
            if (mode.getPhysicalWidth() != current.getPhysicalWidth()
                    || mode.getPhysicalHeight() != current.getPhysicalHeight()) {
                continue;
            }
            if (Math.abs(mode.getRefreshRate() - 60f) < 1f) {
                best = mode;
            }
        }
        if (best != null && best.getModeId() != current.getModeId()) {
            WindowManager.LayoutParams params = getWindow().getAttributes();
            params.preferredDisplayModeId = best.getModeId();
            getWindow().setAttributes(params);
        }
    }
}
