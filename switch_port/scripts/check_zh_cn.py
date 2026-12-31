#!/usr/bin/env python3
"""Check the complete Simplified Chinese translation after the bootstrap.

    python3 switch_port/scripts/check_zh_cn.py [--pokeapi CSV_DIR]

Optional local PokéAPI tables compare the names and categories of both
collections by species identifier. No network, ROM or font files needed.
"""
import argparse
import csv
from pathlib import Path
import re
import sys

import texts

PORT = Path(__file__).resolve().parents[1]
SAVED = ['en', 'es', 'fr', 'de', 'it', 'pt-BR', 'ja', 'zh-CN']


def require(test, message):
    if not test:
        sys.exit(f'check_zh_cn: {message}')


def reference(folder):
    def rows(name):
        with (folder / name).open(encoding='utf-8-sig', newline='') as file:
            yield from csv.DictReader(file)

    species = {r['id']: r['identifier'].replace('-', '_') for r in rows('pokemon_species.csv')}
    return {species[r['pokemon_species_id']]: (r['name'], r['genus'].removesuffix('宝可梦'))
            for r in rows('pokemon_species_names.csv') if r['local_language_id'] == '12'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pokeapi', type=Path, help='folder of pokemon_species.csv and pokemon_species_names.csv')
    args = parser.parse_args()
    if not Path(texts.SPECIES_H).is_file():
        texts.SPECIES_H = PORT.parent / 'build/upstream/include/constants/species.h'
    require(Path(texts.SPECIES_H).is_file(), 'run switch_port/scripts/upstream_bootstrap.py first')

    languages, ui, dex = texts.read_all()  # Includes both weights and the language picker's labels.
    require([code for code, _, _ in languages[:len(SAVED)]] == SAVED, 'saved language numbers changed')
    require(languages[7] == ('zh-CN', True, '简体中文'), 'language 7 should be metric Simplified Chinese')
    missing = ui['en'].keys() - ui['zh-CN'].keys()
    require(not missing, 'missing UI texts: ' + ', '.join(sorted(missing)))
    version = re.search(r'^GAME_VERSION := (\S+)', (PORT / 'product.mk').read_text(encoding='utf-8'), re.M)[1]
    news = texts.read_news(version)  # Includes the same platform filters as English for every version.

    expected = reference(args.pokeapi) if args.pokeapi else None
    seen = {}
    shared = 0
    for folder, order in texts.DEX.items():
        table = dex[folder]['zh-CN']
        species = order()
        require(len(set(species)) == len(species), f'{folder}: duplicate species')
        names = set()
        for key in species:
            for field in texts.DEX_FIELDS:
                require((key, field) in table, f'{folder}: missing {key}.{field}')
            name, category, entry = (table[key, field][0] for field in texts.DEX_FIELDS)
            require(name not in names, f'{folder}: duplicate name {name}')
            names.add(name)
            if expected is not None:
                require((name, category) == expected.get(key), f'{folder}: check {key} ({name}, {category})')
            if key in seen:
                shared += 1
                require(seen[key][:2] == (name, category), f'{key}: inconsistent name or category')
                require(seen[key][2] != entry, f'{key}: same description in both collections')
            seen[key] = name, category, entry
        print(f'{folder}: {len(species)} species, all names, categories and descriptions present')

    # A Japanese-only glyph cannot stand in for a missing SC glyph, even if
    # it is in the same Unicode block. Check the reverse direction too.
    for code, other in (('zh-CN', 'ja'), ('ja', 'zh-CN')):
        foreign = texts.font_letters(other) - texts.font_letters(code)
        han = [c for c in foreign if 0x4e00 <= c <= 0x9fff]
        require(han and texts.font_error(code, chr(min(han))), f'{code}: wrong font accepted')
    print(f'zh-CN: {len(ui["zh-CN"])} UI texts, {len(news)} versions, {sum(len(lines) for _, _, lines in news)} changes, '
          f'{shared} shared species, {len(texts.font_letters("zh-CN"))} glyphs in both weights')


if __name__ == '__main__':
    main()
