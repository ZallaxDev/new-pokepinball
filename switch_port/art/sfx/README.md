# Menu / UI sounds

New sounds for the moments of the new frontend menus (Switch, PC, Android) that the
GBA game has no sound for: tabs, toggles, sliders/steppers, hold-to-confirm and the
Pokéball screen wipe. Everything else (cursor moves, confirm, back, errors, shop,
coins, dialogs, name entry, the hold's completion) uses the game's own sounds.

The cues are soft, short, rounded digital pops with a little body, tuned to one
D-major pentatonic palette so they read as one family; a faint odd harmonic gives them
some of the brightness of the GBA's square-wave menu blips without their edge. They are
meant to sit under the game's music and GBA effects.

All 7 cues are **synthesized**: no recorded material is used. They were made with
Lumina SFX v1.5.0 (commit `81939e5`): its DSP primitives (`engine/dsp.ts`), its editor
sweep (`recipes/_shared/editor-sweep.ts`, used without its optional friction recording)
and its renderer/master (`engine/render.ts`, `engine/wav.ts`). Nothing from
`engine/hrtf/` (Apache-2.0) is used.

Format: WAV, 48 kHz, 16-bit PCM, mono. Attack at sample 0 except `wipe_in`, which swells.
Tails trimmed at -60 dB below the peak and faded (6 ms), except the three cues timed to
animations (`ui_hold`, `wipe_in`, `wipe_out`), which keep their exact length.
Total: 254 KB.

## Cues

Levels as written (after 16-bit quantisation). RMS is over the whole file; "active RMS"
is Lumina's gated measure (quiet tail blocks ignored), closer to perceived loudness.

| File | Use | Length | Peak dBFS | RMS dBFS | Active RMS dBFS | Built from |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| `ui_tab.wav` | switch tab (L/R, tab click, Pokédex filter, high-score board) | 154 ms | -6.0 | -19.9 | -15.9 | rising noise flick 1.8-6.5 kHz + pop F#6 |
| `ui_toggle_on.wav` | switch turned on | 159 ms | -6.0 | -18.3 | -16.3 | pop voice, F#5 -> D6 |
| `ui_toggle_off.wav` | switch turned off | 148 ms | -7.0 | -19.8 | -18.1 | pop voice, D6 -> F#5 |
| `ui_slider.wav` | one slider / stepper / segment step | 44 ms | -13.0 | -25.9 | -22.5 | pop voice, A6, 7 ms decay |
| `ui_hold.wav` | hold-to-confirm, ~1.4 s (cut on release) | 1400 ms | -5.0 | -17.4 | -17.4 | sine A4 -> A6 (exponential), quickening tremolo, accelerating pop ticks |
| `wipe_in.wav` | Pokéball wipe part 1 (0.42 s, swell ends at 0.42 s) | 420 ms | -4.0 | -20.4 | -19.5 | editor sweep 0.9-5 kHz rising, apex 0.97 + spinning tone 330 -> 1320 Hz |
| `wipe_out.wav` | Pokéball wipe part 2 (0.38 s) | 380 ms | -5.0 | -20.3 | -15.4 | pop A5 sliding to D5 + editor sweep falling, apex 0.04 |

The frequent cue (`ui_slider`) is kept about 7 dB under the others.

Every parameter (pitches, decays, harmonics, timing, peak target) is in
[`recipes/ui-family.ts`](recipes/ui-family.ts), one `cue(...)` per file. The family
voice is `pop()`: a sine with a 1.2 ms rounded attack, exponential decay, a short pitch
settle from above (`bend`, `glide`), optional 2nd/3rd harmonics and a 2.76x "glass"
partial, plus a 2 ms band-passed noise contact (Lumina `punch`).

## Sources and licences

| Cue | Source recordings | Licence of the sound |
| --- | --- | --- |
| all 7 | none (fully synthesized) | Lumina Open Game Audio License 1.0 (derived from Lumina recipes and shared models) |

No third-party recording is involved, so there are no CC0/CC-BY/NC/SA terms to track.

## Render

Needs Node 22.12+ (tested on Node 26) and a checkout of Lumina SFX; no `npm install`.

```sh
git clone <lumina-sfx repository> /path/to/lumina-sfx   # tested at 81939e5 (v1.5.0)
node --experimental-strip-types switch_port/art/sfx/recipes/render.mjs \
     --lumina /path/to/lumina-sfx --out switch_port/art/sfx --qa
```

`--only ui_tab,ui_slider` renders a subset. The render is deterministic (fixed seed
104729): re-rendering gives byte-identical files. `--qa` also runs Lumina's recipe QA
(4 seeds at 44.1 kHz, both level profiles). All cues pass except `wipe_in`, which fails
the onset check on purpose: it is a swell, not a hit.

Pipeline per cue: Lumina `renderSound` at 48 kHz (onset alignment, 0.2 ms de-click,
22 ms end taper, RMS master at -30 dBFS so its soft knee never engages), tail trim,
then a fixed gain to the cue's peak target, then 16-bit WAV.

## Licence summary

- **Sounds**: Lumina Open Game Audio License 1.0. Shipping these WAVs inside the game
  (any platform, commercial or not) is allowed; no credit is required (a mention of
  Lumina SFX is appreciated). **Not allowed**: redistributing them, or a collection of
  Lumina-derived sounds, as a sound pack, sample library, training dataset or agent
  skill, free or paid, modified or not. So this folder must not be published on its own
  as an asset pack; it ships only as part of the game.
- **Code**: Lumina's engine and scripts are MIT (Copyright (c) 2026 LuminaBench
  contributors). `render.mjs` only imports them at build time; no Lumina code ships in
  the game. `ui-family.ts` adapts small pieces of Lumina code (see its header), so it
  keeps the MIT notice. If the Lumina runtime is ever bundled, include its MIT text.
- `engine/hrtf/` (Apache-2.0) is not used.
