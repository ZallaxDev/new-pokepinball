package dev.zallax.pinball;

import android.content.Context;
import android.media.AudioAttributes;
import android.os.Build;
import android.os.SystemClock;
import android.os.VibrationAttributes;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.view.InputDevice;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * The rumble through Android's vibrators (switch_port/src/nx_rumble.c, which
 * says when, through android_platform.c): the device's own, when the game is
 * played with the finger or with a controller that is part of the device or
 * has no vibrator, and the controllers', which SDL does not reach here.
 *
 * Each time the game's motor starts (and again every 100 ms while it runs
 * on) the vibrator plays a knock, with the media usage (the game usage
 * before Android 13), as a game's vibration is. What a knock is depends on
 * the device's vibrator:
 * - CLICKS: realme's, OPPO's and OnePlus's. Their system says it plays
 *   anything, and does not: on a realme GT Neo 2 (Android 13), measured with
 *   its accelerometer, neither the "thud" and "click" primitives nor a
 *   one-shot of 110 ms or more move the motor at all, whatever dumpsys
 *   says, and each stretch of 15 to 100 ms becomes one click of its own of
 *   some 50 ms, always as strong. So a level is a number of clicks.
 * - PRIMITIVE: a "thud" (a "click" where there is none), at the level's
 *   strength. Phones with a linear motor have them.
 * - AMPLITUDE: a one-shot of 110 ms at the level's strength, cut when the
 *   motor stops, but not before the vibrator has had time to move.
 * - ON_OFF: a vibrator that cannot set its strength: a longer one-shot for a
 *   higher level. (Pulses of 10 ms were too short for a motor to turn.)
 */
final class Rumble {
    static final int NONE = 0, ON_OFF = 1, AMPLITUDE = 2, PRIMITIVE = 3, CLICKS = 4;
    /** Where a knock goes, and what route() answers. */
    static final int DEVICE = 1, PADS = 2;

    private static final int LEAST_MS = 50;
    /** By level, 1 to 3. */
    private static final int[] ON_OFF_MS = {45, 45, 75, 110};
    private static final long[][] CLICK_TIMES = {
        {0, 45}, {0, 45}, {0, 45, 5, 45}, {0, 15, 5, 15, 5, 15, 5, 15, 5, 15}
    };

    private final Vibrator vibrator;
    private final int kind;
    private int primitive;
    private long started;
    private int strengthPlayed;
    /** The connected controllers that have a vibrator, and what they are. A
     * list is never changed once here: the game's thread looks for them, and
     * the activity's stops them. */
    private volatile List<Vibrator> pads = new ArrayList<>();
    private String padNames = "";

    Rumble(Context context) {
        Vibrator found = null;
        if (Build.VERSION.SDK_INT >= 31) {
            VibratorManager manager = (VibratorManager) context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
            if (manager != null) {
                found = manager.getDefaultVibrator();
            }
        } else {
            found = (Vibrator) context.getSystemService(Context.VIBRATOR_SERVICE);
        }
        vibrator = found != null && found.hasVibrator() ? found : null;
        if (vibrator == null) {
            kind = NONE;
        } else if (ownClicks()) {
            kind = CLICKS;
        } else if (Build.VERSION.SDK_INT >= 31
                && vibrator.areAllPrimitivesSupported(VibrationEffect.Composition.PRIMITIVE_THUD)) {
            kind = PRIMITIVE;
            primitive = VibrationEffect.Composition.PRIMITIVE_THUD;
        } else if (Build.VERSION.SDK_INT >= 30
                && vibrator.areAllPrimitivesSupported(VibrationEffect.Composition.PRIMITIVE_CLICK)) {
            kind = PRIMITIVE;
            primitive = VibrationEffect.Composition.PRIMITIVE_CLICK;
        } else {
            kind = vibrator.hasAmplitudeControl() ? AMPLITUDE : ON_OFF;
        }
    }

    private static boolean ownClicks() {
        String maker = Build.MANUFACTURER.toLowerCase(Locale.ROOT);
        return maker.equals("realme") || maker.equals("oppo") || maker.equals("oneplus");
    }

    int kind() {
        return kind;
    }

