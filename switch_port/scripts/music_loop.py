#!/usr/bin/env python3
"""Finds where a song loops, by listening to it (MUSIC.md).

  music_loop.py TRACK...            writes TRACK's .loop beside it, if it has none
  music_loop.py --force TRACK...    writes it again
  music_loop.py --check TRACK...    how clean the seam of its .loop is
  music_loop.py --seam OUT.wav TRACK  the seam to listen to: the seconds before
                                    the loop's end, then on from its start

TRACK is an audio file ffmpeg reads (Ogg Vorbis, FLAC, WAV). The song is
expected to go on past its loop's end with its loop played again, at least a
few seconds of it (a whole second time round is best), as most game music is
exported: the loop is then found where the end of the song repeats an earlier
part.

  1. Each 21 ms of the song as its energy in 48 bands. For every lag, the
     stretch where the song matches itself that much later: the lag whose
     matching copy ends latest in the song (the second time round goes on to
     the end, or to the fade) is the loop's length, to the 21 ms.
  2. Its length to the sample: the waveform there against itself that much
     later (cross-correlation).
  3. Where to cut: on a beat (from the onsets' tempo and phase) inside the
     repeated part, the one where the two sides of the seam differ least,
     a little before its onset.

A song with nothing repeated is matched by its last seconds against an
earlier part (its end then goes on from where that part ends): written with
`method = end`, to be checked by ear. A song shorter than MIN_LOOP, or with no
match, plays once (`loop = none`).

The .loop file is plain text, to be corrected by hand: frames of the
recording at its own rate, counted from 0. music_pack.py reads loop_start,
loop_end (or `loop = none`) and gain_db; the rest is for people.
"""
import argparse
import os
import subprocess
import sys

import numpy as np

HOP_S = 0.0213          # feature hop, seconds (1024 at 48 kHz)
MIN_LOOP = 3.0          # the shortest loop, seconds
MIN_RUN = 3.0           # the least of a repeat to trust, seconds
# The level the songs are brought to, as RMS dBFS over the loop: the original
# songs' in the game's mix (its tables' music, measured in a recording of the
# port at full volume), so that a remastered song sits as the original did
# beside the game's sounds.
TARGET_RMS_DB = -23.0


def decode(path):
    """(rate, float32 frames x 2) of any file ffmpeg reads."""
    probe = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'a:0', '-show_entries',
                            'stream=sample_rate', '-of', 'csv=p=0', path], capture_output=True, text=True)
    if probe.returncode != 0 or not probe.stdout.strip():
        sys.exit(f'{path}: not an audio file ffmpeg reads ({probe.stderr.strip()})')
    rate = int(probe.stdout.strip().split(',')[0])
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-f', 'f32le', '-ac', '2', '-ar', str(rate), '-'],
                         capture_output=True)
    if raw.returncode != 0:
        sys.exit(f'{path}: {raw.stderr.decode().strip()}')
    return rate, np.frombuffer(raw.stdout, dtype='<f4').reshape(-1, 2).copy()


def features(mono, rate, hop):
    """Log band energies, z-scored per band: frames x 48."""
    win = 2 * hop
    n = (len(mono) - win) // hop + 1
    if n < 8:
        return np.zeros((0, 48))
    idx = np.arange(win)[None, :] + hop * np.arange(n)[:, None]
    spec = np.abs(np.fft.rfft(mono[idx] * np.hanning(win), axis=1)) ** 2
    freqs = np.fft.rfftfreq(win, 1 / rate)
    edges = np.geomspace(60, min(12000, rate / 2 - 1), 49)
    bands = np.stack([spec[:, (freqs >= lo) & (freqs < hi)].sum(1) for lo, hi in zip(edges[:-1], edges[1:])], 1)
    f = np.log(bands + 1e-9)
    return (f - f.mean(0)) / (f.std(0) + 1e-6)


def smooth(v, k):
    return np.convolve(v, np.ones(k) / k, mode='same')


