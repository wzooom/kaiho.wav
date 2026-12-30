# kaiho.wav

Free Audio Units for GarageBand on Mac. Early work in progress: nothing here is released yet.

| Plugin | What it does |
|---|---|
| Dotto | Ducks a sound out of the way of the kick, in time with the song or by following the kick on another track |
| Easy Chords | Plays full chords in your key from one finger |
| Half Speed | Drops a loop to half speed, an octave lower |
| Beat Keys | Plays a whole drum groove while you hold one key |
| Robot Choir | Turns a voice into a robot choir, with its own chords built in |
| Vowel Chops | Sings short vocal chops from the keyboard, with no samples |
| Sample Keys | Plays one sound across the whole keyboard, with every key lasting the same time |
| Slowed | Slows a track down and adds reverb |
| Note Catcher | Hears the tune on a track and hands it back as notes |

To install a plugin, see [INSTALL.txt](INSTALL.txt). To build or add one, see [AGENTS.md](AGENTS.md).
Code follows [docs/code-style.md](docs/code-style.md), and every change gets a [review](docs/code-review.md).

    make check-all                     sound and ear-safety checks, on any computer
    tools/bootstrap.sh                 fetch iPlug2, then on a Mac:
    cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release -DIPLUG2_UNIVERSAL=ON . && ninja -C build

The code is under the MIT licence. Songs and samples in `clips/` have their own licences, listed in
[CREDITS.md](CREDITS.md). Plugins are built with [iPlug2](https://github.com/iPlug2/iPlug2).
The shown brand is set in `brand.json`, and artist names on presets in `artists.json`.
