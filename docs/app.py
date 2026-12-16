"""Glue between the web page and the snpy package. Runs in the browser (MicroPython) and is also
importable in ordinary Python, which is how it is tested. Every function takes and returns
JSON text."""
import json

import snpy

CHECK_LIMIT = 22          # zero-one checks on all 2**n inputs are done up to this many lines
DRAW_LIMIT = 4000         # comparators


def _methods():
    """List of (name, info), in display order (a list: MicroPython dicts do not keep order)."""
    m = [(name, {"kind": "generator"}) for name in _GENERATOR_ORDER if name in snpy.GENERATORS]
    m += [("%d inputs: %d comparator%s, %d step%s" % (n, s, "" if s == 1 else "s", d, "" if d == 1 else "s"), {"kind": "known", "n": n, "size": s, "depth": d})
          for n, s, d, credit, text in snpy.BEST]
    return m


_GENERATOR_ORDER = ["odd-even merge sort", "bitonic sort", "merge exchange", "odd-even transposition", "insertion sort"]


def methods():
    return json.dumps(_methods())


def _describe(net, check, t, first_line, step_lines=False):
    out = {"n": net.n, "size": net.size, "depth": net.depth, "standard": net.is_standard, "notes": []}
    shown = net
    if not net.is_standard:
        shown = net.standardized()
        out["notes"].append("The text contains comparators i:j with i > j. They were turned around and the "
                            "lines renumbered after them (Knuth, exercise 5.3.4-16); the diagram and the "
                            "texts below show this standard form.")
    labels, highlight, verdict, ok = {}, set(), None, None
    if check != "none":
        if net.n > CHECK_LIMIT:
            verdict = f"Not checked: the check runs on all 2^n zero-one inputs and is limited to {CHECK_LIMIT} lines here."
        elif check == "sorting":
            bad = shown.unsorted_input()
            ok = bad is None
            verdict = ("Sorting network: every input is sorted (zero-one principle)." if ok else
                       "Not a sorting network. An input that is not sorted (top to bottom): " + " ".join(map(str, bad)))
        elif check == "selection":
            if not 1 <= t < net.n:
                raise ValueError("the number of largest values to select must be between 1 and n-1")
            lines = shown.selection_lines(t)
            ok = lines is not None
            if ok:
                highlight = set(lines)
                labels = {l: "top" for l in lines}
                verdict = (f"Selection network: the {t} largest values always end on the lines "
                           + ", ".join(str(l + first_line) for l in lines) + ".")
            else:
                verdict = f"Not a selection network for the {t} largest values: they do not always end on the same lines."
        elif check == "median":
            lines = shown.median_lines()
            ok = lines is not None
            if ok:
                highlight = set(lines)
                labels = {l: "median" for l in lines}
                what = "the median always ends on line" if len(lines) == 1 else "the two middle values always end on the lines"
                verdict = "Median network: " + what + " " + " and ".join(str(l + first_line) for l in lines) + "."
            else:
                verdict = "Not a median network."
    out.update(verdict=verdict, ok=ok)
    if shown.size <= DRAW_LIMIT:
        out["svg"] = snpy.to_svg(shown, first_line=first_line, labels=labels, highlight=highlight, step_lines=step_lines)
    else:
        out["notes"].append(f"Too large to draw here (more than {DRAW_LIMIT} comparators).")
    out["text"] = {"colon": shown.to_string("colon", layered=True),
                   "list": shown.to_string("list", layered=True),
                   "knuth": shown.to_string("knuth", layered=True)}
    out["flat"] = shown.to_string("colon")
    return out


def analyse(request):
    """request: {"text", "n" (int or null), "base" (0, 1 or null), "check", "t", "first_line", "step_lines"}"""
    try:
        r = json.loads(request)
        net = snpy.parse(r["text"], n=r.get("n") or None, base=r.get("base"))
        return json.dumps(_describe(net, r.get("check", "sorting"), int(r.get("t") or 0), int(r.get("first_line") or 0), bool(r.get("step_lines"))))
    except Exception as e:                                     # shown to the user as the error text
        return json.dumps({"error": str(e)})


def generate(request):
    """request: {"method", "n", "reduce": "none"|"top"|"bottom"|"median", "k"} -> {"text", "n", "check", "t", "credit", "source"}"""
    try:
        r = json.loads(request)
        method, n = r["method"], int(r.get("n") or 0)
        info = dict(_methods()).get(method)
        if info is None:
            raise ValueError("unknown method")
        credit = ""
        if info["kind"] == "known":
            net = snpy.best_known(info["n"], info["size"], info["depth"])
            credit = _credit(net.credit)
        else:
            if not 2 <= n <= 256:
                raise ValueError("the number of inputs must be between 2 and 256")
            net = snpy.GENERATORS[method](n)
        reduce, k = r.get("reduce", "none"), int(r.get("k") or 0)
        check, t = "sorting", 0
        if reduce in ("top", "bottom"):
            if not 1 <= k < net.n:
                raise ValueError("k must be between 1 and n-1")
            net = snpy.top_k(net, k) if reduce == "top" else snpy.bottom_k(net, k)
            check, t = "selection", (k if reduce == "top" else net.n - k)
        elif reduce == "median":
            net = snpy.median(net)
            check = "median"
        if credit:
            credit = ("Credit: " if reduce == "none" else "Derived from a sorting network. Credit for that network: ") + credit
        return json.dumps({"text": net.to_string("colon", layered=True), "n": net.n, "check": check, "t": t,
                           "credit": credit, "source": snpy.SOURCE if credit else "",
                           "accessed": snpy.ACCESSED if credit else ""})
    except Exception as e:
        return json.dumps({"error": str(e)})


def _credit(credit):
    """The credit of a fixed network with the cited references written out."""
    out = credit + "."
    for key in sorted(snpy.REFERENCES):
        if "[" + key + "]" in credit:
            out += " [" + key + "] " + snpy.REFERENCES[key]
    return out


def hdl(request):
    """request: {"text", "n", "base", "language": "vhdl"|"systemverilog", "width", "name"} -> {"code"}"""
    try:
        r = json.loads(request)
        net = snpy.parse(r["text"], n=r.get("n") or None, base=r.get("base")).standardized()
        f = snpy.to_vhdl if r.get("language") == "vhdl" else snpy.to_systemverilog
        return json.dumps({"code": f(net, name=r.get("name") or "sorting_network", width=int(r.get("width") or 8))})
    except Exception as e:
        return json.dumps({"error": str(e)})
