"""Run with:  python3 -m unittest discover -s tests -v   (from the repository root)"""
import itertools
import random
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import snpy
from snpy import Network, parse


def brute_force_sorts(net):
    """Independent check: run the network on every zero-one input, one at a time."""
    return all(net.apply(v) == sorted(v) for v in itertools.product((0, 1), repeat=net.n))


def brute_force_selection(net, t):
    """Lines that hold a 1 for every zero-one input with exactly t ones, if these are t lines
    and the other lines always hold 0; else None."""
    outs = [net.apply([1 if i in c else 0 for i in range(net.n)]) for c in itertools.combinations(range(net.n), t)]
    if any(o != outs[0] for o in outs):
        return None
    return [l for l in range(net.n) if outs[0][l]]


class TestNetwork(unittest.TestCase):
    def test_convention(self):
        # Knuth: the smaller value goes to the upper line, outputs ascend from top to bottom
        self.assertEqual(Network(2, [(0, 1)]).apply([7, 3]), [3, 7])
        self.assertEqual(snpy.odd_even_merge_sort(4).apply([4, 3, 2, 1]), [1, 2, 3, 4])

    def test_parse_formats(self):
        ref = Network(4, [(0, 1), (2, 3), (0, 2), (1, 3), (1, 2)])
        self.assertEqual(parse("0:1 2:3 0:2 1:3 1:2"), ref)
        self.assertEqual(parse("[(0,1),(2,3)]\n[(0,2),(1,3)]\n[(1,2)]"), ref)
        self.assertEqual(parse("[[0,1],[2,3],[0,2],[1,3],[1,2]]"), ref)
        self.assertEqual(parse("[1:2][3:4][1:3][2:4][2:3]"), ref)
        self.assertEqual(parse("1:2 3:4 1:3 2:4 2:3", base=1), ref)
        self.assertEqual(parse("0:1", n=3).n, 3)
        with self.assertRaises(ValueError):
            parse("no network here")
        with self.assertRaises(ValueError):
            parse("0:5", n=3)

    def test_round_trip(self):
        net = snpy.merge_exchange(7)
        for fmt in ("colon", "list", "knuth"):
            for layered in (False, True):
                back = parse(net.to_string(fmt, layered), n=7)
                self.assertEqual(sorted(back.layers()[0]), sorted(net.layers()[0]))
                self.assertEqual(back.size, net.size)
                self.assertTrue(back.is_sorting())

    def test_size_depth(self):
        net = parse("0:1 2:3 0:2 1:3 1:2")
        self.assertEqual((net.size, net.depth), (5, 3))
        self.assertEqual(net.layers(), [[(0, 1), (2, 3)], [(0, 2), (1, 3)], [(1, 2)]])

    def test_zero_one_against_brute_force(self):
        rng = random.Random(1)
        for n in range(2, 9):
            for _ in range(30):
                m = rng.randint(1, 3 * n)
                net = Network(n, [tuple(sorted(rng.sample(range(n), 2))) for _ in range(m)])
                self.assertEqual(net.is_sorting(), brute_force_sorts(net))
                bad = net.unsorted_input()
                self.assertEqual(bad is None, net.is_sorting())
                if bad is not None:
                    self.assertNotEqual(net.apply(bad), sorted(bad))
                for t in range(1, n):
                    self.assertEqual(net.selection_lines(t), brute_force_selection(net, t))

    def test_standardized(self):
        rng = random.Random(2)
        for _ in range(200):
            n = rng.randint(2, 7)
            net = Network(n, [tuple(rng.sample(range(n), 2)) for _ in range(rng.randint(1, 20))])
            std = net.standardized()
            self.assertTrue(std.is_standard)
            self.assertEqual(std.size, net.size)
            # same multiset of outputs on every input, up to one fixed renumbering of the lines
            perm = None
            for v in itertools.permutations(range(n)):
                a, b = net.apply(v), std.apply(v)
                p = [a.index(x) for x in b]
                perm = perm or p
                self.assertEqual(p, perm)


