#!/usr/bin/env python3
"""Rewrite the game's data assembly for a 64-bit (LP64) target.

The decomp's data (data/*.s and everything they .include) stores pointers as
4-byte words, laid out as agbcc's 32-bit structs. On AArch64/x86-64 the C code
reads those tables with 8-byte pointers and 8-byte aligned structs, so this
filter, run on the preprocessed source before `as`, rewrites them:

- `.4byte`/`.word` lines with a symbolic operand (a label, possibly plus an
  offset) become `.8byte`, each operand on its own 8-byte slot. Numeric-only
  words in a block that holds nothing but pointers (NULL entries) do too.
- Every label block holding pointers starts 8-byte aligned, each pointer is
  8-byte aligned (`.balign 8`, the struct member padding) and the block ends
  8-byte aligned (the struct's tail padding). `.space N` in a pointer-only
  block is a run of NULL entries and doubles.
- Song track data (sound/songs/*.s, everything but the song's header) is a
  byte stream: its GOTO/PATT targets become unaligned 8-byte words with no
  padding, which the C music player reads with memcpy.
- The voice, song-table and sprite-group-table macros are replaced by
  64-bit versions (switch_port/asm/*64.inc), written by hand for struct
  ToneData, Song and MusicPlayer, and gMain.spriteGroups' new offset.
- On x86-64 (DATA64_ARRAY_ALIGN=16), each global array exposed to C starts
  16-byte aligned: the psABI aligns arrays of 16 bytes or more to 16, and
  clang assumes it for `extern` arrays too, copying them with movaps.
- `.section .rodata` becomes `.data.rel.ro`: the tables hold absolute
  pointers, which a position-independent executable relocates at load time.

usage: data64.py ROOT [INPUT] > OUTPUT   (INPUT defaults to stdin)
"""
import os
import re
import sys

ROOT = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
ASM64 = os.path.join(HERE, '..', 'asm')
# 64-bit versions of macros, swapped in by name for the originals.
MACROS64 = ['music_voice64.inc', 'm4a64.inc', 'sprite_oam64.inc']
# Macro invocations that lay out a struct containing a pointer, and those
# that emit only pointers (a pointer table's entries).
STRUCT_MACROS = re.compile(r'^(voice_\w+|song|music_player)\b')
PTR_MACROS = re.compile(r'^spriteGroupAddrs\b')
# Alignment the C compiler assumes for large extern arrays (x86-64: 16).
ARRAY_ALIGN = int(os.environ.get('DATA64_ARRAY_ALIGN', '0') or 0)
LABEL = re.compile(r'^([A-Za-z_.$][\w.$]*)::?(.*)$')
INCLUDE = re.compile(r'^\s*\.include\s+"([^"]+)"')
EQU = re.compile(r'^\s*(?:\.equ|\.set)\s+([A-Za-z_.$][\w.$]*)\s*,\s*(.*)$|^\s*([A-Za-z_.$][\w.$]*)\s*=\s*(.*)$')
# A name, or a number (matched whole, so the x of 0x28 is not taken for a name).
IDENT = re.compile(r'\b0[xX][0-9a-fA-F]+\b|\b\d+\b|[A-Za-z_.$][\w.$]*')
STREAM_CMD = re.compile(r'^\.byte\s+(GOTO|PATT|REPT\b.*)$')
WORD = re.compile(r'^\s*\.(4byte|word|long|int)\s+(.*)$')


def strip_comment(line):
    # '@' starts a comment in ARM syntax; data lines never hold '@' in strings
    # except .ascii, which this filter does not touch.
    if '"' in line:
        return line
    return line.split('@', 1)[0]


def read_include(path, base_dir):
    for cand in (os.path.join(ROOT, path), os.path.join(base_dir, path)):
        if os.path.isfile(cand):
            return cand
    return None


