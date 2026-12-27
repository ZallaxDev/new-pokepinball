#!/usr/bin/env python3
"""Checks a Mach-O build (PLATFORM=mac, macos_port/macos.mk) for what
Apple's linker does otherwise than GNU ld, on the linked program and the
objects it is made of.

  check_macho.py BINARY BUILD_DIR [--map FILE] [--linux HOST_BUILD_DIR] [--root DIR]

BINARY     the linked program (arm64 Mach-O, classic rebases: -no_fixup_chains),
           linked by Apple's ld or ld64.lld, with a link map.
BUILD_DIR  the build it comes from (switch_port/build/mac-import).
--map      the link map (default: BUILD_DIR/pinballnx.map).
--linux    the host build of the same sources (switch_port/build/host-import):
           what d), e) and f) compare against it is then checked too.
--root     the decompilation's root (default: BUILD_DIR/../../..).

a) the data: each label's bytes and pointers in BINARY are those of the ELF
   object rom_split.py made, pointers as symbol + addend and rebased;
b) the gMain_x aliases are gMain + their offset, and gMain is whole;
c) sym_bss.txt's buffers are contiguous, in order and of their sizes;
d) the game's writable variables are all in gRomGameRam's sections, and
   nothing else is;
e) the references are what GNU ld's --wrap would give;
f) with --linux, the game's initialised data (constants and variables, the
   INCBINs and texts among them) is the host build's, byte for byte.
"""
import argparse
import glob
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'switch_port', 'scripts'))
from gen_ram_symbols64 import buffers  # noqa: E402
from rom_split import Elf  # noqa: E402

LC_SEGMENT_64, LC_SYMTAB, LC_DYLD_INFO, LC_DYLD_INFO_ONLY = 0x19, 0x2, 0x22, 0x80000022
LC_DYLD_CHAINED_FIXUPS = 0x80000034
N_STAB, N_TYPE, N_EXT, N_SECT, N_UNDF = 0xE0, 0x0E, 0x01, 0x0E, 0x00
N_ALT_ENTRY = 0x0200
ZEROFILL = {0x1, 0xC, 0x12}
VM_PROT_WRITE = 2
RAM_SECTIONS = ('__game_data', '__game_bss', '__game_ram')
SHT_PROGBITS, SHT_NOBITS = 1, 8
SHF_WRITE, SHF_ALLOC, SHF_EXECINSTR = 1, 2, 4


class Symbol:
    def __init__(self, name, kind, sect, desc, value):
        self.name, self.kind, self.sect, self.desc, self.value = name, kind, sect, desc, value

    @property
    def defined(self):
        return self.kind & N_TYPE == N_SECT

    @property
    def undefined(self):
        return self.kind & N_TYPE == N_UNDF and not self.value

    @property
    def temporary(self):
        return self.name.startswith(('l', 'L'))


