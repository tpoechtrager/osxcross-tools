#!/usr/bin/env python3
# normalize.py: reduce a TSan report on stdin to what must be the same on every host. What TSan writes differently from
# ASan is done here, the rest by the normalize.py of the ASan tests. The threads are numbered in the order in which the
# report names them, because two workers of libdispatch can start in any order.
import io, os, re, runpy, sys

text = sys.stdin.read()
text = re.sub(r'\(pid=\d+\)', '(pid=N)', text)
text = re.sub(r'\(tid=\d+, (?:running|finished)\)', '(tid=N)', text)   # the state depends on the time
text = re.sub(r"(Location is global '[^']*')(?: of size \d+)? at \S+ \(.*\)", r'\1', text)   # atos knows no size
text = re.sub(r'^(SUMMARY: .*\.\w+:\d+):\d+ in ', r'\1 in ', text, flags=re.M)               # and no column
text = re.sub(r'^(\s*#\d+) (?=\S)', r'\1 0x0 in ', text, flags=re.M)   # a frame of ASan has its address
threads = {}
text = re.sub(r'\bT(\d+)\b', lambda m: 'T%d' % threads.setdefault(m.group(1), len(threads) + 1), text)
sys.stdin = io.StringIO(text)
runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../asan/normalize.py'))
