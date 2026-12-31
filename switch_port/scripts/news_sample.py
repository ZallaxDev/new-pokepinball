#!/usr/bin/env python3
"""News of a length made for a test, each change as long as texts.py lets it be:

    news_sample.py short VERSION FOLDER     two changes in VERSION: they fit
    news_sample.py long VERSION FOLDER      twelve changes in VERSION
    news_sample.py several VERSION FOLDER   three in VERSION and in each of five before it

Each change is made of the language's own words (the options' help), as many
letters as the limit. Made for scripts/check_news.sh (Makefile, news-sample-*).
"""
import os
import re
import shutil
import sys

import texts

SIZES = {'short': (2, 1), 'long': (12, 1), 'several': (3, 6)} # changes in each version, versions


def wide(text):
    return sum(2 if ord(c) >= 0x2e80 else 1 for c in text)


def changes(code, count):
    """That many texts of NEWS_LONGEST letters."""
    table = texts.read_table(code)
    said = ' '.join(t for k, (t, _) in table.items() if k.endswith('_help') and '{' not in t).replace('\n', ' ').replace(':', '')
    cjk = code in ('ja', 'zh-CN')
    words = re.findall(r'.', said) if cjk else said.split()
    joint = '' if cjk else ' '
    words *= 1 + count * texts.NEWS_LONGEST // len(said)
    out = []
    while len(out) < count:
        line = words.pop(0)
        while wide(line + joint + words[0]) <= texts.NEWS_LONGEST:
            line += joint + words.pop(0)
        # (To the last letter: a word cut if need be.)
        for c in joint + words[0]:
            if wide(line + c) <= texts.NEWS_LONGEST:
                line += c
        line = line.strip()
        out.append(line + '.' * (texts.NEWS_LONGEST - wide(line)))
    return out


def main():
    if len(sys.argv) != 4 or sys.argv[1] not in SIZES:
        sys.exit(__doc__)
    kind, version, folder = sys.argv[1:]
    number = 0
    for n in version.split('.'):
        number = number * 1000 + int(n)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    each, versions = SIZES[kind]
    said = {code: changes(code, each * versions) for code, _, _ in texts.read_languages()}
    for i in range(versions):
        n = number - i  # (any that is before it)
        name = f'{n // 1000000}.{n // 1000 % 1000}.{n % 1000}'
        with open(os.path.join(folder, name + '.txt'), 'w', encoding='utf-8') as file:
            for code, lines in said.items():
                file.write(f'[{code}]\n' + ''.join(line + '\n' for line in lines[i * each:(i + 1) * each]) + '\n')


main()
