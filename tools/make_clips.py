#!/usr/bin/env python3
"""Builds clips/, the reusable set every demo plays through a plugin.

Only needed to change the set; the results are committed. Needs numpy, ffmpeg, a checkout of
github.com/sgossner/VSCO-2-CE (--vsco) and the songs as mp3 files (--songs).
"""
import argparse, json, pathlib, subprocess
import numpy as np

SR = 44100
OUT = pathlib.Path(__file__).resolve().parent.parent / "clips"

def load(path, sr=SR, ch=2):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-ac", str(ch), "-ar", str(sr), "-f", "f32le", "-"], capture_output=True, check=True).stdout
    x = np.frombuffer(raw, np.float32).astype(np.float64)
    return x.reshape(-1, ch)

def save(name, x, peak=0.8):
    x = x * (peak / np.abs(x).max())
    n = 220; x[-n:] *= np.linspace(1, 0, n)[:, None]
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "f64le", "-ar", str(SR), "-ac", "2", "-i", "-", "-sample_fmt", "s16", str(OUT / f"{name}.flac")], input=x.tobytes(), check=True)

def piano(vsco, notes, beats, bpm):
    folder = pathlib.Path(vsco) / "Keys" / "Upright Piano"
    x = np.zeros((int(beats * 60 / bpm * SR), 2)); cache = {}
    for beat, length, note, vel in notes:
        idx = min(range(0, 44, 2), key=lambda i: abs(21 + 2 * i - note)); src = 21 + 2 * idx
        if (src, note) not in cache:
            s = load(folder / f"Player_dyn2_rr1_{idx:03d}.wav")
            on = int(np.argmax(np.abs(s).max(1) > 0.02 * np.abs(s).max())); s = s[max(0, on - 60):]
            ratio = 2 ** ((note - src) / 12); pos = np.arange(0, min(len(s) - 2, SR * 6), ratio)
            cache[(src, note)] = np.stack([np.interp(pos, np.arange(len(s)), s[:, c]) for c in (0, 1)], 1)
        s = cache[(src, note)]; a = int(beat * 60 / bpm * SR); n = min(len(s), int((length * 60 / bpm + 0.25) * SR), len(x) - a)
        env = np.ones(n); rel = min(n, int(0.25 * SR)); env[-rel:] = np.linspace(1, 0, rel) ** 2
        x[a:a + n] += s[:n] * env[:, None] * vel
    return x

def lowpass(x, hz):
    f = np.fft.rfft(x, axis=0); w = np.fft.rfftfreq(len(x), 1 / SR); return np.fft.irfft(f / np.sqrt(1 + (w / hz) ** 4)[:, None], len(x), axis=0)

PROG = [[45, 57, 60, 64, 69], [41, 57, 60, 65, 69], [48, 55, 60, 64, 67], [43, 55, 59, 62, 67]]

def supersaw(beats, bpm):
    rng = np.random.default_rng(3); n = int(beats * 60 / bpm * SR); t = np.arange(n) / SR; x = np.zeros((n, 2))
    for i in range(int(beats / 4)):
        a, b = int(i * 4 * 60 / bpm * SR), min(n, int((i + 1) * 4 * 60 / bpm * SR)); tt = t[a:b]
        for j, note in enumerate(PROG[i % 4]):
            for d in np.linspace(-0.16, 0.16, 7):
                for c in (0, 1):
                    f = 440 * 2 ** ((note - 69 + d * (1 + 0.1 * c)) / 12); ph = rng.random(); H = int(min(60, 16000 / f))
                    for h in range(1, H + 1): x[a:b, c] += (1.5 if j == 0 else 1) * np.sin(2 * np.pi * h * (f * tt + ph)) / h
    x = lowpass(x, 6500); edge = int(0.004 * SR)
    x[:edge] *= np.linspace(0, 1, edge)[:, None]
    return x

def hit(kind, rng):
    n = int({"kick": .4, "clap": .25, "hat": .07, "open": .22}[kind] * SR); t = np.arange(n) / SR
    if kind == "kick": s = np.sin(2 * np.pi * np.cumsum(47 + 210 * np.exp(-t * 36)) / SR) * np.exp(-t * 8) * np.minimum(1, t * 2000); return np.stack([np.tanh(1.6 * s)] * 2, 1)
    w = rng.standard_normal((n, 2)); hp = w - lowpass(w, 1100 if kind == "clap" else 7000)
    if kind == "clap": e = sum(np.where(t >= d, np.exp(-(t - d) * r), 0) for d, r in ((0, 180), (.011, 180), (.022, 22))); return hp * e[:, None] * 0.22
    return hp * np.exp(-t * (70 if kind == "hat" else 18))[:, None] * 0.16

