#!/usr/bin/env python3
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

"""Cut the files of libc with global functions into one source file per function.

A program that defines its own strcpy must not get a second one from libc.a,
and ld64 pulls whole archive members. Each input file includes the shared
header (#include "../libc-shared.h"); only what follows that line is read.
Every non-static function becomes a unit: the shared header, then the other
items of all files (static functions, declarations) in the order of the files,
then the function. The data file gives the unit libc_data: the shared header
and what the data file has after its #include line.
A condition may surround whole items (#if, #ifdef, #ifndef and #endif); #else
and #elif are only supported inside functions.
usage: split-libc.py outdir libc-shared.h libc-data.c file.c...
"""

import re
import sys

# A comment, a string or a character constant. Comments are matched so that a quote inside one does not start a
# constant, and constants so that "/*" inside one does not start a comment.
TOKEN = re.compile(r"""/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'""", re.S)


def fail(message):
    sys.exit("split-libc.py: " + message)


def blank_comments(text):
    """text with every comment replaced by spaces; the positions do not change."""

    def blank(m):
        s = m.group(0)
        return re.sub(r"[^\n]", " ", s) if s.startswith("/") else s

    return TOKEN.sub(blank, text)


def parse(code):
    """The top level items of code: preprocessor lines, declarations and functions, with their comments."""
    plain = blank_comments(code)
    items, i, n = [], 0, len(code)
    start = 0
    depth = 0
    brace = False
    while i < n:
        c = code[i]
        m = TOKEN.match(code, i)
        if m:
            i = m.end()
            continue
        if code.startswith("/*", i) or c in "\"'":
            fail("unterminated comment or constant: %r" % code[i : i + 40])
        if c == "#" and depth == 0 and plain[start:i].strip() == "":
            e = code.find("\n", i)
            while e > 0 and code[e - 1] == "\\":
                e = code.find("\n", e + 1)
            e = n - 1 if e < 0 else e
            items.append(code[start : e + 1])
            start = i = e + 1
            continue
        if c == "{":
            depth += 1
            brace = True
        elif c == "}":
            depth -= 1
            if depth < 0:
                fail("unbalanced braces at %r" % code[start : i + 1].strip()[-60:])
            if depth == 0:
                j = i + 1
                while j < n and code[j] in " \t":
                    j += 1
                if j < n and code[j] == ";":
                    i = j
                items.append(code[start : i + 1])
                start = i + 1
                brace = False
        elif c == ";" and depth == 0 and not brace:
            items.append(code[start : i + 1])
            start = i + 1
        i += 1
    if plain[start:].strip():
        fail("incomplete item at the end: %r" % plain[start:].strip()[:60])
    return items


def function_name(item):
    """The name of the global function that item defines, else None."""
    body = blank_comments(item)
    body = re.sub(r"__attribute__\s*\(\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\)\)", " ", body).strip()
    m = re.match(r"([^{;=]*?)\b([A-Za-z_]\w*)\s*\([^{;]*\)\s*\{", body, re.S)
    if not m or re.search(r"\b(static|typedef)\b", m.group(1)):
        return None
    return m.group(2)


def classify(items):
    """(name, text) of the global functions and the texts of all other items, each inside its conditions."""
    funcs, extras = [], []
    cond = []  # open #if lines: a function or declaration inside them is wrapped in the same condition
    for it in items:
        d = blank_comments(it).strip()
        if d.startswith("#"):
            word = d[1:].split()[0] if d[1:].split() else ""
            if word in ("if", "ifdef", "ifndef"):
                cond.append(d)
                continue
            if word == "endif":
                if not cond:
                    fail("#endif without #if")
                cond.pop()
                continue
            if word in ("else", "elif"):
                fail("#%s outside a function is not supported" % word)
        text = "".join(c + "\n" for c in cond) + it + "\n" + "#endif\n" * len(cond)
        name = None if d.startswith("#") else function_name(it)
        if name:
            funcs.append((name, text))
        else:
            extras.append(text)
    if cond:
        fail("%s without #endif" % cond[-1])
    return funcs, extras


def read(path):
    with open(path) as f:
        return f.read()


def after_include(path):
    """The text of path after the line that includes the shared header."""
    m = re.search(r'^#include "(?:\.\./)?libc-shared\.h"\n', read(path), re.M)
    if not m:
        fail("%s does not include libc-shared.h" % path)
    return m.string[m.end() :]


def main():
    if len(sys.argv) < 5:
        fail("usage: split-libc.py outdir libc-shared.h libc-data.c file.c...")
    out = sys.argv[1]
    shared = read(sys.argv[2])
    data = after_include(sys.argv[3])

    funcs, extras = [], []
    for path in sys.argv[4:]:
        f, e = classify(parse(after_include(path)))
        funcs += f
        extras += e
    prelude = (
        '#pragma clang diagnostic ignored "-Wunused-function"\n'
        + shared
        + "\n"
        + "".join(extras)
        + "\n"
    )
    units = [(name, prelude + it + "\n") for name, it in funcs]
    units.append(("libc_data", shared + data))
    names = [name for name, text in units]
    for name in names:
        if names.count(name) > 1:
            fail("two units are named %s" % name)
    for name, text in units:
        with open("%s/%s.c" % (out, name), "w") as f:
            f.write(text)
    print(" ".join(names))


if __name__ == "__main__":
    main()
