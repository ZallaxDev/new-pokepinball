#!/usr/bin/env python3
"""Checks that the game's name, ids, version and folders agree with
switch_port/product.mk wherever they have to be written out again, and that the
names used before the public one are gone.

  check_names.py        prints what disagrees; exits 1 if anything does

The Makefile and android_port/app/build.gradle read product.mk themselves;
what cannot (C, the Windows resources, the Linux desktop entry, the READMEs,
the public documents, the test scripts) is checked here.
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PORT = ROOT / 'switch_port'
PROBLEMS = []


def product():
    values = {}
    for line in (PORT / 'product.mk').read_text(encoding='utf-8').splitlines():
        m = re.match(r'^([A-Z_]+) := (.*)$', line)
        if m:
            values[m[1]] = m[2]
    return values


def read(rel):
    # The source export publishes public/ at its root.
    if rel.startswith('public/') and not (ROOT / 'public').is_dir():
        rel = rel[len('public/'):]
    path = ROOT / rel
    if not path.is_file():
        PROBLEMS.append(f'{rel}: missing')
        return ''
    return path.read_text(encoding='utf-8')


def want(rel, text, what):
    if text not in read(rel):
        PROBLEMS.append(f'{rel}: should have {what} {text!r}')


def tracked():
    out = subprocess.run(['git', '-C', str(ROOT), 'ls-files', '-z'], check=True,
                         capture_output=True).stdout.decode('utf-8')
    return [p for p in out.split('\0') if p]


# Where the old names may stay: files that never leave this repository (its
# export's [private] list, when the manifest is here), and what copies the old
# data folder.
def private_patterns():
    manifest = ROOT / 'public-manifest.toml'
    if not manifest.is_file():
        return []
    import tomllib
    with open(manifest, 'rb') as f:
        globs = tomllib.load(f).get('private', {})
    out = []
    for g in globs:
        rx = re.escape(g).replace(r'\*\*/', '(.*/)?').replace(r'\*\*', '.*').replace(r'\*', '[^/]*')
        out.append(re.compile(rx.replace(r'\?', '[^/]') + '$'))
    return out


OLD_FOLDER_ALLOWED = {'switch_port/include/nx_product.h', 'switch_port/include/nx_platform.h',
                      'switch_port/scripts/play_linux.sh', 'switch_port/scripts/check_names.py',
                      'switch_port/scripts/check_data_copy.sh'}
OLD_NAMES = [
    (re.compile(r'Pok[eé]mon Pinball R/S'), 'the old display name'),
    (re.compile(r'Poke Pinball'), 'the name without its accent'),
    (re.compile(r'(?<![\w-])pinballnx(-import)?\.nro'), 'the old NRO name'),
    (re.compile(r'(?<![\w-])pokepinball-(windows|linux|import|debug|release)'), 'an old package name'),
    (re.compile(r'(?<![\w-])pokepinball\.(desktop|png)'), 'the old desktop entry or icon'),
    (re.compile(r'applicationId\s+.dev\.zallax\.pinball'), 'the old Android id'),
    (re.compile(r'default_icon\.jpg'), "libnx's stock icon"),
]
# The program's old name, where players read it.
OLD_EXE = re.compile(r'(?<![\w/-])pinballnx\.exe')
PLAYER_DOCS = re.compile(r'^(public/|switch_port/(windows|linux)/README\.txt$)')
# The old data folder's name as a path's last part (not pokepinballrs, the
# decompilation, nor pokepinball-main, a worktree's name).
OLD_FOLDER = re.compile(r'(?<![\w.-])(?:share|switch|APPDATA%|XDG_DATA_HOME|%s)[/\\]pokepinball(?![\w-]|\.\w)')


def main():
    p = product()
    name, slug, version, short = p['GAME_NAME'], p['GAME_SLUG'], p['GAME_VERSION'], p['GAME_SHORT']
    if 'Poke ' in name or 'Poke ' in short:
        PROBLEMS.append('product.mk: the name is written "Poké", with its accent')

    # The version: three numbers and a number, that the builds take from there.
    if not re.fullmatch(r'\d+\.\d+\.\d+', version) or not re.fullmatch(r'[1-9]\d*', p['GAME_VERSION_CODE']):
        PROBLEMS.append('product.mk: GAME_VERSION is three numbers (1.2.3), GAME_VERSION_CODE one')
    if '#define NX_GAME_VERSION' in read('switch_port/include/nx_product.h'):
        PROBLEMS.append('switch_port/include/nx_product.h: the version by hand (nx_version.h has it)')
    for rel, text in (('switch_port/windows/pinballnx.rc', '\nFILEVERSION NX_GAME_VERSION_NUMBERS, 0\n'),
                      ('switch_port/windows/pinballnx.rc', '\nPRODUCTVERSION NX_GAME_VERSION_NUMBERS, 0\n'),
                      ('switch_port/windows/pinballnx.rc', 'VALUE "FileVersion", NX_GAME_VERSION\n'),
                      ('switch_port/windows/pinballnx.rc', 'VALUE "ProductVersion", NX_GAME_VERSION\n'),
                      ('switch_port/windows/pinballnx.manifest.in', 'version="@VERSION@.0"'),
                      ('android_port/app/build.gradle', 'versionCode product.GAME_VERSION_CODE as int\n'),
                      ('android_port/app/build.gradle', 'versionName product.GAME_VERSION\n')):
        want(rel, text, "product.mk's version")

    # The game's page, which the title menu shows: the site, never the repository.
    if not re.fullmatch(r'https://[a-z0-9-]+(\.[a-z0-9-]+)+', p.get('GAME_SITE', '')):
        PROBLEMS.append('product.mk: GAME_SITE is https://NAME, with nothing after it')
    want('switch_port/Makefile', '#define NX_GAME_SITE "$(GAME_SITE)"', "product.mk's page")
    want('switch_port/src/fe_menu.c', 'strstr(NX_GAME_SITE, "://")', 'the page in the title menu')

    # The updates: where the game looks for them, and the key it believes.
    if not re.fullmatch(r'https://github\.com/[\w.-]+/[\w.-]+', p['GAME_REPOSITORY']):
        PROBLEMS.append('product.mk: GAME_REPOSITORY is https://github.com/OWNER/NAME')
    if not re.fullmatch(r'none|[0-9a-f]{64}', p['GAME_UPDATE_KEY']):
        PROBLEMS.append('product.mk: GAME_UPDATE_KEY is 64 hexadecimal digits in small letters, or none')

    # C
    h = read('switch_port/include/nx_product.h')
    for macro, value in (('NX_GAME_NAME', name), ('NX_GAME_SLUG', slug)):
        if f'#define {macro} "{value}"' not in h:
            PROBLEMS.append(f'switch_port/include/nx_product.h: {macro} should be "{value}"')

    # Windows: resources, manifest, README; the ZIP's name follows GAME_SLUG.
    rc = 'switch_port/windows/pinballnx.rc'
    for key in ('FileDescription', 'ProductName'):
        want(rc, f'VALUE "{key}", "{name}"', key)
    want(rc, f'VALUE "CompanyName", "{p["GAME_AUTHOR"]}"', 'CompanyName')
    want(rc, f'VALUE "OriginalFilename", "{slug}.exe"', 'OriginalFilename')
    want('switch_port/windows/pinballnx.manifest.in', f'name="{slug}"', 'the assembly')
    want('switch_port/windows/README.txt', f'{name}, for Windows', 'the name')
    want('switch_port/windows/README.txt', f'{slug}.exe', 'the program')
    want('switch_port/windows/README.txt', f'%APPDATA%\\{slug}', 'the data folder')

    # Linux: the desktop entry, its icon, the README.
    desktop = f'switch_port/linux/{slug}.desktop'
    want(desktop, f'\nName={name}\n', 'Name')
    want(desktop, f'\nIcon={slug}\n', 'Icon')
    for rel in (f'switch_port/linux/{slug}.png', 'switch_port/icon/icon.jpg', 'switch_port/icon/icon.ico'):
        if not (ROOT / rel).is_file():
            PROBLEMS.append(f'{rel}: missing (scripts/make_icons.py)')
    want('switch_port/scripts/appimage.sh', f'{slug}.desktop', 'the desktop entry')
    want('switch_port/linux/README.txt', f'{name}, for Linux', 'the name')
    want('switch_port/linux/README.txt', f'{slug}-linux-x86_64.AppImage', 'the AppImage')
    want('switch_port/linux/README.txt', f'~/.local/share/{slug}', 'the data folder')
    want('switch_port/scripts/play_linux.sh', f'/{slug}"', 'the data folder')

    # The public documents and the scripts that look for the packages by name.
    want('public/README.md', f'# {name}\n', 'the title')
    want('LICENSE-PORT.md', f'"{name} by Zallax and contributors"', 'the credit line')
    want('LICENSE-PORT.md', 'https://github.com/ZallaxDev/new-pokepinball', 'the repository')
    want('NOTICE.md', f'*{name}*', 'the name')
    for rel, text in (('public/docs/INSTALL.md', f'{slug}-windows.zip'),
                      ('public/docs/INSTALL.md', f'{slug}-linux-x86_64.AppImage'),
                      ('public/docs/INSTALL.md', f'{slug}-import.nro'),
                      ('public/docs/INSTALL.md', f'sdmc:/switch/{slug}'),
                      ('public/README.md', f'{slug}-android.apk'),
                      ('switch_port/scripts/check_windows.sh', f'/{slug}-windows'),
                      ('switch_port/scripts/check_windows.sh', f'{slug}.exe'),
                      ('switch_port/scripts/check_appimage.sh', f'/{slug}-linux-x86_64'),
                      ('switch_port/scripts/check_appimage.sh', f'.local/share/{slug}"'),
                      ('switch_port/scripts/audit_rom.sh', f'{slug}-import.nro'),
                      ('switch_port/scripts/emu/ryujinx.sh', f'switch/{slug}"'),
                      ('switch_port/scripts/emu/ryujinx.sh', f'{slug}.nro'),
                      ('switch_port/scripts/hw/nxlink.sh', f'{slug}.nro'),
                      ('android_port/scripts/build.sh', f'{slug}$SUFFIX')):
        want(rel, text, 'the name')

    # The old names, anywhere they do not belong.
    private = private_patterns()
    for rel in tracked():
        if rel == 'switch_port/scripts/check_names.py' or any(rx.match(rel) for rx in private):
            continue
        path = ROOT / rel
        try:
            text = path.read_text(encoding='utf-8')
        except (UnicodeDecodeError, IsADirectoryError, FileNotFoundError):
            continue
        for n, line in enumerate(text.splitlines(), 1):
            for pattern, what in OLD_NAMES:
                if pattern.search(line):
                    PROBLEMS.append(f'{rel}:{n}: {what}: {line.strip()[:120]}')
            if PLAYER_DOCS.match(rel) and OLD_EXE.search(line):
                PROBLEMS.append(f'{rel}:{n}: the old program name: {line.strip()[:120]}')
            if rel not in OLD_FOLDER_ALLOWED and OLD_FOLDER.search(line):
                PROBLEMS.append(f'{rel}:{n}: the old data folder: {line.strip()[:120]}')

    for problem in PROBLEMS:
        print(problem)
    print(f'check_names: {name} / {short} / {slug} / {p["ANDROID_ID"]} {version}: '
          + (f'{len(PROBLEMS)} problem(s)' if PROBLEMS else 'all agree'))
    return 1 if PROBLEMS else 0


if __name__ == '__main__':
    sys.exit(main())
