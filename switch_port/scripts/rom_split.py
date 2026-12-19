#!/usr/bin/env python3
"""Takes the game's data out of a compiled object (ROM_DATA=import).

  rom_split.py NAME GBA.map ROM IN.o OUT.o RECIPE.s

IN.o is one of the game's data files compiled for this platform (data/*.s
through data64.py, or src/data.c). NAME (data/rom_1, src/data) is the same
file compiled for the GBA, build/pokepinballrs/NAME.o by GBA.map's side,
whose .rodata the linker put where the map says. Both hold the same data, in the same order, but for what 64 bits change:
pointers take 8 bytes and the structs around them are padded with zeros
(data64.py). So the two are walked side by side, symbol by symbol:

- a pointer (a relocation) stays in OUT.o: it is an address of this
  program, not the game's content;
- every other byte is the ROM's: it is set to zero in OUT.o, which keeps the
  space under the same label, and RECIPE.s gets a run {where it goes, its
  offset in the ROM, its length} for the import to copy it back.

Any byte that is neither stops the build: nothing of the game can stay behind
unseen. That also proves the recipe: applying it gives back IN.o's bytes.

The sections written become plain writable data (they were relocated,
read-only ones): the import fills them before the game starts.

RECIPE.s defines gRomRecipe_NAME (slashes as _), an NxRomRecipe
(include/nx_rom.h): the ROM's range the file covers and, for each section,
where it is and its runs.
"""
import os
import re
import struct
import sys

PTR = -1  # a byte of a pointer, in the walk


class Elf:
    """Just enough of ELF: sections, symbols and where relocations fall."""

    def __init__(self, path):
        d = self.data = bytearray(open(path, 'rb').read())
        self.wide = d[4] == 2
        head = ('<Q', 40, '<HHH', 58, '<IIQQQQIIQQ') if self.wide else ('<I', 32, '<HHH', 46, '<IIIIIIIIII')
        self.table, = struct.unpack_from(head[0], d, head[1])
        self.entry, count, names = struct.unpack_from(head[2], d, head[3])
        self.sections = []
        for i in range(count):
            name, kind, flags, _, at, size, link, info, align, each = \
                struct.unpack_from(head[4], d, self.table + i * self.entry)
            self.sections.append(dict(index=i, name=name, kind=kind, flags=flags, at=at, size=size, link=link,
                                      info=info, align=align, each=each))
        for s in self.sections:
            s['name'] = self.string(names, s['name'])
        self.symbols = []
        for s in self.sections:
            if s['kind'] != 2:  # SHT_SYMTAB
                continue
            for at in range(s['at'], s['at'] + s['size'], s['each']):
                if self.wide:
                    name, info, _, section, value, _ = struct.unpack_from('<IBBHQQ', d, at)
                else:
                    name, value, _, info, _, section = struct.unpack_from('<IIIBBH', d, at)
                self.symbols.append((self.string(s['link'], name), value, info >> 4, info & 15, section))

    def string(self, section, offset):
        at = self.sections[section]['at'] + offset
        return self.data[at:self.data.index(0, at)].decode()

    def relocations(self, section):
        out = []
        for s in self.sections:
            if s['kind'] in (4, 9) and s['info'] == section['index']:  # SHT_RELA, SHT_REL
                for at in range(s['at'], s['at'] + s['size'], s['each']):
                    out.append(struct.unpack_from('<Q' if self.wide else '<I', self.data, at)[0])
        return out

    def labels(self, section):
        """name -> offset of the section's labels. (A .set one is an address
        computed from where it stands, not the start of anything:
        asm/macros/m4a.inc's keysplits, which only start late.)"""
        return {n: v for n, v, _, kind, s in self.symbols if s == section['index'] and kind != 3 and n and n[0] != '$'
                and not n.startswith('keysplit_') and v < section['size']}

    def walk(self, section):
        """The section's bytes, PTR for a pointer's."""
        out = list(self.data[section['at']:section['at'] + section['size']])
        step = 8 if self.wide else 4
        for r in self.relocations(section):
            out[r:r + step] = [PTR] * step
        return out

    def make_writable(self, sections, name=b'.data.rom'):
        """The sections as ordinary data: their flags (SHF_ALLOC | SHF_WRITE)
        and their name, which is what the linker places them by."""
        names = self.sections[struct.unpack_from('<H', self.data, 62)[0]]
        table = self.data[names['at']:names['at'] + names['size']] + name + b'\0'
        struct.pack_into('<QQ', self.data, self.table + names['index'] * self.entry + 24, len(self.data), len(table))
        self.data += table
        for s in sections:
            at = self.table + s['index'] * self.entry
            struct.pack_into('<I', self.data, at, names['size'])
            struct.pack_into('<Q', self.data, at + 8, 3)


