"""Knuth diagrams as SVG: horizontal lines numbered from the top, a comparator is a vertical
segment with two dots, the smaller value leaves on the upper line."""

__all__ = ["to_svg", "columns"]


def escape(text):
    """Text made safe for inclusion in SVG."""
    return str(text).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def columns(network):
    """Drawing columns: the parallel steps of the network, each split into as few columns as
    needed so that comparators drawn in one column do not overlap."""
    out = []
    for layer in network.layers():
        cols = []
        for a, b in layer:
            lo, hi = min(a, b), max(a, b)
            for c in cols:
                if all(hi < min(x, y) or lo > max(x, y) for x, y in c):
                    c.append((a, b))
                    break
            else:
                cols.append([(a, b)])
        out.append(cols)
    return out


def to_svg(network, first_line=0, line_gap=22, column_gap=16, step_gap=12, labels=None,
           title=None, color="#111", highlight=None, step_lines=False):
    """SVG text of the diagram.

    first_line: number printed for the top line (0, or 1 as in Knuth's book).
    labels: optional dict {line: text} written at the right end of the lines.
    highlight: optional set of line numbers drawn in a second colour (e.g. the output lines
    of a selection network).
    step_lines: draw a dashed vertical line between consecutive parallel steps and number
    the steps (from 1) above the diagram.
    """
    n = network.n
    cols = columns(network)
    left, top = 34, 14 + (18 if title else 0) + (14 if step_lines else 0)
    x = left + column_gap
    parts = []
    dashes = []
    y0, y1 = top - (23 if step_lines else 9), top + (n - 1) * line_gap + 9
    for number, step in enumerate(cols):
        if step_lines and number:
            xd = x - (column_gap + step_gap) / 2
            dashes.append(f'<line x1="{xd}" y1="{y0}" x2="{xd}" y2="{y1}" stroke="#888" stroke-width="1" stroke-dasharray="4 3"/>')
        if step_lines:      # step number, centred between the dashed lines around the step
            xc = x + (len(step) - 1) * column_gap / 2
            dashes.append(f'<text x="{xc}" y="{top - 12}" text-anchor="middle" font-size="10" fill="#666">{number + 1}</text>')
        for c in step:
            for a, b in c:
                ya, yb = top + a * line_gap, top + b * line_gap
                parts.append(f'<line x1="{x}" y1="{ya}" x2="{x}" y2="{yb}" stroke="{color}" stroke-width="1.6"/>')
                parts.append(f'<circle cx="{x}" cy="{ya}" r="3" fill="{color}"/><circle cx="{x}" cy="{yb}" r="3" fill="{color}"/>')
                if a > b:   # non-standard comparator: arrow head towards the larger value
                    parts.append(f'<path d="M{x - 4},{yb + 8} L{x},{yb + 2} L{x + 4},{yb + 8}" fill="none" stroke="{color}" stroke-width="1.2"/>')
            x += column_gap
        x += step_gap
    right = max(x, left + 3 * column_gap)
    label_w = max((len(str(t)) for t in (labels or {}).values()), default=0) * 7 + (10 if labels else 0)
    width, height = right + 12 + label_w, top + (n - 1) * line_gap + 14
    hl = set(highlight or ())
    wires = []
    for l in range(n):
        y = top + l * line_gap
        c = "#c0392b" if l in hl else color
        wires.append(f'<line x1="{left}" y1="{y}" x2="{right}" y2="{y}" stroke="{c}" stroke-width="1"/>')
        wires.append(f'<text x="{left - 8}" y="{y + 4}" text-anchor="end" font-size="11" fill="{color}">{l + first_line}</text>')
        if labels and l in labels:
            wires.append(f'<text x="{right + 8}" y="{y + 4}" font-size="11" fill="{c}">{escape(str(labels[l]))}</text>')
    head = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
            f'viewBox="0 0 {width} {height}" font-family="Helvetica, Arial, sans-serif">')
    ttl = f'<text x="{left}" y="14" font-size="12" fill="{color}">{escape(title)}</text>' if title else ""
    return "\n".join([head, ttl] + dashes + wires + parts + ["</svg>"]) + "\n"