def longest_run(ok):
    """(start, length) of the longest run of True."""
    best = (0, 0)
    padded = np.concatenate([[False], ok, [False]]).astype(np.int8)
    d = np.diff(padded)
    starts, ends = np.flatnonzero(d == 1), np.flatnonzero(d == -1)
    for s, e in zip(starts, ends):
        if e - s > best[1]:
            best = (int(s), int(e - s))
    return best


def find_repeat(F, hop_s):
    """The lag (frames) whose matching copy ends latest, and its run."""
    n = len(F)
    min_lag = int(MIN_LOOP / hop_s)
    min_run = int(MIN_RUN / hop_s)
    if n < min_lag + min_run:
        return None
    # How far apart two moments of this song are when they do not match.
    rng = np.random.default_rng(0)
    a, b = rng.integers(0, n, 4000), rng.integers(0, n, 4000)
    typical = np.median(np.abs(F[a] - F[b]).mean(1))
    threshold = 0.5 * typical
    found = []
    for lag in range(min_lag, n - min_run):
        d = smooth(np.abs(F[:-lag] - F[lag:]).mean(1), 9)
        start, length = longest_run(d < threshold)
        if length >= min_run:
            found.append((start + length + lag, length, lag, start, float(d[start:start + length].mean())))
    if not found:
        return None
    # Of the repeats at least half as long as the longest (a short match can
    # be anywhere: within a fade, between two bars alike), the copy ending
    # latest; among those ending within 2 s of it, the longest, then the
    # closest match.
    longest = max(f[1] for f in found)
    found = [f for f in found if f[1] >= longest / 2]
    latest = max(f[0] for f in found)
    near = [f for f in found if f[0] >= latest - 2.0 / hop_s]
    near.sort(key=lambda f: (-f[1], f[4]))
    end, length, lag, start, _ = near[0]
    return lag, start, length


def exact_lag(mono, rate, around, coarse, search):
    """The lag to the sample: mono[around:] against mono[around + lag:]."""
    n = min(1 << 17, len(mono) - around - coarse - search - 1)
    if n < rate // 4:
        n = max(1024, len(mono) - around - coarse - search - 1)
    seg = mono[around:around + n]
    lo = around + coarse - search
    tgt = mono[lo:lo + n + 2 * search]
    size = 1 << int(np.ceil(np.log2(len(tgt) + n)))
    corr = np.fft.irfft(np.fft.rfft(tgt, size) * np.conj(np.fft.rfft(seg, size)), size)[:2 * search + 1]
    energy = np.convolve(tgt ** 2, np.ones(n), mode='valid')[:2 * search + 1]
    corr = corr / np.sqrt(energy * (seg ** 2).sum() + 1e-12)
    return coarse - search + int(np.argmax(corr))


def beats(mono, rate):
    """Beat positions (samples), from the onsets' tempo and phase."""
    hop = 512
    win = 1024
    n = (len(mono) - win) // hop
    if n < 16:
        return np.array([], dtype=int)
    idx = np.arange(win)[None, :] + hop * np.arange(n)[:, None]
    mag = np.log1p(np.abs(np.fft.rfft(mono[idx] * np.hanning(win), axis=1)))
    flux = np.maximum(np.diff(mag, axis=0), 0).sum(1)
    flux = flux - smooth(flux, 31)
    flux = np.maximum(flux, 0)
    # Tempo: the onsets' autocorrelation between 60 and 200 beats a minute.
    ac = np.correlate(flux, flux, mode='full')[len(flux) - 1:]
    lo, hi = int(60 / 200 * rate / hop), int(60 / 60 * rate / hop)
    period = lo + int(np.argmax(ac[lo:hi]))
    phase = int(np.argmax([flux[p::period].sum() for p in range(period)]))
    frames = np.arange(phase, len(flux), period)
    # Each beat moved to its onset's peak nearby.
    out = []
    for f in frames:
        a, b = max(0, f - 3), min(len(flux), f + 4)
        out.append((a + int(np.argmax(flux[a:b])) + 1) * hop)
    return np.array(out)


def seam_error(x, start, end, w):
    """How unlike the two sides of a jump from end to start are: the energy of
    their difference over the signal's, within w samples either side."""
    a = x[start - w:start + w]
    b = x[end - w:end + w]
    return float(((a - b) ** 2).sum() / ((a ** 2).sum() + 1e-12))


