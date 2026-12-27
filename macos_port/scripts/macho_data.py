#!/usr/bin/env python3
"""An ELF data object as Mach-O assembly (PLATFORM=mac, macos_port/macos.mk).

The game's data is assembled as ELF (clang --target=aarch64-linux-gnu: data
only), so that switch_port/scripts/rom_split.py takes the game's bytes out of
it as in every other build. This turns what comes out, and the recipes, into
assembly for Apple's assembler:

  macho_data.py [--wrap "X Y"] IN.o OUT.s

- Each loaded section goes to __DATA,__rom_data (writable: the import fills
  it), __DATA,__const (read-only, with pointers) or __TEXT,__const (read-only,
  without), one after another, each at its alignment. Without
  .subsections_via_symbols the data keeps its order and stays together, as the
  game counts on.
- The labels keep their names with "_" before them, the global ones .globl.
  Pointers (R_AARCH64_ABS64, the only relocation taken) become .quad symbol +
  addend, the undefined ones through --wrap as GNU ld would.
- No label inside a pointer's 8 bytes: Apple's ld64, even so, starts an atom at
  every symbol and writes them one by one, the second over the end of the
  pointer. A local label there is left out (pointers reach it as its section's
  start + offset); a global one is refused.
- A symbol outside its section (a voicegroup's base, before its first voice:
  asm/m4a64.inc) gets zeros around, so that it stays inside the atom.
"""
import argparse
import os
import re
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'switch_port', 'scripts'))
from rom_split import Elf  # noqa: E402

SHT_PROGBITS, SHT_RELA, SHT_NOTE, SHT_NOBITS, SHT_REL = 1, 4, 7, 8, 9
SHF_WRITE, SHF_ALLOC, SHF_EXECINSTR, SHF_TLS = 1, 2, 4, 0x400
SHN_ABS, SHN_LORESERVE = 0xFFF1, 0xFF00
STT_SECTION, STT_FILE = 3, 4
STB_LOCAL, STB_WEAK = 0, 2
R_AARCH64_NONE, R_AARCH64_ABS64 = 0, 257
EM_AARCH64 = 183
WRITABLE, CONST, TEXT_CONST = '__DATA,__rom_data', '__DATA,__const', '__TEXT,__const'
PLAIN = re.compile(r'[A-Za-z_.$][\w.$]*')
ZEROS = re.compile(rb'\x00{8,}')


class Refused(Exception):
    pass


def signed(value):
    return value - (1 << 64) if value >= 1 << 63 else value


def symbol(name):
    """A C or assembly name as Mach-O has it."""
    name = '_' + name
    return name if PLAIN.fullmatch(name) else '"%s"' % name


def offset(name, value):
    return name if not value else f'{name} {"+" if value > 0 else "-"} {abs(value)}'


def round_up(value, align):
    return (value + align - 1) // align * align


def place(section, has_pointers):
    """The Mach-O section a loaded ELF section goes to."""
    # (.data.rel.ro is marked writable only for the loader to relocate it.)
    if section['flags'] & SHF_WRITE and not section['name'].startswith('.data.rel.ro'):
        return WRITABLE
    return CONST if has_pointers else TEXT_CONST


def relocations(elf):
    """{section index: [(offset, symbol, addend)]} of the loaded sections."""
    out = {}
    for s in elf.sections:
        if s['kind'] not in (SHT_RELA, SHT_REL) or not elf.sections[s['info']]['flags'] & SHF_ALLOC:
            continue
        target = elf.sections[s['info']]
        if s['kind'] == SHT_REL:
            raise Refused(f'{target["name"]}: relocations without addends (SHT_REL)')
        for at in range(s['at'], s['at'] + s['size'], s['each']):
            where, info, addend = struct.unpack_from('<QQq', elf.data, at)
            kind = info & 0xFFFFFFFF
            if kind == R_AARCH64_NONE:
                continue
            if kind != R_AARCH64_ABS64:
                raise Refused(f'{target["name"]}+{where:#x}: relocation type {kind}, only ABS64 ({R_AARCH64_ABS64}) '
                              'is data')
            out.setdefault(target['index'], []).append((where, elf.symbols[info >> 32], addend))
    return out


