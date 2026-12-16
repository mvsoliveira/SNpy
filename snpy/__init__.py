"""SNpy: generating, checking and drawing sorting, selection and median networks.

Knuth's convention is used throughout: lines are numbered from the top, a comparator i:j with
i < j puts the smaller value on line i (the upper line), and a sorting network delivers its
outputs in ascending order from top to bottom.
"""
from .network import Network, parse
from .generators import (odd_even_merge_sort, odd_even_merge, bitonic_sort, merge_exchange,
                         odd_even_transposition, insertion_sort, top_k, bottom_k, median, GENERATORS)
from .draw import to_svg
from .known import KNOWN, BEST, REFERENCES, SOURCE, ACCESSED, best_known
from .hdl import to_vhdl, to_systemverilog

__version__ = "2.0.0.dev0"
__all__ = ["Network", "parse", "to_svg", "odd_even_merge_sort", "odd_even_merge", "bitonic_sort",
           "merge_exchange", "odd_even_transposition", "insertion_sort", "top_k", "bottom_k",
           "median", "GENERATORS", "KNOWN", "BEST", "REFERENCES", "SOURCE", "ACCESSED", "best_known", "to_vhdl", "to_systemverilog"]
