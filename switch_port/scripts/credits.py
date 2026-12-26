#!/usr/bin/env python3
"""The credits screen's lines (src/fe_credits.c), made by the build from the
project's notices, so that the screen says what they say:

    credits.py OUT.c

  NOTICE.md        the project's name, the game's copyright, the Littleroot
                   background, the libraries, fonts, tools and sounds
  upstream.lock    the decompilation and its commit
  LICENSE-PORT.md  who made the port, its licence, and that licence's legal code
  MODELS.md        each 3D model's author and licence (models_credits.py
                   writes it from the models; the game shows these rows
                   whether or not it has downloaded them)
  licenses/*.txt   the licence texts that go with the game, shown whole
  switch_port/assets/music/CREDITS.md
                   the remastered songs: title, who made it, licence (one
                   table row each; none yet: the original music, as before)

What is said in the player's language (headings, the statements around the
names) is in texts/ (section credits); the screen names those texts by key.
Names, licences and notices stay as the files write them. A letter the
frontend's font lacks stops the build, as texts.py does for the texts.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
import texts  # noqa: E402  (font_letters, c_string)
from models_release import UNNAMED  # noqa: E402

# The licence texts, by file, with the title the screen gives each (in the
# order shown). A new file in licenses/ needs its line here.
LICENCE_TITLES = {
    'OFL-1.1.txt': 'SIL Open Font License 1.1: Noto Sans, Noto Sans CJK JP',
    'DejaVu-Bitstream-Vera.txt': 'Bitstream Vera Fonts licence: DejaVu Sans',
    'SDL2-zlib.txt': 'SDL2: zlib licence',
    'zlib.txt': 'zlib: zlib licence',
    'curl.txt': 'libcurl: curl licence',
    'libnx-ISC.txt': 'libnx: ISC licence',
    'deko3d-zlib.txt': 'deko3d: zlib licence',
    'Mesa-MIT.txt': 'Mesa: MIT licence',
    'HIDAPI-BSD.txt': 'HIDAPI: BSD-style licence',
    'libdrm-MIT.txt': 'libdrm (libdrm_nouveau): MIT licence',
    'MinGW-w64.txt': 'MinGW-w64 runtime and winpthreads: their notices',
    'LLVM-libcxx-Apache-2.0.txt': 'LLVM libc++: Apache License 2.0 with LLVM Exceptions',
    'Xiph-libogg-libvorbis-BSD.txt': 'libogg and libvorbis: BSD-style licence',
    'stb_vorbis-MIT-Unlicense.txt': 'stb_vorbis: MIT licence or public domain',
    'mGBA-MPL-2.0.txt': 'mGBA: Mozilla Public License 2.0',
    'blip_buf-LGPL-2.1.txt': 'blip_buf (inside mGBA): GNU Lesser General Public License 2.1',
    'inih-BSD.txt': 'inih (inside mGBA): New BSD licence',
}

# Kinds of line, as fe_credits.c has them.
KINDS = ['TITLE', 'SECTION', 'SAY', 'NAME', 'DETAIL', 'PARA', 'LICENCE', 'SMALL']

out = []
errors = []


def add(kind, text):
    assert kind in KINDS
    text = re.sub(r'\s+', ' ', text).strip()
    if text:
        out.append((kind, text))


def read(name):
    with open(os.path.join(ROOT, name), encoding='utf-8') as file:
        return file.read()


def need(found, what):
    if not found:
        errors.append(f'credits.py: {what} not found (did the file change its shape?)')
        return None
    return found


def plain(md):
    """Markdown to the words it shows."""
    md = re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', md)
    md = re.sub(r'<(https?://[^>]+)>', r'\1', md)
    md = re.sub(r'\*\*([^*]+)\*\*', r'\1', md)
    md = re.sub(r'(?<![\w*])\*([^*]+)\*(?![\w*])', r'\1', md)
    md = md.replace('`', '')
    return re.sub(r'\s+', ' ', md).strip()


def for_players(md):
    """A notice's words without what only a reader of the repository can
    follow: brackets and sentences that name its files."""
    path = r'`[^`]*[/.][^`]*`'
    md = re.sub(r'\s*\([^()]*' + path + r'[^()]*\)', '', md)
    sentences = re.split(r'(?<=[.;])\s+(?=[A-Z])', md)
    return plain(' '.join(s for s in sentences if not re.search(path, s)))


def sections(md):
    """{heading: body} of a Markdown file's ## sections."""
    found, name = {}, None
    for line in md.split('\n'):
        if line.startswith('## '):
            name = line[3:].strip()
            found[name] = []
        elif name is not None:
            found[name].append(line)
    return {k: '\n'.join(v).strip() for k, v in found.items()}


