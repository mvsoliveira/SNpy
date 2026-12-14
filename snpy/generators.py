"""Constructions of sorting, merging and selection networks (Knuth's convention: the smaller
value goes to the upper line, outputs ascend from top to bottom)."""
from .network import Network

__all__ = ["odd_even_merge_sort", "odd_even_merge", "bitonic_sort", "merge_exchange",
           "odd_even_transposition", "insertion_sort", "top_k", "bottom_k", "median",
           "GENERATORS"]


def _ceil_pow2(n):
    p = 1
    while p < n:
        p *= 2
    return p


def _clean(net, p):
    """Dropping lines from a power-of-two network can leave comparators that never exchange.
    Up to 24 lines they are all removed (exact zero-one check); above that only direct
    repetitions are removed, so a few such comparators may remain."""
    if net.n == p:
        return net
    return net.simplified() if net.n <= 24 else net.deduplicated()


def _oe_merge(lo, hi, r):
    """Batcher's odd-even merge of the lines lo, lo+r, ..., up to hi (a power-of-two count),
    whose two halves are sorted."""
    step = r * 2
    if step < hi - lo:
        yield from _oe_merge(lo, hi, step)
        yield from _oe_merge(lo + r, hi, step)
        yield from ((i, i + r) for i in range(lo + r, hi - r, step))
    else:
        yield (lo, lo + r)


def _oe_sort(lo, hi):
    if hi - lo >= 1:
        mid = lo + (hi - lo) // 2
        yield from _oe_sort(lo, mid)
        yield from _oe_sort(mid + 1, hi)
        yield from _oe_merge(lo, hi, 1)


def odd_even_merge_sort(n):
    """Batcher's odd-even merge sort. For n that is not a power of two the network for the
    next power of two is built and the comparators on the unused lower lines are dropped."""
    p = _ceil_pow2(n)
    net = Network(p, _oe_sort(0, p - 1)).restricted(n)
    return _clean(net, p)


def odd_even_merge(n):
    """Batcher's odd-even merging network: merges the sorted upper half (lines 0..n/2-1) with
    the sorted lower half. n must be a power of two."""
    if n < 2 or n & (n - 1):
        raise ValueError("odd_even_merge needs a power of two")
    return Network(n, _oe_merge(0, n - 1, 1))


def bitonic_sort(n):
    """Batcher's bitonic sorter in its standard form (every comparator puts the smaller value
    on the upper line): the first step of each merge compares line i with its mirror image.
    For n that is not a power of two the comparators on the unused lower lines are dropped."""
    p = _ceil_pow2(n)

    def half_cleaner(lo, m):
        if m > 1:
            h = m // 2
            yield from ((lo + i, lo + i + h) for i in range(h))
            yield from half_cleaner(lo, h)
            yield from half_cleaner(lo + h, h)

    def sort(lo, m):
        if m > 1:
            h = m // 2
            yield from sort(lo, h)
            yield from sort(lo + h, h)
            yield from ((lo + i, lo + m - 1 - i) for i in range(h))
            yield from half_cleaner(lo, h)
            yield from half_cleaner(lo + h, h)

    net = Network(p, sort(0, p)).restricted(n)
    return _clean(net, p)


def merge_exchange(n):
    """Batcher's merge exchange (Knuth, Algorithm 5.2.2M), for any n."""
    if n < 2:
        return Network(n)
    t = 0
    while (1 << t) < n:          # t = ceil(lg n)
        t += 1
    comps = []
    p = 1 << (t - 1)
    while p > 0:
        q, r, d = 1 << (t - 1), 0, p
        while True:
            comps += [(i, i + d) for i in range(n - d) if i & p == r]
            if q == p:
                break
            d, q, r = q - p, q // 2, p
        p //= 2
    return Network(n, comps)


def odd_even_transposition(n):
    """n steps of comparators between neighbouring lines (the parallel form of bubble sort)."""
    return Network(n, [(i, i + 1) for s in range(n) for i in range(s % 2, n - 1, 2)])


def insertion_sort(n):
    """Straight insertion: n(n-1)/2 comparators."""
    return Network(n, [(j - 1, j) for i in range(1, n) for j in range(i, 0, -1)])


GENERATORS = {
    "odd-even merge sort": odd_even_merge_sort,
    "bitonic sort": bitonic_sort,
    "merge exchange": merge_exchange,
    "odd-even transposition": odd_even_transposition,
    "insertion sort": insertion_sort,
}


def top_k(sorter, k):
    """Network that delivers the k largest inputs, sorted, on the k lowest lines: the sorting
    network `sorter` without the comparators that cannot influence these lines."""
    return sorter.pruned(range(sorter.n - k, sorter.n))


def bottom_k(sorter, k):
    """The k smallest inputs, sorted, on the k uppermost lines."""
    return sorter.pruned(range(k))


def median(sorter):
    """Median network obtained from a sorting network by keeping only the comparators that
    influence the middle line (the two middle lines for an even number of inputs)."""
    n = sorter.n
    return sorter.pruned([n // 2] if n % 2 else [n // 2 - 1, n // 2])
