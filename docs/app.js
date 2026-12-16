// Loads MicroPython (WebAssembly, about 200 kB), copies the snpy package and app.py into it,
// and connects the page to it. MicroPython is used instead of a full CPython build because it
// loads in a fraction of a second; the package avoids the few features MicroPython lacks.
import { loadMicroPython } from "https://cdn.jsdelivr.net/npm/@micropython/micropython-webassembly-pyscript@1.27.0/micropython.mjs";
const $ = id => document.getElementById(id);
let py = null, last = null;

async function start() {
  try {
    const [mp, site] = await Promise.all([
      loadMicroPython({ heapsize: 128 * 1024 * 1024 }),
      fetch("files.json", { cache: "no-cache" }).then(r => r.json()),   // written by tools/build_site.py
    ]);
    const files = site.files;
    const texts = await Promise.all(files.map(f => fetch(f + "?v=" + site.version).then(r => { if (!r.ok) throw new Error("cannot load " + f); return r.text(); })));
    mp.FS.mkdir("/site"); mp.FS.mkdir("/site/snpy");
    files.forEach((f, i) => mp.FS.writeFile("/site/" + f, texts[i]));
    mp.runPython("import sys; sys.path.insert(0, '/site'); import app");
    py = mp;
    fillMethods(call("methods", null));
    $("status").hidden = true;
    for (const id of ["go", "gen", "makehdl"]) $(id).disabled = false;
    readHash();
    window.snpyReady = true;
  } catch (e) {
    $("status").textContent = "The Python package could not be loaded: " + e.message;
    $("status").className = "error";
    window.snpyReady = "failed";
  }
}

// Every function of app.py takes and returns JSON text.
function call(fn, request) {
  py.globals.set("_request", JSON.stringify(request));
  py.runPython(request === null ? `_result = app.${fn}()` : `_result = app.${fn}(_request)`);
  return JSON.parse(py.globals.get("_result"));
}
function show(el, text) { el.textContent = text || ""; el.hidden = !text; }
function numberOrNull(id) { const v = $(id).value.trim(); return v === "" ? null : Number(v); }
function baseValue() { return $("base").value === "" ? null : Number($("base").value); }

function request() {
  return { text: $("net").value, n: numberOrNull("n"), base: baseValue(), check: $("check").value,
           t: numberOrNull("t"), step_lines: $("steps").checked, first_line: baseValue() === 1 || (baseValue() === null && /\[\s*\d+\s*:\s*\d+\s*\]/.test($("net").value) && !/(^|\D)0\s*:/.test($("net").value)) ? 1 : 0 };
}

function draw() {
  if (!py) return;
  if ($("net").value.trim() === "") { show($("error"), "Type or paste a list of comparators first."); $("result").hidden = true; return; }
  const r = call("analyse", request());
  if (r.error) { show($("error"), r.error); $("result").hidden = true; return; }
  show($("error"), "");
  last = r;
  $("facts").textContent = `${r.n} lines, ${r.size} comparators, ${r.depth} parallel steps.`;
  $("verdict").textContent = r.verdict || "";
  $("verdict").className = r.ok === true ? "good" : r.ok === false ? "bad" : "";
  $("notes").replaceChildren(...r.notes.map(t => Object.assign(document.createElement("li"), { textContent: t })));
  $("diagram").innerHTML = r.svg || "";        // SVG text produced by snpy.to_svg (labels are escaped there)
  $("savesvg").hidden = !r.svg;
  $("text").textContent = r.text[$("fmt").value];
  $("result").hidden = false;
  $("hdlcode").hidden = true; $("copyhdl").hidden = true;
}

function generate() {
  const r = call("generate", { method: $("method").value, n: numberOrNull("gn"), reduce: $("reduce").value, k: numberOrNull("k") });
  if (r.error) { show($("generror"), r.error); return; }
  show($("generror"), "");
  $("net").value = r.text; $("n").value = r.n; $("base").value = "0";
  $("check").value = r.check; $("t").value = r.t || 1; toggles();
  draw();
  $("credit").hidden = !r.credit;
  if (r.credit) {
    $("credit").textContent = r.credit + " Taken from ";
    $("credit").append(Object.assign(document.createElement("a"), { href: r.source, textContent: "Bert Dobbelaere's list of sorting networks" }), ` (accessed ${r.accessed}).`);
  }
  $("draw").scrollIntoView({ behavior: "smooth" });
}