def bullets(body):
    """A section's list items, each joined into one line."""
    items, cur = [], None
    for line in body.split('\n'):
        if line.startswith('- '):
            cur = [line[2:]]
            items.append(cur)
        elif cur is not None and line.startswith('  '):
            cur.append(line.strip())
        else:
            cur = None
    return [' '.join(i) for i in items]


def table(body):
    """A Markdown table's rows (the header and its rule left out); a \\| in
    a cell is a | of its text."""
    rows = []
    for line in body.split('\n'):
        if not line.startswith('|'):
            if rows:
                break
            continue
        cells = re.split(r'(?<!\\)\|', line.strip()[1:-1])
        rows.append([c.strip().replace('\\|', '|') for c in cells])
    return rows[2:]


def paragraphs(text):
    """A plain text file's paragraphs: its blank-line blocks, a list item
    starting a paragraph of its own, lines of rules left out."""
    paras = []
    for block in re.split(r'\n\s*\n', text.replace('\r', '')):
        cur = []
        for line in block.split('\n'):
            s = line.strip()
            if not s or re.fullmatch(r'[=\-_*]{3,}', s):
                continue
            # (A list item, unless the line before runs on into it.)
            if cur and re.match(r'(\d+\.|\(?[a-z0-9]{1,3}[.)]|[*\-•])\s', s) and re.search(r'[.:;]$', cur[-1]):
                paras.append(' '.join(cur))
                cur = []
            cur.append(s)
        if cur:
            paras.append(' '.join(cur))
    return paras


def music_credits():
    """(title, author, licence) of each remastered song, as the table in
    switch_port/assets/music/CREDITS.md has them (MUSIC.md)."""
    rows = []
    for line in read('switch_port/assets/music/CREDITS.md').split('\n'):
        cells = [c.strip() for c in line.strip().strip('|').split('|')] if line.startswith('|') else []
        if len(cells) != 4 or cells[0] in ('File', '') or set(cells[0]) <= set('-: '):
            continue
        if not cells[1] or not cells[2]:
            errors.append(f'switch_port/assets/music/CREDITS.md: {cells[0]} needs its title and who made it')
        rows.append((cells[1], cells[2], cells[3]))
    return rows


