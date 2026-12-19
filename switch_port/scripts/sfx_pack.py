#!/usr/bin/env python3
"""Packs the frontend's sounds (art/sfx/*.wav, made with Lumina SFX: see
art/sfx/README.md) into one file the build carries (nx_sfx.c reads it).

  python3 scripts/sfx_pack.py OUT WAV_DIR

Format, little endian: "NXS1", u32 count; per sound: name (24 bytes, NUL
padded), u32 rate, u32 frames; then its samples, 16-bit mono.
"""
import os
import struct
import sys
import wave


def main():
    out, src = sys.argv[1], sys.argv[2]
    names = sorted(f[:-4] for f in os.listdir(src) if f.endswith('.wav'))
    blob = [b'NXS1', struct.pack('<I', len(names))]
    for n in names:
        with wave.open(os.path.join(src, n + '.wav')) as w:
            if w.getsampwidth() != 2 or w.getnchannels() != 1:
                sys.exit(f'{n}.wav: must be 16-bit mono')
            frames = w.getnframes()
            blob.append(struct.pack('<24sII', n.encode(), w.getframerate(), frames))
            blob.append(w.readframes(frames))
    with open(out, 'wb') as f:
        f.write(b''.join(blob))


if __name__ == '__main__':
    main()
