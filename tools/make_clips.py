#!/usr/bin/env python3
"""Builds clips/, the reusable set every demo plays through a plugin.

Only needed to change the set; the results are committed. Needs numpy, ffmpeg, a checkout of
github.com/sgossner/VSCO-2-CE (--vsco), the songs as mp3 files (--songs) and the LJ Speech
recordings as wav files (--voice).
"""

import argparse
import json
import pathlib
import subprocess

import numpy as np

SR = 44100
OUT = pathlib.Path(__file__).resolve().parent.parent / "clips"

CHORDS = [[45, 57, 60, 64, 69], [41, 57, 60, 65, 69], [48, 55, 60, 64, 67], [43, 55, 59, 62, 67]]
BEATS_PER_CHORD = 4

# Finding a song's tempo: a low sample rate is enough, looked at in short overlapping windows.
ANALYSIS_SR = 22050
WINDOW = 1024
HOP = 128
SEARCH_SECONDS = 24

OWN_WORK = {"credit": "Made for this project", "licence": "CC0 1.0"}
PIANO_SAMPLES = {
    "credit": "Piano samples: Upright Piano by Simon Dalzell (Ivy Audio), "
    "from Versilian Studios VSCO 2 Community Edition",
    "licence": "CC0 1.0",
    "url": "https://github.com/sgossner/VSCO-2-CE",
}


def load(path, sr=SR, ch=2):
    """Reads any audio file as floats, one row for each frame."""
    command = ["ffmpeg", "-v", "error", "-i", str(path)]
    command += ["-ac", str(ch), "-ar", str(sr), "-f", "f32le", "-"]
    raw = subprocess.run(command, capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32).astype(np.float64).reshape(-1, ch)


def save(name, x, peak=0.8):
    x = x * (peak / np.abs(x).max())
    fade = 220
    x[-fade:] *= np.linspace(1, 0, fade)[:, None]
    command = ["ffmpeg", "-y", "-v", "error", "-f", "f64le", "-ar", str(SR), "-ac", "2", "-i", "-"]
    command += ["-sample_fmt", "s16", str(OUT / f"{name}.flac")]
    subprocess.run(command, input=x.tobytes(), check=True)


def frames(beats, bpm):
    return int(beats * 60 / bpm * SR)


def piano_note(folder, note):
    """One sampled note, starting where its sound does, at the pitch asked for."""
    index = min(range(0, 44, 2), key=lambda i: abs(21 + 2 * i - note))
    sampled_note = 21 + 2 * index
    sample = load(folder / f"Player_dyn2_rr1_{index:03d}.wav")
    level = np.abs(sample)
    onset = int(np.argmax(level.max(1) > 0.02 * level.max()))
    sample = sample[max(0, onset - 60) :]

    ratio = 2 ** ((note - sampled_note) / 12)
    positions = np.arange(0, min(len(sample) - 2, SR * 6), ratio)
    sides = [np.interp(positions, np.arange(len(sample)), sample[:, c]) for c in (0, 1)]
    return np.stack(sides, 1)


def piano(vsco, notes, beats, bpm):
    """Plays (beat, length in beats, MIDI note, velocity) notes on the sampled piano."""
    folder = pathlib.Path(vsco) / "Keys" / "Upright Piano"
    x = np.zeros((frames(beats, bpm), 2))
    samples = {}
    for beat, length, note, velocity in notes:
        if note not in samples:
            samples[note] = piano_note(folder, note)
        sample = samples[note]
        start = frames(beat, bpm)
        n = min(len(sample), int((length * 60 / bpm + 0.25) * SR), len(x) - start)
        release = min(n, int(0.25 * SR))
        envelope = np.ones(n)
        envelope[-release:] = np.linspace(1, 0, release) ** 2
        x[start : start + n] += sample[:n] * envelope[:, None] * velocity
    return x


def lowpass(x, hz):
    spectrum = np.fft.rfft(x, axis=0)
    frequencies = np.fft.rfftfreq(len(x), 1 / SR)
    slope = np.sqrt(1 + (frequencies / hz) ** 4)
    return np.fft.irfft(spectrum / slope[:, None], len(x), axis=0)


def add_saw(x, gain, seconds, hz, phase):
    """Adds a sawtooth built from its overtones, so that none are too high for the sample rate."""
    overtones = int(min(60, 16000 / hz))
    for h in range(1, overtones + 1):
        x += gain * np.sin(2 * np.pi * h * (hz * seconds + phase)) / h


