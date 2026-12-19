// Menu/UI sound family for the Switch / PC / Android frontend.
//
// Only the cues the GBA game has no sound for (tab, toggles, slider,
// hold-to-confirm, screen wipe); everything else uses the game's own sounds.
//
// Every cue is synthesized (no recordings) with Lumina SFX's DSP primitives
// (engine/dsp.ts) and its editor sweep (recipes/_shared/editor-sweep.ts). The Lumina modules are passed in by
// render.mjs so this file does not hard-code where the Lumina checkout lives.
//
// One voice carries the family: a rounded sine "pop" with a short upward
// pitch settle and a faint 2nd harmonic (modelled on Lumina's
// soft-touch-acknowledgement), plus a tiny band-passed noise contact.
// Pitches come from one D-major pentatonic palette so cues sit together; a
// faint odd harmonic (h3) gives the short pops some of the brightness of the
// GBA's square-wave menu blips without their edge.
//
// Parts of this file adapt Lumina SFX code (the pop envelope from
// recipes/soft-touch-acknowledgement.ts, the swept band-pass from
// recipes/_shared/editor-sweep.ts): Copyright (c) 2026 LuminaBench
// contributors, MIT License (see README.md next to the WAVs). The rendered
// sounds fall under the Lumina Open Game Audio License 1.0.

type Lumina = { dsp: any; sweepAudio: any };
type Ctx = { sampleRate: number; frames: number; random(): number };
export type Cue = { file: string; peakDb: number; source: string; recipe: any };

// D major pentatonic palette (Hz).
const N = {
  A4: 440, D5: 587.33, E5: 659.26, Fs5: 739.99, A5: 880, B5: 987.77,
  D6: 1174.66, E6: 1318.51, Fs6: 1479.98, A6: 1760, B6: 1975.53, D7: 2349.32,
};

