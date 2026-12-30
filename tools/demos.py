#!/usr/bin/env python3
"""Renders a plugin's demos: each clip with the effect off, then on, at matched loudness.

Usage: tools/demos.py <Name> [output folder]. Reads plugins/<Name>/demos.json. Needs numpy and ffmpeg.
A demo is {"clip": id, "preset": preset name, "layer": "kick" (optional)} for effects,
or {"riff": chords|onefinger|bass|arp|lead|scale, "preset": preset name, "bpm": number} for instruments.
An instrument can bring its own tune: "riff" is then a new short name, with "title": "what you hear" and
"notes": [[beat, length in beats, note number, velocity 0 to 1], ...] over 16 beats.
A layer is a kick added after the plugin, in both versions, as you would hear it in a song.
"""
import json, pathlib, re, subprocess, sys, tempfile
import numpy as np
ROOT = pathlib.Path(__file__).resolve().parent.parent; sys.path.insert(0, str(ROOT / "tools"))
from make_clips import drums, load, SR

def short_peak(x):
    n = SR // 5; p = np.convolve((x ** 2).mean(1), np.ones(n) / n, "valid"); return float(np.sqrt(p.max()))

def main():
    name = sys.argv[1]; folder = ROOT / "plugins" / name; out = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else ROOT / "out" / "demos" / name)
    out.mkdir(parents=True, exist_ok=True); tmp = pathlib.Path(tempfile.mkdtemp()); exe = tmp / "render"
    subprocess.run(["c++", "-std=c++17", "-O2", f"-I{ROOT}/core", f"-I{ROOT}/tools", f"-I{folder}", str(ROOT / "tools/render.cpp"), "-o", str(exe)], check=True)
    info = json.loads(subprocess.run([exe, "info"], capture_output=True, check=True).stdout); meta = json.loads((folder / "plugin.json").read_text())
    presets = [p["name"] for p in info["presets"]]; clips = {c["id"]: c for c in json.loads((ROOT / "clips/clips.json").read_text())}; credit = json.loads((ROOT / "artists.json").read_text()).get(name, {}); made = []; bad = 0
    def write(x, file):
        nonlocal bad
        peak, loud = 20 * np.log10(np.abs(x).max()), 20 * np.log10(short_peak(x))
        # Nothing reaches a person's ears unless it passes this.
        if not np.isfinite(x).all() or peak > -0.9 or loud > -8: print("  TOO LOUD", file, f"{peak:.1f} dB peak, {loud:.1f} dB loudest fifth of a second"); bad += 1; return
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "f64le", "-ar", str(SR), "-ac", "2", "-i", "-", "-b:a", "192k", str(out / file)], input=x.astype("<f8").tobytes(), check=True)
        print(f"  {file}  {peak:.1f} dB peak, {loud:.1f} dB loudest")
    for d in json.loads((folder / "demos.json").read_text()):
        i = presets.index(d["preset"]); wet = tmp / "wet.f32"
        if info["instrument"]:
            c = dict(title={"onefinger": "Four single notes", "scale": "C major scale"}.get(d["riff"], d.get("title", d["riff"].capitalize())), bpm=d.get("bpm", 120), beats=16, credit="", licence="", url=""); id = d["riff"]; dry = None
            subprocess.run([exe, str(i), str(c["bpm"]), wet, "notes:" + ";".join(",".join(map(str, n)) for n in d["notes"]) if "notes" in d else "riff:" + d["riff"], "16"], check=True)
        else:
            c = clips[d["clip"]]; id = c["id"]; dry = load(ROOT / "clips" / f"{id}.flac"); src = tmp / "in.f32"; (dry * 0.6).astype("<f4").tofile(src); dry = dry * 0.6
            subprocess.run([exe, str(i), str(c["bpm"]), wet, src], check=True)
        x = np.fromfile(wet, "<f4").reshape(-1, 2).astype(float)
        if d.get("layer") == "kick":
            k = drums(c["beats"], c["bpm"], kick_only=True); k = k[:len(x)] * 0.55 / np.abs(k).max(); x = x[:len(k)] + k; dry = None if dry is None else dry[:len(k)] + k
        if dry is not None and not d.get("layer"):   # same average level, so that switching on is never a jump in volume
            x = x * np.sqrt((dry ** 2).mean() / (x ** 2).mean())
        both = [v for v in (dry, x) if v is not None]
        g = min(0.8 / max(np.abs(v).max() for v in both), 0.2 / max(short_peak(v) for v in both))   # one gain for both, so off and on compare fairly
        rise = 10 * np.log10((x ** 2).mean() / (dry ** 2).mean()) if dry is not None else 0
        if rise > 1: print("  TOO LOUD", d["preset"], f"gets {rise:.1f} dB louder when switched on"); bad += 1; continue
        base = f"{name}-{id}-{re.sub(r'[^a-z0-9]+', '-', d['preset'].lower()).strip('-')}".lower(); item = dict(preset=credit.get(d["preset"], d["preset"]), about=d["preset"] if d["preset"] in credit else "", on=base + "-on.mp3", **{k: c.get(k) for k in ("title", "bpm", "beats", "credit", "licence", "url")}, layer=d.get("layer", ""))
        if dry is not None: item["off"] = base + "-off.mp3"; write(dry * g, item["off"])
        write(x * g, item["on"]); made.append(item)
    (out / "demos.json").write_text(json.dumps(dict(plugin=meta, params=info["params"], presets=info["presets"], demos=made), indent=1)); return 1 if bad else 0
if __name__ == "__main__": sys.exit(main())