def supersaw(beats, bpm):
    rng = np.random.default_rng(3)
    n = frames(beats, bpm)
    seconds = np.arange(n) / SR
    x = np.zeros((n, 2))
    for i in range(int(beats / BEATS_PER_CHORD)):
        start = frames(i * BEATS_PER_CHORD, bpm)
        end = min(n, frames((i + 1) * BEATS_PER_CHORD, bpm))
        for position, note in enumerate(CHORDS[i % 4]):
            gain = 1.5 if position == 0 else 1
            for detune in np.linspace(-0.16, 0.16, 7):
                for c in (0, 1):
                    hz = 440 * 2 ** ((note - 69 + detune * (1 + 0.1 * c)) / 12)
                    add_saw(x[start:end, c], gain, seconds[start:end], hz, rng.random())
    x = lowpass(x, 6500)
    fade = int(0.004 * SR)
    x[:fade] *= np.linspace(0, 1, fade)[:, None]
    return x


# Tunes with one note at a time: start and length in beats, then the note number.
SUNG_TUNE = [
    (0, 0.9, 69), (1, 0.9, 72), (2, 1.8, 76), (4, 0.9, 74), (5, 0.9, 72), (6, 1.8, 69),
    (8, 0.9, 67), (9, 0.9, 72), (10, 1.8, 76), (12, 0.9, 74), (13, 0.9, 71), (14, 1.8, 67),
]  # fmt: skip
HUMMED_TUNE = [
    (0.06, 0.85, 57), (1.1, 0.8, 60), (1.94, 1.7, 64), (4.09, 0.8, 62), (4.95, 0.9, 60),
    (6.08, 1.6, 57), (8.05, 0.85, 60), (9.09, 0.75, 62), (9.95, 1.7, 64), (12.07, 0.8, 67),
    (12.94, 0.95, 64), (14.06, 1.6, 60),
]  # fmt: skip
BASS_TUNE = [
    (bar * 4 + beat, length, root + step)
    for bar, root in enumerate((33, 29, 36, 31))
    for beat, length, step in ((0, 0.7, 0), (1, 0.4, 0), (1.5, 0.4, 12), (2.5, 0.4, 7), (3, 0.7, 0))
]
LEAD_TUNE = [
    (bar * 4 + i * 0.5, 0.42, note)
    for bar, notes in enumerate(
        (
            (81, 76, 72, 76, 81, 84, 83, 79),
            (81, 77, 72, 77, 81, 84, 86, 84),
            (79, 76, 72, 76, 79, 84, 83, 79),
            (79, 74, 71, 74, 79, 83, 81, 79),
        )
    )
    for i, note in enumerate(notes)
]


def sung_tone(hz):
    """How strongly a voice singing "ah" carries each frequency."""
    formants = ((800, 130, 1), (1150, 150, 0.6), (2900, 250, 0.2))  # Hz, width in Hz, strength
    return sum(gain / (1 + ((hz - centre) / width) ** 2) for centre, width, gain in formants)


def hummed_tone(hz):
    return 1 / (1 + (hz / 350) ** 3)


def bass_tone(hz):
    return 1 / (1 + (hz / 300) ** 2)


def lead_tone(hz):
    return 1 / (1 + (hz / 3500) ** 2)


def tune(notes, beats, bpm, tone, glide=0.0, vibrato=0.0):
    """Plays one note at a time. `glide` is in seconds, `vibrato` in semitones."""
    x = np.zeros(frames(beats, bpm))
    previous = notes[0][2]
    for start, length, note in notes:
        n = frames(length, bpm)
        seconds = np.arange(n) / SR
        pitch = np.full(n, float(note))
        if glide:
            pitch += (previous - note) * np.exp(-seconds / glide)
        pitch += vibrato * np.minimum(1, seconds / 0.4) * np.sin(2 * np.pi * 5.5 * seconds)
        hz = 440 * 2 ** ((pitch - 69) / 12)
        cycles = np.cumsum(hz) / SR
        sound = np.zeros(n)
        for harmonic in range(1, int(8000 / hz.max()) + 1):
            strength = tone(harmonic * hz) / harmonic
            sound += strength * np.sin(2 * np.pi * harmonic * cycles)
        envelope = np.minimum(1, seconds / 0.02) * np.minimum(1, (seconds[-1] - seconds) / 0.04)
        at = frames(start, bpm)
        x[at : at + n] += sound * envelope / np.sqrt((sound**2).mean())
        previous = note
    return np.stack([x, x], 1)


def kick():
    seconds = np.arange(int(0.4 * SR)) / SR
    cycles = np.cumsum(47 + 210 * np.exp(-seconds * 36))
    x = np.sin(2 * np.pi * cycles / SR) * np.exp(-seconds * 8) * np.minimum(1, seconds * 2000)
    return np.stack([np.tanh(1.6 * x)] * 2, 1)


