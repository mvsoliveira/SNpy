"""Run with:  python3 -m unittest discover -s tests -v   (from the repository root)"""
import random
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import snpy
from snpy import KNOWN, Network, to_systemverilog, to_vhdl

from snpy import BEST, REFERENCES, best_known


class TestKnown(unittest.TestCase):
    def test_registry(self):
        self.assertEqual(len(KNOWN), len(BEST))
        self.assertEqual(sorted(set(e[0] for e in BEST)), list(range(2, 33)))

    def test_size_depth_standard(self):
        for n, size, depth, credit, text in BEST:
            net = best_known(n, size, depth)
            self.assertEqual((net.n, net.size, net.depth), (n, size, depth))
            self.assertTrue(net.is_standard)
            self.assertEqual(len(net.layers()), depth)

    def test_access_date_is_shown(self):
        page = (Path(__file__).resolve().parent.parent / "docs" / "index.html").read_text()
        self.assertRegex(snpy.ACCESSED, r"^\d{4}-\d{2}-\d{2}$")
        self.assertIn("copied from the list on " + snpy.ACCESSED, page)

    def test_names(self):
        net = KNOWN["12 inputs: 39 comparators, 9 steps"]()
        self.assertEqual((net.n, net.size, net.depth), (12, 39, 9))

    def test_default_is_fewest_comparators(self):
        for n in range(2, 33):
            self.assertEqual(best_known(n).size, min(e[1] for e in BEST if e[0] == n))
        self.assertEqual(best_known(16, depth=9).size, 61)
        self.assertRaises(KeyError, best_known, 33)

    def test_credits(self):
        for n, size, depth, credit, text in BEST:
            self.assertTrue(credit, (n, size, depth))
            self.assertEqual(best_known(n, size, depth).credit, credit)
            for key in re.findall(r"\[(\w+)\]", credit):
                self.assertIn(key, REFERENCES)

    def test_returns_fresh_objects(self):
        a = best_known(12)
        a.comparators.append((0, 1))
        self.assertEqual(best_known(12).size, 39)

    def test_sort_up_to_20(self):
        for n, size, depth, credit, text in BEST:
            if n <= 20:
                self.assertTrue(best_known(n, size, depth).is_sorting(), (n, size, depth))

    def test_sort_24_slow(self):
        """All 2**24 zero-one inputs. The networks for 25 to 32 inputs were checked once the same
        way when the file was generated (tools/import_best_known.py --check-all)."""
        self.assertTrue(best_known(24).is_sorting())


def simulate(text, n, lang, rng_values):
    """Tiny pure-Python evaluator of the generated text: executes the signal assignments in text
    order (registers are treated as wires, i.e. the steady state) and returns y."""
    sig = {"x": list(rng_values)}
    if lang == "sv":
        pat = re.compile(r"(?:assign\s+)?(\w+)\[(\d+)\]\s*(?:=|<=)\s*(.*?);")
        ref = re.compile(r"(\w+)\[(\d+)\]")
        for line in text.splitlines():
            line = line.split("//")[0].strip()
            m = pat.match(line)
            if not m or line.startswith("logic") or line.startswith("input") or line.startswith("output"):
                continue
            dst, i, expr = m.group(1), int(m.group(2)), m.group(3)
            t = re.match(r"\((\w+\[\d+\])\s*<=\s*(\w+\[\d+\])\)\s*\?\s*(\w+\[\d+\])\s*:\s*(\w+\[\d+\])$", expr)
            get = lambda r: sig[ref.match(r).group(1)][int(ref.match(r).group(2))]
            val = (get(t.group(3)) if get(t.group(1)) <= get(t.group(2)) else get(t.group(4))) if t else get(expr)
            sig.setdefault(dst, [None] * n)[i] = val
    else:
        ce = re.compile(r"\w+ : (\w+)\((\d+)\) <= (\w+)\((\d+)\) when (\w+)\((\d+)\) <= (\w+)\((\d+)\) else (\w+)\((\d+)\);")
        cp = re.compile(r"(\w+)\((\d+)\) <= (\w+)\((\d+)\);")
        whole = re.compile(r"\s*(\w+) <= (\w+);")
        for line in text.splitlines():
            m = ce.match(line.strip())
            if m:
                d, i, a, ai, c1, c1i, c2, c2i, e, ei = m.groups()
                val = sig[a][int(ai)] if sig[c1][int(c1i)] <= sig[c2][int(c2i)] else sig[e][int(ei)]
                sig.setdefault(d, [None] * n)[int(i)] = val
                continue
            m = cp.match(line.strip())
            if m:
                sig.setdefault(m.group(1), [None] * n)[int(m.group(2))] = sig[m.group(3)][int(m.group(4))]
                continue
            m = whole.match(line)
            if m and m.group(2) in sig and m.group(1) not in ("end",):
                sig[m.group(1)] = list(sig[m.group(2)])
    return sig["y"]


