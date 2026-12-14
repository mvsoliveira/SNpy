#!/usr/bin/env python3
"""Assemble the website: docs/ plus a copy of the snpy package, into _site/ (or the directory
given as argument). The page loads the package files listed in files.json into Pyodide.

usage: python3 tools/build_site.py [OUTPUT_DIR]
To look at it locally:  python3 -m http.server -d _site 8000   and open http://localhost:8000
"""
import json
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "_site"
if out.exists():
    shutil.rmtree(out)
shutil.copytree(ROOT / "docs", out, ignore=shutil.ignore_patterns("__pycache__"))
(out / "snpy").mkdir()
files = ["app.py"]
for f in sorted((ROOT / "snpy").glob("*.py")):
    shutil.copy(f, out / "snpy" / f.name)
    files.append(f"snpy/{f.name}")
# A version tag made from the contents, so that browsers never mix old and new files.
import hashlib
digest = hashlib.sha256()
for f in ["index.html", "app.js", "style.css"] + files:
    digest.update((out / f).read_bytes())
version = digest.hexdigest()[:12]
(out / "files.json").write_text(json.dumps({"version": version, "files": files}, indent=1) + "\n")
index = (out / "index.html").read_text()
for name in ("app.js", "style.css"):
    assert f'"{name}"' in index, name
    index = index.replace(f'"{name}"', f'"{name}?v={version}"')
(out / "index.html").write_text(index)
(out / ".nojekyll").write_text("")
print(f"wrote {out} ({len(files)} Python files, version {version})")