class Macho:
    """Just enough of 64-bit Mach-O: sections, symbols, relocations of objects,
    rebases and binds of programs."""

    def __init__(self, path):
        self.path = path
        d = self.data = open(path, 'rb').read()
        magic, _, _, _, ncmds, _, _, _ = struct.unpack_from('<IiiIIIII', d, 0)
        if magic != 0xFEEDFACF:
            sys.exit(f'{path}: not a 64-bit little-endian Mach-O file')
        self.segments, self.sections, self.symbols = [], [], []
        self.chained, self.dyld_info = False, None
        at = 32
        for _ in range(ncmds):
            cmd, size = struct.unpack_from('<II', d, at)
            if cmd == LC_SEGMENT_64:
                name, vmaddr, vmsize, fileoff, filesize, _, initprot, nsects, _ = \
                    struct.unpack_from('<16sQQQQiiII', d, at + 8)
                self.segments.append(dict(name=text(name), addr=vmaddr, size=vmsize, off=fileoff, filesize=filesize,
                                          prot=initprot))
                for i in range(nsects):
                    sect, seg, addr, ssize, off, _, reloff, nreloc, flags = \
                        struct.unpack_from('<16s16sQQIIIII', d, at + 72 + 80 * i)
                    self.sections.append(dict(seg=text(seg), sect=text(sect), addr=addr, size=ssize, off=off,
                                              flags=flags, reloff=reloff, nreloc=nreloc))
            elif cmd == LC_SYMTAB:
                symoff, nsyms, stroff, _ = struct.unpack_from('<IIII', d, at + 8)
                for i in range(nsyms):
                    strx, kind, sect, desc, value = struct.unpack_from('<IBBHQ', d, symoff + 16 * i)
                    if kind & N_STAB:
                        continue
                    name = d[stroff + strx:d.index(0, stroff + strx)].decode()
                    self.symbols.append(Symbol(name, kind, sect, desc, value))
            elif cmd in (LC_DYLD_INFO, LC_DYLD_INFO_ONLY):
                self.dyld_info = struct.unpack_from('<IIII', d, at + 8)
            elif cmd == LC_DYLD_CHAINED_FIXUPS:
                self.chained = True
            at += size

    def section_of(self, addr):
        return next((s for s in self.sections if s['addr'] <= addr < s['addr'] + s['size']), None)

    def segment_of(self, addr):
        return next((s for s in self.segments if s['addr'] <= addr < s['addr'] + s['size']), None)

    def read(self, addr, size):
        """A program's bytes at an address."""
        seg = self.segment_of(addr)
        if seg is None or addr + size > seg['addr'] + seg['size']:
            raise ValueError(f'{addr:#x}+{size:#x} is not mapped')
        at = addr - seg['addr']
        out = self.data[seg['off'] + at:seg['off'] + min(at + size, seg['filesize'])] if at < seg['filesize'] else b''
        return out + bytes(size - len(out))

    def contents(self, section):
        """An object's section."""
        if section['flags'] & 0xFF in ZEROFILL:
            return bytes(section['size'])
        return self.data[section['off']:section['off'] + section['size']]

    def relocated(self, section):
        """The bytes of an object's section that relocations write."""
        out = set()
        for i in range(section['nreloc']):
            where, info = struct.unpack_from('<iI', self.data, section['reloff'] + 8 * i)
            out.update(range(where, where + (1 << (info >> 25 & 3))))
        return out

    def externals(self):
        return {s.name: s.value for s in self.symbols if s.defined and s.kind & N_EXT}

    def rebases_and_binds(self):
        """({address of each rebased pointer}, {address: (symbol, addend)})."""
        rebases, binds = set(), {}
        if self.dyld_info is None:
            return rebases, binds
        rebase_off, rebase_size, bind_off, bind_size = self.dyld_info
        d, at, end = self.data, rebase_off, rebase_off + rebase_size
        addr = 0
        while at < end:
            op, imm = d[at] & 0xF0, d[at] & 0x0F
            at += 1
            if op == 0x00:
                break
            if op == 0x20:
                offset, at = uleb(d, at)
                addr = self.segments[imm]['addr'] + offset
            elif op == 0x30:
                offset, at = uleb(d, at)
                addr += offset
            elif op == 0x40:
                addr += imm * 8
            elif op in (0x50, 0x60):
                count = imm
                if op == 0x60:
                    count, at = uleb(d, at)
                for _ in range(count):
                    rebases.add(addr)
                    addr += 8
            elif op == 0x70:
                rebases.add(addr)
                offset, at = uleb(d, at)
                addr += offset + 8
            elif op == 0x80:
                count, at = uleb(d, at)
                skip, at = uleb(d, at)
                for _ in range(count):
                    rebases.add(addr)
                    addr += skip + 8
        at, end = bind_off, bind_off + bind_size
        addr, name, addend = 0, '', 0
        while at < end:
            op, imm = d[at] & 0xF0, d[at] & 0x0F
            at += 1
            if op in (0x00, 0x10, 0x30, 0x50):
                continue
            if op == 0x20:
                _, at = uleb(d, at)
            elif op == 0x40:
                stop = d.index(0, at)
                name, at = d[at:stop].decode(), stop + 1
            elif op == 0x60:
                addend, at = sleb(d, at)
            elif op == 0x70:
                offset, at = uleb(d, at)
                addr = self.segments[imm]['addr'] + offset
            elif op == 0x80:
                offset, at = uleb(d, at)
                addr = (addr + offset) % (1 << 64)
            elif op == 0x90:
                binds[addr] = (name, addend)
                addr += 8
            elif op == 0xA0:
                binds[addr] = (name, addend)
                offset, at = uleb(d, at)
                addr = (addr + offset + 8) % (1 << 64)
            elif op == 0xB0:
                binds[addr] = (name, addend)
                addr += imm * 8 + 8
            elif op == 0xC0:
                count, at = uleb(d, at)
                skip, at = uleb(d, at)
                for _ in range(count):
                    binds[addr] = (name, addend)
                    addr += skip + 8
            else:
                raise ValueError(f'bind opcode {op:#x} (threaded binds are not read)')
        return rebases, binds


