#!/usr/bin/env python3
"""The game's texts: one table per language (texts/CODE.txt, the languages in
texts/languages.txt), turned into C and checked.

    texts.py check-public VERSION   validate public texts without the GBA source tree
    texts.py header OUT.h          the keys and the languages, for the code
    texts.py tables OUT.c REPORT   the texts; what a language lacks, in REPORT
    texts.py unused FILE...        keys no source file uses, as an error
    texts.py missing CODE          all that a language lacks, with the English
    texts.py news VERSION [OUT.c]  what each version changed (texts/news/VERSION.txt,
                                   NEWS_DIR), for the window after an update; an error
                                   if VERSION has none, or a language lacks something

The Pokédex's names, categories and entries are in texts/dex/CODE.txt, one
[species] each (include/constants/species.h's names, in small letters):
name, category and text. English has no table there: its come from the
game. What one lacks shows in English too, and is reported with the rest.
The 151 of the Game Boy's game (include/fe_dex_gb.h) are the same in
texts/dex_gb/CODE.txt, by National number; their order is ORDER.txt's there.

A key shop.title is TX_SHOP_TITLE in the code (include/fe_text.h): FeText() of
it, or FeTextf() if the text has {values}. English is the reference. What a
table lacks shows in English and is reported (REPORT is printed at the end of
every build); anything else wrong stops the build: a key English does not
have, a key twice, values or line breaks that are not the English ones, a key
nobody uses, a letter the frontend's font lacks (src/fe_font.h: run
scripts/fe_font.py again).
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
# (TEXTS_DIR: another copy of them, scripts/text_sample.py's.)
OWN = os.path.join(HERE, '..', 'texts')
ROOT = os.environ.get('TEXTS_DIR') or OWN
# (TEXTS_SET: a second set of texts beside the game's, with its own keys, in
# the game's languages: NAME_KEY in the code, and NAME_Texts.)
SET = os.environ.get('TEXTS_SET')
PREFIX = SET or 'TX'
FONT = os.path.join(HERE, '..', 'src', 'fe_font.h')
NAME = r'[a-z][a-z0-9_]*'
# {coins:d}, {number:03d} or {name}; only the English table says which kind.
VALUE = re.compile(r'\{(' + NAME + r')(?::(0?\d*d))?\}')
MAX_VALUES = 8
SHOWN = 10  # how many missing texts of a language a build names
SPECIES_H = os.path.join(HERE, '..', '..', 'include', 'constants', 'species.h')
DEX_COUNT = 205  # include/fe_menu.h's FE_DEX_COUNT: the species the Pokédex has
DEX_FIELDS = ('name', 'category', 'text')
errors = []


def error(path, line, message):
    errors.append(f'texts/{os.path.basename(path)}:{line}: error: {message}')


def stop_if_wrong():
    if errors:
        sys.exit('\n'.join(errors))


def lines(path):
    """Its lines with something in them, comments out: (number, text)."""
    try:
        with open(path, encoding='utf-8') as file:
            text = file.read()
    except UnicodeDecodeError as wrong:
        sys.exit(f'texts/{os.path.basename(path)}:1: error: not UTF-8 ({wrong})')
    for number, line in enumerate(text.removeprefix('﻿').split('\n'), 1):
        line = line.strip(' \t\r')  # (not every space: some languages write numbers with a narrow one)
        if line and not line.startswith('#'):
            yield number, line


def read_languages():
    """[(code, metric, name)], in the order the settings file numbers them."""
    path, found = os.path.join(OWN if SET else ROOT, 'languages.txt'), []
    for number, line in lines(path):
        parts = line.split(None, 2)
        if len(parts) != 3 or parts[1] not in ('metric', 'imperial') or not re.fullmatch(r'[a-z]{2,3}(-[A-Z]{2})?', parts[0]):
            error(path, number, 'not "CODE metric|imperial NAME", with a code like es or pt-BR')
        elif parts[0] in [code for code, _, _ in found]:
            error(path, number, f'{parts[0]} is there twice')
        elif not os.path.exists(os.path.join(ROOT, parts[0] + '.txt')):
            error(path, number, f'there is no texts/{parts[0]}.txt')
        else:
            found.append((parts[0], parts[1] == 'metric', parts[2]))
    for file in sorted(os.listdir(ROOT)):
        if file.endswith('.txt') and file != 'languages.txt' and file[:-4] not in [code for code, _, _ in found]:
            error(os.path.join(ROOT, file), 1, 'its language is not in languages.txt')
    if not errors and (not found or found[0][0] != 'en'):
        error(path, 1, 'the first language has to be en, the reference')
    stop_if_wrong()
    return found


def read_table(code):
    """{key: (text, line)}; \\n in a text is a new line."""
    path, table, section = os.path.join(ROOT, code + '.txt'), {}, None
    for number, line in lines(path):
        head = re.fullmatch(r'\[(' + NAME + r')\]', line)
        entry = re.fullmatch(r'(' + NAME + r')[ \t]*=[ \t]*(.*)', line)
        if head:
            section = head[1]
        elif not entry or section is None:
            error(path, number, 'not "[section]", nor "key = text" inside one')
        elif not entry[2]:
            error(path, number, f'{section}.{entry[1]} has no text: leave the line out to show it in English')
        elif f'{section}.{entry[1]}' in table:
            error(path, number, f'{section}.{entry[1]} is there twice')
        else:
            text = entry[2].replace('\\n', '\n')
            if '\\' in text or any(ord(c) < 32 and c != '\n' for c in text):
                error(path, number, 'a \\ that is not \\n, or a control character')
            table[f'{section}.{entry[1]}'] = (text, number)
    return table


def dex_species():
    """The Pokédex's species, in the game's order: treecko, grovyle..."""
    with open(SPECIES_H, encoding='utf-8') as file:
        found = {int(m[2]): m[1].lower() for m in re.finditer(r'#define SPECIES_(\w+)\s+(\d+)\b', file.read())}
    return [found[i] for i in range(DEX_COUNT)]


def dex_gb_species():
    """The Game Boy game's species, by National number: bulbasaur, ivysaur..."""
    return [line for _, line in lines(os.path.join(ROOT, 'dex_gb', 'ORDER.txt'))]