def expand(lines, base_dir, origin, out):
    """Inline .include files (as `as` would), tagging each line with the file
    it came from (preproc usually has inlined them already)."""
    for line in lines:
        m = INCLUDE.match(strip_comment(line))
        if not m:
            out.append((line, origin))
            continue
        path = m.group(1)
        full = read_include(path, base_dir)
        if full is None:
            out.append((line, origin))  # let `as` report it
            continue
        with open(full, encoding='utf-8', errors='surrogateescape') as f:
            expand(f.read().splitlines(), os.path.dirname(full), os.path.relpath(full, ROOT), out)


def split_operands(text):
    ops, depth, cur = [], 0, ''
    for ch in text:
        if ch == '(':
            depth += 1
        elif ch == ')':
            depth -= 1
        if ch == ',' and depth == 0:
            ops.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        ops.append(cur.strip())
    return ops


class Symbols:
    def __init__(self):
        self.equ = {}

    def numeric(self, expr, seen=()):
        """True when expr resolves to a plain number (no label)."""
        for name in IDENT.findall(expr):
            if re.fullmatch(r'0[xX][0-9a-fA-F]+|\d+', name):
                continue
            if name in seen or name not in self.equ:
                return False
            if not self.numeric(self.equ[name], seen + (name,)):
                return False
        return True


def needs_array_alignment(label_line, globs, split_groups):
    m = LABEL.match(strip_comment(label_line).strip())
    if not m or m.group(1) in split_groups:
        return False
    return m.group(1) in globs or strip_comment(label_line).strip().startswith(m.group(1) + '::')


