#!/usr/bin/env python3
"""That the window with the news scrolls as it should, by its pictures
(scripts/check_news.sh; src/fe_news.c draws it):

    news_frames.py FOLDER TOP MIDDLE END AGAIN    frames: news_FRAME.bmp in FOLDER
    news_frames.py same A.bmp B.bmp               whole pictures
    news_frames.py list A.bmp B.bmp               only the middle of the window

A list higher than the window: at the top, half way, at the end, and back at
the top. Says what is wrong, one line each; nothing if all is right. Two
pictures are the same if no colour is more than 2 of 255 away (the graphics
card's own noise). Round the window the menu moves, and the badge's balls turn.
"""
import os
import sys

from PIL import Image, ImageChops


def same(a, b):
    return max(most for _, most in ImageChops.difference(a.convert('RGB'), b.convert('RGB')).getextrema()) <= 2


def two(how, a, b):
    a, b = Image.open(a), Image.open(b)
    if how == 'list':
        (w, h), unit = a.size, min(a.size) / 1080
        box = tuple(round(v) for v in (w / 2 - 400 * unit, h / 2 - 220 * unit, w / 2 + 400 * unit, h / 2 + 180 * unit))
        a, b = a.crop(box), b.crop(box)
    sys.exit(not same(a, b))


def main():
    if len(sys.argv) == 4 and sys.argv[1] in ('same', 'list'):
        two(*sys.argv[1:])
    if len(sys.argv) != 6:
        sys.exit(__doc__)
    top, middle, end, again = (Image.open(os.path.join(sys.argv[1], f'news_{int(n):05d}.bmp')).convert('L') for n in sys.argv[2:])
    unit = min(top.size) / 1080
    w, h = top.size[0] / unit, top.size[1] / unit
    land = w >= h
    # (As Draw places them, for the highest window there is.)
    width, high = (min(1180, w - 120), h - 130) if land else (940, h - 300)
    left, y0 = w / 2 - width / 2, h / 2 + 24 - high / 2
    y1 = y0 + high
    wrong = []

    def part(picture, a, b, x0=left + 70, x1=left + width - 60):
        return picture.crop(tuple(round(v * unit) for v in (x0, a, x1, b)))

    def ink(picture, a, b, **where):
        return part(picture, a, b, **where).getextrema()[0] < 170

    if not same(part(top, y0 + 50, y1 - 4), part(again, y0 + 50, y1 - 4)):
        wrong.append('back at the top it is not as it was')
    if same(part(top, y0 + 110, y1 - 190), part(middle, y0 + 110, y1 - 190)):
        wrong.append('it does not move')
    if same(part(end, y0 + 110, y1 - 190), part(middle, y0 + 110, y1 - 190)):
        wrong.append('it goes no further than half way')
    for name, picture in (('middle', middle), ('end', end)):
        # The badge's title, and the button from side to side of the card (but its round corners).
        for a, b, half in ((y0 - 40, y0 + 40, 90), (y1 - 143, y1 - 4, width / 2 - 50)):
            if not same(part(picture, a, b, w / 2 - half, w / 2 + half), part(top, a, b, w / 2 - half, w / 2 + half)):
                wrong.append(f'{name}: something over the title or the button')
    side = {'x1': w / 2 - 30}  # (beside the marks, which are in the middle)
    for name, picture in (('top', top), ('middle', middle), ('end', end)):
        if ink(picture, y1 - 176, y1 - 148, **side) or ink(picture, y0 + 42, y0 + 60, **side):
            wrong.append(f'{name}: the list leaves its room')
    if not ink(top, y0 + 80, y0 + 120):
        wrong.append('top: no first line')
    if not ink(end, y1 - 164 - 90, y1 - 164 - 50) or ink(end, y1 - 164 - 42, y1 - 164 - 12, **side):
        wrong.append('end: the last line is not whole at the foot')
    mark = {'x0': w / 2 - 14, 'x1': w / 2 + 14}
    marks = [(ink(p, y0 + 46, y0 + 64, **mark), ink(p, y1 - 172, y1 - 150, **mark)) for p in (top, middle, end)]
    if marks != [(False, True), (True, True), (True, False)]:
        wrong.append(f'the marks of more, above and below, are {marks}')
    print('\n'.join(wrong), end='\n' if wrong else '')
    sys.exit(bool(wrong))


main()