def text(raw):
    return raw.rstrip(b'\0').decode()


def uleb(d, at):
    value, shift = 0, 0
    while True:
        byte = d[at]
        at += 1
        value |= (byte & 0x7F) << shift
        shift += 7
        if not byte & 0x80:
            return value, at


def sleb(d, at):
    value, end = uleb(d, at)
    bits = 7 * (end - at)
    return (value - (1 << bits) if value >> (bits - 1) else value), end


class Map:
    """A link map (ld64 and ld64.lld write the same): which object each symbol
    that stayed comes from, and which -dead_strip took away."""

    ENTRY = re.compile(r'^(0x[0-9A-Fa-f]+|<<dead>>)\s+0x[0-9A-Fa-f]+\s+\[\s*(\d+)\] (.*)$')

    def __init__(self, path, build):
        name = os.path.basename(os.path.normpath(build)) + '/'
        self.objects, self.symbols, self.dead = {}, {}, {}
        part = None
        for line in open(path, encoding='utf-8', errors='replace'):
            line = line.rstrip('\n')
            if line.startswith('# '):
                part = line if line.endswith(':') else part
                continue
            if part == '# Object files:':
                m = re.match(r'^\[\s*(\d+)\] (.*)$', line)
                if m:
                    path_in = m[2].replace('\\', '/')
                    self.objects[int(m[1])] = path_in.split(name, 1)[1] if name in path_in else None
            elif part in ('# Symbols:', '# Dead Stripped Symbols:'):
                m = self.ENTRY.match(line)
                if m:
                    key = self.objects.get(int(m[2]))
                    if m[1] == '<<dead>>':
                        self.dead.setdefault(key, set()).add(m[3])
                    else:
                        self.symbols.setdefault(key, {}).setdefault(m[3], int(m[1], 16))

    def built(self):
        """The objects of the build that were linked."""
        return sorted(k for k in self.objects.values() if k)


def elf_symbols(path):
    """(name, value, size, binding, type, section index) of an ELF object."""
    elf = Elf(path)
    out = []
    for s in elf.sections:
        if s['kind'] != 2:
            continue
        for at in range(s['at'], s['at'] + s['size'], s['each']):
            name, info, _, shndx, value, size = struct.unpack_from('<IBBHQQ', elf.data, at)
            out.append((elf.string(s['link'], name), value, size, info >> 4, info & 15, shndx))
    return elf, out


class Checks:
    def __init__(self):
        self.failed = 0
        self.errors = []

    def error(self, message):
        self.failed += 1
        self.errors.append(message)

    def report(self, what, summary):
        if self.errors:
            print(f'FAIL {what}: {len(self.errors)} errors; {summary}')
            for message in self.errors[:15]:
                print('     ' + message)
        else:
            print(f'ok   {what}: {summary}')
        self.errors = []


def signed(value):
    return value - (1 << 64) if value >= 1 << 63 else value


