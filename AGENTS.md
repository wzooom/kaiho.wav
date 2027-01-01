# kaiho.wav

Free Audio Units that fill gaps in GarageBand, for people starting out in EDM and hyperpop.
You are building one plugin. You own `plugins/<Name>/` and nothing else.

## The rule above all others

**Nothing we make may hurt anyone's ears.** The project owner has called this a big deal.
No loud bursts, runaway feedback, resonant screams, stuck notes or clicks, at any setting, ever.
`core/guard.h` limits every plugin's output, but it is a safety net: your sound code must pass
the "Ear safety" checks without it. Never loosen a shared check, and never edit one to get a
pass. If a check seems wrong for your plugin, stop and report why.

## What a plugin is

| File | What it holds |
|---|---|
| `plugin.json` | Name, four-character `id` (unique, at least one capital), `type` (`effect` or `instrument`), `version`, `accent` colour, `tagline`, `description`. `catches_notes` is only for a plugin that hears notes and hands them out as a MIDI file, like Note Catcher |
| `dsp.h` | The sound: one class, with `using PluginDSP = YourClass;` at the end. Knobs and presets are tables in it. The contract is at the bottom of `core/gs.h` |
| Other headers | Optional. Split `dsp.h` when it covers more than one subject, as Dotto does with `KickBus.h` |
| `tests.h` | `pluginTests(Bench&)`: proof that it does its job. `pluginDemos(Bench&)`: may be empty |
| `demos.json` | Six to eight demos to listen to. The format is at the top of `tools/demos.py` |
| `CHANGELOG.md` | What changed in each version, for musicians |

Copy the shape of `plugins/Dotto/`. The window is generated from the tables, with `picture()` as
the curve on its display, so there is no interface code to write.

    make check-<Name>     build and run every check
    make demos-<Name>     render the demo clips into out/demos/<Name>

## Everything we offer can be tried on the website first

A plugin is not finished until a visitor can hear what it does before downloading it. For an effect, that
is the off and on clips from `demos.json`. For an instrument, or anything you play, it is a version people
can play themselves: `tools/web.py` builds the plugin's real sound code for the browser and checks that it
matches. If your plugin builds chords or notes from a key press, add `lastChord()` as in Easy Chords.

    WASI_SDK=<folder> make web     browser builds of every plugin into out/web

## Sound code

- Plain C++17 and `gs.h` only. `long` is 32 bits in the browser: use `long long` for big counts. No libraries, samples or copied code.
- In `process`: no allocation, locks, files, logging or exceptions. Allocate in `reset`.
- Smooth anything a knob moves. Crossfade anything that jumps, restarts or switches.
- The host may send any buffer size from 1 to 4096, at 44.1 to 96 kHz, mono or stereo.
  Results must not depend on the buffer size. `in` and `out` may be the same memory.
- The song can stop, loop or jump at any time. Instruments must never leave a note hanging.
- Use anti-aliased oscillators, and scale level by the number of voices.
- Aim for under 3% of one core. The check fails at 10%.

## Readable code

Follow [docs/code-style.md](docs/code-style.md), and run `tools/lint.sh --fix` before you finish. `plugins/Dotto/` is a good
example. Code that works but can't be read isn't done.

## Knobs, presets and words

- Six to twelve controls. Defaults must sound good straight away.
- Five to eight presets with plain names, no artist or brand names. Presets are listed by name in
  `demos.json`, so rename them in both places.
- Write for a beginner: short everyday knob names, and one plain sentence of help for each.
- Original names only, nothing close to an existing product.

## Done means

Every check and `tools/lint.sh` pass, a fresh agent has reviewed it with [docs/code-review.md](docs/code-review.md), there is a demo a visitor can try, `make web` matches, your own tests would fail if the plugin's main job broke, the demos render
with nothing marked TOO LOUD, and you have reported anything you are unsure of. You cannot hear
the result, so say what you measured, not that it sounds good.