def main():
    src = open(sys.argv[2], encoding='utf-8', errors='surrogateescape') if len(sys.argv) > 2 else sys.stdin
    flat = []
    expand(src.read().splitlines(), ROOT, '<input>', flat)

    # Swap each macro definition that has a 64-bit version for the 64-bit
    # file, inserted once where the first of them was.
    replacements = {}
    for name in MACROS64:
        # '@' comments are ARM syntax only: drop them for other targets.
        text = [l.split('@', 1)[0].rstrip() for l in open(os.path.join(ASM64, name)).read().splitlines()]
        for l in text:
            m = re.match(r'^\s*\.macro\s+(\w+)', l)
            if m:
                replacements[m.group(1)] = (name, text)
    swapped, inserted, skipping = [], set(), False
    for line, origin in flat:
        m = re.match(r'^\s*\.macro\s+(\w+)', line) if origin != '<asm64>' else None
        if m and m.group(1) in replacements:
            name, text = replacements[m.group(1)]
            if name not in inserted:
                inserted.add(name)
                swapped.extend((l, '<asm64>') for l in text)
            skipping = True
            continue
        if skipping:
            if re.match(r'^\s*\.endm\b', line):
                skipping = False
            continue
        swapped.append((line, origin))
    flat = swapped

    syms = Symbols()
    for line, origin in flat:
        m = EQU.match(strip_comment(line))
        if m:
            name = m.group(1) or m.group(3)
            syms.equ[name] = (m.group(2) or m.group(4)).strip()

    # Key-split labels point inside a contiguous instrument bank.
    # Kyogre plays MIDI note 33, below the strings split's first
    # note (36). As on GBA, this selects index 3, the next group's first voice.
    # Padding between groups would put that lookup inside a 24-byte record.
    split_groups = set()
    globs = set()
    for line, origin in flat:
        m = re.match(r'^\s*voice_keysplit\s+([\w.$]+)\s*,', line)
        if m:
            split_groups.add(m.group(1))
        # (cpp leaves `name::` as `name: ; .global name`, one statement per `;`.)
        for stmt in strip_comment(line).split(';'):
            m = re.match(r'^\s*\.glob(?:a)?l\s+(\S+)', stmt)
            if m:
                globs.add(m.group(1))

    # Song files: the global label is the header; the rest is track data.
    song_headers = set()
    for line, origin in flat:
        if origin.startswith('sound/songs/'):
            m = re.match(r'^\s*\.global\s+(\S+)', line)
            if m:
                song_headers.add(m.group(1))

    # Split into blocks: each starts at a run of labels.
    blocks = []  # (labels_lines, body_lines, in_track)
    cur_labels, cur_body = [], []
    track = False

    def flush():
        if cur_labels or cur_body:
            blocks.append((list(cur_labels), list(cur_body), track))

    in_macro = False
    for line, origin in flat:
        code = strip_comment(line).strip()
        # Macro definitions are text, not data: pass them through untouched.
        if re.match(r'^\.macro\b', code):
            in_macro = True
        if in_macro or origin == '<asm64>' or code.startswith('#'):
            if re.match(r'^\.endm\b', code):
                in_macro = False
            cur_body.append((line, '<asm64>'))
            continue
        m = LABEL.match(code)
        if m and not code.startswith('.'):
            if cur_body:
                flush()
                cur_labels.clear()
                cur_body.clear()
            name = m.group(1)
            if origin.startswith('sound/songs/'):
                track = name not in song_headers
            else:
                track = False
            colons = '::' if code[len(name):].startswith('::') else ':'
            cur_labels.append(line if not m.group(2).strip() else f'{name}{colons}')
            rest = code[len(name) + len(colons):].strip()
            if rest:
                cur_body.append((rest, origin))
            continue
        if code.startswith('.section') or code.startswith('.text') or code.startswith('.data'):
            # A section change ends the block (and song track context).
            if cur_labels or cur_body:
                flush()
                cur_labels.clear()
                cur_body.clear()
            track = False
            blocks.append(([], [(line, origin)], False))
            continue
        cur_body.append((line, origin))
    flush()

    out = []
    for labels, body, in_track in blocks:
        kinds = []
        has_ptr = False
        pure = True
        prev_code = ''
        for line, origin in body:
            code = strip_comment(line).strip().lstrip(';').strip()
            if origin == '<asm64>' or not code:
                kinds.append('raw')
                continue
            w = WORD.match(code)
            if w:
                ops = split_operands(w.group(2))
                if any(not syms.numeric(op) for op in ops):
                    # A song track's GOTO/PATT/REPT target: inside a byte stream.
                    kinds.append(('stream' if STREAM_CMD.match(prev_code) else 'ptr', ops))
                    has_ptr |= kinds[-1][0] == 'ptr'
                    in_track |= kinds[-1][0] == 'stream'
                else:
                    kinds.append(('int', ops))
            elif STRUCT_MACROS.match(code):
                kinds.append('struct')
                has_ptr = True
                pure = False
            elif PTR_MACROS.match(code):
                kinds.append('struct')
                has_ptr = True
            elif re.match(r'^\.space\s', code):
                kinds.append('space')
            elif re.match(r'^\.(b?align|p2align|global|globl|type|size|equ|set)\b', code) or EQU.match(code):
                kinds.append('raw')
            else:
                kinds.append('data')
                pure = False
            prev_code = code
        # Track data is a byte stream: never padded, whatever else it holds.
        aligned = has_ptr and not in_track
        if ARRAY_ALIGN and not in_track and any(needs_array_alignment(l, globs, split_groups) for l in labels):
            out.append(f'\t.balign {ARRAY_ALIGN}')
        elif aligned:
            out.append('\t.balign 8')
        out.extend(labels)
        for (line, origin), kind in zip(body, kinds):
            if isinstance(kind, tuple) and (kind[0] in ('ptr', 'stream') or (kind[0] == 'int' and aligned and pure)):
                for op in kind[1]:
                    if aligned:
                        out.append('\t.balign 8')
                    out.append(f'\t.8byte {op}')
                continue
            if kind == 'space' and aligned and pure:
                n = re.match(r'^\s*\.space\s+(\S+)', strip_comment(line)).group(1)
                out.append(f'\t.space ({n}) * 2')
                continue
            code = strip_comment(line).strip()
            # `.align N` means 2^N bytes on ARM but N bytes on x86: say which.
            m = re.match(r'^\.align\s+(\d+)\s*(,\s*\S+)?\s*$', code)
            if m:
                out.append(f'\t.p2align {m.group(1)}{m.group(2) or ""}')
                continue
            if re.match(r'^\.section\s+\.rodata\b', code):
                out.append('\t.section .data.rel.ro, "aw"')
                continue
            out.append(line)
        if aligned:
            out.append('\t.balign 8')
    sys.stdout.write('\n'.join(out) + '\n')


main()