def check_data(checks, binary, linkmap, build, wrapped):
    rebases, binds = binary.rebases_and_binds()
    externals = binary.externals()
    counts = dict(objects=0, labels=0, bytes=0, pointers=0, bound=0, dead=0)
    if binary.chained:
        checks.error('the program has chained fixups: link with -Wl,-no_fixup_chains')
    paths = sorted(glob.glob(os.path.join(build, 'rom', '**', '*.o'), recursive=True))
    if not paths:
        checks.error(f'no objects in {build}/rom')
    for path in paths:
        name = os.path.relpath(path, build).replace('\\', '/')
        local = linkmap.symbols.get('macho/' + name, {})
        if not local:
            checks.error(f'{name}: nothing of macho/{name} is in the link map')
            continue
        counts['objects'] += 1
        elf, symbols = elf_symbols(path)
        loaded = {i: s for i, s in enumerate(elf.sections)
                  if s['flags'] & SHF_ALLOC and not s['flags'] & SHF_EXECINSTR
                  and s['kind'] in (SHT_PROGBITS, SHT_NOBITS) and s['size']}
        labels = {i: [] for i in loaded}
        for sym, value, _, bind, kind, shndx in symbols:
            if shndx in loaded and kind not in (3, 4) and sym and not sym.startswith(('$', '.L')):
                labels[shndx].append((signed(value), sym, bind))
        pointers = {i: [] for i in loaded}
        for s in elf.sections:
            if s['kind'] == 4 and s['info'] in loaded:
                for at in range(s['at'], s['at'] + s['size'], s['each']):
                    where, info, addend = struct.unpack_from('<QQq', elf.data, at)
                    if info & 0xFFFFFFFF:
                        pointers[s['info']].append((where, symbols[info >> 32], addend))

        # Where each section is in the program: from its labels, or from the
        # pointers into it (a recipe's runs have no label of their own).
        base = {}
        for index in loaded:
            found = set()
            for value, sym, bind in labels[index]:
                addr = externals.get('_' + sym) if bind else local.get('_' + sym)
                if addr is not None:
                    found.add(addr - value)
                    counts['labels'] += 1
            if len(found) > 1:
                checks.error(f'{name} {loaded[index]["name"]}: its labels do not keep their places')
            if found:
                base[index] = min(found)
        for index in list(base):
            for where, target, addend in pointers[index]:
                _, value, _, _, kind, shndx = target
                if shndx in loaded and shndx not in base:
                    stored = struct.unpack('<Q', binary.read(base[index] + where, 8))[0]
                    base[shndx] = stored - addend - (0 if kind == 3 else value)

        for index, section in loaded.items():
            if index not in base:
                # (Nothing refers to it: -dead_strip, as --gc-sections elsewhere.)
                gone = linkmap.dead.get('macho/' + name, set())
                if labels[index] and all('_' + sym in gone for _, sym, _ in labels[index]):
                    counts['dead'] += section['size']
                else:
                    checks.error(f'{name} {section["name"]}: not found in the program')
                continue
            start, size = base[index], section['size']
            ours = bytearray(binary.read(start, size))
            theirs = bytearray(size) if section['kind'] == SHT_NOBITS else \
                bytearray(elf.data[section['at']:section['at'] + size])
            for where, (sym, value, _, bind, kind, shndx), addend in pointers[index]:
                stored = struct.unpack_from('<Q', ours, where)[0]
                ours[where:where + 8] = theirs[where:where + 8] = bytes(8)
                counts['pointers'] += 1
                if not shndx:
                    if sym.startswith('__real_') and sym[7:] in wrapped:
                        sym = sym[7:]
                    elif sym in wrapped:
                        sym = '__wrap_' + sym
                    if '_' + sym not in externals:
                        counts['bound'] += 1
                        if binds.get(start + where) != ('_' + sym, addend):
                            checks.error(f'{name}+{where:#x}: {sym}+{addend} is neither in the program nor bound')
                        continue
                    expected = externals['_' + sym] + addend
                elif shndx == 0xFFF1:
                    expected = (signed(value) + addend) % (1 << 64)
                else:
                    expected = base.get(shndx, 0) + (0 if kind == 3 else signed(value)) + addend
                if stored != expected:
                    checks.error(f'{name}+{where:#x}: pointer {stored:#x}, not {sym or "its section"}+{addend} '
                                 f'({expected:#x})')
                if shndx != 0xFFF1 and start + where not in rebases:
                    checks.error(f'{name}+{where:#x}: the pointer to {sym or "its section"} is not rebased')
            counts['bytes'] += size
            if ours != theirs:
                at = next(i for i in range(size) if ours[i] != theirs[i])
                label = max((v, s) for v, s, _ in labels[index] + [(0, '(start)', 0)] if v <= at)[1]
                checks.error(f'{name} {label}: the bytes differ at +{at:#x} of its section')
            if section['flags'] & SHF_WRITE and not section['name'].startswith('.data.rel.ro'):
                seg = binary.segment_of(start)
                if not seg['prot'] & VM_PROT_WRITE or seg['name'] in ('__DATA_CONST', '__TEXT'):
                    checks.error(f'{name} {section["name"]}: the import writes it, but it is in {seg["name"]}')
    checks.report('a) data', '{objects} objects, {labels} labels, {bytes} bytes, {pointers} pointers '
                  '({bound} bound at load, {dead} bytes unused and stripped)'.format(**counts))


def extent(obj, symbol):
    """The bytes from an object's symbol to the next one that starts an atom."""
    section = obj.sections[symbol.sect - 1]
    after = [s.value for s in obj.symbols if s.defined and s.sect == symbol.sect and s.value > symbol.value
             and not s.temporary and not s.desc & N_ALT_ENTRY]
    return min(after, default=section['addr'] + section['size']) - symbol.value