def main(path):
    notice = read('NOTICE.md')
    parts = sections(notice)
    port = read('LICENSE-PORT.md')
    models = read('MODELS.md')
    lock = read('upstream.lock')

    # The project and what it is.
    name = need(re.search(r'^\*([^*\n]+)\*', notice.split('\n## ')[0].split('\n', 2)[-1], re.M), 'NOTICE.md: the name')
    add('TITLE', name.group(1) if name else '')
    add('SAY', 'fan_port')

    # The original game.
    add('SECTION', 'head_game')
    add('NAME', 'Pokémon Pinball: Ruby & Sapphire')
    add('SAY', 'game_makers')
    game = need(parts.get('Game content'), 'NOTICE.md: Game content')
    owners = need(re.search(r' are (©[^.]+(?:\.[^.]+)*? inc\.)', game or ''), "NOTICE.md: the game's owners")
    if owners:
        add('DETAIL', plain(owners.group(1)))

    # The port.
    add('SECTION', 'head_port')
    holder = need(re.search(r'^Copyright \(c\) \d{4}(?:-\d{4})? (.+)$', port, re.M), 'LICENSE-PORT.md: the copyright')
    port_licence = need(re.search(r'^## Licence \((.+)\)', port, re.M), "LICENSE-PORT.md: the licence's name")
    if holder:
        add('NAME', holder.group(1))
    if port_licence:
        add('DETAIL', port_licence.group(1))
    add('SAY', 'port_licence')
    add('SAY', 'ai')

    # The decompilation.
    add('SECTION', 'head_decomp')
    repo = need(re.search(r'repository = "https://github.com/([^"]+?)(?:\.git)?"', lock), 'upstream.lock: repository')
    commit = need(re.search(r'commit = "([0-9a-f]{7})', lock), 'upstream.lock: commit')
    if repo and commit:
        add('NAME', repo.group(1))
        add('DETAIL', f'github.com/{repo.group(1)} · {commit.group(1)}')
    add('SAY', 'decomp')
    layer = [b for b in bullets(parts.get('The decompilation', '')) if b.startswith('**The portable layer**')]
    if need(layer, 'NOTICE.md: the portable layer'):
        add('SAY', 'sound_engine')
        add('DETAIL', ' · '.join(re.findall(r'\[([^\]]+)\]\(https://github.com/', layer[0])))

    # The 3D models.
    add('SECTION', 'head_models')
    source = need(re.search(r'\[([^\]]+)\]\(https://github.com/[^)]+\), by ([^.]+?)\. That', models.replace('\n', ' ')),
                  'MODELS.md: the models\' repository')
    if source:
        add('NAME', source.group(1))
        add('DETAIL', source.group(2))
    add('SAY', 'models')
    at = models.find('\n| # |')
    rows = [r for r in table(models[at + 1:]) if len(r) == 6] if at >= 0 else []
    rows = need(rows, 'MODELS.md: the models\' table') or []
    species = re.search(r'^\| Species \| (\d+) \|', models, re.M)
    if not species or int(species.group(1)) != len(rows):
        errors.append(f'credits.py: MODELS.md counts {species.group(1) if species else "?"} species, '
                      f'its table read as {len(rows)} rows')
    missing = []
    for number, species, _, author, licence, _ in rows:
        author, licence = plain(author), plain(licence)
        if (author, licence) == UNNAMED:
            missing.append(species)
        else:
            add('DETAIL', f'{species}: {author} · {licence}')
    if missing:
        add('SAY', 'models_missing')
        add('PARA', ', '.join(missing))

    # The Littleroot background, as NOTICE.md credits it.
    add('SECTION', 'head_scenery')
    scenery = need(bullets(parts.get('The Littleroot background', '')), 'NOTICE.md: the Littleroot background') or []
    for item in scenery:
        m = need(re.match(r'\*\*([^*]+)\*\* — <https://(github\.com/[^>]+)>, at commit `([0-9a-f]{7})`, by (.+?), under (.+?)\. ',
                          re.sub(r'\s+', ' ', item)), 'NOTICE.md: the Littleroot background\'s source')
        if m:
            add('NAME', m.group(1))
            add('DETAIL', f'{m.group(2)} · {m.group(3)}')
            add('DETAIL', f'{m.group(4)} · {m.group(5)}')
    add('SAY', 'scenery')

    # Libraries, fonts, tools, sounds, as NOTICE.md lists them.
    add('SECTION', 'head_libraries')
    libs = need(table(parts.get('Libraries linked into the game', '')), 'NOTICE.md: the libraries')
    for lib in libs or []:
        add('NAME', plain(lib[0]))
        add('DETAIL', for_players(lib[2]))
        add('DETAIL', plain(lib[1]))

    add('SECTION', 'head_fonts')
    for font in need(bullets(parts.get('Fonts', '')), 'NOTICE.md: the fonts') or []:
        m = re.match(r'\*\*([^*]+)\*\*([^—]*)—\s*(.*)', font)
        if not need(m, 'NOTICE.md: a font\'s name and notice'):
            continue
        add('NAME', m.group(1) + m.group(2))
        add('DETAIL', for_players(m.group(3)))

    add('SECTION', 'head_tools')
    tools = re.findall(r'\*\*([^*]+)\*\*', parts.get('Tools used to build', ''))
    add('PARA', ' · '.join(need(tools, 'NOTICE.md: the tools') or []))

    add('SECTION', 'head_sounds')
    sounds = parts.get('Sounds', '').replace('\n', ' ')
    lumina = need(re.search(r'\*\*([^*]+)\*\*\s*(v[\d.]+)?', sounds), 'NOTICE.md: the sounds\' tool')
    terms = need(re.search(r'under the ([^,;]+? License [\d.]+)', sounds), 'NOTICE.md: the sounds\' licence')
    if lumina and terms:
        add('NAME', f'{lumina.group(1)} {lumina.group(2) or ""}')
        add('DETAIL', terms.group(1))
    songs = music_credits()
    if songs:
        add('SAY', 'music')
        for title, author, licence in songs:
            add('NAME', title)
            add('DETAIL', ' · '.join(x for x in (author, licence) if x))
    add('SAY', 'sounds_rest_remastered' if songs else 'sounds_rest')

    # The licence texts, whole.
    add('SECTION', 'head_texts')
    add('SAY', 'texts')
    legal = need(re.search(r'```text\n(.*?)```', port, re.S), 'LICENSE-PORT.md: the legal code')
    if legal and port_licence:
        add('LICENCE', f'{port_licence.group(1)}: {holder.group(1) if holder else ""}')
        for para in paragraphs(legal.group(1)):
            add('SMALL', para)
    files = sorted(os.listdir(os.path.join(ROOT, 'licenses')))
    for unknown in sorted(set(files) - set(LICENCE_TITLES)):
        errors.append(f'credits.py: licenses/{unknown} has no title in LICENCE_TITLES')
    for gone in sorted(set(LICENCE_TITLES) - set(files)):
        errors.append(f'credits.py: licenses/{gone} is named in LICENCE_TITLES but not there')
    for file, title in LICENCE_TITLES.items():
        if file in files:
            add('LICENCE', title)
            for para in paragraphs(read(os.path.join('licenses', file))):
                add('SMALL', para)

    # Every key a line names is one the screen knows (src/fe_credits.c) and
    # the English texts have.
    with open(os.path.join(HERE, '..', 'src', 'fe_credits.c'), encoding='utf-8') as file:
        known = set(re.findall(r'\{"([a-z_]+)", TX_CREDITS_', file.read()))
    english = {k for _, k in re.findall(r'^\[(credits)\]|^([a-z_]+) =', read('switch_port/texts/en.txt').split('\n[credits]', 1)[-1].split('\n[', 1)[0], re.M) if k}
    for kind, text in out:
        if kind in ('SECTION', 'SAY') and (text not in known or text not in english):
            errors.append(f'credits.py: the key {text} is not in src/fe_credits.c\'s kSay and texts/en.txt\'s [credits]')

    letters = texts.font_letters()
    for kind, text in out:
        lacking = sorted({c for c in text if ord(c) not in letters and c != ' '})
        if lacking and kind not in ('SECTION', 'SAY'):
            errors.append(f'credits.py: no glyph for {"".join(lacking)!r} in src/fe_font.h ({text[:60]}…): '
                          'run switch_port/scripts/fe_font.py again with those letters')
    if errors:
        sys.exit('\n'.join(errors))

    c = ['/* Written by scripts/credits.py from the project\'s notices; do not edit. */',
         '#include "fe_credits.h"', '',
         'const FeCreditLine kFeCredits[] = {']
    for kind, text in out:
        c.append(f'    {{FE_CREDIT_{kind}, {texts.c_string(text)}}},')
    c += ['};', f'const int kFeCreditCount = {len(out)};', '']
    texts.write(path, '\n'.join(c))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
