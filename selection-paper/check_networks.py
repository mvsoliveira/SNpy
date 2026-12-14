#!/usr/bin/env python3
"""Check every network of this directory with SNpy on all zero-one inputs.

File names: networks/one-sided/topT_of_N_L<size>D<depth>.txt is a network on N lines that
moves the T largest inputs to the last T lines; networks/two-sided/gN_T1_T2_L<size>.txt does
this for T = T1 and for T = T2 at once. Run from anywhere:  python3 check_networks.py
"""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import snpy  # noqa: E402

count = 0
for path in sorted(HERE.glob("networks/*/*.txt")):
    name = path.stem
    m = re.fullmatch(r"top(\d+)_of_(\d+)_L(\d+)D(\d+)", name)
    if m:
        t, n, size, depth = map(int, m.groups())
        ts = [t]
    else:
        n, t1, t2, size = map(int, re.fullmatch(r"g(\d+)_(\d+)_(\d+)_L(\d+)", name).groups())
        ts, depth = [t1, t2], None
    net = snpy.parse(path.read_text(), n=n, base=0)
    assert net.size == size, (name, net.size)
    assert depth is None or net.depth == depth, (name, net.depth)
    for t in ts:
        assert net.selection_lines(t) == list(range(n - t, n)), (name, t)
    count += 1
print("all", count, "networks have the stated size and select as stated")
