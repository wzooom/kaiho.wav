#pragma once
#include "check.h"
#include "dsp.h"

using Plugin = EasyChordsDSP;
using Event = gs::NoteEvent;
using Chord = Plugin::Chord;

static constexpr double kRate = 44100;
static constexpr int kNumSounds = int(std::size(Plugin::kSounds));
static constexpr int kNumPresets = int(std::size(Plugin::kPresets));
static constexpr int kSustainPedal = gs::kSustainPedal;
static constexpr int kAllSoundOff = 120;
static constexpr int kAllNotesOff = gs::kAllNotesOff;
// The plugin's own peak catcher never lets a sample above this.
static constexpr double kPeakLimit = 0.9 + 1e-9;
static constexpr double kSilent = 1e-5;

// ---- Playing ----

struct KeyEvent {
  double seconds;
  Event::Type type;
  int note;
  double value = 0.8;
};

static KeyEvent press(int note, double seconds = 0) {
  return {seconds, Event::On, note};
}
static KeyEvent letGo(int note, double seconds = 0) {
  return {seconds, Event::Off, note};
}
static KeyEvent control(int number, double value, double seconds = 0) {
  return {seconds, Event::Control, number, value};
}

static std::vector<KeyEvent> letGoOfEverything(double seconds = 0) {
  std::vector<KeyEvent> events;
  for (int note = 0; note < 128; ++note) {
    events.push_back(letGo(note, seconds));
  }
  return events;
}

// Plays exact events, which the shared runner can't: note-offs that never come, live playing and
// pedals. The plugin keeps its state from one play() to the next.
struct Player {
  Plugin plugin;
  std::vector<double> params = defaults<Plugin>();
  bool playing = true;
  double beat = 0;
  double bpm = 120;
  int mostVoices = 0;

  explicit Player(int sound = Plugin::kSupersaw) {
    params[Plugin::kSound] = sound;
    plugin.reset(kRate, kBlock);
  }

  Audio play(double seconds, const std::vector<KeyEvent>& keys = {}) {
    Audio out = silence(2, seconds, kRate);
    const int totalFrames = int(out[0].size());
    for (int start = 0; start < totalFrames; start += kBlock) {
      const int frames = std::min(kBlock, totalFrames - start);
      const std::vector<Event> events = eventsInBlock(keys, start, frames);
      double* outputs[2] = {out[0].data() + start, out[1].data() + start};
      processCountingAllocations(plugin, {nullptr,
                                          outputs,
                                          2,
                                          frames,
                                          params.data(),
                                          {bpm, beat, playing},
                                          events.data(),
                                          int(events.size())});
      if (playing) {
        beat += frames * (bpm / 60) / kRate;
      }
      mostVoices = std::max(mostVoices, plugin.busyVoices());
    }
    return out;
  }

private:
  static constexpr int kBlock = 256;

  static std::vector<Event> eventsInBlock(const std::vector<KeyEvent>& keys, int start,
                                          int frames) {
    std::vector<Event> events;
    for (const KeyEvent& key : keys) {
      const int offset = int(key.seconds * kRate) - start;
      if (offset >= 0 && offset < frames) {
        events.push_back({offset, key.type, key.note, key.value});
      }
    }
    sortByOffset(events);
    return events;
  }
};

// ---- Measuring ----

static double hzOf(int note) {
  return 440 * std::pow(2.0, (note - 69) / 12.0);
}

// Level of a note and the detuned copies up to `spreadHz` around it, which beat against each other.
static double noteLevel(const std::vector<double>& samples, int note, int spreadHz) {
  double sum = 0;
  for (int offset = -spreadHz; offset <= spreadHz; ++offset) {
    sum += std::pow(toneLevel(samples, hzOf(note) + offset, kRate), 2);
  }
  return std::sqrt(sum);
}

// The loudest fifth of a second.
static double loudestMoment(const Audio& audio) {
  return loudestWindow(audio, 8820, 2205);
}

// The level of the last tenth of a second.
static double endLevel(const Audio& audio) {
  return rms(audio, audio[0].size() - 4410);
}

// What is left after a steep filter.
static Audio filtered(Audio audio, double hz, double gs::SVF::Out::*side) {
  for (auto& channel : audio) {
    gs::SVF filters[3];
    for (auto& filter : filters) {
      filter.set(hz, 0.7, kRate);
    }
    for (double& value : channel) {
      for (auto& filter : filters) {
        value = filter.tick(value).*side;
      }
    }
  }
  return audio;
}

static Audio above(const Audio& audio, double hz) {
  return filtered(audio, hz, &gs::SVF::Out::high);
}
static Audio below(const Audio& audio, double hz) {
  return filtered(audio, hz, &gs::SVF::Out::low);
}