def check_aliases(checks, binary, linkmap, build, linux):
    with open(os.path.join(build, 'ram_aliases.h'), encoding='utf-8') as f:
        names = sorted(set(re.findall(r'\.set _(gMain_\w+), _gMain', f.read())))
    main = Macho(os.path.join(build, 'game', 'main.o'))
    obj = {s.name: s for s in main.symbols if s.defined}
    inside = binary.externals()
    whole = extent(main, obj['_gMain'])
    for name in names:
        sym = obj.get('_' + name)
        if sym is None or '_' + name not in inside:
            checks.error(f'{name}: not in main.o or not in the program')
            continue
        offset = sym.value - obj['_gMain'].value
        if not sym.desc & N_ALT_ENTRY:
            checks.error(f'{name}: not an alternate entry, the linker may cut gMain there')
        if not 0 <= offset < whole:
            checks.error(f'{name}: {offset:#x} is outside gMain ({whole:#x} bytes)')
        if inside['_' + name] - inside['_gMain'] != offset:
            checks.error(f'{name}: at gMain + {inside["_" + name] - inside["_gMain"]:#x}, not {offset:#x}')
    start = inside['_gMain']
    for key, symbols in linkmap.symbols.items():
        for name, addr in symbols.items():
            if start < addr < start + whole and not name.startswith(('_gMain_', 'l', 'L')):
                checks.error(f'{name} ({key}) is inside gMain')
    compared = 'no host build to compare with'
    if linux:
        _, symbols = elf_symbols(os.path.join(linux, 'game', 'main.o'))
        theirs = {s[0]: s for s in symbols}
        for name in names:
            offset = obj['_' + name].value - obj['_gMain'].value
            if theirs[name][1] - theirs['gMain'][1] != offset:
                checks.error(f'{name}: {offset:#x} here, {theirs[name][1] - theirs["gMain"][1]:#x} on the host')
        if not theirs['gMain'][2] <= whole < theirs['gMain'][2] + 64:
            checks.error(f'gMain: {whole:#x} bytes here, {theirs["gMain"][2]:#x} on the host')
        compared = f'offsets and size ({theirs["gMain"][2]:#x}) as on the host'
    checks.report('b) gMain aliases', f'{len(names)} aliases, gMain {whole:#x} bytes; {compared}')


def check_bss(checks, binary, root):
    wanted = buffers(root)
    inside = binary.externals()
    addrs = [inside.get('_' + name) for name, _ in wanted]
    if None in addrs:
        checks.error('not in the program: ' + ', '.join(n for (n, _), a in zip(wanted, addrs) if a is None))
    else:
        section = binary.section_of(addrs[0])
        if section is None or section['sect'] != '__game_ram' or section['addr'] != addrs[0]:
            checks.error(f'{wanted[0][0]} does not start __game_ram')
        elif addrs[-1] + wanted[-1][1] > section['addr'] + section['size']:
            checks.error(f'{wanted[-1][0]} runs past __game_ram')
        if addrs[0] % 32:
            checks.error(f'{wanted[0][0]} is not aligned to 32')
        for (name, size), addr, after in zip(wanted, addrs, addrs[1:]):
            if after != addr + size:
                checks.error(f'{name}: {size:#x} bytes wanted, the next starts {after - addr:#x} on')
    checks.report('c) ram_bss', f'{len(wanted)} buffers, {sum(s for _, s in wanted):#x} bytes, in order')


def plain(name):
    """A variable's name, without the number (gcc) or function (clang) a static
    local takes."""
    name = re.sub(r'\.\d+$', '', name)
    return name.rsplit('.', 1)[-1]


def writable_on_host(path):
    elf, symbols = elf_symbols(path)
    out = set()
    for name, _, _, _, kind, shndx in symbols:
        if name and kind == 1 and 0 < shndx < len(elf.sections):
            section = elf.sections[shndx]
            if section['flags'] & SHF_WRITE and not section['name'].startswith('.data.rel.ro'):
                out.add(plain(name))
    return out