def bright_noise(n, hz, rng):
    white = rng.standard_normal((n, 2))
    return white - lowpass(white, hz)


def clap(rng):
    """Three bursts of noise close together, like several hands."""
    seconds = np.arange(int(0.25 * SR)) / SR
    bursts = ((0, 180), (0.011, 180), (0.022, 22))  # start in seconds, speed of the fade
    envelope = sum(
        np.where(seconds >= start, np.exp(-(seconds - start) * speed), 0) for start, speed in bursts
    )
    return bright_noise(len(seconds), 1100, rng) * envelope[:, None] * 0.22


def hat(length, fade_speed, rng):
    seconds = np.arange(int(length * SR)) / SR
    envelope = np.exp(-seconds * fade_speed)
    return bright_noise(len(seconds), 7000, rng) * envelope[:, None] * 0.16


def hit(kind, rng):
    if kind == "kick":
        return kick()
    if kind == "clap":
        return clap(rng)
    if kind == "hat":
        return hat(0.07, 70, rng)
    return hat(0.22, 18, rng)


def drums(beats, bpm, kick_only=False):
    rng = np.random.default_rng(9)
    n = frames(beats, bpm)
    x = np.zeros((n, 2))

    def put(beat, kind, gain=1.0):
        sound = hit(kind, rng)
        start = frames(beat, bpm)
        length = min(len(sound), n - start)
        if length > 0:
            x[start : start + length] += gain * sound[:length]

    for beat in range(int(beats)):
        put(beat, "kick")
        if kick_only:
            continue
        if beat % 2:
            put(beat, "clap")
        put(beat + 0.5, "open", 0.7)
        put(beat, "hat", 0.5)
        put(beat + 0.25, "hat", 0.8)
        put(beat + 0.75, "hat", 0.8)
    return x


def onset_strength(x, bins=None):
    """How much new sound starts at each hop. `bins` limits it to the lowest frequencies."""
    window = np.hanning(WINDOW)
    starts = range(0, len(x) - WINDOW, HOP)
    spectra = np.array([np.fft.rfft(x[i : i + WINDOW] * window)[:bins] for i in starts])
    loudness = np.log1p(20 * np.abs(spectra))
    rise = np.maximum(0, np.diff(loudness, axis=0)).sum(1)
    average = np.convolve(rise, np.ones(80) / 80, "same")
    return np.maximum(0, rise - average)


def loudest_second(x):
    """The second from which the next SEARCH_SECONDS are the loudest."""
    length = SEARCH_SECONDS * ANALYSIS_SR
    starts = range(0, len(x) - length, ANALYSIS_SR)
    return int(np.argmax([np.sqrt((x[s : s + length] ** 2).mean()) for s in starts]))


def find_tempo(onsets, times):
    """Returns the tempo, the time of the first beat, and how well they fit from 0 to 1."""

    def beat_vector(bpm):
        # Onsets that keep time with the tempo all point the same way, so their sum is long.
        return (onsets * np.exp(-2j * np.pi * times * bpm / 60)).sum()

    def fit(bpm):
        return abs(beat_vector(bpm)) / onsets.sum()

    bpm = max(np.arange(80, 180, 0.05), key=fit)
    bpm = max(np.arange(bpm - 0.1, bpm + 0.1, 0.005), key=fit)
    first_beat = (-np.angle(beat_vector(bpm)) / (2 * np.pi)) % 1 * 60 / bpm
    return bpm, first_beat, fit(bpm)


def find_strong_beat(bass_onsets, times, bpm, first_beat):
    """Which beat in each group of four has the most bass starting on it."""
    count = int((SEARCH_SECONDS - first_beat - 1) * bpm / 60)
    power = []
    for k in range(count):
        beat = first_beat + k * 60 / bpm
        power.append(bass_onsets[np.abs(times - beat) < 0.05].sum())
    return max(range(4), key=lambda k: sum(power[k::4]))


def song(path, beats):
    """Finds the tempo, then a loud stretch starting on a strong beat."""
    mono = load(path, ANALYSIS_SR, 1)[:, 0]
    offset = loudest_second(mono)
    first = offset * ANALYSIS_SR
    stretch = mono[first : first + SEARCH_SECONDS * ANALYSIS_SR]

    onsets = onset_strength(stretch)
    times = np.arange(len(onsets)) * HOP / ANALYSIS_SR + (WINDOW / 2 + HOP) / ANALYSIS_SR
    bpm, first_beat, confidence = find_tempo(onsets, times)
    strong_beat = find_strong_beat(onset_strength(stretch, 8), times, bpm, first_beat)
    start = offset + (first_beat + strong_beat * 60 / bpm)

    begin = int((start - 0.004) * SR)
    clip = load(path)[begin : begin + int(beats * 60 / bpm * SR)].copy()
    clip[:180] *= np.linspace(0, 1, 180)[:, None]
    return clip, round(float(bpm), 3), round(float(start), 2), round(float(confidence), 2)