// ---- The chords ----

static constexpr int kScaleSteps[2][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};

struct ChordSettings {
  int root, scale, size, voicing, bass;

  Chord chordFor(int key, const Chord* last) const {
    return Plugin::chordFor(key, root, scale, size, voicing, bass, last);
  }
  // The pitch class, 0 to 11, of a step of the scale.
  int pitchClassOf(int step) const { return (root + kScaleSteps[scale][step % 7]) % 12; }
};

struct ChordErrors {
  long presses = 0, wrongNotes = 0, wrongShapes = 0, wrongNumbers = 0, wrongBlackKeys = 0;
};

// The pitch classes above the bass note, one bit for each.
static unsigned upperPitchClasses(const Chord& chord) {
  unsigned classes = 0;
  for (int i = chord.upper(); i < chord.n; ++i) {
    classes |= 1u << (chord.note[i] % 12);
  }
  return classes;
}

static bool isInScale(int note, const ChordSettings& settings) {
  for (int step = 0; step < 7; ++step) {
    if (settings.pitchClassOf(step) == ((note % 12) + 12) % 12) {
      return true;
    }
  }
  return false;
}

static void countChordErrors(const ChordSettings& settings, int key, const Chord& chord,
                             ChordErrors& errors) {
  // For each key in an octave: which chord of the scale it plays, and whether it is black.
  static const int kDegree[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
  static const bool kIsBlack[12] = {false, true,  false, true,  false, false,
                                    true,  false, true,  false, true,  false};
  const int degree = kDegree[key % 12];
  const bool isBlack = kIsBlack[key % 12];
  const unsigned classes = upperPitchClasses(chord);
  ++errors.presses;

  for (int i = 0; i < chord.n; ++i) {
    const int note = chord.note[i];
    const bool isRising = i == 0 || note > chord.note[i - 1];
    errors.wrongNotes += !isInScale(note, settings);
    errors.wrongShapes += note < 24 || note > 96 || !isRising;
  }
  errors.wrongShapes += chord.n != 3 + settings.size + isBlack + settings.bass;

  unsigned triad = 0;
  for (int third = 0; third < 3; ++third) {
    triad |= 1u << settings.pitchClassOf(degree + 2 * third);
  }
  const bool wrongBass = settings.bass && chord.note[0] % 12 != settings.pitchClassOf(degree);
  errors.wrongNumbers += (classes & triad) != triad || wrongBass;

  if (isBlack) {
    const unsigned whiteClasses = upperPitchClasses(settings.chordFor(key - 1, nullptr));
    const bool keepsWhiteNotes = (classes & whiteClasses) == whiteClasses;
    const int added = __builtin_popcount(classes) - __builtin_popcount(whiteClasses);
    errors.wrongBlackKeys += !keepsWhiteNotes || added != 1;
  }
}

// Every key going up, then down, then jumping about, because Smooth depends on the chord before.
static std::vector<int> everyKeyInThreeOrders() {
  std::vector<int> keys;
  for (int i = 0; i < 128; ++i) {
    keys.push_back(i);
  }
  for (int i = 127; i >= 0; --i) {
    keys.push_back(i);
  }
  for (int i = 256; i < 384; ++i) {
    keys.push_back(i * 53 % 128);
  }
  return keys;
}

static std::vector<ChordSettings> everyChordSetting() {
  std::vector<ChordSettings> all;
  for (int root = 0; root < 12; ++root) {
    for (int scale = 0; scale < 2; ++scale) {
      for (int size = 0; size < 3; ++size) {
        for (int voicing = 0; voicing < 3; ++voicing) {
          for (int bass = 0; bass < 2; ++bass) {
            all.push_back({root, scale, size, voicing, bass});
          }
        }
      }
    }
  }
  return all;
}

static void checkEveryChord(Bench& bench) {
  ChordErrors errors;
  const std::vector<int> keys = everyKeyInThreeOrders();
  for (const ChordSettings& settings : everyChordSetting()) {
    Chord last;
    const Chord* before = nullptr;
    for (int key : keys) {
      const Chord chord = settings.chordFor(key, before);
      countChordErrors(settings, key, chord, errors);
      last = chord;
      before = &last;
    }
  }
  bench.expect(errors.wrongNotes == 0,
               "every note is in the key, for all 24 keys and all 128 MIDI notes",
               fmt("%ld key presses, %ld wrong notes", errors.presses, errors.wrongNotes));
  bench.expect(errors.wrongNumbers == 0, "C to B play chords 1 to 7, with the right bass note",
               fmt("%ld wrong", errors.wrongNumbers));
  bench.expect(errors.wrongBlackKeys == 0,
               "black keys add exactly one note to the white key on their left",
               fmt("%ld wrong", errors.wrongBlackKeys));
  bench.expect(errors.wrongShapes == 0,
               "right number of notes, no doubles, none extremely high or low",
               fmt("%ld wrong", errors.wrongShapes));
}

// How many semitones the notes move, added up over a short tune.
static int semitonesMoved(int voicing) {
  const ChordSettings settings{0, 0, 0, voicing, 0};
  int moved = 0;
  Chord last = settings.chordFor(60, nullptr);
  for (int key : {69, 65, 67, 60, 64, 65, 62, 67, 60}) {
    const Chord chord = settings.chordFor(key, &last);
    for (int i = 0; i < chord.n; ++i) {
      moved += std::abs(chord.note[i] - last.note[i]);
    }
    last = chord;
  }
  return moved;
}

static void checkSmoothMovesLess(Bench& bench) {
  const int smooth = semitonesMoved(Plugin::kSmooth);
  const int close = semitonesMoved(Plugin::kClose);
  bench.expect(smooth * 2 < close, "Smooth moves less than half as far as Close",
               fmt("%d semitones against %d", smooth, close));
}

// ---- The sound ----

// One second from the middle of a chord, faded at both ends so that notes a semitone apart don't
// smear together when they are measured.
static std::vector<double> windowedSecond(const Audio& audio) {
  constexpr int kSkippedFrames = 2205;
  const auto start = audio[0].begin() + kSkippedFrames;
  std::vector<double> samples(start, start + int(kRate));
  for (size_t i = 0; i < samples.size(); ++i) {
    samples[i] *= 1 - std::cos(2 * gs::kPi * i / samples.size());
  }
  return samples;
}

// Whether a note is in the chord, or is one of the overtones of its notes.
static bool belongsTo(const Chord& chord, int note) {
  for (int i = 0; i < chord.n; ++i) {
    const int interval = note - chord.note[i];
    if (interval % 12 == 0 || interval == 19 || interval == 28 || interval == 31) {
      return true;
    }
  }
  return false;
}

// Listens to what comes out, in all 24 keys and all four sounds, one semitone at a time.
static void checkHeardNotes(Bench& bench) {
  double quietest = 1e9;
  double loudestStray = 0;  // compared with the weakest note of the chord
  for (int sound = 0; sound < kNumSounds; ++sound) {
    for (int root = 0; root < 12; ++root) {
      for (int scale = 0; scale < 2; ++scale) {
        Player player(sound);
        player.params[Plugin::kKey] = root;
        player.params[Plugin::kScale] = scale;
        player.params[Plugin::kWidth] = 0;
        player.params[Plugin::kBright] = 30;
        const int key = 60 + (root * 5 + scale) % 12;
        const Chord chord = Plugin::chordFor(key, root, scale, 0, Plugin::kSmooth, true, nullptr);
        const std::vector<double> samples = windowedSecond(player.play(1.1, {press(key)}));

        double weakest = 1e9;
        for (int i = 1; i < chord.n; ++i) {
          weakest = std::min(weakest, noteLevel(samples, chord.note[i], 4));
        }
        quietest = std::min(quietest, weakest);
        // Up to where overtones begin, nothing else may be sounding.
        for (int note = chord.note[1] - 4; note < chord.note[1] + 12; ++note) {
          if (!belongsTo(chord, note)) {
            loudestStray = std::max(loudestStray, noteLevel(samples, note, 1) / weakest);
          }
        }
      }
    }
  }
  bench.expect(quietest > 0.01 && loudestStray < 0.1,
               "the sound really has those notes, and no others",
               fmt("weakest chord note %.0f dB, loudest stray %.0f dB below it", toDb(quietest),
                   -toDb(loudestStray)));
}

// What the left channel has and the right doesn't.
static Audio sideOf(const Audio& audio) {
  Audio side = {audio[0]};
  mix(side, {audio[1]}, -1);
  return side;
}

static void checkWidth(Bench& bench) {
  Player narrow;
  narrow.params[Plugin::kWidth] = 0;
  const double narrowDifference = peak(sideOf(narrow.play(1, {press(60)})));

  bool allWide = true;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    Player wide(sound);
    wide.params[Plugin::kWidth] = 100;
    allWide &= rms(sideOf(wide.play(1, {press(60)}))) > 0.02;
  }
  bench.expect(narrowDifference < 1e-12 && allWide,
               "width goes from exactly mono to properly wide, in every sound");
}