function makeHdl() {
  const r = call("hdl", { text: $("net").value, n: numberOrNull("n"), base: baseValue(), language: $("lang").value,
                          width: numberOrNull("width"), name: $("hdlname").value });
  if (r.error) { show($("hdlerror"), r.error); $("hdlcode").hidden = true; $("copyhdl").hidden = true; return; }
  show($("hdlerror"), "");
  $("hdlcode").textContent = r.code; $("hdlcode").hidden = false; $("copyhdl").hidden = false;
}

function fillMethods(methods) {            // methods: list of [name, {kind, n}] in display order
  const groups = { generator: "Constructions (any number of inputs)", known: "Best known networks (from B. Dobbelaere's list)" };
  for (const kind of Object.keys(groups)) {
    const items = methods.filter(([, info]) => info.kind === kind);
    if (!items.length) continue;
    const g = Object.assign(document.createElement("optgroup"), { label: groups[kind] });
    for (const [name, info] of items) {
      const o = Object.assign(document.createElement("option"), { value: name, textContent: name });
      o.dataset.kind = kind;
      g.append(o);
    }
    $("method").append(g);
  }
  toggles();
}

function toggles() {
  $("tbox").hidden = $("check").value !== "selection";
  $("kbox").hidden = !["top", "bottom"].includes($("reduce").value);
  const sel = $("method").selectedOptions[0];
  $("gnbox").hidden = !!sel && sel.dataset.kind === "known";
}

function download(name, text, type) {
  const a = Object.assign(document.createElement("a"), { href: URL.createObjectURL(new Blob([text], { type })), download: name });
  a.click(); URL.revokeObjectURL(a.href);
}
async function copy(text, button) {
  try { await navigator.clipboard.writeText(text); const old = button.textContent; button.textContent = "Copied"; setTimeout(() => button.textContent = old, 1200); }
  catch (e) { window.prompt("Copy:", text); }
}
function hashFor() {
  const p = new URLSearchParams({ net: last ? last.flat : $("net").value, check: $("check").value });
  if ($("check").value === "selection") p.set("t", $("t").value);
  if (last) p.set("n", last.n);
  if ($("steps").checked) p.set("steps", "1");
  return "#" + p.toString();
}
function readHash() {
  const h = location.hash.slice(1);
  if (!h.includes("net=")) return;
  const p = new URLSearchParams(h);
  $("net").value = p.get("net") || ""; $("base").value = "0";
  if (p.get("n")) $("n").value = p.get("n");
  if (p.get("check")) $("check").value = p.get("check");
  $("steps").checked = p.get("steps") === "1";
  if (p.get("t")) $("t").value = p.get("t");
  toggles(); draw();
}

$("go").addEventListener("click", draw);
$("gen").addEventListener("click", generate);
$("steps").addEventListener("change", () => { if (!$("result").hidden) draw(); });
$("net").addEventListener("input", () => { $("credit").hidden = true; });
$("makehdl").addEventListener("click", makeHdl);
$("check").addEventListener("change", toggles);
$("reduce").addEventListener("change", toggles);
$("method").addEventListener("change", toggles);
$("fmt").addEventListener("change", () => { if (last) $("text").textContent = last.text[$("fmt").value]; });
$("example").addEventListener("click", () => {
  $("net").value = "0:1 2:3 4:5 6:7\n0:2 1:3 4:6 5:7\n1:2 5:6 0:4 3:7\n1:5 2:6\n1:4 3:6\n2:4 3:5\n3:4";
  $("n").value = ""; $("base").value = ""; $("check").value = "sorting"; toggles(); draw();
});
$("savesvg").addEventListener("click", () => last && last.svg && download(`network_n${last.n}_c${last.size}.svg`, last.svg, "image/svg+xml"));
$("copytext").addEventListener("click", e => copy($("text").textContent, e.target));
$("copyhdl").addEventListener("click", e => copy($("hdlcode").textContent, e.target));
$("link").addEventListener("click", e => { history.replaceState(null, "", hashFor()); copy(location.href, e.target); });
function showTheme() {
  const dark = document.documentElement.dataset.theme === "dark";
  $("theme").textContent = dark ? "Light" : "Dark";             // the button names the theme it switches to
  $("theme").setAttribute("aria-pressed", String(dark));
  $("theme").setAttribute("aria-label", dark ? "Switch to light theme" : "Switch to dark theme");
}
$("theme").addEventListener("click", () => {
  const dark = document.documentElement.dataset.theme !== "dark";
  if (dark) document.documentElement.dataset.theme = "dark"; else delete document.documentElement.dataset.theme;
  try { localStorage.setItem("snpy-theme", dark ? "dark" : "light"); } catch (e) {}
  showTheme();
});
showTheme();
window.addEventListener("hashchange", () => py && readHash());
window.hashFor = hashFor;        // used by the browser tests
start();
