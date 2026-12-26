#!/usr/bin/env python3
"""The Game Boy tables' recordings (MUSIC.md), each heard in its place and only there.

  check_gb_music.py ROM [-v]      after the host build; under a minute. -v: every run's songs

ROM: Pokémon Pinball for Game Boy Color; it is not in git. Every song of the game and of
these tables is given a tone of its own in a music.pack for the test (beside a copy of the
game, in a temporary folder), so that a run's audio.wav says which recording was heard and
when. How a recording sounds, and its loop, are for the ear.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import wave
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import music_pack

HOST = os.path.normpath(os.path.join(HERE, '..', 'build', 'host'))
RATE = 48000
FIRST, STEP = 500, 40   # Hz: the first song's tone, and from one to the next
LOUD = 12000            # a tone's level; the original music has notes of the same pitch, at half of it at most
GAME = 26.6             # seconds: before, the title and the table select
SELECT = 20.5           # the table select, in the runs that stay there
SONGS = ['MUS_TABLE_SELECT', 'MUS_FIELD_RUBY', 'MUS_CATCH_EM_MODE', 'MUS_EVO_MODE', 'MUS_TRAVEL_MODE', 'MUS_BONUS_FIELD_KECLEON',
         'MUS_BONUS_FIELD_DUSKULL', 'MUS_BONUS_FIELD_DUSCLOPS', 'MUS_BONUS_FIELD_GROUDON', 'MUS_BONUS_FIELD_RAYQUAZA'] \
    + [name for name in music_pack.song_numbers() if name.startswith('MUS_GB_')]
strikes = lambda first, count, every: [f'{first + every * i}:gbstrike' for i in range(count)]

# Evolution starts with the ball in Slowpoke's mouth (Blue), or in the hole that Ditto leaves open (Red), once the ball
# has been by a side alley and there is something to evolve: nx_gb_red.c, TouchSpot. (`shop` is Ruby's and Sapphire's way.)
EVOLVES = {'red': ['1780:ball218.187.0.0', '1800:party', '1830:ball32.62.0.0'], 'blue': ['1800:party', '1830:ball71.181.0.0']}

# NAME: which pack, the table (None: Ruby's), the settings, what is asked for, the last frame, the songs to be heard in this order.
RUNS = {
    'the table and Catch \'Em mode': ('all', 'red', [], ['1800:catch'], 3400, ['GB_FIELD_RED', 'GB_CATCH_RED']),
    'Evolution': ('all', 'red', [], EVOLVES['red'], 3000, ['GB_FIELD_RED', 'GB_CATCH_RED']),
    'the map move': ('all', 'red', [], ['2000:travelmode'], 2400, ['GB_FIELD_RED', 'GB_MAP_MOVE']),
    'Diglett and Dugtrio': ('all', 'red', [], ['1700:gbbonus3'] + strikes(1850, 60, 3), 2700,
                            ['GB_FIELD_RED', 'GB_DIGLETT', 'GB_DUGTRIO']),
    'the ghosts': ('all', 'red', [], ['1700:gbbonus0'] + strikes(2200, 45, 40), 4000,
                   ['GB_FIELD_RED', 'GB_GASTLY', 'GB_HAUNTER', 'GB_GENGAR']),
    'Mewtwo': ('all', 'red', [], ['1700:gbbonus1'], 2500, ['GB_FIELD_RED', 'GB_MEWTWO']),
    'Blue, the table and Catch \'Em mode': ('all', 'blue', [], ['1800:catch'], 3400, ['GB_FIELD_BLUE', 'GB_CATCH_BLUE']),
    'Blue, Evolution': ('all', 'blue', [], EVOLVES['blue'], 3000, ['GB_FIELD_BLUE', 'GB_CATCH_BLUE']),
    'Blue, the map move': ('all', 'blue', [], ['2000:travelmode'], 2400, ['GB_FIELD_BLUE', 'GB_MAP_MOVE']),
    'Blue, Meowth': ('all', 'blue', [], ['1700:gbbonus2'], 2500, ['GB_FIELD_BLUE', 'GB_MEOWTH']),
    'Blue, Seel': ('all', 'blue', [], ['1700:gbbonus4'], 2500, ['GB_FIELD_BLUE', 'GB_SEEL']),
    'Blue, Mewtwo': ('all', 'blue', [], ['1700:gbbonus1'], 2500, ['GB_FIELD_BLUE', 'GB_MEWTWO']),
    'Ruby, with them there': ('all', None, [], ['1800:catch'], 3400, ['FIELD_RUBY', 'CATCH_EM_MODE']),
    'Ruby\'s Dusclops, with them there': ('all', None, [], ['1700:dusclops', '2500:dusclopsnow'], 3200,
                                          ['FIELD_RUBY', 'BONUS_FIELD_DUSKULL', 'BONUS_FIELD_DUSCLOPS']),
    'none of them there: as before': ('ruby', 'red', [], ['2000:travelmode'], 2400, ['FIELD_RUBY', 'TRAVEL_MODE']),
    'none there, the ghosts': ('ruby', 'red', [], ['1700:gbbonus0'], 2500, ['FIELD_RUBY', 'BONUS_FIELD_DUSKULL']),
    'the classic soundtrack': ('all', 'red', ['classic_music=1'], ['1800:catch'], 3400, []),
    'the choice of table': ('all', 'select', [], ['1300 RIGHT', '1700 LEFT'], 2100, ['TABLE_SELECT', 'GB_TABLE_SELECT', 'TABLE_SELECT']),
    'the choice of table, none of them there': ('ruby', 'select', [], ['1300 RIGHT', '1700 LEFT'], 2100, ['TABLE_SELECT']),
    'the choice of table, the classic soundtrack': ('all', 'select', ['classic_music=1'], ['1300 RIGHT', '1700 LEFT'], 2100, []),
}
# From the title to Sapphire's card: one more to the right is Red's.
TO_SELECT = ['720 START', '820 A', '1000 A', '1200 RIGHT']


def tones(folder, songs):
    """A song each, as music_pack.py takes them."""
    os.makedirs(folder)
    for name in songs:
        n = RATE * 2
        tone = np.sin(2 * np.pi * (FIRST + STEP * SONGS.index(name)) * np.arange(n) / RATE) * LOUD
        with wave.open(f'{folder}/{name.lower()}.wav', 'wb') as f:
            f.setnchannels(2), f.setsampwidth(2), f.setframerate(RATE)
            f.writeframes(np.repeat(tone.astype('<i2'), 2).tobytes())
        with open(f'{folder}/{name.lower()}.loop', 'w') as f:
            f.write(f'loop_start = 0\nloop_end = {n}\ngain_db = 0\n')


def game(work, kind, songs):
    """A copy of the host build with that pack: a link to all but the game and music.pack."""
    tones(f'{work}/{kind}-songs', songs)
    os.makedirs(f'{work}/{kind}')
    subprocess.run([sys.executable, f'{HERE}/music_pack.py', f'{work}/{kind}/music.pack', f'{work}/{kind}-songs'],
                   check=True, stdout=subprocess.DEVNULL)
    for name in os.listdir(HOST):
        if name.endswith('.pack') and name != 'music.pack':
            os.symlink(f'{HOST}/{name}', f'{work}/{kind}/{name}')
    shutil.copy(f'{HOST}/pinballnx', f'{work}/{kind}/')


def heard(path, first):
    """[(second, song)], as each begins."""
    with wave.open(path) as f:
        rate, x = f.getframerate(), np.frombuffer(f.readframes(f.getnframes()), '<i2').reshape(-1, 2).mean(1)
    size, found, last = rate // 4, [], None
    window, freqs = np.hanning(size), np.fft.rfftfreq(size, 1 / rate)
    bins = [int(np.argmin(abs(freqs - FIRST - STEP * i))) for i in range(len(SONGS))]
    before = None
    for at in range(int(rate * first), len(x) - size, size // 2):
        level = np.abs(np.fft.rfft(x[at:at + size] * window))[bins] / size * 4
        best = int(np.argmax(level))
        song = SONGS[best][4:] if level[best] > .75 * LOUD and level[best] > 3 * np.partition(level, -2)[-2] else None
        if song and song == before and song != last: # (a sound effect is not two windows long)
            found.append((round(at / rate, 1), song))
            last = song
        before = song
    return found


def run(work, rom, item):
    index, (name, (kind, table, settings, asked, end, want)) = item
    folder = f'{work}/run{index}'
    os.makedirs(folder)
    env = dict(os.environ, LANG='C', HOME=folder, PINBALL_HEADLESS='1', PINBALL_DATA_DIR=folder, PINBALL_SIZE='320x180',
               PINBALL_EXIT_FRAME=str(end), PINBALL_DEBUG=','.join(asked))
    env.pop('PINBALL_GB_ROM', None), env.pop('PINBALL_GB_TABLE', None)
    script = '@soak_ruby'
    if table == 'select':
        script, env['PINBALL_DEBUG'] = 'keys.txt', ''
        settings = settings + [f'gbrom={rom}']
        with open(f'{folder}/keys.txt', 'w') as f:
            f.writelines(f'{key}\n{int(key.split()[0]) + 4} -\n' for key in TO_SELECT + asked)
    elif table:
        env['PINBALL_GB_ROM'], env['PINBALL_GB_TABLE'] = rom, table
    done = subprocess.run([f'{work}/{kind}/pinballnx', 'save=0', 'wav=1', 'gameboy_asked=1', f'script={script}'] + settings,
                          cwd=folder, env=env, capture_output=True, text=True, timeout=110)
    if done.returncode or not os.path.exists(f'{folder}/audio.wav'):
        return name, False, [(0, done.stderr[-400:])], want
    songs = heard(f'{folder}/audio.wav', SELECT if table == 'select' else GAME)
    if table == 'select':
        return name, [s for _, s in songs] == want, songs, want
    # The table's own again after a mode or a board that ended is no fault.
    order = [s for i, (_, s) in enumerate(songs) if s not in [t for _, t in songs[:i]]]
    return name, order == want, songs, want


def main():
    rom = os.path.realpath(sys.argv[1]) if len(sys.argv) > 1 else sys.exit(__doc__)
    work, wrong = tempfile.mkdtemp(prefix='gb-music-'), 0
    try:
        game(work, 'all', SONGS)
        game(work, 'ruby', [s for s in SONGS if not s.startswith('MUS_GB_')])
        with ThreadPoolExecutor(max(2, min(6, (os.cpu_count() or 4) // 2))) as pool:
            for name, ok, songs, want in pool.map(lambda item: run(work, rom, item), enumerate(RUNS.items())):
                print(f'{"ok" if ok else "WRONG":6s} {name}')
                wrong += not ok
                if not ok or '-v' in sys.argv:
                    print('       heard: ' + ', '.join(f'{s} at {t} s' for t, s in songs) + ('' if ok else f'\n       wanted: {want}'))
    finally:
        shutil.rmtree(work)
    sys.exit('FAILED' if wrong else 0)


if __name__ == '__main__':
    main()