static void checkStrum(Bench& bench) {
  constexpr int kTopNote = 67;
  Player player(Plugin::kGlass);
  player.params[Plugin::kStrum] = 80;
  player.params[Plugin::kVoicing] = Plugin::kClose;
  player.params[Plugin::kBass] = 0;
  const Audio out = player.play(0.3, {press(60)});
  const double early = toneLevel(out[0], hzOf(kTopNote), kRate, 2205, 6615);
  const double late = toneLevel(out[0], hzOf(kTopNote), kRate, 8000, 12410);
  bench.expect(late > 0.02 && late > early * 4, "strum brings the notes in one after another",
               fmt("top note %.0f dB, then %.0f dB", toDb(early), toDb(late)));

  Player interrupted(Plugin::kPad);
  interrupted.params[Plugin::kStrum] = 80;
  const Audio ending = interrupted.play(2, {press(60), letGo(60, 0.05)});
  bench.expect(interrupted.plugin.busyVoices() == 0 && endLevel(ending) < kSilent,
               "letting go in the middle of a strum leaves nothing behind");
}

static void checkPresetsMatchInLoudness(Bench& bench) {
  Run song;
  song.bpm = 120;
  song.notes = {{0, 1.9, 60}, {2, 1.9, 69}, {4, 1.9, 65}, {6, 1.9, 67}};
  double quietest = 1e9;
  double loudest = 0;
  for (int i = 0; i < kNumPresets; ++i) {
    const Audio out = run<Plugin>(silence(2, 4, kRate), preset<Plugin>(i), song);
    quietest = std::min(quietest, loudestMoment(out));
    loudest = std::max(loudest, loudestMoment(out));
  }
  bench.expect(toDb(loudest / quietest) < 4, "presets are close to each other in loudness",
               fmt("loudest moments from %.1f to %.1f dBFS", toDb(quietest), toDb(loudest)));
}

