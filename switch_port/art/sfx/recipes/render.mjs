#!/usr/bin/env node
// Renders the menu/UI family in ui-family.ts to 48 kHz, 16-bit mono WAVs.
//
//   node --experimental-strip-types switch_port/art/sfx/recipes/render.mjs \
//        --lumina /path/to/lumina-sfx --out switch_port/art/sfx [--qa]
//
// --lumina  a checkout of Lumina SFX (tested at commit 81939e5, v1.5.0)
// --qa      also run Lumina's recipe QA (qa/check-recipe.mjs, 4 seeds) on every cue
import { mkdir, writeFile } from 'node:fs/promises';
import { join, resolve, dirname } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';

const { values: v } = parseArgs({ options: {
  lumina: { type: 'string' }, out: { type: 'string' }, qa: { type: 'boolean' }, only: { type: 'string' },
} });
if (!v.lumina || !v.out) throw Error('Usage: render.mjs --lumina <lumina-sfx dir> --out <dir> [--qa] [--only id,id]');
const lumina = resolve(v.lumina);
const load = (p) => import(pathToFileURL(join(lumina, p)).href);

const dsp = await load('engine/dsp.ts');
const { renderSound, activeRms, DEFAULT_SEED } = await load('engine/render.ts');
const { encodeWav } = await load('engine/wav.ts');
const { sweepAudio } = await load('recipes/_shared/editor-sweep.ts');
const { family } = await import(pathToFileURL(join(dirname(fileURLToPath(import.meta.url)), 'ui-family.ts')).href);

const RATE = 48000;
const FIXED_LENGTH = new Set(['wipe_in', 'wipe_out', 'ui_hold']); // timed to animations
const db = (x) => 20 * Math.log10(Math.max(x, 1e-9));
const out = resolve(v.out);
await mkdir(out, { recursive: true });
const only = v.only ? new Set(v.only.split(',')) : null;

const rows = [];
let failed = 0;
for (const { file, peakDb, recipe } of family({ dsp, sweepAudio })) {
  if (only && !only.has(file)) continue;
  if (v.qa) {
    const { checkRecipe } = await load('qa/check-recipe.mjs');
    const qa = await checkRecipe(recipe, { bothLevels: true });
    if (!qa.pass) {
      failed++;
      console.error(file, 'QA failed:', JSON.stringify(qa.variants.filter((x) => !x.pass).map((x) =>
        Object.fromEntries(Object.entries(x.checks ?? { error: x.error }).filter(([, c]) => c && c.pass === false))), null, 0));
    }
  }
  let x = renderSound(recipe, { seed: DEFAULT_SEED }, RATE);
  let peak = 0;
  for (const s of x) peak = Math.max(peak, Math.abs(s));
  if (!FIXED_LENGTH.has(file)) {
    // Trim the tail where it falls 60 dB below the peak, then fade the last 6 ms.
    const floor = peak * 10 ** (-60 / 20);
    let end = x.length;
    while (end > 1 && Math.abs(x[end - 1]) < floor) end--;
    end = Math.min(x.length, end + Math.round(0.002 * RATE));
    x = x.slice(0, end);
    const fade = Math.min(Math.round(0.006 * RATE), end >> 1);
    for (let i = 0; i < fade; i++) x[end - 1 - i] *= 0.5 - 0.5 * Math.cos(Math.PI * i / fade);
  }
  const gain = 10 ** (peakDb / 20) / peak;
  for (let i = 0; i < x.length; i++) x[i] *= gain;
  const wav = Buffer.from(encodeWav(x, RATE));
  await writeFile(join(out, file + '.wav'), wav);
  // Measure what was written (after 16-bit quantisation).
  const pcm = new Int16Array(wav.buffer, wav.byteOffset + 44, (wav.length - 44) / 2);
  const f = Float32Array.from(pcm, (s) => s / 32768);
  let p = 0, sum = 0;
  for (const s of f) { p = Math.max(p, Math.abs(s)); sum += s * s; }
  rows.push({ file: file + '.wav', ms: Math.round(f.length / RATE * 1000), peakDbfs: +db(p).toFixed(1),
    rmsDbfs: +db(Math.sqrt(sum / f.length)).toFixed(1), activeRmsDbfs: +db(activeRms(f, RATE)).toFixed(1),
    firstSample: pcm[0], bytes: wav.length });
}
console.table(rows);
console.log('total bytes', rows.reduce((a, r) => a + r.bytes, 0));
if (failed) process.exitCode = 1;