    /** A controller, as the game counts them: not a keyboard, though Android
     * gives those with arrow keys a D-pad source. */
    static boolean isController(InputDevice device) {
        if (device == null || device.isVirtual()
                || device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC) {
            return false;
        }
        int sources = device.getSources();
        return (sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    /** Part of the device (a handheld console): Android says so, or it has
     * the device's name ("Retroid Pocket Controller" on a "Retroid Pocket 5"). */
    private static boolean isBuiltIn(InputDevice device) {
        if (Build.VERSION.SDK_INT >= 29 && !device.isExternal()) {
            return true;
        }
        String model = Build.MODEL.trim().split("[ _-]")[0].toLowerCase(Locale.ROOT);
        return model.length() >= 4 && device.getName().toLowerCase(Locale.ROOT).contains(model);
    }

    /**
     * The controllers connected now, looked at again, and where their rumble
     * goes: PADS, those with a vibrator; DEVICE, when one is part of the
     * device (it may say that it has a vibrator and do nothing) or none has
     * any; 0 with no controller.
     */
    @SuppressWarnings("deprecation") // (getVibrator: the new one needs Android 12)
    int route() {
        StringBuilder names = new StringBuilder();
        boolean builtIn = false;
        int count = 0;
        List<Vibrator> found = new ArrayList<>();
        stopPads();
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice device = InputDevice.getDevice(id);
            if (!isController(device)) {
                continue;
            }
            Vibrator own = device.getVibrator();
            boolean has = own != null && own.hasVibrator();
            boolean inside = isBuiltIn(device);
            if (has) {
                found.add(own);
            }
            builtIn |= inside;
            names.append(count++ == 0 ? "" : ", ").append('"').append(device.getName()).append("\" (")
                    .append(inside ? "built in, " : "").append(has ? "a vibrator" : "no vibrator").append(')');
        }
        pads = found;
        padNames = names.toString();
        if (count == 0) {
            return 0;
        }
        return (found.isEmpty() ? 0 : PADS) | (builtIn || found.isEmpty() ? DEVICE : 0);
    }

    /** For the log: each controller of the last route(). */
    String padNames() {
        return padNames;
    }

    /** For the log. */
    static String deviceName() {
        return Build.MANUFACTURER + " " + Build.MODEL + ", Android " + Build.VERSION.RELEASE;
    }

    /** A knock, on DEVICE, PADS or both: ms long where the length can be
     * chosen, strength 1 to 255, level 1 (low) to 3 (high). */
    void start(int where, int ms, int strength, int level) {
        if (ms <= 0) {
            return;
        }
        strength = Math.max(1, Math.min(255, strength));
        level = Math.max(1, Math.min(3, level));
        if ((where & PADS) != 0) {
            for (Vibrator pad : pads) {
                play(pad, pad.hasAmplitudeControl()
                        ? VibrationEffect.createOneShot(ms, strength)
                        : VibrationEffect.createOneShot(ON_OFF_MS[level], VibrationEffect.DEFAULT_AMPLITUDE));
            }
        }
        if ((where & DEVICE) == 0 || kind == NONE) {
            return;
        }
        started = SystemClock.uptimeMillis();
        strengthPlayed = strength;
        if (kind == PRIMITIVE) {
            play(vibrator, VibrationEffect.startComposition().addPrimitive(primitive, strength / 255f).compose());
        } else if (kind == AMPLITUDE) {
            play(vibrator, VibrationEffect.createOneShot(ms, strength));
        } else if (kind == CLICKS) {
            play(vibrator, VibrationEffect.createWaveform(CLICK_TIMES[level], -1));
        } else {
            play(vibrator, VibrationEffect.createOneShot(ON_OFF_MS[level], VibrationEffect.DEFAULT_AMPLITUDE));
        }
    }

    private static void play(Vibrator vibrator, VibrationEffect effect) {
        try {
            if (Build.VERSION.SDK_INT >= 33) {
                vibrator.vibrate(effect, VibrationAttributes.createForUsage(VibrationAttributes.USAGE_MEDIA));
            } else {
                vibrator.vibrate(effect, new AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_GAME)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                        .build());
            }
        } catch (RuntimeException e) {
            /* (A vibrator gone or refused: no rumble, the game goes on.) */
        }
    }

    /** The game's motor stopped: what has a strength ends with it, the
     * device's after LEAST_MS; the other knocks play out. */
    void end() {
        for (Vibrator pad : pads) {
            if (pad.hasAmplitudeControl()) {
                cancel(pad);
            }
        }
        if (kind == AMPLITUDE) {
            long left = LEAST_MS - (SystemClock.uptimeMillis() - started);
            if (left > 0 && started != 0) {
                play(vibrator, VibrationEffect.createOneShot(left, strengthPlayed));
            } else {
                cancel(vibrator);
            }
        }
        started = 0;
    }

    /** At once: the game paused, gone or the setting turned off. */
    void stop() {
        started = 0;
        stopPads();
        if (vibrator != null) {
            cancel(vibrator);
        }
    }

    private void stopPads() {
        for (Vibrator pad : pads) {
            cancel(pad);
        }
    }

    private static void cancel(Vibrator vibrator) {
        try {
            vibrator.cancel();
        } catch (RuntimeException e) {
            /* (A controller just gone.) */
        }
    }
}