// ---- Loudness and brightness ----

static void checkEveryKeyHeldAtOnce(Bench& bench) {
  double highestGain = 0;
  double highestPeak = 0;
  double afterwards = 0;
  int mostVoices = 0;
  int stuck = 0;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    for (double outputDb : {-9., 0.}) {  // -9 leaves the peak catcher out of it
      Player single(sound);
      single.params[Plugin::kOutput] = outputDb;
      single.params[Plugin::kSize] = 2;
      const Audio oneHardChord = single.play(1, {{0, Event::On, 60, 1.0}});

      Player player(sound);
      player.params = single.params;
      std::vector<KeyEvent> keys = letGoOfEverything(1.5);
      for (int note = 0; note < 128; ++note) {
        keys.push_back({0, Event::On, note, 1.0});
      }
      const Audio out = player.play(3, keys);
      highestGain = std::max(highestGain, loudestMoment(out) / loudestMoment(oneHardChord));
      highestPeak = std::max(highestPeak, peak(out));
      afterwards = std::max(afterwards, endLevel(out));
      mostVoices = std::max(mostVoices, player.mostVoices);
      stuck += player.plugin.heldVoices();
    }
  }
  bench.expect(
      highestGain < gs::dbToGain(3) && highestPeak <= kPeakLimit && mostVoices <= Plugin::kVoices,
      "all 128 keys held at once is hardly louder than one hard chord",
      fmt("%+.1f dB, peak %.1f dB, %d voices", toDb(highestGain), toDb(highestPeak), mostVoices));
  bench.expect(afterwards < kSilent && stuck == 0, "and all of them stop when let go");
}

static const int kKeysAcrossTheKeyboard[] = {36, 60, 84, 119};

// At the highest volume.
static void checkFullBrightness(Bench& bench) {
  double highestGain = 0;
  double harshest = 0;
  double highestPeak = 0;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    for (int key : kKeysAcrossTheKeyboard) {
      Player normal(sound);
      normal.params[Plugin::kOutput] = 0;
      Player bright(sound);
      bright.params[Plugin::kOutput] = 0;
      bright.params[Plugin::kBright] = 100;
      bright.params[Plugin::kAttack] = 1;
      const Audio normalOut = normal.play(1, {press(key)});
      const Audio brightOut = bright.play(1, {press(key)});
      highestGain = std::max(highestGain, loudestMoment(brightOut) / loudestMoment(normalOut));
      harshest = std::max(harshest, rms(above(brightOut, 5000)) / rms(brightOut));
      highestPeak = std::max(highestPeak, peak(brightOut));
    }
  }
  bench.expect(highestGain < gs::dbToGain(3) && highestPeak <= kPeakLimit,
               "full brightness adds almost no loudness",
               fmt("%+.1f dB against the default", toDb(highestGain)));
  bench.expect(harshest < 0.4, "full brightness never screams",
               fmt("everything above 5 kHz is %.1f dB under the whole", -toDb(harshest)));
}

