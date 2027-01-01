#!/usr/bin/env python3
"""Renders a plugin's demos: each clip with the effect off, then on, at matched loudness.

Usage: tools/demos.py <Name> [output folder]. Reads plugins/<Name>/demos.json. Needs numpy and
ffmpeg. A demo is {"clip": id, "preset": preset name, "layer": "kick" (optional)} for effects, or
{"riff": chords|onefinger|bass|arp|lead|scale, "preset": preset name, "bpm": number} for
instruments. An instrument can bring its own tune: "riff" is then a new short name, with
"title": "what you hear" and "notes": [[beat, length in beats, note number, velocity 0 to 1], ...]
over 16 beats. A layer is a kick added after the plugin, in every version, as you would hear it in
a song.

If plugin.json names a "demo_slider", a knob that fades evenly between the clip and the effect at
its fullest, each demo also gets a "full" version with that knob at its highest. The website mixes
"off" and "full" to let people turn the knob; "amount" is where the preset has it, from 0 to 1.
"""

import json
import pathlib
import re
import subprocess
import sys
import tempfile

import numpy as np
from make_clips import SR, drums, load

ROOT = pathlib.Path(__file__).resolve().parent.parent

RIFF_TITLES = {"onefinger": "Four single notes", "scale": "C major scale"}
RIFF_BEATS = 16
CLIP_LEVEL = 0.6  # leaves the plugin some headroom
KICK_LEVEL = 0.55

# Nothing reaches a person's ears unless it is under these.
MAX_PEAK_DB = -0.9
MAX_LOUDNESS_DB = -8  # over the loudest fifth of a second
MAX_RISE_DB = 1  # on average, from switching the effect on
MAX_LOUDEST_RISE_DB = 3  # the same, comparing only the loudest fifth of a second of each

TARGET_PEAK = 0.8
TARGET_LOUDNESS = 0.2


def loudest_moment(x):
    """The level of the loudest fifth of a second."""
    n = SR // 5
    power = np.convolve((x**2).mean(1), np.ones(n) / n, "valid")
    return float(np.sqrt(power.max()))


def read_json(path):
    return json.loads(path.read_text())


def build_renderer(folder, exe):
    includes = [f"-I{ROOT}/core", f"-I{ROOT}/tools", f"-I{folder}"]
    source = str(ROOT / "tools/render.cpp")
    subprocess.run(["c++", "-std=c++17", "-O2", *includes, source, "-o", str(exe)], check=True)


class Renderer:
    """Plays clips and riffs through one plugin."""

    def __init__(self, folder, work):
        self.work = work
        self.exe = work / "render"
        build_renderer(folder, self.exe)
        info = subprocess.run([self.exe, "info"], capture_output=True, check=True).stdout
        self.info = json.loads(info)
        self.presets = [preset["name"] for preset in self.info["presets"]]

    def play(self, preset, bpm, *source):
        out = self.work / "wet.f32"
        index = str(self.presets.index(preset))
        subprocess.run([self.exe, index, str(bpm), out, *source], check=True)
        return np.fromfile(out, "<f4").reshape(-1, 2).astype(float)

    def play_riff(self, demo, bpm):
        if "notes" in demo:
            notes = [",".join(map(str, note)) for note in demo["notes"]]
            tune = "notes:" + ";".join(notes)
        else:
            tune = "riff:" + demo["riff"]
        return self.play(demo["preset"], bpm, tune, str(RIFF_BEATS))

    def play_clip(self, preset, bpm, x, full_knob=None):
        source = self.work / "in.f32"
        x.astype("<f4").tofile(source)
        return self.play(preset, bpm, source, "demo", *([full_knob] if full_knob else []))

    def knob_amount(self, preset, knob):
        """Where a preset has a knob, from 0 to 1."""
        index = [param["name"] for param in self.info["params"]].index(knob)
        param = self.info["params"][index]
        value = self.info["presets"][self.presets.index(preset)]["values"][index]
        return (value - param["min"]) / (param["max"] - param["min"])


def write_mp3(x, path):
    """Writes a clip, unless it is too loud. Returns whether it did."""
    peak = 20 * np.log10(np.abs(x).max())
    loudness = 20 * np.log10(loudest_moment(x))
    if not np.isfinite(x).all() or peak > MAX_PEAK_DB or loudness > MAX_LOUDNESS_DB:
        levels = f"{peak:.1f} dB peak, {loudness:.1f} dB loudest fifth of a second"
        print("  TOO LOUD", path.name, levels)
        return False
    command = ["ffmpeg", "-y", "-v", "error", "-f", "f64le", "-ar", str(SR), "-ac", "2", "-i", "-"]
    command += ["-b:a", "192k", str(path)]
    subprocess.run(command, input=x.astype("<f8").tobytes(), check=True)
    print(f"  {path.name}  {peak:.1f} dB peak, {loudness:.1f} dB loudest")
    return True