# The Pokédex's collections: the folder of each in texts/ and its species.
DEX = {'dex': dex_species, 'dex_gb': dex_gb_species}


def read_dex(code, folder='dex', check_species=True):
    """{(species, field): (text, line)}, from texts/FOLDER/CODE.txt if there is one."""
    path, table, species = os.path.join(ROOT, folder, code + '.txt'), {}, None
    if not os.path.exists(path):
        return table
    known = set(DEX[folder]()) if check_species else None
    for number, line in lines(path):
        head = re.fullmatch(r'\[(' + NAME + r')\]', line)
        entry = re.fullmatch(r'(' + NAME + r')[ \t]*=[ \t]*(.*)', line)
        if head:
            species = head[1]
            if known is not None and species not in known:
                error(path, number, f'{species} is not one of the Pokédex\'s species (include/constants/species.h; dex_gb: ORDER.txt)')
        elif not entry or species is None:
            error(path, number, 'not "[species]", nor "name|category|text = text" inside one')
        elif entry[1] not in DEX_FIELDS:
            error(path, number, f'{entry[1]}: only ' + ', '.join(DEX_FIELDS))
        elif (species, entry[1]) in table:
            error(path, number, f'{species}.{entry[1]} is there twice')
        elif entry[2]:  # (empty: still to be written, shown in English)
            if '\\' in entry[2] or '{' in entry[2] or '}' in entry[2] or any(ord(c) < 32 for c in entry[2]):
                error(path, number, 'a \\, { or } or a control character: a Pokédex text is plain')
            table[(species, entry[1])] = (entry[2], number)
    return table


def values(text):
    """{name: how it is written, or None for a text}, in order."""
    return {m[1]: m[2] for m in VALUE.finditer(text)}