// Overtones too high for the sample rate would fold back down and whistle under the chord.
static void checkNoFalseTones(Bench& bench) {
  double loudest = 0;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    for (int key : kKeysAcrossTheKeyboard) {
      const Chord chord = Plugin::chordFor(key, 0, 0, 0, Plugin::kSmooth, false, nullptr);
      if (chord.note[0] <= 80) {
        continue;
      }
      Player player(sound);
      player.params[Plugin::kBright] = 100;
      player.params[Plugin::kBass] = 0;
      player.params[Plugin::kAttack] = 100;
      const Audio out = player.play(1, {press(key)});
      loudest = std::max(loudest, rms(below(out, 300)) / rms(out));
    }
  }
  bench.expect(loudest < 0.01, "the highest chords have no false tones under them",
               fmt("%.0f dB", toDb(loudest)));
}

// How far the overtones of the lowest note stand above a plain saw's, where overtone number n has
// one nth of the level. Measured over a tenth of a second.
static double overtoneExcess(const std::vector<double>& samples, const Chord& chord, size_t from) {
  const size_t to = from + 4410;
  double strongestNote = 0;
  for (int i = 0; i < chord.n; ++i) {
    strongestNote =
        std::max(strongestNote, toneLevel(samples, hzOf(chord.note[i]), kRate, from, to));
  }
  double excess = 0;
  const double lowestHz = hzOf(chord.note[0]);
  for (int overtone = 2; overtone < 80; overtone += 1 + overtone / 8) {
    const double level = toneLevel(samples, lowestHz * overtone, kRate, from, to);
    excess = std::max(excess, overtone * level / strongestNote);
  }
  return excess;
}

// A ringing filter lifts one overtone well above the natural slope of the sound. Glass keys isn't
// tried, because it isn't made from saws.
static void checkNoFilterRings(Bench& bench) {
  const Chord chord = Plugin::chordFor(48, 0, 0, 0, Plugin::kSmooth, false, nullptr);
  double worst = 0;
  for (int sound : {Plugin::kSupersaw, Plugin::kPad, Plugin::kPluck}) {
    for (double brightness = 0; brightness <= 100; brightness += 12.5) {
      Player player(sound);
      player.params[Plugin::kBright] = brightness;
      player.params[Plugin::kBass] = 0;
      const Audio out = player.play(0.5, {press(48)});
      for (size_t from = 882; from < 17000; from += 4410) {
        worst = std::max(worst, overtoneExcess(out[0], chord, from));
      }
    }
  }
  bench.expect(
      worst < 5, "no filter ever rings, at any brightness",
      fmt("no overtone more than %.1f dB over a plain saw's, beating included", toDb(worst)));
}

static void checkSlammingBrightness(Bench& bench) {
  const Audio in = silence(2, 2, kRate);
  double worst = 0;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    auto params = defaults<Plugin>();
    params[Plugin::kSound] = sound;
    Run song;
    song.block = 64;
    song.bpm = 120;
    song.notes = {{0, 4, 60}};

    double loudestHeldStill = 0;
    for (double brightness : {0., 25., 50., 75., 100.}) {
      params[Plugin::kBright] = brightness;
      loudestHeldStill = std::max(loudestHeldStill, peak(run<Plugin>(in, params, song)));
    }

    int block = 0;
    song.automate = [&](double, std::vector<double>& moving) {
      moving[Plugin::kBright] = (block / 8) % 2 ? 100 : 0;
      ++block;
    };
    worst = std::max(worst, peak(run<Plugin>(in, params, song)) / loudestHeldStill);
  }
  bench.expect(worst < 1.26, "slamming Brightness up and down does not spike",
               fmt("%+.1f dB against holding it still", toDb(worst)));
}

// ---- Stuck notes ----

// Playback stops, and the note-offs never come.
static void checkStoppingEndsNotes(Bench& bench) {
  double afterwards = 0;
  int stuck = 0;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    Player player(sound);
    player.params[Plugin::kStrum] = 80;
    player.play(0.2, {press(60), press(64, 0.01), control(kSustainPedal, 1, 0.05)});
    player.playing = false;
    afterwards = std::max(afterwards, endLevel(player.play(1)));
    stuck += player.plugin.busyVoices();
  }
  bench.expect(afterwards < kSilent && stuck == 0,
               "stopping the song ends every note it was holding",
               fmt("%.0f dB, %d voices left", toDb(afterwards), stuck));
}

static constexpr int kDefaultChordVoices = 4;  // three notes and the bass

static void checkJumpingEndsOldNotes(Bench& bench) {
  Player player(Plugin::kPad);
  player.play(0.5, {press(60)});
  player.beat = 64;
  const Audio out = player.play(1, {press(65)});
  bench.expect(player.plugin.heldVoices() == kDefaultChordVoices && rms(out) > 0.02,
               "jumping to another part ends the old notes and keeps the new one");
}