class TestHdl(unittest.TestCase):
    nets = [snpy.merge_exchange(6), snpy.odd_even_merge_sort(8), snpy.odd_even_transposition(5),
            best_known(12), Network(3)]

    def test_instance_counts_and_ports(self):
        for net in self.nets:
            v = to_vhdl(net, width=11)
            s = to_systemverilog(net, width=11)
            self.assertEqual(len(re.findall(r"_min : ", v)), net.size)
            self.assertEqual(len(re.findall(r"_max : ", v)), net.size)
            self.assertEqual(len(re.findall(r"// compare-exchange ", s)), net.size)
            self.assertIn(f"unsigned(10 downto 0)", v)
            self.assertIn(f"x   : in  sorting_network_array_t(0 to {net.n - 1})", v)
            self.assertIn(f"y   : out sorting_network_array_t(0 to {net.n - 1})", v)
            self.assertIn(f"input  logic [WIDTH-1:0] x [0:{net.n - 1}]", s)
            self.assertIn("parameter int WIDTH = 11", s)
            self.assertNotIn("clk", v)
            self.assertNotIn("clk", s)

    def test_deterministic(self):
        net = best_known(16)
        for f in (to_vhdl, to_systemverilog):
            self.assertEqual(f(net, "net16", 5, [1, 4]), f(net, "net16", 5, [1, 4]))

    def test_registers(self):
        net = snpy.odd_even_merge_sort(8)
        v = to_vhdl(net, registered_steps=[2, 0, 2])
        s = to_systemverilog(net, registered_steps=[0, 2])
        self.assertEqual(v.count("rising_edge(clk)"), 2)
        self.assertEqual(s.count("always_ff @(posedge clk)"), 2)
        self.assertIn("clk : in  std_logic;", v)
        self.assertIn("input  logic             clk,", s)
        self.assertEqual(len(re.findall(r"_min : ", v)), net.size)
        for bad in ([net.depth], [-1]):
            with self.assertRaises(ValueError):
                to_vhdl(net, registered_steps=bad)
            with self.assertRaises(ValueError):
                to_systemverilog(net, registered_steps=bad)

    def test_argument_checks(self):
        net = snpy.merge_exchange(4)
        for f in (to_vhdl, to_systemverilog):
            with self.assertRaises(ValueError):
                f(net, name="1bad")
            with self.assertRaises(ValueError):
                f(net, width=0)
            with self.assertRaises(ValueError):
                f(Network(3, [(2, 0)]))

    def test_text_is_a_sorting_network(self):
        """Structural check: evaluate the generated text with a small interpreter and compare
        with sorted() on random inputs (this exercises line order and the smaller-to-upper rule)."""
        rng = random.Random(1)
        for net in self.nets:
            for regs in (None, [0, net.depth - 1] if net.depth > 1 else None):
                for lang, f in (("vhdl", to_vhdl), ("sv", to_systemverilog)):
                    text = f(net, registered_steps=regs)
                    for _ in range(40):
                        vals = [rng.randrange(256) for _ in range(net.n)]
                        got = simulate(text, net.n, lang, vals)
                        self.assertEqual(got, net.apply(vals), (lang, net, regs))
                        if net.is_sorting():
                            self.assertEqual(got, sorted(vals))


if __name__ == "__main__":
    unittest.main()
