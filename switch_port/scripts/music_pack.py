#!/usr/bin/env python3
"""Packs the remastered songs (MUSIC.md) into music.pack, for src/nx_music.c.

  music_pack.py OUT DIR

DIR holds one file per song, named by the song's constant in
include/constants/bg_music.h in small letters (mus_field_ruby.flac), or by a
Game Boy table's in switch_port/include/nx_gb_songs.h (mus_gb_field_red.flac), and
beside it its .loop (scripts/music_loop.py). A song with no .loop has its
loop found now, and its .loop written beside it, to be looked at and kept
with the song.

  .ogg          Ogg Vorbis, packed as it is
  .flac, .wav   made Ogg Vorbis by ffmpeg (QUALITY), cut at the loop's end
                (nothing after it is ever played), kept in build/music/ogg so
                that only a song that changed is made again; checked to
                start and end on the same frames as the file it was made from

A song that is a copy of another in the game (COPIES) plays its recording
unless it has its own.

Format, little endian: "NXM1", u32 count; per song 24 bytes: u16 song,
u16 flags (bit 0: it loops), u32 loop start, u32 loop end, f32 gain, u32
offset, u32 size of its file in the pack; then the files.
"""
import hashlib
import os
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)

QUALITY = 6           # libvorbis -q: about 190 kbit/s for stereo at 48 kHz
KINDS = ('.ogg', '.flac', '.wav')
# Songs the game has twice or three times, the same notes under another number.
COPIES = {
    'MUS_SUCCESS': ['MUS_SUCCESS2', 'MUS_SUCCESS3'],
    'MUS_END_OF_BALL': ['MUS_END_OF_BALL2', 'MUS_END_OF_BALL3'],
    'MUS_EVO_MODE': ['MUS_EVO_MODE2'],
    'MUS_GB_GASTLY': ['MUS_GB_HAUNTER'],    # (the same, two semitones up)
}


def song_numbers():
    """{'MUS_FIELD_RUBY': 0x1C, ...} from the game's own list and the Game Boy tables'."""
    paths = (os.path.join(ROOT, 'include', 'constants', 'bg_music.h'),
             os.path.join(HERE, '..', 'include', 'nx_gb_songs.h'))
    return {name: int(value, 0) for path in paths
            for name, value in re.findall(r'^#define\s+(MUS_\w+)\s+(0x[0-9A-Fa-f]+|\d+)', open(path).read(), re.M)}


def read_loop(path):
    import music_loop
    info = music_loop.read_loop(path)
    if info.get('loop') == 'none':
        start = end = 0
    else:
        try:
            start, end = int(info['loop_start']), int(info['loop_end'])
        except (KeyError, ValueError):
            sys.exit(f'{path}: needs loop_start and loop_end (frames), or loop = none')
        if not 0 <= start < end:
            sys.exit(f'{path}: loop_start must come before loop_end')
    try:
        gain = float(info.get('gain_db', '0'))
    except ValueError:
        sys.exit(f'{path}: gain_db must be a number (dB)')
    return start, end, gain


def frames_of(path):
    """(rate, frames) of a file, by decoding it whole."""
    import music_loop
    rate, x = music_loop.decode(path)
    return rate, x


def encode(src, out_dir, end):
    """src as Ogg Vorbis, cut at frame end (0: whole), made again only when
    src, the cut or the quality changed."""
    digest = hashlib.sha256()
    with open(src, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            digest.update(block)
    digest.update(f'{end} {QUALITY}'.encode())
    stem = os.path.splitext(os.path.basename(src))[0]
    ogg = os.path.join(out_dir, stem + '.ogg')
    stamp = ogg + '.sha256'
    if os.path.exists(ogg) and os.path.exists(stamp) and open(stamp).read().strip() == digest.hexdigest():
        return ogg
    os.makedirs(out_dir, exist_ok=True)
    cut = ['-af', f'atrim=end_sample={end}'] if end else []
    run = subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src] + cut +
                         ['-map_metadata', '-1', '-c:a', 'libvorbis', '-q:a', str(QUALITY), ogg + '.tmp.ogg'],
                         capture_output=True, text=True)
    if run.returncode != 0:
        sys.exit(f'{src}: ffmpeg could not make it Ogg Vorbis ({run.stderr.strip()}); '
                 'a build without ffmpeg (Docker) takes the host build\'s music.pack: build host first')
    # The same frames, from the same first one: the loop's points hold.
    import numpy as np
    rate_a, a = frames_of(src)
    rate_b, b = frames_of(ogg + '.tmp.ogg')
    want = end or len(a)
    n = max(0, min(rate_a, want - 8))   # room for the 8 offsets tried
    if rate_a != rate_b or len(b) != want:
        sys.exit(f'{src}: its Ogg Vorbis has {len(b)} frames at {rate_b} Hz, not {want} at {rate_a}')
    corr = [float(np.dot(a[:n, 0], b[k:k + n, 0])) for k in range(0, 8)]
    if n and a[:n, 0].any() and int(np.argmax(corr)) != 0:
        sys.exit(f'{src}: its Ogg Vorbis starts {int(np.argmax(corr))} frames late')
    os.replace(ogg + '.tmp.ogg', ogg)
    with open(stamp, 'w') as f:
        f.write(digest.hexdigest() + '\n')
    return ogg


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    out, src = sys.argv[1], sys.argv[2]
    numbers = song_numbers()
    by_name = {n.lower(): n for n in numbers}
    files = {}
    for f in sorted(os.listdir(src)) if os.path.isdir(src) else []:
        stem, kind = os.path.splitext(f)
        if kind.lower() not in KINDS:
            continue
        if stem.lower() not in by_name:
            sys.exit(f'{src}/{f}: no song is called {stem.upper()} (include/constants/bg_music.h, switch_port/include/nx_gb_songs.h; MUSIC.md lists them)')
        if by_name[stem.lower()] in files:
            sys.exit(f'{src}/{f}: {stem} has two files')
        files[by_name[stem.lower()]] = os.path.join(src, f)

    entries, blobs = [], []
    work = os.path.join(os.path.dirname(os.path.abspath(out)), 'ogg')
    for name, path in files.items():
        loop = os.path.splitext(path)[0] + '.loop'
        if not os.path.exists(loop):
            import music_loop
            rate, x = music_loop.decode(path)
            lines = music_loop.write_loop(path, rate, x, music_loop.analyse(x, rate))
            print(f'{loop}: written (keep it with the song; correct it by hand if it is wrong):')
            for line in lines[2:]:
                print('    ' + line)
        start, end, gain_db = read_loop(loop)
        if path.lower().endswith('.ogg'):
            data = open(path, 'rb').read()
        else:
            data = open(encode(path, work, end), 'rb').read()
        flags = 1 if end else 0
        gain = 10 ** (gain_db / 20)
        for song in [name] + [c for c in COPIES.get(name, []) if c not in files]:
            entries.append((numbers[song], flags, start, end, gain, len(blobs)))
        blobs.append(data)

    head = 8 + 24 * len(entries)
    offsets, at = [], head
    for b in blobs:
        offsets.append(at)
        at += len(b)
    table = b''.join(struct.pack('<HHIIfII', song, flags, start, end, gain, offsets[i], len(blobs[i]))
                     for song, flags, start, end, gain, i in entries)
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out + '.tmp', 'wb') as f:
        f.write(b'NXM1' + struct.pack('<I', len(entries)) + table + b''.join(blobs))
    os.replace(out + '.tmp', out)
    print(f'{out}: {len(files)} remastered songs ({len(entries)} with their copies), {at / 1e6:.1f} MB')


if __name__ == '__main__':
    main()