static void checkJumpAfterBrokenPosition(Bench& bench) {
  Player player(Plugin::kPad);
  player.play(0.5, {press(60)});
  player.beat = NAN;
  player.play(0.1);
  const int heldThrough = player.plugin.heldVoices();
  player.beat = 64;
  player.play(1);
  bench.expect(heldThrough == kDefaultChordVoices && player.plugin.heldVoices() == 0,
               "a position that isn't a number changes nothing, and a jump after it is noticed");
}

static void checkJumpAfterBrokenTempo(Bench& bench) {
  Player player(Plugin::kPad);
  player.play(0.5, {press(60)});
  player.bpm = NAN;
  player.play(0.1);
  player.bpm = 120;
  player.beat = 64;
  player.play(1);
  bench.expect(player.plugin.heldVoices() == 0,
               "a jump after a tempo that isn't a number is noticed");
}

static void checkLivePlaying(Bench& bench) {
  Player player(Plugin::kPad);
  player.playing = false;
  const double starting = rms(player.play(1, {press(60)}), 22050);
  const double held = rms(player.play(1));
  player.playing = true;
  const double heldAsSongStarts = rms(player.play(1));
  const double afterwards = endLevel(player.play(1, {letGo(60)}));
  bench.expect(starting > 0.05 && held > 0.05 && heldAsSongStarts > 0.05 && afterwards < kSilent,
               "live playing works with the song stopped, and carries on when it starts");
}

static void checkStoppingKeepsLiveChord(Bench& bench) {
  Player player(Plugin::kPad);
  player.playing = false;
  player.play(0.5, {press(60)});
  player.playing = true;
  player.play(0.5, {press(65)});
  player.playing = false;
  const double liveChord = endLevel(player.play(2));
  bench.expect(
      liveChord > 0.03 && player.plugin.heldVoices() == kDefaultChordVoices,
      "stopping ends the song's notes but not a chord you began yourself while it was stopped");
}

static void checkChangesUnderHeldChord(Bench& bench) {
  double largestChange = 0;
  double afterwards = 0;
  int stuck = 0;
  for (int which : {Plugin::kKey, Plugin::kScale, Plugin::kSound, Plugin::kSize, Plugin::kVoicing,
                    Plugin::kStrum, Plugin::kBass}) {
    for (double value : {Plugin::kParams[which].min, Plugin::kParams[which].max}) {
      Player steady;
      Player changed;
      steady.play(0.5, {press(64)});
      changed.play(0.5, {press(64)});
      changed.params[which] = value;
      largestChange = std::max(largestChange, largestDifference(steady.play(1), changed.play(1)));
      afterwards = std::max(afterwards, endLevel(changed.play(1, {letGo(64)})));
      stuck += changed.plugin.busyVoices();
    }
  }
  bench.expect(largestChange < 1e-9,
               "changing key, scale or sound under a held chord does not disturb it");
  bench.expect(stuck == 0 && afterwards < kSilent, "and that chord still stops when you let go",
               fmt("%d voices left", stuck));
}

// One key hammered for two seconds, sometimes without letting go in between.
static std::vector<KeyEvent> hammeredKey() {
  std::vector<KeyEvent> keys;
  for (int i = 0; i < 100; ++i) {
    keys.push_back(press(60, i * 0.02));
    if (i % 3) {
      keys.push_back(letGo(60, i * 0.02 + 0.01));
    }
  }
  keys.push_back(letGo(60, 2.0));
  return keys;
}

// With a long release, so that a pile-up would show.
static void checkHammeringOneKey(Bench& bench) {
  double highestGain = 0;
  double afterwards = 0;
  int mostVoices = 0;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    Player single(sound);
    single.params[Plugin::kRelease] = 3000;
    const double oneChord = loudestMoment(single.play(1, {press(60)}));

    Player player(sound);
    player.params[Plugin::kRelease] = 3000;
    highestGain = std::max(highestGain, loudestMoment(player.play(2.1, hammeredKey())) / oneChord);
    mostVoices = std::max(mostVoices, player.mostVoices);
    afterwards = std::max(afterwards, endLevel(player.play(6)));
  }
  // A pluck fades within the 200 ms measured, so a stream of fresh ones is fairly a little louder
  // than one.
  bench.expect(highestGain < gs::dbToGain(3) && mostVoices <= 8 && afterwards < kSilent,
               "hammering one key 50 times a second never piles up",
               fmt("%+.1f dB, %d voices at most", toDb(highestGain), mostVoices));
}

