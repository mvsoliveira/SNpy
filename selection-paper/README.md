# Selection and median networks: programs, networks and results

Material for the paper *A three-comparator step for selection networks and the optimality of
the median networks on 10, 11 and 12 inputs* (M. V. Silva Oliveira, 2026).

Convention, as in the rest of SNpy and in Knuth's book: lines are numbered from 0 at the top and
a comparator `i:j` with `i < j` puts the smaller value on line `i`.

## Contents

| folder | what it holds |
|---|---|
| `networks/one-sided/` | selection networks. `topT_of_N_L<size>D<depth>.txt` moves the `T` largest of `N` inputs to the last `T` lines. Turned upside down, the same network selects the `N-T` largest, so it is also a network for the paper's `U_{N-T}(N)`. |
| `networks/two-sided/` | `gN_T1_T2_L<size>.txt` selects the `T1` largest and the `T2` largest at once (the paper's `g(N;T1,T2)`); one network of least size for every case up to 9 lines, and the networks for `g(10;3,6) = 23` and `g(11;4,5) = 25`. |
| `lean/` | formal proof of the three-comparator lemma in Lean 4 (see below). |
| `programs/` | the search programs, the certificate checker and the zero-one checker (C++17, OpenMP). |
| `checkers/` | two further certificate checkers, written by language models from `specification.txt` alone, and that specification. |
| `test-certificates/` | three small certificates and one damaged certificate, for `make test`. |
| `results/` | `g_table_n_le_9.tsv` (all values of `g(n;t1,t2)` up to 9 lines) and the logs of the runs. |

`python3 check_networks.py` checks all networks on all zero-one inputs with SNpy. Any of them
can also be pasted into the [SNpy web page](https://mvsoliveira.github.io/SNpy/), which draws
and checks it.

## Formal proof of the lemma

`lean/ThreeComparator/Basic.lean` contains the three-comparator lemma in its general two-sided
form, checked by Lean 4 with Mathlib (theorem `three_comparator_general`): a network, given as a list of
comparators of either orientation, that maps all 0-1 inputs with `t1` ones to one vector and all
inputs with `t2` ones to one vector, where `1 <= t1 <= n - 4` and `4 <= t2 <= n - 1` (no order
between `t1` and `t2` is assumed), has an input that meets at
least three comparators when it is the smallest of all inputs, or when it is the largest. The
theorems `eval_single_zero` and `eval_single_one` show that the tokens used to count comparators
are where the single smallest and the single largest input are.

To check it, install Lean (https://lean-lang.org/install/) and run, inside `lean/`:

```
lake exe cache get     # downloads the compiled Mathlib
lake build             # checks the proof
lake env lean Check.lean   # prints the axioms used and evaluates the definitions on a real selector
```

The proof uses only the three standard axioms of Lean (`propext`, `Classical.choice`,
`Quot.sound`). Not formalised: the zero-one principle, the deletion lemma, the step for the
least sizes, and the computer searches.

## Building

```
make          # builds bin/certcheck, bin/selgpath2c, ... from programs/
make test     # replays the test certificates; the damaged one must be refused
```

## Programs

| program | arguments | what it does |
|---|---|---|
| `verify` | `--task sort` / `select:K` / `median`, `--n N`, network file | exact check on zero-one inputs. `select:K` means that the `K` smallest values end on lines `0..K-1`. |
| `selbfs` | `N T [BOUND] [THREADS]` | program (a) of the paper: plain breadth-first search for `U_T(N)` |
| `selbfs2` | `N T1 T2 [BOUND] [THREADS]` | the same for `g(N;T1,T2)` (the output line is labelled `U_T1(N)`; the value is `g`) |
| `selgp` | | program (b): generate-and-prune, no path limits |
| `selpath` | `N T BOUND DMIN DMAX` | program (c): path limits, images merged as in (a); up to 15 lines |
| `selgpath` | `N T BOUND DMIN DMAX [THREADS] [NODE_LIMIT]` | program (c) with pruning as in (b); prints `FOUND` or `NONE` |
| `selgpath2` | `N T1 T2 BOUND DMIN DMAX [THREADS] [NODE_LIMIT]` | the same for two-sided selectors; prints the network when one is found |
| `selgpath2c` | `N T1 T2 BOUND DMIN DMAX THREADS CERT_DIR` | the same, writing a certificate |
| `certcheck` | `N T1 T2 BOUND DMIN DMAX CERT_DIR [THREADS]` | replays a certificate without any search; prints `VERIFIED:` or `FAILED:` |
| `selpathk`, `selbeam`, `selins` | | variants used to find networks (side conditions, beam search, inserting a line) |

`DMIN` and `DMAX` are the largest numbers of comparators allowed on the path of the smallest
and of the largest value; `9` means no limit. The format of a certificate is described in the
header of `programs/certcheck.cpp` and in `checkers/specification.txt`.

## The three certified lower bounds

The certificates take 6 GB together and are not stored here. Each is regenerated and checked by
two commands:

| statement | search | check |
|---|---|---|
| `U_4(13) > 28` | `bin/selgpath2c 13 4 4 28 2 9 28 cert13` | `bin/certcheck 13 4 4 28 2 9 cert13` |
| `U_4(14) > 31` | `bin/selgpath2c 14 4 4 31 2 9 28 cert14` | `bin/certcheck 14 4 4 31 2 9 cert14` |
| `g(11;4,6) > 25` | `bin/selgpath2c 11 4 6 25 3 3 30 cert11` | `bin/certcheck 11 4 6 25 3 3 cert11` |

## Run times and machine

The runs below were made on a desktop computer with one AMD Ryzen 9 9950X3D2 processor (16 cores,
32 threads) and 91 GB of memory, under Linux, with the programs built by `make` (g++, `-O3
-march=native`, OpenMP). Times are wall-clock times of the search, taken from the last line of the log.

| log in `results/logs/` | command | threads | time | result |
|---|---|---|---|---|
| `U4_13_cert.search.log` | `selgpath2c 13 4 4 28 2 9` | 28 | 98.5 s | none exists; certificate 0.3 GB |
| `U4_14_cert.search.log` | `selgpath2c 14 4 4 31 2 9` | 28 | 4351 s (73 min) | none exists; certificate 2.3 GB |
| `G_11_4_6_25.search.log` | `selgpath2c 11 4 6 25 3 3` | 30 | 5277 s (88 min) | none exists; certificate 3.4 GB |
| `G_11_4_6_25.log` | `selgpath2 11 4 6 25 3 3` | 10 | 18530 s (5.1 h) | none exists |
| `G_11_5_7_25.log` | `selgpath2 11 5 7 25 3 3` (mirrored problem) | 10 | 25350 s (7.0 h) | none exists |
| `U4_14_mirror.log` | `selgpath 14 10 31 9 2` (mirrored problem) | 22 | 9352 s (2.6 h) | none exists |
| `U5_12_path.log` | `selpath 12 5 25 2 2` | 24 | 296 s | none exists |
| `U5_11_gp.log` | `selgp 11 5` | 32 | 1414 s | `U_5(11) = 23` |
| `U5_10.log` | `selbfs 10 5` | 24 | 14.5 s | `U_5(10) = 20` |
| `G_10_3_6_23.log` | `selgpath2 10 3 6 23 9 9` | 20 | 1047 s | network with 23 comparators |
| `G_11_4_5_25_net.log` | `selgpath2 11 4 5 25 3 3` | 20 | 318 s | network with 25 comparators |

The `.check.log` files are the outputs of `certcheck` on the three certificates; the time of
the checks was not recorded. The plain searches on 10 lines (`selbfs2 10 4 6`, `selbfs2 10 3 5`)
and a second run for `U_4(13)` need up to 60 GB of memory and were made on a server with 48
threads and 1.5 TB of memory; `selbfs2 10 3 5` took about 20 minutes there. Their logs are not
included.
