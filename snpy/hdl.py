"""HDL export of a sorting network (VHDL-2008 and SystemVerilog).

Convention (Knuth): a comparator (i, j), i < j, puts the smaller value on line i and the larger on
line j, so the outputs ascend with the index: y(0) <= y(1) <= ... <= y(n-1). Data are unsigned.

Structure of the generated code
  * one signal array per parallel step (Network.layers()), s0 = inputs ... s<depth> = outputs;
  * one compare-exchange per comparator (a "min" and a "max" assignment on the two lines); the
    lines a step does not touch are copied unchanged;
  * registered_steps: 0-based indices of steps whose result is stored in registers (clock edge
    rising). A `clk` port exists only when registers are requested; there is no reset (pure data
    path), so the latency is len(registered_steps) clock cycles. Without registers the network is
    purely combinational.

VHDL port style: the text contains a package <name>_pkg with
    type <name>_array_t is array (natural range <>) of unsigned(width-1 downto 0);
followed by the entity, whose ports are x : in <name>_array_t(0 to n-1) and y : out the same.
SystemVerilog port style: unpacked arrays, input logic [WIDTH-1:0] x [0:N-1] and output y likewise
(parameter WIDTH, default = width).

The text is deterministic. It was not run through any simulator or synthesiser by the author of
this module unless the test notes say so.
"""
import re

__all__ = ["to_vhdl", "to_systemverilog"]

_IDENT = re.compile(r"^[A-Za-z][A-Za-z0-9_]*$")


def _check(network, name, width, registered_steps):
    if not _IDENT.match(name) or name.endswith("_") or "__" in name:
        raise ValueError(f"{name!r} is not a valid VHDL/Verilog identifier")
    if int(width) < 1:
        raise ValueError("width must be at least 1")
    if not network.is_standard:
        raise ValueError("network must be standard (use .standardized())")
    layers = network.layers()
    regs = sorted(set(registered_steps or ()))
    for r in regs:
        if not 0 <= r < len(layers):
            raise ValueError(f"registered step {r} out of range (depth {len(layers)})")
    return layers, set(regs)


def _stage_lines(layer, n):
    """For one step: list of (line, kind, partner) for every line, kind in 'min', 'max', 'pass'."""
    kind = {}
    for a, b in layer:
        kind[a] = ("min", b)
        kind[b] = ("max", a)
    return [(l,) + kind.get(l, ("pass", l)) for l in range(n)]


def to_vhdl(network, name="sorting_network", width=8, registered_steps=None):
    """VHDL-2008 package + entity + architecture (one string) for the network; see module doc."""
    layers, regs = _check(network, name, width, registered_steps)
    n, depth, w = network.n, len(layers), int(width)
    arr = f"{name}_array_t"
    o = []
    o.append("library ieee;\nuse ieee.std_logic_1164.all;\nuse ieee.numeric_std.all;\n")
    o.append(f"package {name}_pkg is")
    o.append(f"  type {arr} is array (natural range <>) of unsigned({w - 1} downto 0);")
    o.append(f"end package {name}_pkg;\n")
    o.append("library ieee;\nuse ieee.std_logic_1164.all;\nuse ieee.numeric_std.all;")
    o.append(f"use work.{name}_pkg.all;\n")
    o.append(f"-- {n} inputs, {network.size} compare-exchange units, {depth} parallel steps,")
    o.append(f"-- {len(regs)} register stages. Smaller value to the lower index: y(0) <= ... <= y({n - 1}).")
    o.append(f"entity {name} is")
    o.append("  port (")
    if regs:
        o.append("    clk : in  std_logic;")
    o.append(f"    x   : in  {arr}(0 to {n - 1});")
    o.append(f"    y   : out {arr}(0 to {n - 1})")
    o.append("  );")
    o.append(f"end entity {name};\n")
    o.append(f"architecture rtl of {name} is")
    for k in range(depth + 1):
        o.append(f"  signal s{k} : {arr}(0 to {n - 1});")
    for k in sorted(regs):
        o.append(f"  signal r{k} : {arr}(0 to {n - 1});")
    o.append("begin")
    o.append("  s0 <= x;")
    for k, layer in enumerate(layers):
        src = f"s{k}"
        dst = f"r{k}" if k in regs else f"s{k + 1}"
        o.append(f"  -- step {k}" + (" (registered)" if k in regs else ""))
        for a, b in layer:
            o.append(f"  ce_{k}_{a}_{b}_min : {dst}({a}) <= {src}({a}) when {src}({a}) <= {src}({b}) else {src}({b});")
            o.append(f"  ce_{k}_{a}_{b}_max : {dst}({b}) <= {src}({b}) when {src}({a}) <= {src}({b}) else {src}({a});")
        for l, kind, _ in _stage_lines(layer, n):
            if kind == "pass":
                o.append(f"  {dst}({l}) <= {src}({l});")
        if k in regs:
            o.append(f"  reg_{k} : process (clk)")
            o.append("  begin")
            o.append("    if rising_edge(clk) then")
            o.append(f"      s{k + 1} <= r{k};")
            o.append("    end if;")
            o.append("  end process;")
    o.append(f"  y <= s{depth};")
    o.append("end architecture rtl;")
    return "\n".join(o) + "\n"


def to_systemverilog(network, name="sorting_network", width=8, registered_steps=None):
    """SystemVerilog module (one string) for the network; see module doc."""
    layers, regs = _check(network, name, width, registered_steps)
    n, depth, w = network.n, len(layers), int(width)
    o = []
    o.append(f"// {n} inputs, {network.size} compare-exchange units, {depth} parallel steps,")
    o.append(f"// {len(regs)} register stages. Smaller value to the lower index: y[0] <= ... <= y[{n - 1}].")
    o.append(f"module {name} #(parameter int WIDTH = {w}) (")
    if regs:
        o.append("  input  logic             clk,")
    o.append(f"  input  logic [WIDTH-1:0] x [0:{n - 1}],")
    o.append(f"  output logic [WIDTH-1:0] y [0:{n - 1}]")
    o.append(");")
    for k in range(depth + 1):
        o.append(f"  logic [WIDTH-1:0] s{k} [0:{n - 1}];")
    for k in sorted(regs):
        o.append(f"  logic [WIDTH-1:0] r{k} [0:{n - 1}];")
    for l in range(n):
        o.append(f"  assign s0[{l}] = x[{l}];")
    for k, layer in enumerate(layers):
        src = f"s{k}"
        dst = f"r{k}" if k in regs else f"s{k + 1}"
        o.append(f"  // step {k}" + (" (registered)" if k in regs else ""))
        for a, b in layer:
            o.append(f"  // compare-exchange {a}:{b}")
            o.append(f"  assign {dst}[{a}] = ({src}[{a}] <= {src}[{b}]) ? {src}[{a}] : {src}[{b}];")
            o.append(f"  assign {dst}[{b}] = ({src}[{a}] <= {src}[{b}]) ? {src}[{b}] : {src}[{a}];")
        for l, kind, _ in _stage_lines(layer, n):
            if kind == "pass":
                o.append(f"  assign {dst}[{l}] = {src}[{l}];")
        if k in regs:
            o.append("  always_ff @(posedge clk) begin")
            for l in range(n):
                o.append(f"    s{k + 1}[{l}] <= r{k}[{l}];")
            o.append("  end")
    for l in range(n):
        o.append(f"  assign y[{l}] = s{depth}[{l}];")
    o.append("endmodule")
    return "\n".join(o) + "\n"
