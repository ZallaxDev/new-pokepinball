#!/usr/bin/env python3
"""A test of the texts on every screen, before there are translations: a
copy of texts/ in which Spanish's table is a sample made from the English.

    text_sample.py long|ja OUT_DIR

long  every text longer than any language will make it, in the letters the
      new languages need: ã ç ß œ ñ ü ê... Short texts double (Back is
      [Bäçk-Ñœßãêÿ]), long ones grow by a half; a text of one word stays one
      word, the hardest case. [ ] at both ends show what is cut.
ja    every text in Japanese-looking placeholder kana and kanji of the
      font, as wide as Japanese is: no spaces, 、 and 。, 「」, ー and small
      kana where a line may not start.

The game built with one (make PLATFORM=host text-sample-long, or -ja) shows
it as Spanish: language=1. Nothing here is a translation.
"""
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TEXTS = os.path.join(HERE, '..', 'texts')
sys.path.insert(0, HERE)
import texts  # noqa: E402  (its reader and checks)

VALUE = texts.VALUE
SPLIT = re.compile(r'(\{[a-z][a-z0-9_]*(?::0?\d*d)?\}|\n)')
HARD = 'ãçßœñüêÿäöåøéèàìòùâîôûëïÃÇŒÑÜÊÉÀÖ'
# What the Japanese placeholder is cut from: every letter in the font (see
# scripts/fe_font.py), and kinsoku's cases.
JA = ('ポケモンピンボールのハイスコアを、ルビーとサファイアのテーブルでめざそう。'
      '「ボーナス」ステージでは、ちょっとだけボールがはやくなります！'
      'ゲームをセーブしますか？日本語でプレイできます。ジャンプ（ロゴ）をタッチ：')
NOT_FIRST = '、。！？）」ーャュョッァィゥェォ：'


def pad(word, extra, seed):
    """word and extra letters of HARD, inside the word, hyphenated as a word
    of a language could be."""
    filler = ''.join(HARD[(seed + i * 7) % len(HARD)] for i in range(extra))
    filler = filler.upper() if word.isupper() else filler
    return word + ('-' + filler if extra > 2 else filler)


def lengthen(text, seed):
    """text, longer: [ ] at the ends, its words padded."""
    parts = SPLIT.split(text)
    total = len(VALUE.sub('', text))
    grow = 1.0 if total <= 10 else .6 if total <= 20 else .45
    out = []
    for part in parts:
        if not part or VALUE.fullmatch(part) or part == '\n':
            out.append(part)
            continue
        words = part.split(' ')
        for i, w in enumerate(words):
            letters = sum(c.isalpha() for c in w)
            if letters >= 2:
                words[i] = pad(w, max(1, round(len(w) * grow)), seed + i)
        out.append(' '.join(words))
    return '[' + ''.join(out) + ']'


def japanese(text, seed):
    """As many placeholder letters as Japanese would take for text."""
    parts = SPLIT.split(text)
    out = []
    at = seed * 11 % len(JA)
    for part in parts:
        if not part or VALUE.fullmatch(part) or part == '\n':
            out.append(part)
            continue
        letters = sum(c.isalnum() for c in part)
        n = max(1, round(letters * .6)) if letters else 0
        while JA[at % len(JA)] in NOT_FIRST:
            at += 1
        piece = ''.join(JA[(at + i) % len(JA)] for i in range(n))
        at += n
        # Keep the English's own marks at the ends (a : or ?).
        lead = re.match(r'\s*', part)[0]
        tail = re.search(r'[\s.:?!%°"\']*$', part)[0].strip()
        tail = tail.replace('?', '？').replace('!', '！').replace(':', '：').replace('.', '。')
        out.append((' ' if lead else '') + piece + tail)
    return ''.join(out)


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ('long', 'ja'):
        sys.exit(__doc__)
    kind, out = sys.argv[1:]
    if os.path.isdir(out):
        shutil.rmtree(out)
    shutil.copytree(TEXTS, out)
    english = texts.read_table('en')
    texts.stop_if_wrong()
    make = lengthen if kind == 'long' else japanese
    lines = [f'# A sample of {kind} texts made by scripts/text_sample.py: not a translation.']
    section = None
    for n, (key, (text, _)) in enumerate(english.items()):
        head, name = key.split('.', 1)
        if head == 'format':
            continue  # (Spanish's own: numbers are not the test.)
        if head != section:
            lines += ['', f'[{head}]']
            section = head
        sample = re.sub(r'\{([a-z0-9_]+):[0-9d]+\}', r'{\1}', make(text, n))  # (:d is the English's to say)
        lines.append(f'{name} = ' + sample.replace('\n', '\\n'))
    with open(os.path.join(TEXTS, 'es.txt'), encoding='utf-8') as file:
        spanish = file.read()
    fmt = re.search(r'^\[format\]\n(?:[^\[\n].*\n)*', spanish, re.M)[0]
    with open(os.path.join(out, 'es.txt'), 'w', encoding='utf-8') as file:
        file.write(fmt + '\n'.join(lines) + '\n')


main()