def analyse(x, rate):
    mono = x.mean(1)
    hop = max(256, int(round(HOP_S * rate)))
    hop_s = hop / rate
    F = features(mono, rate, hop)
    w = rate // 20  # 50 ms either side of a seam
    # The lags searched four frames at a time (85 ms), then to the frame.
    k = 4
    Fc = F[:len(F) // k * k].reshape(-1, k, F.shape[1]).mean(1) if len(F) >= 4 * k else F[:0]
    rep = find_repeat(Fc, hop_s * k) if len(Fc) else None
    if rep is not None:
        lag_c, run_c, len_c = rep
        run_start, run_len = run_c * k, len_c * k
        a0, b0 = run_start, min(run_start + run_len, len(F))
        lag_f = min(range(max(1, lag_c * k - 2 * k), lag_c * k + 2 * k + 1),
                    key=lambda L: np.abs(F[a0:min(b0, len(F) - L)] - F[a0 + L:min(b0, len(F) - L) + L]).mean()
                    if min(b0, len(F) - L) > a0 else 1e9)
        # The repeated part, in samples, away from its edges.
        a = run_start * hop + int(0.5 * rate)
        b = (run_start + run_len) * hop - int(0.5 * rate)
        coarse = lag_f * hop
        lag = exact_lag(mono, rate, (a + b) // 2 - (1 << 16) if b - a > (1 << 17) else a, coarse, 2 * hop)
        b = min(b, len(x) - lag - w - 1)
        if b <= a:
            b = a + 1
        # On a beat a little after the repeat begins (the first time round
        # can still ring with the intro), where the seam differs least.
        cands = [int(t - 0.01 * rate) for t in beats(mono, rate) if a + w <= t - 0.01 * rate < b]
        if not cands:
            cands = list(range(a + w, b, max(1, (b - a) // 64)))[:64] or [a + w]
        # The earliest that is as good as the best (or alike to 40 dB): the
        # pack keeps nothing past the loop's end.
        errors = [(c, seam_error(mono, c, c + lag, w)) for c in sorted(cands)]
        least = min(e for _, e in errors)
        start = next(c for c, e in errors if e <= max(2 * least, 1e-4))
        end = start + lag
        return {'method': 'repeat', 'loop_start': start, 'loop_end': end,
                'error': seam_error(mono, start, end, w), 'repeat_s': run_len * hop_s}
    # Nothing repeated: the end against an earlier part.
    tail = int(min(4.0 / hop_s, len(F) / 4))
    if len(F) * hop_s < MIN_LOOP * 2 or tail < 16:
        return {'method': 'none'}
    last = F[-tail:]
    best = None
    for j in range(tail, len(F) - int(MIN_LOOP / hop_s)):
        d = np.abs(F[j - tail:j] - last).mean()
        if best is None or d < best[0]:
            best = (d, j)
    rng = np.random.default_rng(1)
    typical = np.median([np.abs(F[rng.integers(0, len(F))] - F[rng.integers(0, len(F))]).mean() for _ in range(2000)])
    if best is None or best[0] > 0.45 * typical:
        return {'method': 'none'}
    end = len(x) - 1
    coarse = end - best[1] * hop
    # The earlier copy: the stretch that ends where the last one's starts, so
    # that the later one (a lag on) ends with the file.
    n = min(len(x) // 8, 1 << 16)
    around = end - coarse - n - 2 * hop - 1
    lag = exact_lag(mono, rate, around, coarse, 2 * hop) if around >= 0 and n >= 1024 else coarse
    start = end - lag
    return {'method': 'end', 'loop_start': start, 'loop_end': end,
            'error': seam_error(mono, start, end - w, w) if end - w > start + w else 1.0}


def rms_db(x, a=0, b=None):
    seg = x[a:b]
    return float(10 * np.log10((seg.astype(np.float64) ** 2).mean() + 1e-12))


def loop_path(track):
    return os.path.splitext(track)[0] + '.loop'


def read_loop(path):
    """{key: value} of a .loop file (comments and blank lines skipped)."""
    out = {}
    for line in open(path, encoding='utf-8'):
        line = line.split('#', 1)[0].strip()
        if '=' in line:
            k, v = (s.strip() for s in line.split('=', 1))
            out[k] = v
    return out


def write_loop(track, rate, x, r):
    name = os.path.basename(track)
    lines = [f'# {name}: where it loops, found by scripts/music_loop.py. Correct it by hand',
             f'# if it is wrong (frames at {rate} a second, counted from 0; MUSIC.md).']
    if r['method'] == 'none':
        lines.append('loop = none            # played once')
        level = rms_db(x.mean(1))
    else:
        s, e = r['loop_start'], r['loop_end']
        lines.append(f"loop_start = {s:<10d} # {s / rate:.3f} s")
        lines.append(f"loop_end = {e:<12d} # {e / rate:.3f} s: from here on from loop_start")
        level = rms_db(x.mean(1), s, e)
    gain = round(max(-24.0, min(12.0, TARGET_RMS_DB - level)), 1)
    lines.append(f'gain_db = {gain:<11} # its level beside the game\'s sounds (its own: {level:.1f} dBFS RMS)')
    if r['method'] != 'none':
        snr = -10 * np.log10(max(r['error'], 1e-12))
        lines.append(f"seam_db = {snr:.1f}         # the seam's two sides alike to this many dB (40: clean)")
        lines.append(f"method = {r['method']}" + ('          # its end matched an earlier part: check it by ear'
                                                  if r['method'] == 'end' else
                                                  f"       # repeated for {r['repeat_s']:.1f} s past the loop" +
                                                  (': a short repeat, check it by ear' if r['repeat_s'] < 8 else '')))
    with open(loop_path(track), 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    return lines


def check(track):
    rate, x = decode(track)
    info = read_loop(loop_path(track))
    if info.get('loop') == 'none':
        print(f'{track}: played once')
        return True
    s, e = int(info['loop_start']), int(info['loop_end'])
    if not 0 <= s < e <= len(x):
        print(f'{track}: loop {s}..{e} outside its {len(x)} frames')
        return False
    w = rate // 20
    mono = x.mean(1)
    # The jump against what the song itself does there: the seconds after
    # loop_end as played (from loop_start) against those after loop_start.
    err = seam_error(mono, s, e, w) if e + w <= len(x) else seam_error(mono, s, e - w, w)
    step = np.abs(np.diff(mono[max(0, s - w):s + w])).max()
    jump = abs(float(mono[e - 1] - mono[s]))
    snr = -10 * np.log10(max(err, 1e-12))
    print(f'{track}: loop {s / rate:.3f}..{e / rate:.3f} s, seam alike to {snr:.1f} dB; the jump\'s step '
          f'{jump:.4f} against the largest nearby {step:.4f}')
    # (Two passes of a lossy file differ by its coding noise, some 25 dB
    # under the music: not heard at a jump.)
    return snr >= 20 and jump <= step * 1.5 + 1e-4


def seam(track, out):
    rate, x = decode(track)
    info = read_loop(loop_path(track))
    s, e = int(info['loop_start']), int(info['loop_end'])
    y = np.concatenate([x[max(0, e - 6 * rate):e], x[s:s + 6 * rate]])
    import wave
    with wave.open(out, 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes((np.clip(y, -1, 1) * 32767).astype('<i2').tobytes())
    print(f'{out}: 6 s to the loop\'s end, then on from its start')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('tracks', nargs='+')
    p.add_argument('--force', action='store_true')
    p.add_argument('--check', action='store_true')
    p.add_argument('--seam', metavar='OUT.wav')
    a = p.parse_args()
    if a.seam:
        seam(a.tracks[0], a.seam)
        return
    ok = True
    for t in a.tracks:
        if a.check:
            ok &= check(t)
            continue
        if os.path.exists(loop_path(t)) and not a.force:
            print(f'{t}: has its {os.path.basename(loop_path(t))} (--force to find it again)')
            continue
        rate, x = decode(t)
        for line in write_loop(t, rate, x, analyse(x, rate))[2:]:
            print(f'{os.path.basename(t)}: {line}')
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