def check_ram(checks, binary, linkmap, build, linux):
    game = [k for k in linkmap.built()
            if k == 'ram_bss.o' or k.startswith('game/') and k not in ('game/data.o', 'game/platform/m4a_tables.o')]
    bounds = [(s['addr'], s['addr'] + s['size'], s['sect']) for s in binary.sections
              if s['seg'] == '__DATA' and s['sect'] in RAM_SECTIONS]

    def covered(addr):
        return any(a <= addr < b for a, b, _ in bounds)

    variables, host, only_host, only_here = 0, 0, [], []
    for key in game:
        obj = Macho(os.path.join(build, key))
        written = [s for s in obj.sections if s['seg'] == '__DATA' and s['sect'] != '__const' and s['size']]
        for section in written:
            if section['sect'] not in RAM_SECTIONS:
                checks.error(f'{key}: variables in {section["seg"]},{section["sect"]}, outside the game\'s memory')
        here = set()
        for sym in obj.symbols:
            if sym.kind & N_TYPE == N_UNDF and sym.value:
                checks.error(f'{key}: {sym.name} is a common symbol, outside the game\'s memory')
            if not sym.defined or sym.temporary or sym.desc & N_ALT_ENTRY:
                continue
            section = obj.sections[sym.sect - 1]
            if section['seg'] != '__DATA' or section['sect'] == '__const':
                continue
            variables += 1
            here.add(plain(sym.name[1:]))
            addr = linkmap.symbols.get(key, {}).get(sym.name)
            if addr is not None and not covered(addr):
                checks.error(f'{key}: {sym.name} at {addr:#x} is outside gRomGameRam')
        if linux and key != 'ram_bss.o':
            theirs = writable_on_host(os.path.join(linux, key))
            host += len(theirs)
            only_host += [f'{key}:{n}' for n in sorted(theirs - here) if not n.startswith('gMain_')]
            only_here += [f'{key}:{n}' for n in sorted(here - theirs)]
    for key, symbols in linkmap.symbols.items():
        if key not in game:
            for name, addr in symbols.items():
                if key and covered(addr) and not name.startswith(('l', 'L', 'section$')):
                    checks.error(f'{name} ({key}) is in the game\'s memory')
    table = Macho(os.path.join(build, 'ram', 'table.o'))
    asked = {s.name for s in table.symbols if s.undefined}
    for sect in RAM_SECTIONS:
        for bound in ('start', 'end'):
            if f'section${bound}$__DATA${sect}' not in asked:
                checks.error(f'table.o does not take the {bound} of {sect}')
    count = binary.externals().get('_gRomGameRamCount')
    if count is None or '_gRomGameRam' not in binary.externals():
        checks.error('gRomGameRam is not in the program')
    elif struct.unpack('<Q', binary.read(count, 8))[0] != len(RAM_SECTIONS):
        checks.error('gRomGameRamCount is not the sections\' number')
    summary = f'{len(game)} objects, {variables} variables; ' + ', '.join(
        f'{sect} {b - a:#x}' for a, b, sect in bounds)
    checks.report('d) game memory', summary)
    if linux:
        # (The compilers do not keep the same variables: an unused static one,
        # a never written one made constant. Listed to be read, not a failure.)
        print(f'     names against the host build: {host} writable there; only there {len(only_host)}'
              f'{": " + ", ".join(only_host[:8]) if only_host else ""}; only here {len(only_here)}'
              f'{": " + ", ".join(only_here[:8]) if only_here else ""}')


def check_wrap(checks, binary, linkmap, build, linux, wrapped):
    compared, references = 0, 0
    externals = binary.externals()
    for name in wrapped:
        if '___wrap_' + name not in externals and any(
                '___wrap_' + name in symbols for symbols in linkmap.symbols.values()):
            checks.error(f'__wrap_{name} is referred to but not in the program')
    ours_names = set(wrapped) | {'__wrap_' + n for n in wrapped}
    for key in linkmap.built():
        obj = Macho(os.path.join(build, key))
        used = {s.name for s in obj.symbols if s.undefined}
        made = {s.name[1:] for s in obj.symbols if s.defined and s.name[1:] in ours_names}
        stray = sorted(u for u in used if '__real_' in u)
        if stray:
            checks.error(f'{key}: not renamed: {", ".join(stray)}')
        here = {u[1:] for u in used if u[1:] in ours_names}
        references += len(here)
        if not linux:
            direct = sorted(here & set(wrapped))
            if direct and key.startswith(('game/', 'macho/')):
                checks.error(f'{key}: refers to {", ".join(direct)}, not to the wrapper')
            continue
        theirs = os.path.join(linux, key[6:] if key.startswith('macho/') else key)
        if not os.path.exists(theirs):
            continue
        _, symbols = elf_symbols(theirs)
        expected, their_made = set(), set()
        for sym, _, _, _, _, shndx in symbols:
            if not shndx and sym:
                if sym in wrapped:
                    expected.add('__wrap_' + sym)
                elif sym.startswith('__real_') and sym[7:] in wrapped:
                    expected.add(sym[7:])
                elif sym in ours_names:
                    expected.add(sym)
            elif sym in ours_names:
                their_made.add(sym)
        compared += 1
        if here != expected:
            checks.error(f'{key}: refers to {sorted(here - expected)} more and {sorted(expected - here)} less '
                         'than --wrap gives')
        if made != their_made:
            checks.error(f'{key}: defines {sorted(made)}, the host object {sorted(their_made)}')
    checks.report('e) --wrap', f'{len(wrapped)} functions, {references} references in {len(linkmap.built())} objects; '
                  + (f'{compared} objects as --wrap gives on the host build\'s' if linux else 'no host build'))