def make_clip(x, id, title, kind, bpm, beats, credit, licence, url="", **more):
    """Saves one clip and returns its entry for clips.json."""
    save(id, x)
    print(id, bpm, more)
    return {
        "id": id,
        "title": title,
        "kind": kind,
        "bpm": bpm,
        "beats": beats,
        "credit": credit,
        "licence": licence,
        "url": url,
        **more,
    }


def piano_clips(vsco):
    up = [60, 62, 64, 65, 67, 69, 71, 72]
    scale = [(i, 1, note, 0.9) for i, note in enumerate(up + up[::-1])]
    chords = [(4 * i, 3.9, note, 0.7) for i, chord in enumerate(CHORDS) for note in chord]
    x = piano(vsco, scale, 16, 120)
    yield make_clip(x, "piano-scale", "C major scale, piano", "melody", 120, 16, **PIANO_SAMPLES)
    x = piano(vsco, chords, 16, 120)
    yield make_clip(x, "piano-chords", "Piano chords", "chords", 120, 16, **PIANO_SAMPLES)


def synthetic_clips():
    x = supersaw(16, 140)
    yield make_clip(x, "supersaw", "Big synth chords", "chords", 140, 16, **OWN_WORK)
    x = drums(16, 140)
    yield make_clip(x, "beat", "Dance beat", "drums", 140, 16, **OWN_WORK)


def tune_clips():
    x = tune(SUNG_TUNE, 16, 110, sung_tone, glide=0.03, vibrato=0.35)
    yield make_clip(x, "sung-tune", "A made-up singing voice", "voice", 110, 16, **OWN_WORK)
    x = tune(HUMMED_TUNE, 16, 100, hummed_tone, glide=0.05, vibrato=0.25)
    yield make_clip(
        x, "hummed-tune", "A hummed tune, a little off the beat", "voice", 100, 16, **OWN_WORK
    )
    x = tune(BASS_TUNE, 16, 124, bass_tone)
    yield make_clip(x, "bass-line", "Synth bass", "bass", 124, 16, **OWN_WORK)
    x = tune(LEAD_TUNE, 16, 128, lead_tone)
    yield make_clip(x, "lead-line", "Synth lead", "lead", 128, 16, **OWN_WORK)


def voice(folder, sentences, beats, bpm, gap=0.45):
    """Joins spoken sentences, each named by its LJ Speech id, with a pause between them."""
    x = np.zeros((int(beats * 60 / bpm * SR), 2))
    at = int(0.15 * SR)
    fade = int(0.01 * SR)
    for name in sentences:
        sentence = load(folder / f"{name}.wav")
        sentence[:fade] *= np.linspace(0, 1, fade)[:, None]
        sentence[-fade:] *= np.linspace(1, 0, fade)[:, None]
        x[at : at + len(sentence)] += sentence
        at += len(sentence) + int(gap * SR)
    return x


def voice_clips(folder):
    x = voice(folder, ["LJ001-0107", "LJ001-0090"], 16, 120)
    yield make_clip(
        x,
        "voice-spoken",
        "A spoken sentence",
        "voice",
        120,
        16,
        credit="Read by Linda Johnson for LibriVox, from the LJ Speech Dataset by Keith Ito, "
        "shortened",
        licence="Public domain",
        url="https://keithito.com/LJ-Speech-Dataset/",
    )


def song_clips(folder):
    for info in json.loads((folder / "songs.json").read_text()):
        x, bpm, start, confidence = song(folder / info["file"], 16)
        yield make_clip(
            x,
            info["id"],
            info["title"],
            "song",
            bpm,
            16,
            credit=f'"{info["title"]}" by {info["artist"]}, shortened',
            licence=info["licence"],
            url=info["url"],
            artist=info["artist"],
            start=start,
            beat_confidence=confidence,
        )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--vsco", required=True, type=pathlib.Path)
    parser.add_argument("--songs", required=True, type=pathlib.Path)
    parser.add_argument("--voice", required=True, type=pathlib.Path)
    args = parser.parse_args()
    OUT.mkdir(exist_ok=True)
    clips = [
        *piano_clips(args.vsco),
        *synthetic_clips(),
        *tune_clips(),
        *voice_clips(args.voice),
        *song_clips(args.songs),
    ]
    (OUT / "clips.json").write_text(json.dumps(clips, indent=2) + "\n")


if __name__ == "__main__":
    main()