export function family(L: Lumina): Cue[] {
  const { punch, layer, mix, tone, noise } = L.dsp;

  // The family voice. `bend` > 0 starts above the note and settles onto it
  // (a soft "plip"), `bend` < 0 starts below. `click` adds a contact.
  type Pop = { hz: number; decay: number; attack?: number; bend?: number; glide?: number;
    h2?: number; h3?: number; bell?: number; click?: number; gain?: number; to?: number; slide?: number };
  function pop(ctx: Ctx, out: Float32Array, at: number, p: Pop) {
    const { hz, decay, attack = 0.0012, bend = 0.06, glide = 0.006, h2 = 0.14, h3 = 0,
      bell = 0, click = 0.25, gain = 1, to, slide = 0.05 } = p;
    layer(ctx, out, at, Math.min(decay * 9, 2), (v: Ctx) => {
      const jitter = 0.998 + 0.004 * v.random();
      const pitch = (t: number) => {
        const base = to === undefined ? hz : to + (hz - to) * Math.exp(-t / slide);
        return base * jitter * (1 + bend * Math.exp(-t / glide));
      };
      const rise = (t: number) => Math.sin(0.5 * Math.PI * Math.min(1, t / attack)) ** 2;
      const s = tone(v, pitch, (t: number) => rise(t) * Math.exp(-t / decay));
      if (h2) mix(s, tone(v, (t: number) => 2 * pitch(t), (t: number) => rise(t) * Math.exp(-t / (decay * 0.45))), h2);
      if (h3) mix(s, tone(v, (t: number) => 3 * pitch(t), (t: number) => rise(t) * Math.exp(-t / (decay * 0.3))), h3);
      // A glassy inharmonic partial for chimes and coins.
      if (bell) mix(s, tone(v, (t: number) => 2.76 * pitch(t), (t: number) => rise(t) * Math.exp(-t / (decay * 0.5))), bell);
      if (click) mix(s, punch(v, [
        { color: 'pink', kind: 'bandpass', hz: Math.min(hz * 2.4, 9000), q: 1.1, gain: 0.9, attack: 0.0004, decay: 0.0022 },
        { color: 'white', kind: 'highpass', hz: 3800, gain: 0.25, attack: 0.0003, decay: 0.0011 },
      ]), click);
      return s;
    }, gain);
  }

  // A filtered-noise air layer (the whoosh material of the family): pink noise
  // through a state-variable band-pass whose centre glides from fromHz to toHz,
  // as in Lumina's editor sweep.
  function air(ctx: Ctx, out: Float32Array, at: number, dur: number, fromHz: number, toHz: number,
    shape: (u: number) => number, gain: number, q = 0.9) {
    layer(ctx, out, at, dur, (v: Ctx) => {
      const src = noise(v.random, 'pink');
      const s = new Float32Array(v.frames);
      let ic1 = 0, ic2 = 0;
      const k = 1 / q;
      for (let i = 0; i < s.length; i++) {
        const u = i / Math.max(1, s.length - 1);
        const g = Math.tan(Math.PI * Math.min(fromHz * (toHz / fromHz) ** u, v.sampleRate * 0.43) / v.sampleRate);
        const a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const x = src();
        const v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
        s[i] = v1 * shape(u);
      }
      return s;
    }, gain);
  }

  const base = {
    category: 'Footsteps & UI', isolation: 'isolated', loopable: false, mixRole: 'interface',
    perspective: 'local interface', targetRmsDbfs: -30,
    params: { pressure: { label: 'Pressure', min: 0, max: 1, default: 0.55 } },
  };
  const cue = (file: string, peakDb: number, source: string, durationSec: number,
    tags: string[], render: (ctx: Ctx, p: number) => Float32Array, extra: object = {}): Cue => ({
    file, peakDb, source,
    recipe: { ...base, id: 'pinball-' + file.replace(/_/g, '-'), name: file, tags, durationSec, ...extra,
      render(ctx: Ctx, { params }: any) { return render(ctx, params.pressure); } },
  });
  const buf = (ctx: Ctx) => new Float32Array(ctx.frames);

  return [
    cue('ui_tab', -6, 'custom pop voice + air flick', 0.16, ['menu', 'tab', 'flick'], (ctx) => {
      const o = buf(ctx);
      air(ctx, o, 0, 0.09, 1800, 6500, (u) => Math.sin(Math.PI * Math.min(1, u * 1.6)) ** 2 * (1 - u), 0.55, 1.2);
      pop(ctx, o, 0.035, { hz: N.Fs6, decay: 0.024, bend: 0.08, h2: 0.08, h3: 0.05, click: 0.2, gain: 0.7 });
      return o;
    }),

    cue('ui_toggle_on', -6, 'custom pop voice', 0.16, ['menu', 'toggle', 'on'], (ctx) => {
      const o = buf(ctx);
      pop(ctx, o, 0, { hz: N.Fs5, decay: 0.016, bend: 0.05, h2: 0.18, h3: 0.06, click: 0.35, gain: 0.75 });
      pop(ctx, o, 0.03, { hz: N.D6, decay: 0.032, bend: 0.1, h2: 0.12, h3: 0.06, click: 0.12 });
      return o;
    }),

    cue('ui_toggle_off', -7, 'custom pop voice', 0.15, ['menu', 'toggle', 'off'], (ctx) => {
      const o = buf(ctx);
      pop(ctx, o, 0, { hz: N.D6, decay: 0.014, bend: 0.03, h2: 0.1, h3: 0.06, click: 0.3, gain: 0.7 });
      pop(ctx, o, 0.03, { hz: N.Fs5, decay: 0.028, bend: -0.03, h2: 0.16, h3: 0.06, click: 0.1 });
      return o;
    }),

    cue('ui_slider', -13, 'custom pop voice', 0.05, ['menu', 'slider', 'step'], (ctx) => {
      const o = buf(ctx);
      pop(ctx, o, 0, { hz: N.A6, decay: 0.007, bend: 0.05, glide: 0.002, h2: 0.05, h3: 0.04, click: 0.3 });
      return o;
    }),

    cue('ui_hold', -5, 'custom rising tone + pop ticks', 1.4, ['menu', 'hold', 'charge'], (ctx) => {
      const o = buf(ctx);
      const T = 1.4;
      // Exponential pitch rise A4 -> A6, with a gentle tremolo that quickens like a filling gauge.
      const f = (t: number) => N.A4 * 4 ** (t / T);
      let trem = 0;
      const lvl = (t: number) => {
        trem += 2 * Math.PI * (7 + 14 * (t / T)) / ctx.sampleRate;
        const swell = 0.35 + 0.65 * (t / T) ** 0.8;
        const fadeIn = Math.min(1, t / 0.012);
        return fadeIn * swell * (0.82 + 0.18 * Math.sin(trem));
      };
      const s = tone(ctx, f, lvl);
      mix(s, tone(ctx, (t: number) => 2 * f(t), (t: number) => 0.12 * Math.min(1, t / 0.012) * (t / T)), 1);
      mix(o, s, 0.5);
      // Ticks every step, accelerating, on the same palette notes.
      let t = 0, step = 0.16;
      while (t < T - 0.05) {
        pop(ctx, o, t, { hz: f(t) * 2, decay: 0.012, bend: 0.06, h2: 0.05, h3: 0.04, click: 0.15, gain: 0.32 + 0.3 * (t / T) });
        t += step; step = Math.max(0.065, step * 0.86);
      }
      return o;
    }),

    // Part 1: the ball spins in and grows to cover the screen; the swell ends at 0.42 s.
    cue('wipe_in', -4, 'editor sweep (glass-edge texture, rising) + custom spin tone', 0.42, ['transition', 'whoosh', 'rise'], (ctx) => {
      const o = buf(ctx);
      const sw = L.sweepAudio(ctx, 0.5, 0, { lowHz: 900, highHz: 5000, grainHz: 120, grainDepth: 0.1, air: 0.03, body: 1.0 },
        { duration: 0.42, apex: 0.97, reverse: false, echo: 0 });
      mix(o, sw, 0.9);
      // Spin: a rising tone whose amplitude flutters faster as it grows.
      let ph = 0;
      const spin = tone(ctx, (t: number) => 330 * 4 ** (t / 0.42), (t: number) => {
        ph += 2 * Math.PI * (9 + 30 * (t / 0.42)) / ctx.sampleRate;
        return (t / 0.42) ** 1.6 * (0.6 + 0.4 * Math.sin(ph));
      });
      mix(o, spin, 0.18);
      // Short fade to zero at the very end so part 2 can start on the next sample.
      const n = Math.round(0.004 * ctx.sampleRate);
      for (let i = 0; i < n; i++) o[o.length - 1 - i] *= i / n;
      return o;
    }, { immediateOnset: false }),

    // Part 2: airy release with a pop at the start, decaying as the new screen shows.
    cue('wipe_out', -5, 'custom pop + editor sweep (soft-air texture, falling)', 0.38, ['transition', 'reveal', 'release'], (ctx) => {
      const o = buf(ctx);
      pop(ctx, o, 0, { hz: N.A5, to: N.D5, slide: 0.02, decay: 0.05, bend: 0.1, h2: 0.2, click: 0.5, gain: 0.8 });
      const sw = L.sweepAudio(ctx, 0.5, 1, { lowHz: 500, highHz: 5200, grainHz: 6, grainDepth: 0.08, air: 0.04, body: 1.6 },
        { duration: 0.38, apex: 0.04, reverse: true, echo: 0.03 });
      mix(o, sw, 0.9);
      return o;
    }),
  ];
}
