#!/usr/bin/env python3
"""Gathers every plugin's rendered demos into out/listen, ready to publish. Run the demos first.

Usage: tools/listening_page.py [Name ...]
"""

import json
import pathlib
import shutil
import sys

import numpy as np
from make_clips import load

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "out/listen"
DEFAULT_PLUGINS = [
    "Dotto",
    "EasyChords",
    "HalfSpeed",
    "BeatKeys",
    "RobotChoir",
    "VowelChops",
    "SampleKeys",
    "Slowed",
    "NoteCatcher",
]
WAVEFORM_BARS = 150


def waveform_peaks(path):
    level = np.abs(load(path, 22050, 1)[:, 0])
    return [round(float(part.max()), 2) for part in np.array_split(level, WAVEFORM_BARS)]


def gather_plugin(name):
    """Copies a plugin's clips and returns its entry for the page, with the waveforms added."""
    folder = ROOT / "out/demos" / name
    summary = json.loads((folder / "demos.json").read_text())
    for demo in summary["demos"]:
        for version in ("off", "on", "full"):
            if version in demo:
                clip = folder / demo[version]
                shutil.copyfile(clip, OUT / clip.name)
                demo[version + "Peaks"] = waveform_peaks(clip)
    return {"plugin": summary["plugin"], "demos": summary["demos"]}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    plugins = [gather_plugin(name) for name in sys.argv[1:] or DEFAULT_PLUGINS]
    (OUT / "data.json").write_text(json.dumps(plugins))
    shutil.copyfile(ROOT / "site/listen.html", OUT / "index.html")
    print(len(list(OUT.iterdir())), "files")


if __name__ == "__main__":
    main()
