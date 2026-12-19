#!/usr/bin/env python3
"""extract_trace.py TRACE UPTO OUT [--tmpdir DIR]: turn fuzzer --trace output into a --script file (steps 0..UPTO).
Temp-dir paths are rewritten to $DIR so the script replays in any run."""
import re, sys
trace, upto, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
lines = []
for l in open(trace, encoding='utf-8', errors='surrogateescape'):
    m = re.match(r'STEP (\d+) (.*)$', l.rstrip('\n'))
    if m and int(m.group(1)) <= upto:
        l2 = re.sub(r'/tmp/Aestra_tests/MuseStateFuzz_[0-9_]+', '$DIR', m.group(2))
        lines.append(re.sub(r'"[0-9a-f]{16}([0-9a-f]{16})"', r'"$IDP\1"', l2))
open(out, 'w', encoding='utf-8', errors='surrogateescape').write('\n'.join(lines) + '\n')
print(len(lines), 'steps')
