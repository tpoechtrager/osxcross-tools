#!/usr/bin/env python3
# Runs a command and prints how long it took: wall time, CPU time (user and
# system, with the child processes) and the peak resident set size.
#
# Usage: measure.py <command> [arguments...]

import resource
import subprocess
import sys
import time

start = time.time()
status = subprocess.call(sys.argv[1:])
wall = time.time() - start
usage = resource.getrusage(resource.RUSAGE_CHILDREN)
# ru_maxrss is in KiB on Linux, in bytes on macOS.
rss = usage.ru_maxrss * (1 if sys.platform == "darwin" else 1024)
sys.stderr.write("measure: wall %.1f s, cpu %.1f s (user %.1f, system %.1f), "
                 "peak RSS %d MiB, exit %d\n" %
                 (wall, usage.ru_utime + usage.ru_stime, usage.ru_utime,
                  usage.ru_stime, rss // (1 << 20), status))
sys.exit(status)
