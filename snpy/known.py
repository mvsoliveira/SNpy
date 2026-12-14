"""Fixed sorting networks ported from the old SortingUtils.generate_net_pairs.

Knuth's convention: the smaller value goes to the upper line (lower index), outputs ascend from
top to bottom. The old code sorted in descending order; the comparator lists sort ascending
with "min to the lower index" unchanged, and every network here is checked with is_sorting() in
the tests. Each function returns a new Network. KNOWN maps names to these functions.

The old code gives no citation beyond the method names (and, for alhajbaddar22, a comment that
the list comes from the CE-list in Al-Haj Baddar's thesis, flipped upside-down); the sizes below
are those of the lists as ported and were not compared with any published record.
"""
from .network import Network

__all__ = ["shapiro12", "vanvoorhis16", "alhajbaddar18", "alhajbaddar22", "KNOWN"]

_SHAPIRO12 = [
    (0,1), (2,3), (4,5), (6,7), (8,9), (10,11), (0,2), (1,3), (4,6), (5,7), (8,10), (9,11), (0,4),
    (1,5), (2,6), (7,11), (9,10), (1,2), (3,7), (4,8), (5,9), (6,10), (0,4), (1,5), (2,6), (3,8),
    (7,11), (9,10), (1,4), (2,3), (5,6), (7,10), (8,9), (2,4), (3,5), (6,8), (7,9), (3,4), (5,6),
    (7,8)]


def shapiro12():
    """12 inputs, 40 comparators, depth 8 (old method 'shapiro12', no citation in the old code)."""
    return Network(12, _SHAPIRO12)


_VANVOORHIS16 = [
    (0,1), (2,3), (4,5), (6,7), (8,9), (10,11), (12,13), (14,15), (0,2), (1,3), (4,6), (5,7),
    (8,10), (9,11), (12,14), (13,15), (0,4), (1,5), (2,6), (3,7), (8,12), (9,13), (10,14), (11,15),
    (0,8), (1,9), (2,10), (3,11), (4,12), (5,13), (6,14), (7,15), (1,2), (3,12), (13,14), (7,11),
    (4,8), (5,10), (6,9), (1,4), (2,8), (3,10), (5,9), (6,12), (7,13), (11,14), (2,4), (3,5), (6,8),
    (7,9), (10,12), (11,13), (3,6), (5,8), (7,10), (9,12), (3,4), (5,6), (7,8), (9,10), (11,12)]


def vanvoorhis16():
    """16 inputs, 61 comparators, depth 9 (old method 'vanvoorhis16', no citation in the old code)."""
    return Network(16, _VANVOORHIS16)


_ALHAJBADDAR18 = [
    (0,1), (2,3), (4,5), (6,7), (8,9), (10,11), (12,13), (14,15), (16,17), (0,2), (1,3), (4,6),
    (5,7), (8,10), (9,11), (12,17), (13,14), (15,16), (0,4), (1,5), (2,6), (3,7), (9,10), (8,12),
    (11,16), (13,15), (14,17), (7,16), (6,17), (3,5), (10,14), (11,12), (9,15), (2,4), (1,13),
    (0,8), (16,17), (7,14), (5,12), (3,15), (6,13), (4,10), (2,11), (8,9), (0,1), (1,8), (14,16),
    (6,9), (7,13), (5,11), (3,10), (4,15), (4,8), (14,15), (5,9), (7,11), (1,2), (12,16), (3,6),
    (10,13), (5,8), (11,14), (2,3), (12,13), (6,7), (9,10), (7,9), (3,5), (12,14), (2,4), (13,15),
    (6,8), (10,11), (13,14), (11,12), (9,10), (7,8), (5,6), (3,4), (12,13), (10,11), (8,9), (6,7),
    (4,5)]


def alhajbaddar18():
    """18 inputs, 84 comparators, depth 11 (old method 'alhajbaddar18', no citation in the old code)."""
    return Network(18, _ALHAJBADDAR18)


_ALHAJBADDAR22 = [
    (20,21), (18,19), (16,17), (14,15), (12,13), (10,11), (8,9), (6,7), (4,5), (2,3), (0,1),
    (17,19), (18,20), (16,21), (13,15), (12,14), (9,11), (8,10), (5,7), (4,6), (1,3), (0,2),
    (11,15), (10,14), (9,13), (8,12), (3,7), (2,6), (1,5), (0,4), (16,18), (17,20), (19,21), (4,12),
    (6,14), (2,10), (5,13), (9,18), (11,21), (3,20), (1,16), (0,8), (7,15), (17,19), (14,21), (1,4),
    (6,18), (3,12), (10,19), (5,17), (11,16), (13,20), (2,9), (7,8), (0,1), (15,21), (13,18), (3,9),
    (8,19), (5,7), (12,16), (6,11), (14,17), (4,10), (1,5), (2,3), (4,6), (7,9), (10,11), (12,14),
    (8,13), (16,17), (18,20), (15,19), (1,2), (4,5), (3,6), (7,10), (8,12), (9,11), (13,14),
    (16,18), (15,17), (19,20), (2,3), (5,7), (6,8), (9,10), (12,13), (11,16), (14,15), (18,19),
    (2,4), (3,5), (6,7), (8,9), (10,12), (11,13), (14,16), (15,18), (17,19), (3,4), (5,6), (7,8),
    (9,10), (11,12), (13,14), (15,16), (17,18), (4,5), (6,7), (8,9), (10,11), (12,13), (14,15),
    (16,17)]


def alhajbaddar22():
    """22 inputs, 116 comparators, depth 12 (old method 'alhajbaddar22', from the CE-list in Al-Haj Baddar's thesis per the old comment, lines flipped top to bottom)."""
    return Network(22, _ALHAJBADDAR22)


KNOWN = {"shapiro12": shapiro12, "vanvoorhis16": vanvoorhis16, "alhajbaddar18": alhajbaddar18,
         "alhajbaddar22": alhajbaddar22}