def read_all(public_only=False):
    """The languages, and each one's table, checked against the English."""
    languages = read_languages()
    tables = {code: read_table(code) for code, _, _ in languages}
    identifiers = {}
    for code, table in tables.items():
        path = os.path.join(ROOT, code + '.txt')
        for key, (text, number) in table.items():
            if '{' in VALUE.sub('', text) or '}' in VALUE.sub('', text):
                error(path, number, f'{key}: a {{ or }} that is not a {{value}}')
            if code == 'en':
                kinds = [(m[1], m[2]) for m in VALUE.finditer(text)]
                if len(set(kinds)) != len(values(text)) or len(values(text)) > MAX_VALUES:
                    error(path, number, f'{key}: a value of two kinds, or more than {MAX_VALUES}')
                if identifiers.setdefault(identifier(key), key) != key:
                    error(path, number, f'{key} and {identifiers[identifier(key)]} are the same in the code')
                continue
            if key not in tables['en']:
                error(path, number, f'{key} is not in en.txt')
                continue
            if text.count('\n') != tables['en'][key][0].count('\n'):
                error(path, number, f'{key}: not as many \\n as in the English')
            if any(values(text).values()):
                error(path, number, f'{key}: how a value is written (:d) is said in en.txt only')
            mine, english = set(values(text)), set(values(tables['en'][key][0]))
            if mine != english:
                what = [f'{{{v}}} is missing' for v in sorted(english - mine)] + [f'{{{v}}} is not in the English' for v in sorted(mine - english)]
                error(path, number, f'{key}: ' + ', '.join(what))
    for folder in DEX:
        path = os.path.join(ROOT, folder)
        if os.path.exists(os.path.join(path, 'en.txt')):
            error(os.path.join(path, 'en.txt'), 1, 'English\'s Pokédex comes from the game: no table')
        for file in sorted(os.listdir(path)) if os.path.isdir(path) else []:
            if file.endswith('.txt') and file != 'ORDER.txt' and file[:-4] not in tables:
                error(os.path.join(path, file), 1, 'its language is not in languages.txt')
    # The public export does not contain the GBA decompilation's exact species
    # header. Validate syntax, duplicate keys and font coverage even there;
    # keep the Game Boy ORDER.txt check and the full build's exact GBA check.
    gba_species = not public_only or os.path.isfile(SPECIES_H)
    dex = {folder: {code: read_dex(code, folder, folder != 'dex' or gba_species)
                   for code in tables if code != 'en'} for folder in DEX}
    font = font_letters()
    every = [(code, os.path.join(ROOT, code + '.txt'), table) for code, table in tables.items()]
    every += [(code, os.path.join(ROOT, folder, code + '.txt'), {'.'.join(k): v for k, v in table.items()})
              for folder in DEX for code, table in dex[folder].items()]
    for code, path, table in every:
        for key, (text, number) in table.items():
            lacks = sorted({c for c in text if c != '\n' and ord(c) not in font})
            if lacks:
                error(path, number, f'{key}: the font has no ' + ' '.join(f'{c} (U+{ord(c):04X})' for c in lacks)
                      + ': run switch_port/scripts/fe_font.py again (it says how)')
    stop_if_wrong()
    return languages, tables, dex


def font_letters():
    """The codes src/fe_font.h has a glyph for (in both weights)."""
    with open(FONT, encoding='utf-8') as file:
        text = file.read()
    weights = re.findall(r'Glyphs\[\d+\] = \{(.*?)\};', text, re.S)
    sets = [{int(c) for c in re.findall(r'\{(\d+),', w)} for w in weights]
    return set.intersection(*sets) if sets else set()


NEWS_MOST = 40     # lines of a version on one platform (the window scrolls: only against a mistake)
NEWS_LONGEST = 130  # letters of a line, a Japanese one counted twice
NEWS_PLATFORMS = {'pc': 1, 'switch': 2, 'android': 4}