class Coff(Elf):
    """The same for COFF (the Windows build's MinGW objects), in ELF's terms:
    section kinds (1 data, 8 zeros), flags (1 write, 2 loaded, 4 code) and
    symbol kinds (3 a section's own). Relocations keep their addend in the
    section's bytes, which the walk covers anyway."""

    SIZES = {0: 0, 1: 8, 2: 4, 3: 4, 4: 4, 5: 4, 6: 4, 7: 4, 8: 4, 9: 4, 10: 2, 11: 4, 12: 1, 13: 4, 14: 4,
             16: 4}  # bytes written, by IMAGE_REL_AMD64_* (0 writes none)

    def __init__(self, path):
        d = self.data = bytearray(open(path, 'rb').read())
        machine, count, _, self.symtab, nsyms, optional, _ = struct.unpack_from('<HHIIIHH', d, 0)
        if machine != 0x8664:
            sys.exit(f'{path}: not an x86-64 COFF object')
        self.wide = True
        self.table, self.entry = 20 + optional, 40
        self.strings = self.symtab + 18 * nsyms
        self.sections = []
        for i in range(count):
            at = self.table + i * 40
            raw = bytes(d[at:at + 8]).rstrip(b'\0').decode()
            size, data_at, relocs_at, _, nrelocs, _, chars = struct.unpack_from('<IIIIHHI', d, at + 16)
            name = self.string_at(int(raw[1:])) if raw.startswith('/') else raw
            if chars & 0x01000000:  # (over 65535 relocations: the count is elsewhere)
                raise SystemExit(f'{path}: {name} has too many relocations to read')
            kind = 8 if chars & 0x80 else 1
            # (Not the program's: debug, the compiler's name (.rdata$zzz, ELF's
            # .comment) and the unwind tables, .pdata and .xdata.)
            meta = chars & 0xA00 or name.startswith(('.debug', '.pdata', '.xdata')) or name == '.rdata$zzz'
            flags = (1 if chars & 0x80000000 else 0) | (4 if chars & 0x20000020 else 0) \
                | (0 if meta else 2) | (0x400 if name.startswith('.tls') else 0)
            self.sections.append(dict(index=i + 1, name=name, kind=kind, flags=flags, at=data_at, size=size,
                                      relocs=(relocs_at, nrelocs), chars=chars, header=at))
        self.symbols = []
        i = 0
        while i < nsyms:
            at = self.symtab + 18 * i
            short, value, section, _, storage, aux = struct.unpack_from('<8sIhHBB', d, at)
            name = self.string_at(struct.unpack_from('<I', short, 4)[0]) if short[:4] == b'\0\0\0\0' \
                else short.rstrip(b'\0').decode()
            # A section's own symbol: static, at 0, its aux record the section's.
            own = storage == 3 and aux and value == 0 and 0 < section <= count and name == self.sections[section - 1]['name']
            self.symbols.append((name, value, 1 if storage == 2 else 0, 3 if own else 0, section))
            i += 1 + aux

    def string_at(self, offset):
        at = self.strings + offset
        return self.data[at:self.data.index(0, at)].decode()

    def relocations(self, section):
        at, count = section['relocs']
        out = []
        for i in range(count):
            where, _, kind = struct.unpack_from('<IIH', self.data, at + 10 * i)
            out.append((where, self.SIZES.get(kind, 4)))
        return out

    def walk(self, section):
        out = list(self.data[section['at']:section['at'] + section['size']])
        for r, step in self.relocations(section):
            out[r:r + step] = [PTR] * step
        return out

    def make_writable(self, sections, name=b'.data$r'):
        """Initialised, readable and writable data, kept aligned as it was,
        under a name the linker puts in .data (.data$*: 8 bytes at most, to
        fit in the header)."""
        for s in sections:
            self.data[s['header']:s['header'] + 8] = name.ljust(8, b'\0')
            struct.pack_into('<I', self.data, s['header'] + 36, (s['chars'] & 0x00F00000) | 0xC0000040)


def read_object(path):
    """An object of this platform's: ELF, or COFF on Windows."""
    with open(path, 'rb') as f:
        return Elf(path) if f.read(4) == b'\x7fELF' else Coff(path)


# Tables of the port's own where the GBA has another: they stay as they are.
OURS = {'gPcmSamplesPerVBlankTable'}  # one sample rate changed (src/platform/m4a_tables.c)


def match(native, n, n_end, gba, g, g_end):
    """Pairs (native offset, GBA offset) for the non-zero bytes of a block,
    or where it fails. Native has the same bytes as the GBA's but for zeros
    added (padding, wider NULLs) and pointers of 8 bytes for 4."""
    pairs = []
    while n < n_end:
        b = native[n]
        if b == PTR:
            # Zeros the GBA has before it were this block's own; a pointer
            # that is a number on the GBA (an address the 64-bit macros
            # write as a symbol) takes its four bytes.
            if g + 4 > g_end or any(x != PTR for x in gba[g:g + 4]) and any(x == PTR for x in gba[g:g + 4]):
                return pairs, (n, g)
            n, g = n + 8, g + 4
        elif g < g_end and b == gba[g]:
            if b:
                pairs.append((n, g))
            n, g = n + 1, g + 1
        elif b == 0:
            n += 1
        else:
            return pairs, (n, g)
    if any(x > 0 or x == PTR for x in gba[g:g_end]):
        return pairs, (n, g)
    return pairs, None


