#!/usr/bin/env python3
"""Tests of macos_port/scripts/macho_*.py (python3 macos_port/tests/test_macho.py).
The conversion's need a clang with AArch64 (CLANG, or clang in PATH); what a
whole linked program has to be is check_macho.py's."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'scripts'))
import macho_data  # noqa: E402
import macho_ram  # noqa: E402
import macho_wrap  # noqa: E402

CLANG = os.environ.get('CLANG') or shutil.which('clang')

UNIT = r'''
# 1 "unit.c"
void Declared(void);
extern int Declared2(int (*callback)(void));
void Called(void) { Declared(); if (Declared2(0)) { } }
static const char *text = "Quoted(void) {";
void __attribute__((used)) Attributed(void) __attribute__((cold));
void Defined(int a,
             int b) __attribute__((noinline))
{
}
int (Parenthesised)(void) { return 0; }
'''

ASM = '''
    .section .rodata
    .global first
    .set before, first - 16
    .global before
first:
    .quad before
    .quad .Llocal + 4
    .quad Wrapped
    .quad __real_Wrapped
    .quad Other - 8
.Llocal:
    .byte 1, 2
    .space 20
    .byte 3
    .data
    .global written
written:
    .quad 0
'''


class Wrap(unittest.TestCase):
    def test_definitions_only(self):
        names = {'Declared', 'Declared2', 'Called', 'Quoted', 'Attributed', 'Defined', 'Parenthesised'}
        self.assertEqual(macho_wrap.defined(UNIT, names), {'Called', 'Defined', 'Parenthesised'})

    def test_the_unit_that_defines_is_left_alone(self):
        out = macho_wrap.pragmas(['A', 'B'], '_', {'A'})
        self.assertNotIn('redefine_extname A ___wrap_A', out)
        self.assertIn('redefine_extname B ___wrap_B', out)
        self.assertIn('redefine_extname __real_A _A', out)

    def test_header_refuses_a_definition(self):
        with tempfile.TemporaryDirectory() as folder:
            source = os.path.join(folder, 'a.c')
            with open(source, 'w') as f:
                f.write('void A(void) {}\n')
            r = subprocess.run([sys.executable, macho_wrap.__file__, '--wrap', 'A', '--header',
                                os.path.join(folder, 'wrap.h'), source], capture_output=True, text=True)
            self.assertNotEqual(r.returncode, 0)
            self.assertIn('defines A', r.stderr)


class Ram(unittest.TestCase):
    def test_every_section_has_its_bounds(self):
        out = macho_ram.table()
        for name in macho_ram.SECTIONS:
            self.assertIn(f'section$start$__DATA${name}', out)
            self.assertIn(f'section$end$__DATA${name}', out)


@unittest.skipUnless(CLANG, 'no clang')
class Data(unittest.TestCase):
    def assemble(self, folder, source, name='data'):
        path = os.path.join(folder, name + '.s')
        with open(path, 'w') as f:
            f.write(source)
        obj = os.path.join(folder, name + '.o')
        subprocess.run([CLANG, '--target=aarch64-linux-gnu', '-c', path, '-o', obj], check=True)
        return macho_data.Elf(obj)

    def test_conversion(self):
        with tempfile.TemporaryDirectory() as folder:
            out = macho_data.convert(self.assemble(folder, ASM), {'Wrapped'})
            self.assertNotIn('.subsections_via_symbols', out)
            self.assertIn('.section __DATA,__const', out)
            self.assertIn('.section __DATA,__rom_data', out)
            # (before: 16 bytes of padding put ahead of its section.)
            self.assertIn('.globl _before\n_before:\n\t.space 16\nl_md', out)
            self.assertIn('.quad _before\n', out)
            self.assertIn('.quad ___wrap_Wrapped\n', out)
            self.assertIn('.quad _Wrapped\n', out)
            self.assertIn('.quad _Other - 8\n', out)
            self.assertRegex(out, r'\.quad l_md\d+ \+ 44\n')
            # And Apple's assembler takes it.
            path = os.path.join(folder, 'mac.s')
            with open(path, 'w') as f:
                f.write(out)
            subprocess.run([CLANG, '-target', 'arm64-apple-macos11.0', '-c', path, '-o', path + '.o'], check=True)

    def test_no_label_inside_a_pointer(self):
        # (ld64 starts an atom at every symbol: the pointer's end would be lost.)
        with tempfile.TemporaryDirectory() as folder:
            source = '.data\nx: .quad y\n.set within, x + 4\n.quad within\n'
            out = macho_data.convert(self.assemble(folder, source), set())
            self.assertNotIn('_within', out)
            self.assertRegex(out, r'_x:\n\t\.quad _y\n\t\.quad l_md\d+ \+ 4\n')
            with self.assertRaisesRegex(macho_data.Refused, 'within: a global label inside a pointer'):
                macho_data.convert(self.assemble(folder, '.global within\n' + source, 'global'), set())

    def test_code_and_other_relocations_are_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            for i, source in enumerate(['.text\nf: ret\n', '.data\nx: .word y\n']):
                with self.assertRaises(macho_data.Refused):
                    macho_data.convert(self.assemble(folder, source, f'bad{i}'), set())


if __name__ == '__main__':
    unittest.main()
