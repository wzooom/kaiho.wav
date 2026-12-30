#!/usr/bin/env python3
"""Gathers every plugin's rendered demos into out/listen, ready to publish. Run the demos first."""
import json, pathlib, shutil, sys
import numpy as np
ROOT = pathlib.Path(__file__).resolve().parent.parent; sys.path.insert(0, str(ROOT / "tools"))
from make_clips import load
out = ROOT / "out/listen"; out.mkdir(parents=True, exist_ok=True); data = []
def peaks(f, n=150):
    x = np.abs(load(f, 22050, 1)[:, 0]); return [round(float(c.max()), 2) for c in np.array_split(x, n)]
for name in sys.argv[1:] or ["Dotto", "EasyChords", "HalfSpeed"]:
    d = ROOT / "out/demos" / name; j = json.loads((d / "demos.json").read_text())
    for m in j["demos"]:
        for k in ("off", "on"):
            if k in m: shutil.copyfile(d / m[k], out / m[k]); m[k + "Peaks"] = peaks(d / m[k])
    data.append(dict(plugin=j["plugin"], demos=j["demos"]))
(out / "data.json").write_text(json.dumps(data)); shutil.copyfile(ROOT / "site/listen.html", out / "index.html"); print(len(list(out.iterdir())), "files")