def main():
    name, map_path, rom_path, in_path, out_path, recipe_path = sys.argv[1:]
    rom = open(rom_path, 'rb').read()
    placed = re.search(r'^ \.rodata +0x([0-9a-f]+) +0x[0-9a-f]+ ' + re.escape(name) + r'\.o$', open(map_path).read(), re.M)
    if placed is None:
        sys.exit(f'rom_split.py: no .rodata of {name}.o in {map_path}')
    base = int(placed[1], 16) - 0x8000000
    gba = Elf(os.path.join(os.path.dirname(map_path), 'build/pokepinballrs', name + '.o'))
    native = read_object(in_path)
    source = next(s for s in gba.sections if s['name'] == '.rodata')
    theirs, where = gba.walk(source), gba.labels(source)
    for i, b in enumerate(theirs):
        if b != PTR and b != rom[base + i]:
            sys.exit(f'rom_split.py: {name}.o +{i:#x} is not what the ROM has at {base + i:#x}')
    parts = []
    failed = 0
    for section in native.sections:
        if section['kind'] != 1 or not section['flags'] & 2 or section['flags'] & 4 or not section['size']:
            continue  # only PROGBITS that are loaded and not code
        ours = native.walk(section)
        marks = {v: n for n, v in sorted(native.labels(section).items()) if n in where}
        if not marks or min(marks) != 0:
            sys.exit(f'rom_split.py: {in_path} {section["name"]}: its start has no label the GBA object has')
        if set(marks.values()) <= OURS:
            continue
        starts = sorted(marks)
        runs = []
        for at, end in zip(starts, starts[1:] + [len(ours)]):
            g = where[marks[at]]
            # (A label of the GBA's that is not here only splits a block.)
            g_end = where[marks[end]] if end < len(ours) else min((v for v in where.values() if v > g),
                                                                  default=len(theirs))
            pairs, error = match(ours, at, end, theirs, g, g_end)
            if error:
                failed += 1
                print(f'rom_split.py: {in_path}: {marks[at]}: native +{error[0] - at:#x} and GBA +{error[1] - g:#x} '
                      f'(ROM {base + error[1]:#x}) do not match', file=sys.stderr)
            for n, g in pairs:
                # One run while both advance alike; zeros between stay in it.
                if runs and n - runs[-1][0] == g - runs[-1][1] and 0 <= n - runs[-1][0] - runs[-1][2] < 64 \
                        and not any(ours[runs[-1][0] + runs[-1][2]:n]):
                    runs[-1][2] = n - runs[-1][0] + 1
                else:
                    runs.append([n, g, 1])
        # What the recipe gives back is what is taken out, byte by byte.
        left = list(ours)
        for n, g, length in runs:
            if left[n:n + length] != list(rom[base + g:base + g + length]):
                sys.exit(f'rom_split.py: {in_path} {section["name"]}: a run is not the ROM\'s')
            left[n:n + length] = [0] * length
            native.data[section['at'] + n:section['at'] + n + length] = bytes(length)
        if not failed and any(x > 0 for x in left):
            sys.exit(f'rom_split.py: {in_path} {section["name"]}: bytes left behind')
        parts.append((section, marks[0], runs))
    if failed:
        sys.exit(f'rom_split.py: {in_path}: {failed} blocks do not match the ROM')
    native.make_writable([p[0] for p in parts])
    with open(out_path, 'wb') as f:
        f.write(native.data)
    symbol = 'gRomRecipe_' + name.replace('/', '_')
    with open(recipe_path, 'w') as f:
        # NxRomRecipe: from, size, count, 0; then its NxRomParts.
        f.write(f'\t.section .data.rel.ro, "aw"\n\t.balign 8\n\t.global {symbol}\n{symbol}:\n'
                f'\t.4byte {base:#x}, {len(theirs):#x}, {len(parts)}, 0\n')
        for i, (_, label, runs) in enumerate(parts):
            f.write(f'\t.8byte {label}, .Lruns{i}\n\t.4byte {len(runs)}, 0\n')
        f.write('\t.section .rodata\n\t.balign 4\n')
        for i, (_, _, runs) in enumerate(parts):
            f.write(f'.Lruns{i}:\n')
            for n, g, length in runs:
                f.write(f'\t.4byte {n:#x}, {base + g:#x}, {length:#x}\n')
        if isinstance(native, Elf) and not isinstance(native, Coff):
            f.write('\t.section .note.GNU-stack, "", %progbits\n')


if __name__ == '__main__':
    main()
