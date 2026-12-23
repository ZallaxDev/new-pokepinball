package dev.zallax.pinball;

import android.content.Context;
import android.media.AudioAttributes;
import android.os.Build;
import android.os.VibrationAttributes;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;

/**
 * The phone's own vibrator, for the rumble when the game is played with the
 * finger (switch_port/src/nx_rumble.c, through android_platform.c).
 *
 * Each time the game's motor starts (and again every 100 ms while it runs
 * on) the vibrator plays a knock, with the media usage (the game usage
 * before Android 13), as a game's vibration is. What a knock is depends on
 * the vibrator, best first:
 * - a "thud" primitive (a "click" where there is none), at the level's
 *   strength. Phones with a linear motor have them, and some replace a plain
 *   one-shot with an effect of their own at one fixed strength, which would
 *   make the levels the same.
 * - a one-shot of 110 ms, cut when the motor stops, at the level's strength.
 * - on a vibrator that cannot set its strength, pulses of on and off: a
 *   lower level is on for less of each pulse.
 */
final class Rumble {
    static final int NONE = 0, ON_OFF = 1, AMPLITUDE = 2, PRIMITIVE = 3;

    private final Vibrator vibrator;
    private final int kind;
    private int primitive;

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

    int kind() {
        return kind;
    }

    /** A knock: ms long where the length can be chosen, strength 1 to 255,
     * level 1 (low) to 3 (high). */
    void start(int ms, int strength, int level) {
        if (kind == NONE || ms <= 0) {
            return;
        }
        strength = Math.max(1, Math.min(255, strength));
        VibrationEffect effect;
        if (kind == PRIMITIVE) {
            effect = VibrationEffect.startComposition().addPrimitive(primitive, strength / 255f).compose();
        } else if (kind == AMPLITUDE) {
            effect = VibrationEffect.createOneShot(ms, strength);
        } else if (level >= 3) {
            effect = VibrationEffect.createOneShot(ms, VibrationEffect.DEFAULT_AMPLITUDE);
        } else {
            /* Pulses of 20 ms: on for 10 (low) or 15 (medium) of them. */
            int on = level <= 1 ? 10 : 15;
            int count = Math.max(1, ms / 20);
            long[] timings = new long[count * 2];
            for (int i = 0; i < count; i++) {
                timings[i * 2] = i == 0 ? 0 : 20 - on;
                timings[i * 2 + 1] = on;
            }
            effect = VibrationEffect.createWaveform(timings, -1);
        }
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

    /** The game's motor stopped: a one-shot ends with it; a primitive, a
     * knock of its own, plays out. */
    void end() {
        if (kind != PRIMITIVE) {
            stop();
        }
    }

    /** At once: the game paused, gone or the setting turned off. */
    void stop() {
        if (vibrator != null) {
            vibrator.cancel();
        }
    }
}
