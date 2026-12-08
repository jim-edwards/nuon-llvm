#!/usr/bin/env python3
"""cmpfiles.py <a> <b>: exits 1 (saying where) unless the files are equal."""
import sys

a, b = (open(p, 'rb').read() for p in sys.argv[1:3])
if a != b:
    at = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]),
              min(len(a), len(b)))
    sys.exit('%s and %s differ at byte %d (sizes %d, %d)' %
             (sys.argv[1], sys.argv[2], at, len(a), len(b)))
