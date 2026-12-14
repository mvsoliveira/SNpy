#!/usr/bin/env python3
"""Rewrite the list of networks in the "Selection networks" section of docs/index.html (between
the markers PAPER-NETWORKS) from the files in selection-paper/networks. Each entry is a link
that loads the network into the page, which draws and checks it."""
import sys
from pathlib import Path
from urllib.parse import urlencode

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
import snpy  # noqa: E402

NETS = ROOT / "selection-paper" / "networks"
# (file, lines, t checked on the page, description)
ENTRIES = [
    ("one-sided/top5_of_10_L20D7.txt", 10, 5, "Halver for 10 inputs, 20 comparators (optimal)"),
    ("one-sided/top6_of_12_L26D8.txt", 12, 6, "Halver for 12 inputs, 26 comparators (optimal)"),
    ("one-sided/top6_of_11_L23D9.txt", 11, 6, "6 largest of 11 (equivalently 5 smallest), 23 comparators (optimal)"),
    ("one-sided/top7_of_12_L26D9.txt", 12, 7, "7 largest of 12 (equivalently 5 smallest), 26 comparators (optimal)"),
    ("one-sided/top8_of_13_L29D11.txt", 13, 8, "8 largest of 13 (equivalently 5 smallest), 29 comparators (optimal)"),
    ("one-sided/top4_of_13_L29D12.txt", 13, 4, "4 largest of 13, 29 comparators (optimal)"),
    ("one-sided/top4_of_14_L32D14.txt", 14, 4, "4 largest of 14, 32 comparators (optimal)"),
    ("two-sided/g10_3_6_L23.txt", 10, 3, "3 largest and 6 largest of 10 at once, 23 comparators (optimal)"),
    ("two-sided/g11_4_5_L25.txt", 11, 4, "4 largest and 5 largest of 11 at once, 25 comparators (optimal)"),
]

items = []
for f, n, t, text in ENTRIES:
    net = snpy.parse((NETS / f).read_text(), n=n, base=0)
    assert net.selection_lines(t) == list(range(n - t, n)), f
    assert ("%d comparators" % net.size) in text, (f, net.size)
    link = "#" + urlencode({"net": net.to_string("colon"), "check": "selection", "t": t, "n": n})
    items.append('    <li><a href="%s">%s</a></li>' % (link, text))

page = ROOT / "docs" / "index.html"
s = page.read_text()
a, b = "<!-- PAPER-NETWORKS -->\n", "    <!-- /PAPER-NETWORKS -->"
i, j = s.index(a) + len(a), s.index(b)
page.write_text(s[:i] + "\n".join(items) + "\n" + s[j:])
print("wrote", len(items), "links")