// The newest chord must still sound, and nothing may hang.
static void checkMoreNotesThanVoices(Bench& bench) {
  static const int kKeys[] = {48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 72};
  Player player(Plugin::kGlass);
  player.params[Plugin::kSize] = 2;
  player.params[Plugin::kVoicing] = Plugin::kClose;
  player.params[Plugin::kBass] = 0;
  std::vector<KeyEvent> keys;
  for (int i = 0; i < int(std::size(kKeys)); ++i) {
    keys.push_back(press(kKeys[i], i * 0.1));
  }
  const Audio out = player.play(2.4, keys);
  const int mostVoices = player.mostVoices;

  const Chord newest = Plugin::chordFor(72, 0, 0, 2, Plugin::kClose, false, nullptr);
  double weakest = 1e9;
  for (int i = 0; i < newest.n; ++i) {
    weakest = std::min(weakest, toneLevel(out[0], hzOf(newest.note[i]), kRate, 61740, 83790));
  }

  const double afterwards = endLevel(player.play(2, letGoOfEverything()));
  bench.expect(mostVoices == Plugin::kVoices && weakest > 0.005 &&
                   player.plugin.busyVoices() == 0 && afterwards < kSilent,
               "with more notes than voices, the newest chord is heard and nothing hangs",
               fmt("%d voices, its weakest note %.0f dB", mostVoices, toDb(weakest)));
}

static void checkPedalAndAllNotesOff(Bench& bench) {
  Player player(Plugin::kPad);
  player.play(0.6, {control(kSustainPedal, 1), press(60, 0.1), letGo(60, 0.3)});
  const double held = rms(player.play(1));
  const double pedalUp = endLevel(player.play(1, {control(kSustainPedal, 0)}));
  player.play(0.5, {press(60), press(64, 0.1)});
  const double allOff = endLevel(player.play(1, {control(kAllNotesOff, 0)}));
  bench.expect(held > 0.05 && pedalUp < kSilent && allOff < kSilent,
               "the pedal holds a chord and lets it go, and All notes off works");
}

// ---- Clicks ----

// On a dark sound a click is the only thing up high, so everything is compared with a chord
// starting gently.
struct ClickMeter {
  double worst = 0;
  const char* worstCase = "";

  static double treble(const Audio& audio) { return peak(above(audio, 6000)); }

  void measure(const Audio& audio, double plainTreble, const char* name) {
    const double ratio = treble(audio) / std::max(plainTreble, 3e-4);
    if (ratio > worst) {
      worst = ratio;
      worstCase = name;
    }
  }
};

struct DarkPlayer : Player {
  explicit DarkPlayer(int sound) : Player(sound) {
    params[Plugin::kBright] = 0;
    params[Plugin::kAttack] = 60;
    params[Plugin::kRelease] = 200;
  }
};

static const std::vector<KeyEvent>& fourChords() {
  static const std::vector<KeyEvent> keys = {press(60), press(62), press(64), press(67)};
  return keys;
}

static Audio playRetriggering(int sound) {
  std::vector<KeyEvent> keys;
  for (int i = 0; i < 12; ++i) {
    keys.push_back(press(60, i * 0.083));
  }
  return DarkPlayer(sound).play(1.5, keys);
}

static constexpr int kStealingChords = 24;

static Audio playStealingVoices(int sound) {
  DarkPlayer player(sound);
  player.params[Plugin::kSize] = 2;
  std::vector<KeyEvent> keys;
  for (int i = 0; i < kStealingChords; ++i) {
    keys.push_back(press(48 + i, i * 0.053));
  }
  return player.play(1.5, keys);
}

// The chords of playStealingVoices reach higher than the plain ones, so they are compared with
// themselves, each played alone.
static double plainStealingTreble(int sound) {
  double loudest = 0;
  for (int i = 0; i < kStealingChords; ++i) {
    DarkPlayer player(sound);
    player.params[Plugin::kSize] = 2;
    loudest = std::max(loudest, ClickMeter::treble(player.play(0.4, {press(48 + i)})));
  }
  return loudest;
}

static Audio playStopping(int sound) {
  DarkPlayer player(sound);
  Audio out = player.play(0.5, fourChords());
  player.playing = false;
  const Audio stopped = player.play(0.5);
  for (int c = 0; c < 2; ++c) {
    out[c].insert(out[c].end(), stopped[c].begin(), stopped[c].end());
  }
  return out;
}

static Audio playAllSoundOff(int sound) {
  std::vector<KeyEvent> keys = fourChords();
  keys.push_back(control(kAllSoundOff, 0, 0.5));
  return DarkPlayer(sound).play(1, keys);
}

static Audio playShortestRelease(int sound) {
  DarkPlayer player(sound);
  player.params[Plugin::kRelease] = 20;
  std::vector<KeyEvent> keys = fourChords();
  for (const KeyEvent& chord : fourChords()) {
    keys.push_back(letGo(chord.note, 0.5));
  }
  return player.play(1, keys);
}

