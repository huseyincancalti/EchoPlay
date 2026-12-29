"""licenses/voice-cleaner.txt: what is inside echoplay_voice.dll (tools/voice) and under which terms. Run after Cargo.lock changed.
Usage: python tools/voice/licenses.py    Needs cargo."""
import json
import subprocess
from pathlib import Path

here = Path(__file__).resolve().parent
data = json.loads(subprocess.run(["cargo", "metadata", "--format-version", "1", "--locked", "--filter-platform", "x86_64-pc-windows-msvc"],
                                 cwd=here, capture_output=True, check=True).stdout)
packages = {p["id"]: p for p in data["packages"]}
nodes = {n["id"]: n for n in data["resolve"]["nodes"]}
inside, todo = set(), [data["resolve"]["root"]]
while todo:  # what is linked in: not build scripts, macros or tests
    name = todo.pop()
    if name in inside or any("proc-macro" in t["kind"] for t in packages[name]["targets"]):
        continue
    inside.add(name)
    todo += [d["pkg"] for d in nodes[name]["deps"] if any(k["kind"] is None for k in d["dep_kinds"])]
texts, lines = {}, []
for p in sorted((packages[i] for i in inside if i != data["resolve"]["root"]), key=lambda p: p["name"]):
    lines.append(f"{p['name']} {p['version']}: {p['license'] or 'see its files'}  {p['repository'] or ''}".rstrip())
    folder = Path(p["manifest_path"]).parent
    found = [f for d in (folder, folder.parent) for f in sorted(d.glob("*")) if f.is_file() and f.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE"))][:6]
    if not found:
        print("no license file:", p["name"], p["license"])
    for f in found:
        texts.setdefault("\n".join(l.rstrip() for l in f.read_text("utf-8", "replace").strip().splitlines()), []).append(p["name"])
out = ["echoplay_voice.dll: DeepFilterNet 3 with its model, and the Rust libraries it is built with.", "", *lines]
for text, names in texts.items():
    out += ["", "=" * 100, "For: " + ", ".join(sorted(set(names))), "", text]
(here.parent.parent / "licenses/voice-cleaner.txt").write_text("\n".join(out) + "\n", "utf-8", newline="\n")
print(len(lines), "libraries,", len(texts), "texts")
print(sorted({l.split(": ", 1)[1].split("  ")[0] for l in lines}))
