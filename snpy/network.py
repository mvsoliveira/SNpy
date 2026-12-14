"""Comparator networks in Knuth's convention.

Lines are numbered from 0 at the top. A comparator (i, j) with i < j compares the values on
lines i and j and puts the smaller one on line i (the upper line) and the larger one on line j
(the lower line), as in the diagrams of Knuth, The Art of Computer Programming, Section 5.3.4.
A sorting network therefore delivers its outputs in ascending order from top to bottom.

This module has no dependencies outside the Python standard library.
"""
__all__ = ["Network", "parse"]


class Network:
    """A sequence of comparators on n lines.

    comparators: iterable of pairs (i, j), i != j. A pair with i > j is a non-standard
    comparator (smaller value to line i, the lower line); use standardized() to remove them.
    """

    def __init__(self, n, comparators=()):
        self.n = int(n)
        self.comparators = [(int(a), int(b)) for a, b in comparators]
        for a, b in self.comparators:
            if a == b or not (0 <= a < self.n and 0 <= b < self.n):
                raise ValueError(f"comparator {a}:{b} is not valid on {self.n} lines")

    # ---- basic properties -------------------------------------------------------------
    def __len__(self):
        return len(self.comparators)

    def __iter__(self):
        return iter(self.comparators)

    def __eq__(self, other):
        return isinstance(other, Network) and self.n == other.n and self.comparators == other.comparators

    def __repr__(self):
        return f"Network({self.n}, size={self.size}, depth={self.depth})"

    @property
    def size(self):
        """Number of comparators."""
        return len(self.comparators)

    @property
    def depth(self):
        """Number of parallel steps (delay)."""
        return len(self.layers())

    @property
    def is_standard(self):
        """True if every comparator puts the smaller value on the upper line."""
        return all(a < b for a, b in self.comparators)

    def layers(self):
        """Comparators grouped into parallel steps, each comparator as early as possible."""
        free = [0] * self.n
        out = []
        for a, b in self.comparators:
            d = max(free[a], free[b])
            if d == len(out):
                out.append([])
            out[d].append((a, b))
            free[a] = free[b] = d + 1
        return out

    def standardized(self):
        """Equivalent network of the same size without non-standard comparators
        (Knuth, exercise 5.3.4-16): when a comparator i:j with i > j is met, it is turned
        around and the lines i and j are exchanged in everything that follows."""
        comps = list(self.comparators)
        for k, (a, b) in enumerate(comps):
            if a > b:
                comps[k] = (b, a)
                swap = {a: b, b: a}
                comps[k + 1:] = [(swap.get(x, x), swap.get(y, y)) for x, y in comps[k + 1:]]
        return Network(self.n, comps)

    # ---- evaluation -------------------------------------------------------------------
    def apply(self, values):
        """Run the network on a list of n values and return the list of outputs."""
        v = list(values)
        if len(v) != self.n:
            raise ValueError(f"expected {self.n} values")
        for a, b in self.comparators:
            if v[b] < v[a]:
                v[a], v[b] = v[b], v[a]
        return v

    def _zero_one_outputs(self):
        """Outputs on all 2**n zero-one inputs at once. Line l is an integer whose bit x is
        the value on line l for input number x (bit l of x is the input on line l)."""
        n = self.n
        lines = []
        for l in range(n):
            width = 1 << (l + 1)
            pattern = ((1 << (1 << l)) - 1) << (1 << l)        # 0..0 1..1, each 2**l long
            while width < (1 << n):                              # repeat by doubling
                pattern |= pattern << width
                width *= 2
            lines.append(pattern)
        for a, b in self.comparators:
            lines[a], lines[b] = lines[a] & lines[b], lines[a] | lines[b]
        return lines

    @staticmethod
    def _weight_masks(n):
        """masks[k]: integer whose bit x is 1 exactly if x has k ones (x < 2**n)."""
        masks = [1]
        for l in range(n):
            sh = 1 << l
            new = [0] * (len(masks) + 1)
            for k, m in enumerate(masks):
                new[k] |= m
                new[k + 1] |= m << sh
            masks = new
        return masks

    def _check_size(self, limit=24):
        if self.n > limit:
            raise ValueError(f"zero-one validation is limited to {limit} lines (asked: {self.n})")

    def is_sorting(self):
        """True if the network sorts every input (zero-one principle), ascending from top
        to bottom."""
        self._check_size()
        lines = self._zero_one_outputs()
        return all(lines[l] & ~lines[l + 1] == 0 for l in range(self.n - 1))

    def unsorted_input(self):
        """A zero-one input (list) that is not sorted by the network, or None."""
        self._check_size()
        lines = self._zero_one_outputs()
        for l in range(self.n - 1):
            bad = lines[l] & ~lines[l + 1]
            if bad:
                x = _lowest_bit(bad)
                return [(x >> i) & 1 for i in range(self.n)]
        return None

    def selection_lines(self, t):
        """If the network moves the t largest of its inputs to t fixed lines, for every input,
        return the sorted list of these lines; otherwise None."""
        self._check_size()
        if not 0 <= t <= self.n:
            raise ValueError("t out of range")
        w = self._weight_masks(self.n)[t]
        lines = self._zero_one_outputs()
        top = []
        for l, x in enumerate(lines):
            if x & w == w:
                top.append(l)
            elif x & w:
                return None
        return top if len(top) == t else None

    def is_selection(self, t, lines=None):
        """True if the t largest inputs always end on t fixed lines (on `lines`, if given)."""
        got = self.selection_lines(t)
        return got is not None and (lines is None or sorted(lines) == got)

    def median_lines(self):
        """Lines that always receive the median (one line for odd n, the two middle values on
        two lines for even n, in either order), or None if the network is not a median network."""
        n = self.n
        lo, hi = ((n - 1) // 2, (n + 1) // 2) if n % 2 else (n // 2 - 1, n // 2 + 1)
        a, b = self.selection_lines(lo), self.selection_lines(hi)
        if a is None or b is None:
            return None
        return sorted(set(b) - set(a))

    def is_median(self):
        return self.median_lines() is not None

    # ---- transformations --------------------------------------------------------------
    def pruned(self, outputs):
        """Remove the comparators that cannot influence the given output lines. This is how a
        sorting network is reduced to a network that delivers only some of its outputs."""
        live = set(outputs)
        keep = []
        for a, b in reversed(self.comparators):
            if a in live or b in live:
                keep.append((a, b))
                live.add(a)
                live.add(b)
        return Network(self.n, reversed(keep))

    def simplified(self):
        """Remove the comparators that never exchange anything (checked on all zero-one
        inputs), for example repeated comparators. The outputs are unchanged for every input."""
        self._check_size()
        n = self.n
        lines = Network(n)._zero_one_outputs()
        keep = []
        for a, b in self.comparators:
            if lines[a] & ~lines[b]:
                keep.append((a, b))
                lines[a], lines[b] = lines[a] & lines[b], lines[a] | lines[b]
        return Network(n, keep)

    def deduplicated(self):
        """Remove every comparator that directly repeats the previous comparator on the same
        two lines (it can never exchange anything). Cheap, and needs no zero-one check."""
        lastc = {}
        keep = []
        for a, b in self.comparators:
            k = (min(a, b), max(a, b))
            if lastc.get(a) == k and lastc.get(b) == k:
                continue
            keep.append((a, b))
            lastc[a] = lastc[b] = k
        return Network(self.n, keep)

    def restricted(self, n):
        """Network on the first n lines obtained by dropping every comparator that touches a
        line >= n. If self is a standard sorting network, so is the result (think of the removed
        lines as carrying values larger than all others)."""
        if not self.is_standard:
            raise ValueError("restricted() needs a standard network")
        return Network(n, [(a, b) for a, b in self.comparators if a < n and b < n])

    def reversed_order(self):
        """Mirror image: line l becomes line n-1-l and every comparator is turned around, so
        that the result is again standard. Turns a (t, n)-selector into an (n-t, n)-selector."""
        m = self.n - 1
        return Network(self.n, [(m - b, m - a) for a, b in self.comparators])

    # ---- text -------------------------------------------------------------------------
    def to_string(self, fmt="colon", layered=False):
        """fmt: 'colon' -> 0:1 2:3 ...; 'list' -> [(0,1),(2,3)] (one bracket per step if
        layered); 'knuth' -> [1:2][3:4] with lines numbered from 1."""
        groups = self.layers() if layered else [self.comparators]
        if fmt == "colon":
            return "\n".join(" ".join(f"{a}:{b}" for a, b in g) for g in groups)
        if fmt == "list":
            return "\n".join("[" + ",".join(f"({a},{b})" for a, b in g) + "]" for g in groups)
        if fmt == "knuth":
            return "\n".join("".join(f"[{a + 1}:{b + 1}]" for a, b in g) for g in groups)
        raise ValueError("fmt must be 'colon', 'list' or 'knuth'")

    def __str__(self):
        return self.to_string()


def _lowest_bit(x):
    """Index of the lowest 1 bit of x > 0 (written without int.bit_length, which MicroPython,
    used by the web page, does not have)."""
    i = 0
    for s in range(24, -1, -1):
        if x & ((1 << (1 << s)) - 1) == 0:
            x >>= 1 << s
            i += 1 << s
    return i


def _scan(text):
    """All pairs 'a SEP b' of non-negative integers with SEP one of ':', ',', '-' (spaces
    allowed around it), and whether some pair is written as [a:b] (Knuth's notation).
    Written without regular expressions so that it also runs under MicroPython."""
    pairs, knuth, i, n = [], False, 0, len(text)
    digits, space = "0123456789", " \t\r\n"
    while i < n:
        if text[i] not in digits:
            i += 1
            continue
        a0 = i
        while i < n and text[i] in digits:
            i += 1
        a1 = j = i
        while j < n and text[j] in space:
            j += 1
        if j < n and text[j] in ":,-":
            sep = text[j]
            j += 1
            while j < n and text[j] in space:
                j += 1
            b0 = j
            while j < n and text[j] in digits:
                j += 1
            if j > b0:
                pairs.append((int(text[a0:a1]), int(text[b0:j])))
                before = a0 - 1
                while before >= 0 and text[before] in space:
                    before -= 1
                after = j
                while after < n and text[after] in space:
                    after += 1
                if sep == ":" and before >= 0 and text[before] == "[" and after < n and text[after] == "]":
                    knuth = True
                i = j
    return pairs, knuth


def parse(text, n=None, base=None):
    """Read a network from text. Every pair of integers separated by ':', ',' or '-' is a
    comparator, so all of these work:

        0:1 2:3 0:2 1:3 1:2
        [(0,1),(2,3)]            (one or several lines)
        [[0,1],[2,3]]
        [1:2][3:4][1:3][2:4][2:3]   (Knuth's notation, lines numbered from 1)

    base: 0 or 1, the number of the first line. If None it is 0 when some comparator uses
    line 0, and otherwise 1 for Knuth's bracket notation and 0 for the other notations.
    n: number of lines; by default the largest line used.
    """
    pairs, knuth = _scan(text)
    if not pairs:
        raise ValueError("no comparators found")
    lowest = min(min(p) for p in pairs)
    if base is None:
        base = 0 if lowest == 0 else (1 if knuth else 0)
    if base not in (0, 1) or lowest < base:
        raise ValueError("base must be 0 or 1 and not above the smallest line number")
    pairs = [(a - base, b - base) for a, b in pairs]
    lines = max(max(p) for p in pairs) + 1
    if n is None:
        n = lines
    elif n < lines:
        raise ValueError(f"the text uses {lines} lines, more than n = {n}")
    return Network(n, pairs)
