#!/usr/bin/env python3
"""Tests of src/macho-runtime/tools/split-libc.py."""

import os
import subprocess
import sys
import tempfile
import unittest

SPLIT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../src/macho-runtime/tools/split-libc.py")


class SplitTest(unittest.TestCase):
    def split(self, *codes):
        """Split a shared header, a data file and one file per code. Returns the run and the text of every file that
        was written."""
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "out")
            os.mkdir(out)

            def source(name, text):
                path = os.path.join(d, name)
                with open(path, "w") as f:
                    f.write(text)
                return path

            args = [out, source("libc-shared.h", "int shared;\n"),
                    source("libc-data.c", '#include "libc-shared.h"\nint data;\n')]
            for i, code in enumerate(codes):
                args.append(source("%d.c" % i, '/* file comment */\n#include "../libc-shared.h"\n' + code))
            run = subprocess.run([sys.executable, SPLIT] + args, capture_output=True, text=True)
            units = {}
            for name in os.listdir(out):
                with open(os.path.join(out, name)) as f:
                    units[name[:-2]] = f.read()
            return run, units

    def units(self, *codes):
        run, units = self.split(*codes)
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(sorted(run.stdout.split()), sorted(units))
        return units

    def fails(self, code, message, *more):
        run, units = self.split(code, *more)
        self.assertNotEqual(run.returncode, 0)
        self.assertIn(message, run.stderr)
        self.assertEqual(units, {})

    def test_one_unit_per_function(self):
        units = self.units("int one(void) { return '}'; }\n/* { */\nint two(void) { return \"{\"[0]; }\n")
        self.assertEqual(sorted(units), ["libc_data", "one", "two"])
        self.assertIn("int shared;", units["one"])
        self.assertNotIn("two", units["one"])
        self.assertIn("int data;", units["libc_data"])
        self.assertNotIn("one", units["libc_data"])

    def test_several_files(self):
        units = self.units("static int a(void) { return 1; }\nint one(void) { return a(); }\n",
                           "static int b(void) { return 2; }\nint two(void) { return b(); }\n")
        self.assertEqual(sorted(units), ["libc_data", "one", "two"])
        for name in ("one", "two"):
            self.assertIn("int shared;", units[name])
            self.assertLess(units[name].index("int a(void)"), units[name].index("int b(void)"))
            self.assertNotIn("file comment", units[name])
            self.assertNotIn("#include", units[name])

    def test_condition_around_functions(self):
        units = self.units("#ifdef A\nint one(void) { return 1; }\nint two(void) { return 2; }\n#endif\n"
                           "int three(void) {\n#if B\n  return 1;\n#else\n  return 3;\n#endif\n}\n")
        for name in ("one", "two"):
            self.assertIn("#ifdef A\n", units[name])
            self.assertTrue(units[name].rstrip().endswith("#endif"))
        self.assertNotIn("#ifdef A", units["three"])
        self.assertIn("#else", units["three"])

    def test_comment_before_condition(self):
        units = self.units("/* only for A */\n#if A\nint one(void) { return 1; }\n#endif\nint two(void) { return 2; }\n")
        self.assertEqual(sorted(units), ["libc_data", "one", "two"])
        self.assertIn("#if A\n", units["one"])
        self.assertNotIn("#if A", units["two"])

    def test_line_comment_before_function(self):
        units = self.units("// see f(x); and x = 1 {\nint one(void) { return 1; }\n"
                           "int two(void) // (second);\n{ return 2; }\n")
        self.assertEqual(sorted(units), ["libc_data", "one", "two"])

    def test_static_items_go_into_every_unit(self):
        units = self.units("static int a(void) { return 1; }\nstatic const int table[] = {1, 2};\n"
                           "__attribute__((unused)) static inline int b(void) { return 2; }\n"
                           "typedef long t_;\nextern int c(int);\n"
                           "__attribute__((noinline)) int one(void) { return a(); }\n"
                           "int two(void) __attribute__((aligned(16))) { return b(); }\n")
        self.assertEqual(sorted(units), ["libc_data", "one", "two"])
        for name in ("one", "two"):
            for item in ("int a(void)", "table[] = {1, 2};", "int b(void)", "typedef long t_;", "extern int c(int);"):
                self.assertIn(item, units[name])

    def test_duplicate_names(self):
        self.fails("int one(void) { return 1; }\n#ifdef A\nint one(void) { return 2; }\n#endif\n", "two units are named one")
        self.fails("int libc_data(void) { return 1; }\n", "two units are named libc_data")
        self.fails("int one(void) { return 1; }\n", "two units are named one", "int one(void) { return 2; }\n")

    def test_missing_include(self):
        with tempfile.NamedTemporaryFile("w", suffix=".c") as f:
            f.write("int one(void) { return 1; }\n")
            f.flush()
            run = subprocess.run([sys.executable, SPLIT, "unused", f.name, f.name, f.name],
                                 capture_output=True, text=True)
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("does not include libc-shared.h", run.stderr)

    def test_unsupported(self):
        self.fails("#if A\nint one(void) { return 1; }\n#else\nint two(void) { return 2; }\n#endif\n", "#else")
        self.fails("#if A\nint one(void) { return 1; }\n", "without #endif")
        self.fails("int one(void) { return 1; }\n#endif\n", "#endif without #if")
        self.fails("int one(void) { return 1; }\n}\n", "unbalanced braces")
        self.fails("int one(void) { return 1;\n", "incomplete item")
        self.fails("int one(void) { return 1; }\n/* open\n", "unterminated")


if __name__ == "__main__":
    unittest.main()
