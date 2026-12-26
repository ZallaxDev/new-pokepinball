package dev.zallax.pinball;

import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.os.Build;
import android.os.Bundle;
import android.os.Process;
import android.view.Display;
import android.view.InputDevice;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

/**
 * SDL2's activity with the game's libmain.so. What it adds: the screen kept
 * on while playing, and a 60 Hz display mode where the screen offers one
 * (the game runs at 60 frames a second; on a 90 or 120 Hz screen frames
 * would alternate in length). And Android's bars kept hidden (keepBarsHidden).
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
        if (!debuggable() || args == null || args.trim().isEmpty()) {
            return new String[0];
        }
        return args.trim().split("\\s+");
    }

    private boolean debuggable() {
        return (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
    }

    /**
     * Test runs too: how the screen is held, whatever the phone's sensor says
     * (ActivityInfo's values: --ei orientation 0 lying, 1 standing). adb
     * cannot turn every phone's screen.
     */
    @Override
    public void setRequestedOrientation(int orientation) {
        super.setRequestedOrientation(debuggable() ? getIntent().getIntExtra("orientation", orientation) : orientation);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        pick = new FilePick(this);
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        preferSixtyHertz();
        keepBarsHidden();
    }

    /**
     * Coming back to the game, Android sometimes shows its bars again: black
     * bands over the top and the bottom of the picture. SDL hides them once,
     * two seconds later, with flags that Android may not heed, and then they
     * stay. So they are hidden again whenever the window is told that they
     * show. (Bars swiped in for a moment are not told of: they go by
     * themselves. Before Android 11, SDL's way is the only one.)
     */
    private void keepBarsHidden() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            return;
        }
        View decor = getWindow().getDecorView();
        decor.setOnApplyWindowInsetsListener((view, insets) -> {
            if (insets.isVisible(WindowInsets.Type.statusBars())
                    || insets.isVisible(WindowInsets.Type.navigationBars())) {
                view.post(this::hideBars); // not from inside the answer to the insets
            }
            return view.onApplyWindowInsets(insets);
        });
    }

    private void hideBars() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            return;
        }
        WindowInsetsController bars = getWindow().getInsetsController();
        if (bars != null && hasWindowFocus()) {
            bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            bars.hide(WindowInsets.Type.systemBars());
        }
    }

    /** What was asked without the focus may have been lost: once more. */
    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            hideBars();
        }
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
            if (Rumble.isController(InputDevice.getDevice(id))) {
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

    /* ── Rumble: Android's vibrators (Rumble.java), for the native side ── */

    private Rumble rumble;

    private Rumble rumble() {
        if (rumble == null) {
            rumble = new Rumble(this);
        }
        return rumble;
    }

    /** Rumble.NONE, ON_OFF, AMPLITUDE, PRIMITIVE or CLICKS. */
    public int rumbleKind() {
        return rumble().kind();
    }

    /** Where the controllers' goes (Rumble.DEVICE, PADS), looked at again. */
    public int rumbleRoute() {
        return rumble().route();
    }

    public String rumblePads() {
        return rumble().padNames();
    }

    public String rumbleDevice() {
        return Rumble.deviceName();
    }

    public void rumbleStart(int where, int ms, int strength, int level) {
        rumble().start(where, ms, strength, level);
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