def check_contents(checks, linkmap, build, linux):
    game = [k for k in linkmap.built()
            if k.startswith('game/') and k not in ('game/data.o', 'game/platform/m4a_tables.o')]
    symbols_checked, total = 0, 0
    for key in game:
        obj = Macho(os.path.join(build, key))
        ours = {}
        for sym in obj.symbols:
            if sym.defined and not sym.temporary and not sym.desc & N_ALT_ENTRY:
                section = obj.sections[sym.sect - 1]
                if section['sect'] != '__text':
                    ours.setdefault(plain(sym.name[1:]), []).append(sym)
        elf, symbols = elf_symbols(os.path.join(linux, key))
        theirs = {}
        for name, value, size, _, kind, shndx in symbols:
            if kind == 1 and size and 0 < shndx < len(elf.sections):
                theirs.setdefault(plain(name), []).append((value, size, shndx))
        relocations = {}
        for name in sorted(ours.keys() & theirs.keys()):
            if len(ours[name]) != 1 or len(theirs[name]) != 1:
                continue
            sym, (value, size, shndx) = ours[name][0], theirs[name][0]
            section, host = obj.sections[sym.sect - 1], elf.sections[shndx]
            if host['kind'] == SHT_NOBITS:
                continue
            if shndx not in relocations:
                relocations[shndx] = {r + i for r in elf.relocations(host) for i in range(8)}
            start = sym.value - section['addr']
            mine = obj.contents(section)[start:start + size]
            yours = elf.data[host['at'] + value:host['at'] + value + size]
            pointer = obj.relocated(section)
            differ = [i for i in range(size) if i + start not in pointer and i + value not in relocations[shndx]
                      and (i >= len(mine) or mine[i] != yours[i])]
            symbols_checked += 1
            total += size
            if differ:
                checks.error(f'{key}: {name} ({size:#x} bytes) differs from +{differ[0]:#x}')
    if not symbols_checked:
        checks.error('nothing to compare')
    checks.report('f) game data as on the host', f'{symbols_checked} symbols, {total} bytes in {len(game)} objects')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('binary')
    ap.add_argument('build')
    ap.add_argument('--map')
    ap.add_argument('--linux')
    ap.add_argument('--root')
    args = ap.parse_args()
    build = os.path.abspath(args.build)
    root = args.root or os.path.dirname(os.path.dirname(os.path.dirname(build)))
    binary = Macho(args.binary)
    linkmap = Map(args.map or os.path.join(build, 'pinballnx.map'), build)
    with open(os.path.join(build, 'wrap.h'), encoding='utf-8') as f:
        wrapped = re.findall(r'redefine_extname (\w+) ___wrap_\1$', f.read(), re.M)
    if not wrapped:
        sys.exit('check_macho.py: no wrapped function in wrap.h')
    checks = Checks()
    check_data(checks, binary, linkmap, build, set(wrapped))
    check_aliases(checks, binary, linkmap, build, args.linux)
    check_bss(checks, binary, root)
    check_ram(checks, binary, linkmap, build, args.linux)
    check_wrap(checks, binary, linkmap, build, args.linux, wrapped)
    if args.linux:
        check_contents(checks, linkmap, build, args.linux)
    print(f'check_macho: {checks.failed} errors')
    return 1 if checks.failed else 0


if __name__ == '__main__':
    sys.exit(main())