def convert(elf, wrap):
    """The assembly of `elf` (rom_split.Elf)."""
    if not elf.wide or struct.unpack_from('<H', elf.data, 18)[0] != EM_AARCH64:
        raise Refused('not an AArch64 ELF object')
    pointers = relocations(elf)

    labels, absolute, named = {}, [], set()
    for name, value, bind, kind, shndx in elf.symbols:
        if kind in (STT_SECTION, STT_FILE) or not name or name.startswith(('$', '.L')) or not shndx:
            continue
        if shndx == SHN_ABS:
            if bind != STB_LOCAL:  # (a local one is a constant of the assembly: nothing refers to it)
                absolute.append((name, signed(value), bind))
        elif shndx >= SHN_LORESERVE:
            raise Refused(f'{name}: a common or special symbol')
        else:
            labels.setdefault(shndx, []).append((signed(value), name, bind))
            named.add(shndx)

    sections = []
    for s in elf.sections:
        if not s['flags'] & SHF_ALLOC or s['kind'] == SHT_NOTE:
            continue
        used = s['size'] or s['index'] in named or s['index'] in pointers
        if s['flags'] & SHF_EXECINSTR:
            if used:
                raise Refused(f'{s["name"]}: code; only data is converted')
            continue
        if s['flags'] & SHF_TLS:
            if used:
                raise Refused(f'{s["name"]}: thread-local data')
            continue
        if s['kind'] not in (SHT_PROGBITS, SHT_NOBITS):
            if used:
                raise Refused(f'{s["name"]}: section type {s["kind"]} is no data')
            continue
        if used:
            sections.append(s)
    loaded = {s['index'] for s in sections}
    for index in named:
        if index not in loaded:
            raise Refused(f'{labels[index][0][1]}: a label in a section that is not loaded')

    # Each pointer as (expression, plain number): the targets defined here are
    # reached by their global name, or by the start of their section.
    anchor = 'l_md{}'.format
    targets, pointer_text = {}, {}
    for index, entries in pointers.items():
        for where, (name, value, bind, kind, shndx), addend in entries:
            if not shndx:
                if name.startswith('__real_') and name[7:] in wrap:
                    name = name[7:]
                elif name in wrap:
                    name = '__wrap_' + name
                text = offset(symbol(name), addend)
            elif shndx == SHN_ABS:
                text = str((signed(value) + addend) % (1 << 64))
            elif shndx >= SHN_LORESERVE or shndx not in loaded:
                raise Refused(f'a pointer to {name or elf.sections[shndx]["name"]}, which is not loaded data')
            else:
                into = (0 if kind == STT_SECTION else signed(value)) + addend
                targets.setdefault(shndx, []).append(into)
                if bind != STB_LOCAL and kind != STT_SECTION:
                    text = offset(symbol(name), addend)
                else:
                    text = offset(anchor(shndx), into)
            pointer_text[index, where] = text

    groups = {}
    for s in sections:
        groups.setdefault(place(s, s['index'] in pointers), []).append(s)

    out = ['// Made by macos_port/scripts/macho_data.py from an ELF object.\n']
    for target in (WRITABLE, CONST, TEXT_CONST):
        group = groups.get(target)
        if not group:
            continue
        align = max(max(s['align'], 1) for s in group)

        def layout(pad):
            """Where each section starts, where the last ends, and where the
            symbols and the pointers' targets fall, the sections together."""
            base, at = {}, pad
            for s in group:
                at = round_up(at, max(s['align'], 1))
                base[s['index']] = at
                at += s['size']
            reached = [base[s['index']] + v for s in group
                       for v in [v for v, _, _ in labels.get(s['index'], [])] + targets.get(s['index'], [])]
            return base, at, reached

        # Zeros before and after take what falls outside.
        base, end, reached = layout(0)
        low = min(reached, default=0)
        if low < 0:
            base, end, reached = layout(round_up(-low, align))
        blob = bytearray(max([end] + reached))
        marks, quads = {}, {}
        for s in group:
            index = s['index']
            start = base[index]
            if s['kind'] == SHT_PROGBITS:
                blob[start:start + s['size']] = elf.data[s['at']:s['at'] + s['size']]
            marks.setdefault(start, []).append(f'{anchor(index)}:\n')
            for where, _, _ in pointers.get(index, []):
                if where + 8 > s['size']:
                    raise Refused(f'{s["name"]}+{where:#x}: a pointer past the end')
                quads[start + where] = pointer_text[index, where]
        # (With every pointer placed: a label may fall in another section's.)
        for s in group:
            for value, name, bind in sorted(labels.get(s['index'], [])):
                position = base[s['index']] + value
                if any(position - back in quads for back in range(1, 8)):
                    if bind != STB_LOCAL:
                        raise Refused(f'{name}: a global label inside a pointer, which the linker would cut in two')
                    continue
                text = f'\t.globl {symbol(name)}\n' if bind != STB_LOCAL else ''
                if bind == STB_WEAK:
                    text += f'\t.weak_definition {symbol(name)}\n'
                marks.setdefault(position, []).append(text + f'{symbol(name)}:\n')

        out.append(f'\t.section {target}\n\t.p2align {align.bit_length() - 1}\n')

        def emit(a, b):
            chunk = bytes(blob[a:b])
            at = 0
            for zeros in ZEROS.finditer(chunk):
                literal(chunk[at:zeros.start()])
                out.append(f'\t.space {zeros.end() - zeros.start()}\n')
                at = zeros.end()
            literal(chunk[at:])

        def literal(data):
            for i in range(0, len(data), 32):
                out.append('\t.byte ' + ','.join(map(str, data[i:i + 32])) + '\n')

        at = 0
        for position in sorted(set(marks) | set(quads) | {len(blob)}):
            if position < at:
                raise Refused(f'{target}+{position:#x}: two pointers overlap')
            emit(at, position)
            out += marks.get(position, [])
            at = position
            if position in quads:
                out.append(f'\t.quad {quads[position]}\n')
                at += 8

    for name, value, bind in absolute:
        out.append(f'\t.globl {symbol(name)}\n\t.set {symbol(name)}, {value}\n')
    return ''.join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--wrap', default='', help='the wrapped functions, separated by spaces')
    ap.add_argument('object')
    ap.add_argument('out')
    args = ap.parse_args()
    try:
        text = convert(Elf(args.object), set(args.wrap.split()))
    except Refused as e:
        sys.exit(f'macho_data.py: {args.object}: {e}')
    with open(args.out + '.tmp', 'w', newline='\n') as f:
        f.write(text)
    os.replace(args.out + '.tmp', args.out)


if __name__ == '__main__':
    main()