def drums(beats, bpm, kick_only=False):
    rng = np.random.default_rng(9); n = int(beats * 60 / bpm * SR); x = np.zeros((n, 2))
    def put(beat, kind, g=1.0):
        s = hit(kind, rng); a = int(beat * 60 / bpm * SR); m = min(len(s), n - a)
        if m > 0: x[a:a + m] += g * s[:m]
    for b in range(int(beats)):
        put(b, "kick")
        if kick_only: continue
        if b % 2: put(b, "clap")
        put(b + .5, "open", .7)
        for q in (0, .25, .75): put(b + q, "hat", .8 if q else .5)
    return x

def song(path, beats):
    """Finds the tempo, then a loud stretch starting on a strong beat."""
    lo = load(path, 22050, 1)[:, 0]; H, N, sr = 128, 1024, 22050
    def onsets(x, top=None):
        w = np.hanning(N); S = np.log1p(20 * np.abs(np.array([np.fft.rfft(x[i:i + N] * w)[:top] for i in range(0, len(x) - N, H)])))
        d = np.maximum(0, np.diff(S, axis=0)).sum(1); return np.maximum(0, d - np.convolve(d, np.ones(80) / 80, "same"))
    win = 24 * sr; e = [np.sqrt((lo[s:s + win] ** 2).mean()) for s in range(0, len(lo) - win, sr)]
    s0 = int(np.argmax(e)) * sr; seg = lo[s0:s0 + win]; o = onsets(seg); t = np.arange(len(o)) * H / sr + (N / 2 + H) / sr
    score = lambda bpm: abs((o * np.exp(-2j * np.pi * t * bpm / 60)).sum()) / o.sum()
    bpm = max(np.arange(80, 180, .05), key=score); bpm = max(np.arange(bpm - .1, bpm + .1, .005), key=score)
    phase = (-np.angle((o * np.exp(-2j * np.pi * t * bpm / 60)).sum()) / (2 * np.pi)) % 1 * 60 / bpm
    bass = onsets(seg, 8); beat = lambda k: phase + k * 60 / bpm
    power = [bass[np.abs(t - beat(k)) < .05].sum() for k in range(int((24 - phase - 1) * bpm / 60))]
    bar = max(range(4), key=lambda b: sum(power[b::4])); need = beats * 60 / bpm
    start = next(k for k in range(bar, 400, 4)); at = s0 / sr + beat(start)
    x = load(path); a = int((at - 0.004) * SR); y = x[a:a + int(need * SR)].copy(); y[:180] *= np.linspace(0, 1, 180)[:, None]
    return y, round(float(bpm), 3), round(float(at), 2), round(float(score(bpm)), 2)

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--vsco", required=True); ap.add_argument("--songs", required=True); a = ap.parse_args(); OUT.mkdir(exist_ok=True)
    mine = "Made for this project"; vs = "Piano samples: Upright Piano by Simon Dalzell (Ivy Audio), from Versilian Studios VSCO 2 Community Edition"
    clips = []
    def add(id, title, kind, x, bpm, beats, credit, licence, url="", **more):
        save(id, x); clips.append(dict(id=id, title=title, kind=kind, bpm=bpm, beats=beats, credit=credit, licence=licence, url=url, **more)); print(id, bpm, more)
    up = [60, 62, 64, 65, 67, 69, 71, 72]; seq = up + up[::-1]
    add("piano-scale", "C major scale, piano", "melody", piano(a.vsco, [(i, 1, n, .9) for i, n in enumerate(seq)], 16, 120), 120, 16, vs, "CC0 1.0", "https://github.com/sgossner/VSCO-2-CE")
    add("piano-chords", "Piano chords", "chords", piano(a.vsco, [(4 * i, 3.9, n, .7) for i, c in enumerate(PROG) for n in c], 16, 120), 120, 16, vs, "CC0 1.0", "https://github.com/sgossner/VSCO-2-CE")
    add("supersaw", "Big synth chords", "chords", supersaw(16, 140), 140, 16, mine, "CC0 1.0")
    add("beat", "Dance beat", "drums", drums(16, 140), 140, 16, mine, "CC0 1.0")
    songs = json.load(open(pathlib.Path(a.songs) / "songs.json"))
    for s in songs:
        x, bpm, at, conf = song(pathlib.Path(a.songs) / s["file"], 16)
        add(s["id"], s["title"], "song", x, bpm, 16, f'"{s["title"]}" by {s["artist"]}, shortened', s["licence"], s["url"], artist=s["artist"], start=at, beat_confidence=conf)
    (OUT / "clips.json").write_text(json.dumps(clips, indent=2) + "\n")
if __name__ == "__main__": main()
