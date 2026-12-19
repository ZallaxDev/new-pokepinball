#!/usr/bin/env python3
"""Text files into a C header of (name, text) pairs: the input scripts built
into the port (script=@NAME on its command line), for runs on hardware,
where nxlink sends only the program.
    embed_text.py OUT.h FILE..."""
import os
import sys


def main():
    out, files = sys.argv[1], sys.argv[2:]
    lines = ['/* Made by scripts/embed_text.py. */', 'static const struct', '{',
             '    const char *name, *text;', '} kBuiltinScripts[] = {']
    for path in sorted(files):
        name = os.path.splitext(os.path.basename(path))[0]
        with open(path) as f:
            text = f.read()
        body = ''.join('    "%s\\n"\n' % line.replace('\\', '\\\\').replace('"', '\\"')
                       for line in text.splitlines())
        lines.append('    {"%s",\n%s    },' % (name, body))
    lines.append('};')
    os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')


main()
