#!/usr/bin/env python3
"""--wrap for Apple's linker, which has none (PLATFORM=mac, macos_port/macos.mk).

With GNU ld's --wrap=X every reference to X that an object does not satisfy
itself goes to __wrap_X, and __real_X to the real X. Here the compiler renames
them instead (#pragma redefine_extname), in every unit that does not define X:
the references inside the unit that does stay, as with GNU ld.

  macho_wrap.py --wrap "X Y" --prefix _ [--ram] < unit.i > out.i
  macho_wrap.py --wrap "X Y" --prefix _ --header OUT.h SOURCE.c...

--prefix  what the target puts before a C name ("_" for Mach-O, "" for ELF):
          the new name is taken as it is written.
--ram     the unit's writable variables go to sections of their own, which the
          table of macho_ram.py covers (the const ones, with pointers or
          without, stay where they are).
--header  one header for the units compiled straight from their source
          (-include): none of the SOURCEs may define a wrapped function.
"""
import argparse
import re
import sys

RAM_PRAGMA = '#pragma clang section bss="__DATA,__game_bss" data="__DATA,__game_data"\n'
# Comments and literals, whose braces and parentheses are no code; and the
# preprocessor's lines, with their continuations.
NOISE = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
DIRECTIVE = re.compile(r'^[ \t]*#(?:\\\n|[^\n])*', re.M)
TOKEN = re.compile(r'[A-Za-z_$][\w$]*|\d[\w.]*|\S')
# What may stand between a function's parameters and its body.
ATTRIBUTES = {'__attribute__', '__attribute', '__asm__', '__asm', 'asm'}


def closing(tokens, at):
    """The index of the parenthesis that closes the one at tokens[at]."""
    depth = 0
    for i in range(at, len(tokens)):
        if tokens[i] == '(':
            depth += 1
        elif tokens[i] == ')':
            depth -= 1
            if not depth:
                return i
    return len(tokens) - 1


def defined(code, names):
    """Which of `names` the C source `code` defines as a function (a body, not
    only a declaration or a use)."""
    code = DIRECTIVE.sub(' ', NOISE.sub(' ', code))
    tokens = TOKEN.findall(code) + ['', '', '']
    found, depth = set(), 0
    for i, token in enumerate(tokens):
        if token == '{':
            depth += 1
        elif token == '}':
            depth -= 1
        elif not depth and token in names:
            after = i + 1
            if tokens[after] == ')' and tokens[i - 1] == '(':  # void (name)(void) {...}
                after += 1
            if tokens[after] != '(':
                continue
            after = closing(tokens, after) + 1
            while tokens[after] in ATTRIBUTES:
                after = closing(tokens, after + 1) + 1
            if tokens[after] == '{':
                found.add(token)
    return found


def pragmas(names, prefix, own):
    """The renames for a unit that defines `own` of the wrapped names."""
    out = []
    for name in names:
        if name not in own:
            out.append(f'#pragma redefine_extname {name} {prefix}__wrap_{name}\n')
        out.append(f'#pragma redefine_extname __real_{name} {prefix}{name}\n')
    return ''.join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--wrap', required=True, help='the wrapped functions, separated by spaces')
    ap.add_argument('--prefix', default='_')
    ap.add_argument('--ram', action='store_true')
    ap.add_argument('--header')
    ap.add_argument('sources', nargs='*')
    args = ap.parse_args()
    names = args.wrap.split()
    if args.header:
        for path in args.sources:
            with open(path, encoding='latin-1') as f:
                found = defined(f.read(), set(names))
            if found:
                sys.exit(f'macho_wrap.py: {path} defines {", ".join(sorted(found))}: the header would rename '
                         'its definition; compile it from preprocessed source, as the game\'s units')
        with open(args.header, 'w', newline='\n') as f:
            f.write('/* Made by macos_port/scripts/macho_wrap.py: --wrap for Apple\'s linker. */\n')
            f.write(pragmas(names, args.prefix, set()))
        return
    # (Bytes: preproc's output is passed on as it came.)
    unit = sys.stdin.buffer.read()
    own = defined(unit.decode('latin-1'), set(names))
    head = (RAM_PRAGMA if args.ram else '') + pragmas(names, args.prefix, own)
    sys.stdout.buffer.write(head.encode() + unit)


if __name__ == '__main__':
    main()