def read_news(version):
    """[(numbers, version, [(platforms, {code: text})])], the newest first; it has to have VERSION."""
    folder = os.environ.get('NEWS_DIR') or os.path.join(OWN, 'news')
    codes, font, found = [code for code, _, _ in read_languages()], font_letters(), []
    for file in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        if file.startswith('.') or file.endswith('~'):  # (an editor's)
            continue
        path, name = os.path.join(folder, file), file.removesuffix('.txt')
        label = os.path.join('news', file)
        if not file.endswith('.txt') or not re.fullmatch(r'\d{1,3}\.\d{1,3}\.\d{1,3}', name):
            errors.append(f'texts/{label}:1: error: not VERSION.txt, as 1.2.3.txt')
            continue

        def wrong(number, message):
            errors.append(f'texts/{label}:{number}: error: {message}')

        table, code = {}, None
        for number, line in lines(path):
            head = re.fullmatch(r'\[(.+)\]', line)
            if head:
                code = head[1]
                if code not in codes or code in table:
                    wrong(number, f'[{code}] is there twice, or not in languages.txt')
                table[code] = []
                continue
            if code is None:
                wrong(number, 'a line before the first [language]')
                continue
            only = re.match(r'((?:pc|switch|android)(?: (?:pc|switch|android))*): *', line)
            text = line[only.end():] if only else line
            platforms = sum(NEWS_PLATFORMS[p] for p in set(only[1].split())) if only else 7
            start = text.partition(':')[0]
            if ':' in text and (re.fullmatch(r'[a-z ,]+', start) or set(re.findall(r'\w+', start.lower())) & set(NEWS_PLATFORMS)):
                wrong(number, f'"{start}:" is not a platform: pc, switch or android, in small letters, with spaces between them')
            if not text or '\\' in text or any(ord(c) < 32 for c in text):
                wrong(number, 'no text, a \\ or a control character')
            if sum(2 if ord(c) >= 0x2e80 else 1 for c in text) > NEWS_LONGEST:
                wrong(number, f'too long: {NEWS_LONGEST} letters at most (Japanese, half)')
            lacks = sorted({c for c in text if ord(c) not in font})
            if lacks:
                wrong(number, 'the font has no ' + ' '.join(f'{c} (U+{ord(c):04X})' for c in lacks)
                      + ': run switch_port/scripts/fe_font.py again (it says how)')
            table[code].append((platforms, text))
        for code in codes:
            if not table.get(code):
                wrong(1, f'[{code}] is missing, or empty')
            elif [p for p, _ in table[code]] != [p for p, _ in table.get('en') or []]:
                wrong(1, f'[{code}] has not the same lines as [en], for the same platforms')
        for platform, bit in NEWS_PLATFORMS.items():
            count = sum(1 for p, _ in table.get('en') or [] if p & bit)
            if not 1 <= count <= NEWS_MOST:
                wrong(1, f'{count} lines for {platform}: from 1 to {NEWS_MOST}')
        found.append((tuple(int(n) for n in name.split('.')), name, table))
    if version not in [name for _, name, _ in found]:
        errors.append(f'texts/news/{version}.txt:1: error: version {version} does not say what it changes: '
                      'write it, in every language (the other files there say how)')
    stop_if_wrong()
    return [(numbers, name, [(table['en'][i][0], {code: table[code][i][1] for code in codes}) for i in range(len(table['en']))])
            for numbers, name, table in sorted(found, reverse=True)]


def news(version, out=None):
    every = read_news(version)
    if out is None:
        return
    codes = [code for code, _, _ in read_languages()]
    text = ['/* Made by scripts/texts.py from texts/news/: see include/fe_news_data.h. */', '#include "fe_news_data.h"', '']
    for numbers, _, changes in every:
        text.append(f'static const FeNewsLine kLines{"_".join(map(str, numbers))}[] = {{')
        for platforms, said in changes:
            text.append('    {{' + ',\n      '.join(c_string(said[code]) for code in codes) + f'}}, {platforms}}},')
        text += ['};', '']
    text.append('const FeNewsVersion kFeNews[] = {')
    for (a, b, c), name, changes in every:
        text.append(f'    {{{a * 1000000 + b * 1000 + c}, "{name}", {len(changes)}, kLines{a}_{b}_{c}}},')
    text += ['};', f'const int kFeNewsCount = {len(every)};', '']
    write(out, '\n'.join(text))


