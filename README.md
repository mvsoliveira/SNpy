# SNpy

![SNpy logo](doc/logo.png?raw=true "SNpy")

SNpy is a small Python package for working with comparator networks: sorting networks, and the
selection and median networks derived from them. It can read a network from text, check it exhaustively
(zero-one principle), generate classic constructions, prune a sorter into a top-k or median network, and
draw a network as SVG. It is pure Python and has no dependencies.

A website with an in-browser tool (draw a network from a string, generate networks, links to resources)
is in preparation and will be served at <https://mvsoliveira.github.io/SNpy/>.

## Convention

Only Knuth's convention is used (The Art of Computer Programming, vol. 3, section 5.3.4): lines are
numbered from the top, starting at 0 in the code; a comparator `i:j` with `i < j` puts the smaller value
on line `i` (the upper line) and the larger on line `j`; a sorting network therefore delivers its outputs
in ascending order from top to bottom. The thesis-era scripts in `src/py/` sorted in descending order, so
do not mix their networks with this package without reversing them.

```python
>>> from snpy import Network
>>> Network(2, [(0, 1)]).apply([7, 3])
[3, 7]
```

## Install

```
pip install git+https://github.com/mvsoliveira/SNpy
```

or just copy the `snpy/` folder into your project: it has no dependencies. Python 3.8 or later.

## Quick start

Parse a network, from any of the three text formats. Every pair of integers separated by `:`, `,` or `-`
is a comparator; Knuth's bracket notation is numbered from 1, the others from 0.

```python
>>> from snpy import parse
>>> net = parse("0:1 2:3 0:2 1:3 1:2")
>>> net
Network(4, size=5, depth=3)
>>> parse("[1:2][3:4][1:3][2:4][2:3]") == net
True
>>> parse("[(0,1),(2,3)]\n[(0,2),(1,3)]\n[(1,2)]") == net
True
>>> net.layers()
[[(0, 1), (2, 3)], [(0, 2), (1, 3)], [(1, 2)]]
```

`size` is the number of comparators and `depth` the number of parallel steps.

Check that a network sorts (all `2**n` zero-one inputs at once, up to 24 lines), and get a
counterexample when it does not:

```python
>>> net.is_sorting()
True
>>> bad = parse("0:1 2:3 0:2 1:3")
>>> bad.is_sorting()
False
>>> bad.unsorted_input()
[1, 0, 1, 0]
```

Generate a network. `snpy.GENERATORS` maps names to the available sorters:

```python
>>> import snpy
>>> list(snpy.GENERATORS)
['odd-even merge sort', 'bitonic sort', 'merge exchange', 'odd-even transposition', 'insertion sort']
>>> s = snpy.odd_even_merge_sort(8)
>>> s
Network(8, size=19, depth=6)
>>> s.is_sorting()
True
```

Prune a sorter into a network that delivers only some outputs. `top_k` keeps the comparators that can
influence the k largest outputs; `median` keeps those that influence the middle line. `selection_lines(t)`
returns the lines that always receive the t largest inputs, or `None`:

```python
>>> t = snpy.top_k(s, 2)
>>> t
Network(8, size=15, depth=6)
>>> t.selection_lines(2)
[6, 7]
>>> m = snpy.median(snpy.odd_even_merge_sort(9))
>>> m
Network(9, size=22, depth=9)
>>> m.median_lines()
[4]
```

Write the text back in any of the formats (`layered=True` puts one parallel step per line):

```python
>>> print(net.to_string())
0:1 2:3 0:2 1:3 1:2
>>> print(net.to_string("list", layered=True))
[(0,1),(2,3)]
[(0,2),(1,3)]
[(1,2)]
>>> print(net.to_string("knuth", layered=True))
[1:2][3:4]
[1:3][2:4]
[2:3]
```

Draw it. `to_svg` returns the SVG text; `first_line=1` numbers the lines from 1 as in Knuth's book:

```python
>>> with open("net.svg", "w") as f:
...     _ = f.write(snpy.to_svg(net, first_line=1, title="4 inputs"))
```

HDL export (VHDL and SystemVerilog): see `snpy/hdl.py`.

### Best known networks

`snpy/known.py` holds the best sorting networks known for 2 to 32 inputs (fewest comparators,
fewest parallel steps, and the trade-offs between the two), with the credit for each:

```python
net = snpy.best_known(16)            # fewest comparators: 60 comparators, 10 steps
net = snpy.best_known(16, depth=9)   # fewest steps: 61 comparators, 9 steps
print(net.credit)
```

The networks and the credits were copied on the date in `snpy.ACCESSED` from Bert Dobbelaere's
[list of sorting networks](https://bertdobbelaere.github.io/sorting_networks.html), which is the
reference for current records and goes up to 64 inputs; the credits are the ones given there
(for up to 16 inputs the list refers to Knuth's book, which names the original discoverers).
`tools/import_best_known.py` regenerates the file from a saved copy of that page and checks
every network.

## Tests

From the repository root:

```
python3 -m unittest discover -s tests -v
```

## Legacy material

The folders `src/`, `prj/`, `sim/` and `in/` of this repository belong to the author's PhD work (EPFL
thesis no. 7689, 2020, "Low-latency high-bandwidth circuit and system design for trigger systems in
high energy physics") and are kept unchanged. The generated results of that work (`hls/`, `syn/`,
`out/`, `rpt/`, about 5 GB) were removed from the current tree to keep a clone small; the tag
`thesis-2020` points to the last commit that contains them (`git checkout thesis-2020`).

The class `SortingUtils` that the old scripts in `src/py/` import is no longer in
`src/py/SortingUtils.py`; it is in the git history (commit `7c407ba`).

## Licence

MIT, see `LICENSE`. Copyright (c) 2019-2026 Marcos Vinícius Silva Oliveira.

## How to cite

If you use SNpy, cite the repository and, for the earlier work, the thesis:

- Marcos Vinícius Silva Oliveira, SNpy, <https://github.com/mvsoliveira/SNpy>.
- Marcos Vinícius Silva Oliveira, "Low-latency high-bandwidth circuit and system design for trigger
  systems in high energy physics", PhD thesis no. 7689, EPFL, 2020.

## Selection networks

The folder [`selection-paper/`](selection-paper/) holds the material of a paper on selection and
median networks: optimal selection networks, the search programs, a certificate checker and the
logs of the runs. See its README.