static void checkClicks(Bench& bench) {
  ClickMeter meter;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    const double plain = ClickMeter::treble(DarkPlayer(sound).play(1, fourChords()));
    meter.measure(playRetriggering(sound), plain, "retriggering");
    meter.measure(playStealingVoices(sound), plainStealingTreble(sound), "stealing voices");
    meter.measure(playStopping(sound), plain, "stopping");
    meter.measure(playAllSoundOff(sound), plain, "all sound off");
    meter.measure(playShortestRelease(sound), plain, "the shortest release");
  }
  bench.expect(meter.worst < 2, "no clicks from retriggering, stealing, stopping or letting go",
               fmt("at worst %.1f times a plain chord, %s", meter.worst, meter.worstCase));
}

// ---- Everything at once ----

// Random things to do to a player. The order of the picks decides what is played.
class Chaos {
public:
  void disturb(Player& player) {
    if (oneIn(4)) {
      player.params = preset<Plugin>(pick(kNumPresets));
    } else {
      moveOneKnob(player);
    }
    if (oneIn(8)) {
      player.playing = !player.playing;
    }
    if (oneIn(8)) {
      player.beat = pick(64);
    }
  }

  std::vector<KeyEvent> events() {
    std::vector<KeyEvent> keys;
    const int count = pick(12);
    for (int i = 0; i < count; ++i) {
      keys.push_back(event());
    }
    return keys;
  }

private:
  int pick(int count) { return int(mRng() % unsigned(count)); }
  bool oneIn(int count) { return pick(count) == 0; }

  void moveOneKnob(Player& player) {
    const int which = pick(Plugin::kNumParams);
    const gs::Param& param = Plugin::kParams[which];
    const double value = param.min + pick(5) / 4.0 * (param.max - param.min);
    player.params[which] = param.kind == gs::Param::Knob ? value : std::round(value);
  }

  // Six in ten are key presses and two are releases, so many notes never get a note-off.
  KeyEvent event() {
    const int kind = pick(10);
    const double seconds = pick(100) * 0.001;
    if (kind == 9) {
      return control(kSustainPedal, pick(101) / 100.0, seconds);
    }
    const int note = 30 + pick(70);
    if (kind == 8) {
      return {seconds, Event::Bend, note, pick(3) - 1.0};
    }
    return {seconds, kind < 6 ? Event::On : Event::Off, note, pick(101) / 100.0};
  }

  std::mt19937 mRng{11};
};

// Random keys, missing note-offs, knobs, presets, stops and jumps. Then one stop.
static void checkChaos(Bench& bench) {
  Chaos chaos;
  double highestPeak = 0;
  double afterwards = 0;
  int stuck = 0;
  bool allFinite = true;
  for (int round = 0; round < 12; ++round) {
    Player player(round % kNumSounds);
    player.params[Plugin::kOutput] = 0;
    for (int i = 0; i < 40; ++i) {
      chaos.disturb(player);
      const Audio out = player.play(0.1, chaos.events());
      highestPeak = std::max(highestPeak, peak(out));
      allFinite &= finite(out);
    }
    // Let go of live keys, and stop the song for the rest.
    player.params[Plugin::kRelease] = 3000;
    player.playing = false;
    std::vector<KeyEvent> keys = letGoOfEverything();
    keys.push_back(control(kSustainPedal, 0));
    afterwards = std::max(afterwards, endLevel(player.play(7, keys)));
    stuck += player.plugin.busyVoices();
  }
  bench.expect(allFinite && highestPeak <= kPeakLimit && afterwards < 1e-6 && stuck == 0,
               "random playing, knobs, stops and jumps never spike or leave a note behind",
               fmt("peak %.1f dB, %d voices left", toDb(highestPeak), stuck));
}

static void pluginTests(Bench& bench) {
  checkEveryChord(bench);
  checkSmoothMovesLess(bench);

  checkHeardNotes(bench);
  checkWidth(bench);
  checkStrum(bench);
  checkPresetsMatchInLoudness(bench);

  checkEveryKeyHeldAtOnce(bench);
  checkFullBrightness(bench);
  checkNoFalseTones(bench);
  checkNoFilterRings(bench);
  checkSlammingBrightness(bench);

  checkStoppingEndsNotes(bench);
  checkJumpingEndsOldNotes(bench);
  checkJumpAfterBrokenPosition(bench);
  checkJumpAfterBrokenTempo(bench);
  checkLivePlaying(bench);
  checkStoppingKeepsLiveChord(bench);
  checkChangesUnderHeldChord(bench);
  checkHammeringOneKey(bench);
  checkMoreNotesThanVoices(bench);

  checkClicks(bench);
  checkPedalAndAllNotesOff(bench);
  checkChaos(bench);
}

static void pluginDemos(Bench&) {}