def identifier(key):
    return PREFIX + '_' + key.replace('.', '_').upper()


def c_string(text):
    out = ''
    for byte in text.encode():
        char = chr(byte)
        out += char if 32 <= byte < 127 and char not in '"\\?' else f'\\{byte:03o}'
    return f'"{out}"'


def write(path, text):
    with open(path + '.tmp', 'w', encoding='utf-8') as file:
        file.write(text)
    os.replace(path + '.tmp', path)


def header(out, public_only=False):
    languages, tables, _ = read_all(public_only=public_only)
    english = tables['en']
    plain = [k for k, (text, _) in english.items() if not values(text)]
    filled = [k for k, (text, _) in english.items() if values(text)]
    guard, fill = (f'{SET}_TEXT_IDS_H', f'{SET}_Fill') if SET else ('FE_TEXT_IDS_H', 'FeText_Fill')
    text = ['/* Made by scripts/texts.py from texts/: see include/fe_text.h. */', f'#ifndef {guard}', f'#define {guard}', '#include <stdio.h>', '']
    if not SET:
        text += [f'#define FE_LANGUAGE_COUNT {len(languages)}',
                 f'#define FE_DEX_TEXTS {DEX_COUNT} /* species with a name, a category and a text */',
                 f'#define FE_DEX_GB_TEXTS {len(dex_gb_species())} /* the same, of the Game Boy game */', '']
    text += ['enum', '{', f'    {PREFIX}_NONE,']
    text += [f'    {identifier(k)},' for k in plain]
    # Not for FeText(): their values would be left out.
    text += [f'    {identifier(k)}_FILLED,' for k in filled]
    text += [f'    {PREFIX}_COUNT', '};', '', f'void {fill}(char *out, int size, int id, const char *const *values);', '']
    for k in filled:
        kinds = values(english[k][0])
        name = identifier(k)
        text.append('/* ' + english[k][0].replace('\n', '\\n') + ' */')
        text.append(f'static inline void {name}_F(char *out, int size, '
                    + ', '.join(f'int value_{v}' if kind else f'const char *value_{v}' for v, kind in kinds.items()) + ')')
        text.append('{')
        for v, kind in kinds.items():
            if kind:
                text.append(f'    char digits_{v}[16];')
        text.append('    const char *values[] = {' + ', '.join(('digits_' if kind else 'value_') + v for v, kind in kinds.items()) + '};')
        text.append('')
        for v, kind in kinds.items():
            if kind:
                text.append(f'    snprintf(digits_{v}, sizeof(digits_{v}), "%{kind}", value_{v});')
        text += [f'    {fill}(out, size, {name}_FILLED, values);', '}', '']
    text += ['#endif', '']
    write(out, '\n'.join(text))