class TestGenerators(unittest.TestCase):
    def test_all_sort(self):
        for name, gen in snpy.GENERATORS.items():
            for n in range(1, 17):
                net = gen(n)
                self.assertEqual(net.n, n)
                self.assertTrue(net.is_standard, name)
                if n >= 2:
                    self.assertTrue(net.is_sorting(), f"{name} n={n}")

    def test_known_sizes(self):
        # Batcher's odd-even merge sort: 1, 3, 9, 19, 63 comparators for 2, 4, 8, 16 ... (Knuth 5.3.4)
        self.assertEqual([snpy.odd_even_merge_sort(n).size for n in (2, 4, 8, 16, 32)], [1, 5, 19, 63, 191])
        self.assertEqual([snpy.odd_even_merge_sort(n).depth for n in (2, 4, 8, 16, 32)], [1, 3, 6, 10, 15])
        self.assertEqual([snpy.bitonic_sort(n).size for n in (2, 4, 8, 16)], [1, 6, 24, 80])
        self.assertEqual([snpy.bitonic_sort(n).depth for n in (2, 4, 8, 16)], [1, 3, 6, 10])
        self.assertEqual(snpy.merge_exchange(16).size, 63)
        self.assertEqual(snpy.insertion_sort(6).size, 15)

    def test_no_redundant_comparators(self):
        for name, gen in snpy.GENERATORS.items():
            if name in ("odd-even merge sort", "bitonic sort"):
                for n in range(2, 17):
                    net = gen(n)
                    self.assertEqual(net.simplified().size, net.size, f"{name} n={n}")
        net = Network(3, [(0, 1), (0, 1), (1, 2), (0, 1), (1, 2)])
        self.assertEqual(net.simplified().comparators, [(0, 1), (1, 2), (0, 1)])
        self.assertEqual(snpy.odd_even_merge_sort(20).size, snpy.odd_even_merge_sort(20).simplified().size)

    def test_merge(self):
        for n in (2, 4, 8, 16):
            net = snpy.odd_even_merge(n)
            h = n // 2
            for i in range(h + 1):
                for j in range(h + 1):
                    v = [0] * (h - i) + [1] * i + [0] * (h - j) + [1] * j
                    self.assertEqual(net.apply(v), sorted(v))

    def test_top_bottom_median(self):
        for n in range(3, 13):
            s = snpy.odd_even_merge_sort(n)
            for k in range(1, n):
                top = snpy.top_k(s, k)
                self.assertLessEqual(top.size, s.size)
                self.assertEqual(top.selection_lines(k), list(range(n - k, n)))
                self.assertEqual(snpy.bottom_k(s, k).selection_lines(n - k), list(range(k, n)))
            med = snpy.median(s)
            self.assertEqual(med.median_lines(), [n // 2] if n % 2 else [n // 2 - 1, n // 2])
            self.assertLessEqual(med.size, s.size)

    def test_reversed_order(self):
        s = snpy.top_k(snpy.merge_exchange(9), 3)
        r = s.reversed_order()
        self.assertTrue(r.is_standard)
        self.assertEqual(r.selection_lines(6), list(range(3, 9)))


class TestDraw(unittest.TestCase):
    def test_svg(self):
        import xml.etree.ElementTree as ET
        net = snpy.odd_even_merge_sort(8)
        svg = snpy.to_svg(net, first_line=1, labels={7: "max"}, title="Batcher, 8 inputs", highlight={7})
        root = ET.fromstring(svg)
        ns = "{http://www.w3.org/2000/svg}"
        self.assertEqual(len(root.findall(ns + "circle")), 2 * net.size)
        self.assertEqual(len(root.findall(ns + "line")), net.n + net.size)
        svg = snpy.to_svg(net, step_lines=True)          # one dashed line between consecutive steps
        root = ET.fromstring(svg)
        dashed = [l for l in root.findall(ns + "line") if l.get("stroke-dasharray")]
        self.assertEqual(len(dashed), net.depth - 1)
        numbers = [t for t in root.findall(ns + "text") if t.get("text-anchor") == "middle"]
        self.assertEqual([t.text for t in numbers], [str(k) for k in range(1, net.depth + 1)])
        bounds = sorted(float(l.get("x1")) for l in dashed)
        for k in range(1, net.depth - 1):                 # centred between the two lines around the step
            self.assertAlmostEqual(float(numbers[k].get("x")), (bounds[k - 1] + bounds[k]) / 2)
        xs = sorted(float(c.get("cx")) for c in root.findall(ns + "circle"))
        for l in dashed:                                  # never drawn through a comparator
            self.assertTrue(all(abs(float(l.get("x1")) - x) >= 6 for x in xs))

    def test_columns_do_not_overlap(self):
        from snpy.draw import columns
        net = snpy.merge_exchange(12)
        seen = 0
        for step in columns(net):
            for col in step:
                spans = sorted((min(c), max(c)) for c in col)
                self.assertTrue(all(spans[i][1] < spans[i + 1][0] for i in range(len(spans) - 1)))
                seen += len(col)
        self.assertEqual(seen, net.size)


class TestMicroPythonCompatible(unittest.TestCase):
    def test_no_unsupported_features(self):
        """The website runs snpy/ and docs/app.py under MicroPython, which has no int.bit_length,
        no re.findall/finditer/split and no xml module. Keep them out of these files."""
        root = Path(__file__).resolve().parent.parent
        for f in list((root / "snpy").glob("*.py")) + [root / "docs" / "app.py"]:
            code = "\n".join(l.split("#")[0] for l in f.read_text().splitlines())
            for bad in (".bit_length(", "re.findall", "re.finditer", "re.split", "import xml", "from xml",
                        "import itertools", "import functools", "import collections"):
                self.assertNotIn(bad, code, f"{f.name} uses {bad}")


if __name__ == "__main__":
    unittest.main()