def riff_info(demo):
    riff = demo["riff"]
    return {
        "id": riff,
        "title": RIFF_TITLES.get(riff, demo.get("title", riff.capitalize())),
        "bpm": demo.get("bpm", 120),
        "beats": RIFF_BEATS,
        "credit": "",
        "licence": "",
        "url": "",
    }


def kick_layer(clip, frames):
    kick = drums(clip["beats"], clip["bpm"], kick_only=True)
    return kick[:frames] * KICK_LEVEL / np.abs(kick).max()


def render(renderer, demo, clips, slider):
    """Returns the clip's details and its versions: on, and for effects off and maybe full."""
    if renderer.info["instrument"]:
        clip = riff_info(demo)
        versions = {"on": renderer.play_riff(demo, clip["bpm"])}
    else:
        clip = clips[demo["clip"]]
        off = load(ROOT / "clips" / f"{clip['id']}.flac") * CLIP_LEVEL
        versions = {"off": off, "on": renderer.play_clip(demo["preset"], clip["bpm"], off)}
        if slider:
            versions["full"] = renderer.play_clip(demo["preset"], clip["bpm"], off, slider)

    if demo.get("layer") == "kick":
        kick = kick_layer(clip, len(versions["on"]))
        versions = {name: x[: len(kick)] + kick for name, x in versions.items()}
    elif slider:
        raise ValueError("a demo with a slider needs a layer, because its level is not matched")
    elif "off" in versions:
        # The same average level, so that switching on is never a jump in volume.
        off, on = versions["off"], versions["on"]
        versions["on"] = on * np.sqrt((off**2).mean() / (on**2).mean())
    return clip, versions


def gets_louder(off, on, name):
    """Whether switching the effect on raises the level too much. Says so if it does."""
    rise = 10 * np.log10((on**2).mean() / (off**2).mean())
    loudest_rise = 20 * np.log10(loudest_moment(on) / loudest_moment(off))
    # Written so that broken sound, where neither is a number, fails too.
    if rise <= MAX_RISE_DB and loudest_rise <= MAX_LOUDEST_RISE_DB:
        return False
    rises = f"{rise:.1f} dB on average, {loudest_rise:.1f} dB in its loudest moment"
    print("  TOO LOUD", name, f"gets louder when switched on: {rises}")
    return True


def shared_gain(versions):
    """One gain for every version, so that they compare fairly."""
    peak = max(np.abs(x).max() for x in versions)
    loudness = max(loudest_moment(x) for x in versions)
    return min(TARGET_PEAK / peak, TARGET_LOUDNESS / loudness)


def file_stem(name, clip_id, preset):
    slug = re.sub(r"[^a-z0-9]+", "-", preset.lower()).strip("-")
    return f"{name}-{clip_id}-{slug}".lower()


def demo_entry(demo, clip, credit):
    """The demo's entry for demos.json."""
    preset = demo["preset"]
    entry = {
        "preset": credit.get(preset, preset),
        "about": preset if preset in credit else "",
    }
    for key in ("title", "bpm", "beats", "credit", "licence", "url"):
        entry[key] = clip.get(key)
    entry["layer"] = demo.get("layer", "")
    return entry


def make_demos(name, out, work):
    """Renders every demo. Returns how many clips were too loud."""
    folder = ROOT / "plugins" / name
    renderer = Renderer(folder, work)
    clips = {clip["id"]: clip for clip in read_json(ROOT / "clips/clips.json")}
    credit = read_json(ROOT / "artists.json").get(name, {})
    plugin = read_json(folder / "plugin.json")
    slider = plugin.get("demo_slider")
    entries = []
    too_loud = 0

    for demo in read_json(folder / "demos.json"):
        clip, versions = render(renderer, demo, clips, slider)
        off = versions.get("off")
        if off is not None and any(
            gets_louder(off, x, f"{demo['preset']} ({version})")
            for version, x in versions.items()
            if version != "off"
        ):
            too_loud += 1
            continue

        gain = shared_gain(versions.values())
        stem = file_stem(name, clip["id"], demo["preset"])
        entry = demo_entry(demo, clip, credit)
        if slider:
            entry["slider"] = slider
            entry["amount"] = renderer.knob_amount(demo["preset"], slider)
        refused = 0
        for version, x in versions.items():
            entry[version] = f"{stem}-{version}.mp3"
            refused += not write_mp3(x * gain, out / entry[version])
        if refused:
            too_loud += refused
        else:
            entries.append(entry)

    summary = {
        "plugin": plugin,
        "params": renderer.info["params"],
        "presets": renderer.info["presets"],
        "demos": entries,
    }
    (out / "demos.json").write_text(json.dumps(summary, indent=1))
    return too_loud


def main():
    name = sys.argv[1]
    out = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "out/demos" / name
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        too_loud = make_demos(name, out, pathlib.Path(work))
    return 1 if too_loud else 0


if __name__ == "__main__":
    sys.exit(main())