def tables_c(out, report):
    languages, tables, dex = read_all()
    english = tables['en']
    order = [k for k in english if not values(english[k][0])] + [k for k in english if values(english[k][0])]
    text = ['/* Made by scripts/texts.py from texts/: see include/fe_text.h. */', '#include "fe_text.h"', '']
    if SET:
        text += [f'extern const char *const {SET}_Texts[FE_LANGUAGE_COUNT][{SET}_COUNT];']
    else:
        text += ['const FeLanguage kFeLanguages[FE_LANGUAGE_COUNT] = {']
        text += [f'    {{"{code}", {c_string(name)}, {"true" if metric else "false"}}},' for code, metric, name in languages]
        text += ['};', '']
    text += ['/* (A value is a byte from 1: its place in the English text. A new line is 10.) */',
             f'const char *const {SET + "_Texts" if SET else "kFeTexts"}[FE_LANGUAGE_COUNT][{PREFIX}_COUNT] = {{']
    missing_lines = []
    for code, _, _ in languages:
        text += ['    {', '        "",']
        lacks = [k for k in order if k not in tables[code]]
        for k in order:
            places = list(values(english[k][0]))
            string = VALUE.sub(lambda m: chr(1 + places.index(m[1])), tables[code].get(k, english[k])[0])
            text.append(f'        {c_string(string)},')
        text.append('    },')
        if lacks:
            missing_lines.append(f'texts/{code}.txt: warning: {len(lacks)} of {len(order)} texts missing, shown in English:')
            missing_lines += ['    ' + k for k in sorted(lacks, key=list(english).index)[:SHOWN]]
            if len(lacks) > SHOWN:
                missing_lines.append(f'    ... (all of them: switch_port/scripts/texts.py missing {code})')
    if SET:
        write(out, '\n'.join(text + ['};', '']))
        write(report, ''.join(line + '\n' for line in missing_lines))
        return
    text += ['};', '', '/* The Pokédex\'s name, category and text of each species; NULL: the game\'s, in English. */']
    for folder, size in (('dex', 'FE_DEX_TEXTS'), ('dex_gb', 'FE_DEX_GB_TEXTS')):
        if folder != 'dex':
            text += ['};', '']
        text.append(f'const char *const {"kFeDexTexts" if folder == "dex" else "kFeDexGbTexts"}[FE_LANGUAGE_COUNT][{size}][3] = {{')
        species = DEX[folder]()
        for code, _, _ in languages:
            mine = dex[folder].get(code, {})
            text.append('    {')
            for s in species:
                text.append('        {' + ', '.join(c_string(mine[(s, f)][0]) if (s, f) in mine else 'NULL' for f in DEX_FIELDS) + '},')
            text.append('    },')
            lacks = [f'{s}.{f}' for s in species for f in DEX_FIELDS if (s, f) not in mine]
            if code != 'en' and lacks:
                missing_lines.append(f'texts/{folder}/{code}.txt: warning: {len(lacks)} of {len(species) * len(DEX_FIELDS)} Pokédex texts missing, shown in English:')
                missing_lines += ['    ' + k for k in lacks[:SHOWN]]
                if len(lacks) > SHOWN:
                    missing_lines.append(f'    ... (all of them: switch_port/scripts/texts.py missing {code})')
    text += ['};', '']
    write(out, '\n'.join(text))
    write(report, ''.join(line + '\n' for line in missing_lines))


def unused(sources):
    english = read_table('en')
    stop_if_wrong()
    used = set()
    for path in sources:
        with open(path, encoding='utf-8') as file:
            code = re.sub(r'/\*.*?\*/|//[^\n]*', '', file.read(), flags=re.S)
        used |= set(re.findall(r'\b' + PREFIX + r'_[A-Z0-9_]+\b', code))
    path = os.path.join(ROOT, 'en.txt')
    for key, (_, number) in english.items():
        if identifier(key) not in used:
            error(path, number, f'{key}: no source file uses {identifier(key)}')
    stop_if_wrong()


def missing(code):
    _, tables, dex = read_all()
    if code not in tables:
        sys.exit(f'texts/languages.txt has no {code}')
    for key, (text, _) in tables['en'].items():
        if key not in tables[code]:
            print(f'{key} = ' + text.replace('\n', '\\n'))
    if code != 'en':
        for folder, species in DEX.items():
            for s in species():
                for f in DEX_FIELDS:
                    if (s, f) not in dex[folder][code]:
                        print(f'{folder}/{code}.txt: [{s}] {f}')


if __name__ == '__main__':
    command = sys.argv[1:]
    if len(command) == 2 and command[0] == 'header':
        header(command[1])
    elif len(command) == 2 and command[0] == 'check-public':
        languages, tables, _ = read_all(public_only=True)
        read_news(command[1])
        for code, _, _ in languages:
            print(f'{code}: {len(tables[code])}/{len(tables["en"])} UI texts (missing fall back to English)')
        if not os.path.isfile(SPECIES_H):
            print('Exact GBA species IDs require the full source tree; all other text checks passed.')
    elif len(command) == 3 and command[0] == 'tables':
        tables_c(*command[1:])
    elif len(command) > 1 and command[0] == 'unused':
        unused(command[1:])
    elif len(command) == 2 and command[0] == 'missing':
        missing(command[1])
    elif len(command) in (2, 3) and command[0] == 'news':
        news(*command[1:])
    else:
        sys.exit(__doc__)
