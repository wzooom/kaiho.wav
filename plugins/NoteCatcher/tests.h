#pragma once
#include <ctime>
#include <map>
#include <thread>

using NC = NoteCatcherDSP;
using Changes = std::vector<std::pair<int, double>>;
using Bytes = std::vector<std::uint8_t>;

static constexpr double kRate = 44100;

// ---- Made-up players: a few overtones, with whatever pitch and loudness a test needs ----

enum Sound { kHum, kReed, kPluck, kVoice };

struct Player {
  Sound sound = kReed;
  double level = 0.2;
  double vibrato = 0;  // semitones each side
  double slide = 0;    // seconds taken to reach a note from the one before
  double glide = 0;    // the same, but quick at first and then slower, as voices do: seconds
                       // until about a third of the way is left
  double tuning = 0;   // semitones
  double wander = 0;   // semitones that each note misses by, up and down in turn
  double bpm = 120;
  double startBeat = 0;  // where in the song the sound starts
  double sampleRate = kRate;
};

static double overtone(Sound sound, int number, double hz) {
  switch (sound) {
    case kHum:
      return number == 1 ? 1 : number == 2 ? 0.25 : number == 3 ? 0.08 : 0;
    case kReed:
      return 1.0 / number;
    case kPluck:
      return 1.0 / (number * std::sqrt(number));
    case kVoice:
      break;
  }
  // Roughly an "ah": strongest around 700 and 1100 Hz.
  const double first = (number * hz - 700) / 180;
  const double second = (number * hz - 1100) / 220;
  return 0.35 / number + 0.7 * std::exp(-first * first) + 0.45 * std::exp(-second * second);
}

static double loudnessAt(Sound sound, double t, double length) {
  const double attack = sound == kPluck ? 0.003 : sound == kVoice ? 0.03 : 0.01;
  const double body = sound == kPluck ? std::exp(-t * 3) : 1;
  return body * gs::smoothstep(t / attack) * gs::smoothstep((length - t) / 0.02);
}

static void playNote(Audio& audio, const Player& player, const Note& note, int previous) {
  const double secondsPerBeat = 60 / player.bpm;
  const double start = (note.beat - player.startBeat) * secondsPerBeat;
  const double length = note.length * secondsPerBeat;
  const size_t first = size_t(std::max(0.0, start * player.sampleRate));
  const double base = 440 * std::exp2((note.note - 69) / 12.0);
  double phase = 0;
  for (size_t i = 0; i < size_t(length * player.sampleRate); ++i) {
    if (first + i >= audio[0].size())
      break;
    const double t = i / player.sampleRate;
    double pitch = note.note + player.tuning;
    if (previous && t < player.slide)
      pitch += (previous - note.note) * (1 - t / player.slide);
    if (previous && player.glide > 0)
      pitch += (previous - note.note) * std::exp(-t / player.glide);
    pitch += player.vibrato * std::sin(2 * gs::kPi * 5.5 * t);
    phase += 440 * std::exp2((pitch - 69) / 12) / player.sampleRate;
    double y = 0;
    for (int k = 1; k <= 30 && k * base < 9000; ++k) {
      y += overtone(player.sound, k, base) * std::sin(2 * gs::kPi * k * phase);
    }
    y *= player.level * note.velocity * loudnessAt(player.sound, t, length);
    for (auto& channel : audio)
      channel[first + i] += y;
  }
}

static Audio play(const Player& player, const std::vector<Note>& tune, double seconds) {
  Audio audio = silence(2, seconds, player.sampleRate);
  int previous = 0;
  Player now = player;
  for (const Note& note : tune) {
    now.wander = -now.wander;
    now.tuning = player.tuning + now.wander;
    playNote(audio, now, note, previous);
    previous = note.note;
  }
  return audio;
}

// ---- Tunes ----

static std::vector<Note> tuneOf(const std::vector<int>& pitches, double from, double every,
                                double length) {
  std::vector<Note> tune;
  for (size_t i = 0; i < pitches.size(); ++i) {
    tune.push_back({from + i * every, length, pitches[i], 0.8});
  }
  return tune;
}

static const std::vector<int> kEight = {60, 64, 67, 65, 62, 71, 69, 60};

// ---- An independent reader for MIDI files, written from the file format, not from our writer ----

struct ReadNote {
  double start, length;  // beats from the start of the file
  int pitch, velocity;
};

struct ReadFile {
  bool isGood = false;
  double bpm = 0;
  double length = 0;  // beats
  std::vector<ReadNote> notes;
};

class MidiReader {
public:
  static ReadFile read(const Bytes& bytes) { return MidiReader(bytes).file(); }

private:
  explicit MidiReader(const Bytes& bytes) : mBytes(bytes) {}

  int byte() {
    if (mAt >= mBytes.size()) {
      mIsBroken = true;
      return 0;
    }
    return mBytes[mAt++];
  }

  long big(int count) {
    long value = 0;
    while (count-- > 0)
      value = value * 256 + byte();
    return value;
  }

  long variable() {
    long value = 0;
    for (int i = 0; i < 4; ++i) {
      const int next = byte();
      value = value * 128 + next % 128;
      if (next < 128)
        return value;
    }
    mIsBroken = true;
    return 0;
  }

  bool says(const char* word) {
    bool same = true;
    for (; *word; ++word)
      same &= byte() == *word;
    return same;
  }

  ReadFile file() {
    ReadFile result;
    bool good = says("MThd") && big(4) == 6 && big(2) == 0 && big(2) == 1;
    const double division = double(big(2));
    good = good && says("MTrk") && division > 0;
    const long length = big(4);
    if (!good || mBytes.size() != 22 + size_t(length))
      return result;
    result.isGood = track(result, division) && !mIsBroken && mAt == mBytes.size();
    return result;
  }

  bool track(ReadFile& result, double division) {
    std::map<int, ReadNote> sounding;
    double now = 0;
    while (!mIsBroken) {
      now += variable() / division;
      const int status = byte();
      if (status == 0xFF) {
        const int kind = byte();
        const long size = variable();
        if (kind == 0x2F) {
          result.length = now;
          return size == 0 && sounding.empty();
        }
        const long value = big(int(size));
        if (kind == 0x51)
          result.bpm = 6e7 / value;
        continue;
      }
      const int pitch = byte();
      const int velocity = byte();
      if (pitch > 127 || velocity > 127)
        return false;
      if (status == 0x90 && velocity > 0) {
        if (sounding.count(pitch))
          return false;
        sounding[pitch] = {now, 0, pitch, velocity};
      } else if (status == 0x80 || status == 0x90) {
        if (!sounding.count(pitch))
          return false;
        ReadNote note = sounding[pitch];
        note.length = now - note.start;
        result.notes.push_back(note);
        sounding.erase(pitch);
      } else {
        return false;
      }
    }
    return false;
  }

  const Bytes& mBytes;
  size_t mAt = 0;
  bool mIsBroken = false;
};

// ---- Catching ----

static std::vector<double> with(const Changes& changes) {
  auto params = defaults<NC>();
  for (auto& change : changes)
    params[change.first] = change.second;
  return params;
}

static void finishWork(NC& plugin, const std::vector<double>& params) {
  plugin.finish(params.data());
}

struct Scenario {
  std::unique_ptr<NC> plugin = std::make_unique<NC>();
  std::vector<double> params = with({});
  Run host;

  explicit Scenario(const Player& player = {}) {
    host.sr = player.sampleRate;
    host.bpm = player.bpm;
    host.startBeat = player.startBeat;
    plugin->reset(host.sr, host.block);
  }
  const catcher::Caught& hear(const Audio& audio) {
    stream(*plugin, audio, params, host);
    host.startBeat += audio[0].size() * host.bpm / 60 / host.sr;
    return result();
  }
  // As when the song is stopped. The sound that is left over is silent.
  void stop() {
    host.playing = false;
    stream(*plugin, silence(2, 0.05, host.sr), params, host);
    host.playing = true;
  }
  const catcher::Caught& result() {
    finishWork(*plugin, params);
    return plugin->listener().caught();
  }
  const catcher::Caught& set(int param, double value) {
    params[param] = value;
    return result();
  }
};

// ---- Scoring ----

struct Marks {
  int right = 0, wanted = 0, extra = 0;
  double latest = 0;  // the worst start, in milliseconds
};

static Marks compare(const std::vector<catcher::Note>& got, const std::vector<Note>& wanted,
                     double bpm, int moved = 0) {
  Marks marks;
  marks.wanted = int(wanted.size());
  std::vector<bool> used(got.size(), false);
  for (const Note& want : wanted) {
    for (size_t i = 0; i < got.size(); ++i) {
      const double late = std::abs(got[i].start - want.beat) * 60000 / bpm;
      if (used[i] || got[i].pitch != want.note + moved || late > 100)
        continue;
      used[i] = true;
      marks.latest = std::max(marks.latest, late);
      ++marks.right;
      break;
    }
  }
  marks.extra = int(got.size()) - marks.right;
  return marks;
}

static std::string describe(const Marks& marks) {
  return fmt("%d of %d notes, %d extra, starts within %.0f ms", marks.right, marks.wanted,
             marks.extra, marks.latest);
}

static bool isRight(const Marks& marks, double allowedMs = 30) {
  return marks.right == marks.wanted && marks.extra == 0 && marks.latest < allowedMs;
}

static Audio render(const Player& player, const std::vector<Note>& tune, double noiseLevel = 0) {
  const double beats = tune.back().beat + tune.back().length + 1 - player.startBeat;
  const double seconds = beats * 60 / player.bpm;
  Audio audio = play(player, tune, seconds);
  if (noiseLevel > 0)
    mix(audio, noise(seconds, player.sampleRate, noiseLevel));
  return audio;
}

struct Totals {
  double shortest = 80;  // the Shortest note setting
  Marks marks;
  double leastClear = 1;
  bool isGood = true;

  void add(const Player& player, const std::vector<Note>& tune, double noiseLevel = 0,
           double allowedMs = 30) {
    Scenario scenario(player);
    scenario.params[NC::kShortest] = shortest;
    const auto& caught = scenario.hear(render(player, tune, noiseLevel));
    const Marks one = compare(caught.notes, tune, player.bpm);
    marks.right += one.right;
    marks.wanted += one.wanted;
    marks.extra += one.extra;
    marks.latest = std::max(marks.latest, one.latest);
    leastClear = std::min(leastClear, caught.clear);
    isGood = isGood && isRight(one, allowedMs) && !caught.soundsUnclear;
  }
  std::string detail() const { return describe(marks) + fmt(", %.0f%% clear", 100 * leastClear); }
};

static std::vector<Note> eightNotes(int moved = 0, double from = 33, double every = 1,
                                    double length = 0.9) {
  std::vector<int> pitches = kEight;
  for (int& pitch : pitches)
    pitch += moved;
  return tuneOf(pitches, from, every, length);
}

static Player playerAtBar9(Sound sound = kReed) {
  Player player;
  player.sound = sound;
  player.startBeat = 32;
  return player;
}

static constexpr Sound kSounds[] = {kHum, kReed, kPluck, kVoice};

// ---- What it must never do: change the sound ----

static void testSoundUntouched(Bench& t) {
  bool same = true;
  for (double rate : {44100.0, 48000.0, 96000.0}) {
    for (int channels : {1, 2}) {
      for (int block : {1, 64, 777, 4096}) {
        Audio in = noise(0.3, rate, 0.9);
        in.resize(channels);
        Run host;
        host.sr = rate;
        host.block = block;
        same = same && run<NC>(in, with({}), host) == in;
      }
    }
  }
  t.expect(same, "the sound comes out identical, bit for bit, while it is catching");

  // The host may hand over the same memory for sound in and sound out.
  Audio in = noise(0.1, kRate, 0.9);
  Audio inPlace = in;
  double* both[2] = {inPlace[0].data(), inPlace[1].data()};
  const auto params = with({});
  NC plugin;
  plugin.reset(kRate, 4410);
  plugin.process({both, both, 2, 4410, params.data(), {120, 0, true}, nullptr, 0});
  t.expect(inPlace == in, "also when it works in place");
}

// ---- Hearing ----

static void testMainJob(Bench& t) {
  const Player player = playerAtBar9();
  const auto tune = eightNotes();
  Scenario scenario(player);
  const auto& caught = scenario.hear(render(player, tune));
  const Marks marks = compare(caught.notes, tune, 120);
  t.expect(isRight(marks) && !caught.soundsUnclear, "eight notes come back in the right places",
           describe(marks));
  t.expect(caught.firstBar == 9 && caught.lastBar == 11, "and it says where to drop them",
           scenario.plugin->listener().message());

  const ReadFile file = MidiReader::read(scenario.plugin->listener().midiFile());
  bool same = file.isGood && file.notes.size() == tune.size();
  double latest = 0;
  double wrongLength = 0;
  for (size_t i = 0; same && i < tune.size(); ++i) {
    same = file.notes[i].pitch == tune[i].note;
    latest = std::max(latest, 500 * std::abs(file.notes[i].start + 32 - tune[i].beat));
    wrongLength = std::max(wrongLength, 500 * std::abs(file.notes[i].length - tune[i].length));
  }
  t.expect(same && latest < 30 && wrongLength < 60,
           "the MIDI file holds the same notes, from the bar line before the first",
           fmt("starts within %.0f ms, lengths within %.0f ms", latest, wrongLength));
  t.expect(std::abs(file.bpm - 120) < 0.01 && file.length == 12,
           "with the tempo of the song, and whole bars",
           fmt("%.2f BPM, %.0f beats", file.bpm, file.length));
}

static void testCutOutNotes(Bench& t) {
  const Player player = playerAtBar9();
  auto tune = eightNotes();
  Audio audio = render(player, tune);
  // Beats 36 to 38, where the fourth and fifth notes are, cut out of the region.
  for (auto& channel : audio)
    std::fill_n(channel.begin() + size_t(1.98 * kRate), kRate, 0.0);
  tune.erase(tune.begin() + 3, tune.begin() + 5);
  Scenario scenario(player);
  const Marks marks = compare(scenario.hear(audio).notes, tune, 120);
  t.expect(isRight(marks), "notes cut out of the track are not caught", describe(marks));
}

static void testRatesAndTempos(Bench& t) {
  Totals rates;
  for (double rate : {44100.0, 48000.0, 88200.0, 96000.0}) {
    Player player = playerAtBar9();
    player.sampleRate = rate;
    rates.add(player, eightNotes());
  }
  t.expect(rates.isGood, "at 44.1, 48, 88.2 and 96 kHz", rates.detail());

  Totals tempos;
  for (double bpm : {5.0, 40.0, 174.0, 999.0}) {
    Player player = playerAtBar9();
    player.bpm = bpm;
    const double every = bpm / 120;  // half a second, whatever the tempo
    tempos.add(player, eightNotes(0, 33, every, 0.9 * every));
  }
  t.expect(tempos.isGood, "from 5 to 999 BPM", tempos.detail());

  const Player player = playerAtBar9();
  const Audio audio = render(player, eightNotes());
  std::vector<Bytes> files;
  for (int block : {1, 32, 500, 4096}) {
    Scenario scenario(player);
    scenario.host.block = block;
    scenario.hear(audio);
    files.push_back(scenario.plugin->listener().midiFile());
  }
  bool same = true;
  for (const Bytes& file : files)
    same = same && file == files.front() && !file.empty();
  t.expect(same, "the same file at any buffer size");
}

static void testPlayingStyles(Bench& t) {
  Totals plain, vibrato, legato, tuning, wandering;
  for (Sound sound : kSounds) {
    Player player = playerAtBar9(sound);
    plain.add(player, eightNotes());
    legato.add(player, eightNotes(0, 33, 1, 1));
    legato.add(player, eightNotes(0, 33, 0.25, 0.25));
    for (double off : {-0.4, 0.2, 0.4}) {
      player.tuning = off;
      tuning.add(player, eightNotes());
    }
    player.tuning = 0.35;
    player.wander = 0.2;
    wandering.add(player, eightNotes());
    player.tuning = 0;
    player.wander = 0;
    for (double depth : {0.3, 0.5, 0.8}) {
      player.vibrato = depth;
      vibrato.add(player, eightNotes(0, 33, 1, 0.95));
    }
  }
  t.expect(plain.isGood, "humming, reeds, plucks and voices", plain.detail());
  t.expect(legato.isGood, "notes joined together, down to 125 ms each", legato.detail());
  t.expect(vibrato.isGood, "vibrato up to 0.8 semitones each way", vibrato.detail());
  t.expect(tuning.isGood, "a recording up to 40 cents sharp or flat", tuning.detail());
  t.expect(wandering.isGood, "a singer 35 cents sharp who misses by 20 more either way",
           wandering.detail());

  Totals slides;
  for (Sound sound : {kHum, kReed, kPluck}) {
    Player player = playerAtBar9(sound);
    for (double slide : {0.05, 0.1, 0.2}) {
      player.slide = slide;
      slides.add(player, eightNotes(0, 33, 1, 1), 0, 100);
    }
  }
  t.expect(slides.isGood, "slides of 50 to 200 ms, starting somewhere in the slide",
           slides.detail());
}

// Voices rarely land on a note. They start on the last one and slide.
static const std::vector<int> kSteps = {57, 60, 64, 62, 60, 57, 60, 62, 64, 67, 64, 60};
static const std::vector<int> kLeaps = {69, 72, 76, 64, 72, 69, 67, 74, 76, 74, 71, 67};

static void testSlidingIn(Bench& t) {
  Totals glides, slides;
  for (Sound sound : kSounds) {
    for (double every : {0.4, 0.5, 1.0}) {
      for (double gap : {0.06, 0.12}) {
        for (double vibrato : {0.0, 0.2}) {
          Player player = playerAtBar9(sound);
          player.vibrato = vibrato;
          for (double seconds : {0.02, 0.035}) {
            player.glide = seconds;
            glides.add(player, tuneOf(kSteps, 33, every, every - gap), 0, 25);
            // In a shorter note, an octave takes too much of it to say where it was going.
            if (every >= 0.5)
              glides.add(player, tuneOf(kLeaps, 33, every, every - gap), 0, 25);
          }
          player.glide = 0;
          player.slide = 0.05;
          slides.add(player, tuneOf(kLeaps, 33, every, every - gap), 0, 25);
          // An octave in 100 ms is too fast to hear a pitch in, so only the steps are this slow.
          player.slide = 0.1;
          slides.add(player, tuneOf(kSteps, 33, every, every - gap), 0, 25);
        }
      }
    }
  }
  for (Sound sound : kSounds) {
    // About 200 ms to settle, with vibrato that holds it still for a moment on the way.
    Player slow = playerAtBar9(sound);
    slow.glide = 0.07;
    slow.vibrato = 0.1;
    glides.add(slow, tuneOf(kSteps, 33, 1, 0.92), 0, 25);
  }
  t.expect(glides.isGood, "a note that slides in after a gap starts where its sound does",
           glides.detail());
  t.expect(slides.isGood, "and so does one with a steady slide of 50 or 100 ms", slides.detail());

  // Late by just over half of what would put them on the next sixteenth.
  Player player = playerAtBar9(kVoice);
  player.glide = 0.035;
  const auto onTheBeat = tuneOf(kSteps, 33, 0.75, 0.6);
  auto late = onTheBeat;
  for (Note& note : late)
    note.beat += 0.07;
  Scenario scenario(player);
  scenario.hear(render(player, late));
  const Marks marks = compare(scenario.set(NC::kGrid, 3).notes, onTheBeat, 120);
  t.expect(isRight(marks, 1), "Snap to grid puts sliding notes on the right sixteenth",
           describe(marks));
}

static void testNotSlides(Bench& t) {
  // After each gap, a real quick note on the way to a longer one.
  const int quickOnes[] = {60, 64, 65, 69, 67, 62};
  const int longOnes[] = {62, 65, 60, 67, 71, 60};
  Totals quick, legato;
  Marks falls;
  quick.shortest = 30;
  for (Sound sound : kSounds) {
    for (double length : {0.14, 0.18, 0.24, 0.3}) {
      std::vector<Note> tune;
      for (int i = 0; i < 6; ++i) {
        const double beat = 33 + i * 1.5;
        tune.push_back({beat, length, quickOnes[i], 0.8});
        tune.push_back({beat + length, 1.1, longOnes[i], 0.8});
      }
      Player player = playerAtBar9(sound);
      quick.add(player, tune);
      player.vibrato = 0.3;
      quick.add(player, tune);
      legato.add(player, tuneOf(kSteps, 33, 2 * length, 2 * length));
    }
    Player wide = playerAtBar9(sound);
    wide.vibrato = 0.5;
    legato.add(wide, tuneOf(kSteps, 33, 0.3, 0.3), 0, 45);
    legato.add(wide, tuneOf(kSteps, 33, 0.4, 0.4), 0, 45);
  }
  t.expect(quick.isGood, "a real note of 70 to 150 ms before a longer one is not a slide",
           quick.detail());
  t.expect(legato.isGood, "nor are quick joined notes with vibrato", legato.detail());

  // The player slides down three semitones in 100 ms at the end of every note.
  for (Sound sound : {kHum, kReed}) {
    Player player = playerAtBar9(sound);
    player.slide = 0.1;
    std::vector<Note> played, wanted;
    for (int i = 0; i < 6; ++i) {
      const Note note = {33 + i * 2.0, 1, kSteps[i], 0.8};
      wanted.push_back(note);
      played.push_back(note);
      played.push_back({note.beat + 1, 0.2, note.note - 3, 0.8});
    }
    Scenario scenario(player);
    const Marks marks = compare(scenario.hear(render(player, played)).notes, wanted, 120);
    falls.right += marks.right;
    falls.wanted += marks.wanted;
    falls.extra += marks.extra;
    falls.latest = std::max(falls.latest, marks.latest);
  }
  t.expect(isRight(falls), "falling off the end of a note adds no note", describe(falls));

  // Ten seconds that never rest on a note. No right answer, but one long note is a wrong one.
  Player restless = playerAtBar9();
  restless.slide = 0.3;
  std::vector<int> turns;
  for (int i = 0; i < 50; ++i)
    turns.push_back(i % 2 ? 67 : 60);
  Scenario scenario(restless);
  double longest = 0;
  const auto& caught = scenario.hear(render(restless, tuneOf(turns, 33, 0.4, 0.4)));
  for (const auto& note : caught.notes)
    longest = std::max(longest, note.length / 2);
  t.expect(caught.notes.size() > 15 && longest < 1, "one slide after another is not one long note",
           fmt("%d notes, the longest %.1f seconds", int(caught.notes.size()), longest));
}

static void testRange(Bench& t) {
  Totals bass, octaves, repeated, quiet;
  const std::vector<int> bassline = {28, 28, 31, 33, 35, 28, 26, 40};
  const std::vector<int> leaps = {48, 60, 72, 60, 48, 72, 36, 48};
  const std::vector<int> again = {60, 60, 60, 62, 62, 62, 60, 60};
  for (Sound sound : kSounds) {
    const Player player = playerAtBar9(sound);
    bass.add(player, tuneOf(bassline, 33, 0.5, 0.45));
    octaves.add(player, tuneOf(leaps, 33, 0.5, 0.45));
    for (int moved : {-36, -24, -12, 12, 24})
      octaves.add(player, eightNotes(moved));
    repeated.add(player, tuneOf(again, 33, 0.5, 0.45));
    Player quietPlayer = player;
    quietPlayer.level = 0.01;
    quiet.add(quietPlayer, eightNotes(), 0.001);
    quiet.add(quietPlayer, eightNotes(), 0.003);
  }
  t.expect(bass.isGood, "bass notes down to the low D of a bass", bass.detail());
  t.expect(octaves.isGood, "no wrong octaves, from C1 to B6", octaves.detail());
  t.expect(repeated.isGood, "the same note played again is a new note", repeated.detail());
  t.expect(quiet.isGood, "a melody 26 dB quieter, with hiss 10 and 20 dB under it", quiet.detail());
}

// ---- Knowing its limits ----

static Audio chords(Sound sound, const std::vector<std::vector<int>>& progression) {
  Audio audio = silence(2, 8, kRate);
  Player player;
  player.sound = sound;
  double beat = 0;
  for (const auto& chord : progression) {
    for (int note : chord)
      mix(audio, play(player, {{beat, 3.8, note, 0.7}}, 8));
    beat += 4;
  }
  return audio;
}

static void expectUnclear(Bench& t, const char* what, const std::vector<Audio>& sounds) {
  double most = 0;
  bool allUnclear = true;
  for (const Audio& audio : sounds) {
    Scenario scenario;
    const auto& caught = scenario.hear(audio);
    allUnclear = allUnclear && caught.soundsUnclear;
    most = std::max(most, caught.clear);
  }
  t.expect(allUnclear, what, fmt("%.0f%% clear at most", 100 * most));
}

static void testUnclearSounds(Bench& t) {
  std::vector<Audio> major, minor, fifths;
  for (Sound sound : kSounds) {
    major.push_back(chords(sound, {{60, 64, 67}, {65, 69, 72}, {67, 71, 74}, {60, 64, 67}}));
    minor.push_back(chords(sound, {{57, 60, 64}, {62, 65, 69}, {64, 67, 71}, {57, 60, 64}}));
    fifths.push_back(chords(sound, {{48, 55}, {53, 60}, {55, 62}, {48, 55}}));
  }
  expectUnclear(t, "major chords are reported as unclear", major);
  expectUnclear(t, "minor chords are reported as unclear", minor);
  expectUnclear(t, "two notes at once are reported as unclear", fifths);

  Audio beat = kickLoop(16, 120, kRate);
  mix(beat, hatLoop(16, 120, kRate));
  Audio song = chordLoop(16, 120, kRate);
  expectUnclear(t, "big synth chords over a bass are reported as unclear", {song});
  expectUnclear(t, "a drum beat is reported as unclear", {beat, kickLoop(16, 120, kRate)});
  mix(song, beat);
  expectUnclear(t, "a whole song is reported as unclear", {song, noise(4, kRate)});
}

// ---- Changing controls afterwards ----

static std::vector<int> pitchesOf(const catcher::Caught& caught, bool isHarmony = false) {
  std::vector<int> pitches;
  for (const auto& note : caught.notes) {
    if (note.isHarmony == isHarmony)
      pitches.push_back(note.pitch);
  }
  return pitches;
}

static void testKeyControls(Bench& t) {
  const Player player = playerAtBar9();
  Scenario scenario(player);
  const std::vector<int> played = {60, 62, 66, 64, 67, 70, 72};
  scenario.set(NC::kSnapToKey, 0);
  const auto& caught = scenario.hear(render(player, tuneOf(played, 33, 0.5, 0.45)));
  t.expect(pitchesOf(caught) == played, "with Snap to key off, every note stays");

  scenario.set(NC::kSnapToKey, 1);
  scenario.set(NC::kScale, 1);
  scenario.set(NC::kKey, 1);
  bool inKey = caught.notes.size() == played.size();
  for (int pitch : pitchesOf(caught))
    inKey = inKey && catcher::Key{0, false}.degreeOf(pitch) >= 0;
  t.expect(inKey, "with it on, every note is in the key you pick");

  // A tune that stays inside any one key must never be changed by finding the key.
  Totals keys;
  for (int root = 0; root < 12; ++root)
    keys.add(player, eightNotes(root - 6));
  t.expect(keys.isGood, "finding the key never moves a note that belongs", keys.detail());

  Scenario minor(player);
  const std::vector<int> minorTune = {57, 59, 60, 62, 64, 65, 67, 64, 60, 57, 57, 57};
  const auto& heard = minor.hear(render(player, tuneOf(minorTune, 33, 0.5, 0.45)));
  t.expect(heard.key.root == 9 && heard.key.isMinor, "a tune in A minor is heard as A minor",
           std::string(NC::kKeys[heard.key.root + 1]) + (heard.key.isMinor ? " minor" : " major"));
}

static void testHarmonyAndOctave(Bench& t) {
  const Player player = playerAtBar9();
  Scenario scenario(player);
  scenario.params[NC::kKey] = 1;
  scenario.params[NC::kScale] = 1;
  const auto& caught = scenario.hear(render(player, eightNotes()));

  struct Expected {
    int harmony;
    std::vector<int> pitches;
  };
  // The tune is C E G F D B A C.
  // clang-format off
  const std::vector<Expected> wanted = {
    {1, {72, 76, 79, 77, 74, 83, 81, 72}}, {2, {48, 52, 55, 53, 50, 59, 57, 48}},
    {3, {64, 67, 71, 69, 65, 74, 72, 64}}, {4, {57, 60, 64, 62, 59, 67, 65, 57}},
    {5, {67, 71, 74, 72, 69, 77, 76, 67}}
  };
  // clang-format on
  bool right = true;
  for (const Expected& one : wanted) {
    scenario.set(NC::kHarmony, one.harmony);
    right = right && pitchesOf(caught) == kEight && pitchesOf(caught, true) == one.pitches;
    const ReadFile file = MidiReader::read(scenario.plugin->listener().midiFile());
    right = right && file.isGood && file.notes.size() == 16;
  }
  t.expect(right, "every harmony is right, and in the file, without playing the track again");

  scenario.set(NC::kHarmony, 0);
  bool moved = true;
  for (int octave = -3; octave <= 3; ++octave) {
    std::vector<int> pitches = kEight;
    for (int& pitch : pitches)
      pitch += 12 * octave;
    scenario.set(NC::kOctave, octave + 3);
    moved = moved && pitchesOf(caught) == pitches;
  }
  t.expect(moved, "Octave moves the notes from three down to three up");
}

static bool isOnGrid(const std::vector<catcher::Note>& notes, double grid) {
  for (const auto& note : notes) {
    for (double beat : {note.start, note.start + note.length}) {
      if (std::abs(beat / grid - std::round(beat / grid)) > 1e-9)
        return false;
    }
  }
  return true;
}

static void testTimingControls(Bench& t) {
  const Player player = playerAtBar9();
  auto tune = eightNotes(0, 33, 0.5, 0.4);
  const double loose[8] = {0.05, -0.06, 0.04, 0, -0.05, 0.07, -0.02, 0.03};
  for (int i = 0; i < 8; ++i)
    tune[i].beat += loose[i];
  Scenario scenario(player);
  const auto& caught = scenario.hear(render(player, tune));
  bool lined = !isOnGrid(caught.notes, 0.25);
  const double grids[4] = {0, 1, 0.5, 0.25};
  for (int choice : {1, 2, 3}) {
    scenario.set(NC::kGrid, choice);
    lined = lined && !caught.notes.empty() && isOnGrid(caught.notes, grids[choice]);
    const ReadFile file = MidiReader::read(scenario.plugin->listener().midiFile());
    lined = lined && file.isGood && file.notes.size() == caught.notes.size();
  }
  const Marks marks = compare(caught.notes, eightNotes(0, 33, 0.5, 0.4), 120);
  t.expect(lined && isRight(marks, 1), "Snap to grid lines up loose playing", describe(marks));

  auto mixed = tuneOf({60, 64, 67, 65}, 33, 1, 0.9);
  mixed.push_back({37, 0.2, 71, 0.8});  // 100 ms
  mixed.push_back({38, 0.2, 69, 0.8});
  Scenario lengths(player);
  const auto& result = lengths.hear(render(player, mixed));
  const size_t all = result.notes.size();
  const size_t longOnes = lengths.set(NC::kShortest, 200).notes.size();
  const size_t again = lengths.set(NC::kShortest, 80).notes.size();
  t.expect(all == 6 && longOnes == 4 && again == 6, "Shortest note leaves out the short ones",
           fmt("%d notes, then %d, then %d", int(all), int(longOnes), int(again)));

  auto soft = tuneOf({60, 64, 67, 65}, 33, 1, 0.9);
  soft[2].velocity = 0.8 * 0.05;  // 26 dB under the others
  Scenario sensitive(player);
  const auto& found = sensitive.hear(render(player, soft));
  const size_t low = sensitive.set(NC::kSensitivity, 0).notes.size();
  const size_t high = sensitive.set(NC::kSensitivity, 100).notes.size();
  t.expect(low == 3 && high == 4 && found.notes.size() == 4,
           "Sensitivity decides if a soft note counts, without playing it again",
           fmt("%d notes, then %d", int(low), int(high)));
}

// ---- Playing again ----

// A tune with one note on every beat, starting a quarter of a beat late.
static Audio bars(const std::vector<int>& pitches, double beats) {
  return play({}, tuneOf(pitches, 0.25, 1, 0.8), beats / 2);
}

static std::vector<int> joined(std::vector<int> pitches, const std::vector<int>& more) {
  pitches.insert(pitches.end(), more.begin(), more.end());
  return pitches;
}

// A song that can be played from anywhere, as in a host.
struct Playback {
  Scenario scenario;

  // Goes on from the last sound without stopping, or jumps there.
  std::vector<int> play(double beat, const Audio& audio) {
    scenario.host.startBeat = beat;
    return pitchesOf(scenario.hear(audio));
  }
  std::vector<int> stop() {
    scenario.stop();
    return pitches();
  }
  std::vector<int> pitches() { return pitchesOf(scenario.result()); }
  std::string message() const { return scenario.plugin->listener().message(); }
  std::string status() const { return scenario.plugin->listener().status(); }
};

static const std::vector<int> kUp = {60, 62, 64, 65};
static const std::vector<int> kDown = {67, 65, 64, 62};
static const std::vector<int> kHigh = {72, 71, 69, 67};

static void testNothingToPress(Bench& t) {
  NC plugin;
  plugin.reset(kRate, 256);
  const auto params = defaults<NC>();
  Run host;
  host.bpm = 120;
  host.startBeat = 16;
  plugin.finish(params.data());
  const std::string before = plugin.listener().message();
  std::string during;
  int updates = 0;
  int wasteful = 0;
  const Audio audio = bars(kUp, 4);
  const size_t frames = size_t(0.02 * kRate);  // as often as the window side gets its turn
  int version = plugin.listener().version();
  for (size_t at = 0; at + frames <= audio[0].size(); at += frames) {
    Audio part = silence(2, 0, kRate);
    for (int c = 0; c < 2; ++c)
      part[c].assign(audio[c].begin() + at, audio[c].begin() + at + frames);
    host.startBeat = 16 + at / kRate * 2;
    stream(plugin, part, params, host);
    while (plugin.work(params.data())) {
      if (++wasteful > 2000)
        break;
    }
    updates += plugin.listener().version() != version;
    version = plugin.listener().version();
    if (at < frames * 20)
      during = plugin.listener().message();
  }
  host.playing = false;
  stream(plugin, silence(2, 0.05, kRate), params, host);
  plugin.finish(params.data());
  t.expect(pitchesOf(plugin.listener().caught()) == kUp,
           "a new plugin catches as soon as the song plays, with nothing pressed");
  const std::string after = plugin.listener().message();
  t.expect(before == "Press play. The notes appear here." &&
               during == "Listening. The notes appear here." &&
               after == "Bar 5. Drop the notes at bar 5.",
           "and says what to do", before + " / " + during + " / " + after);
  t.expect(updates >= 3 && updates <= 10, "the notes appear while it plays, a few times a second",
           fmt("%d times in 2 seconds", updates));
}

static void testPlayingAgain(Bench& t) {
  Playback song;
  song.play(16, bars(joined(joined(kUp, kDown), kUp), 12));
  song.stop();
  const std::vector<int> all = joined(joined(kUp, kDown), kUp);
  t.expect(song.pitches() == all, "three bars are caught", song.message());

  song.play(20, bars(kHigh, 4));
  const std::vector<int> middle = joined(joined(kUp, kHigh), kUp);
  t.expect(song.stop() == middle, "playing the middle bar again refreshes only that bar",
           song.message());

  // From the middle of the second bar to the middle of the third.
  song.play(22, bars(kDown, 4));
  t.expect(song.stop() == middle, "bars that were not played all the way through stay");

  bool stays = true;
  for (double beat : {16.0, 18.4, 21.0, 23.9}) {
    for (double seconds : {0.05, 0.5, 1.2}) {
      Audio moment = noise(seconds, kRate, 0.3);
      song.play(beat, moment);
      stays = stays && song.stop() == middle;
      song.play(beat, silence(2, seconds, kRate));
      stays = stays && song.stop() == middle;
    }
  }
  t.expect(stays, "a moment of playback anywhere changes nothing");

  song.play(16, silence(2, 6, kRate));
  const bool kept = song.stop() == middle;
  t.expect(kept, "a track that is muted all the way through changes nothing", song.status());

  // 50 ms of a low note, 34 dB down, then nothing.
  song.play(16, play({}, {{0, 0.1, 50, 0.1}}, 6));
  t.expect(song.stop() == middle, "nor does the tail of an echo");

  Audio cut = bars(joined(joined(kUp, kHigh), kUp), 12);
  for (auto& channel : cut)
    std::fill(channel.begin() + size_t(2 * kRate), channel.begin() + size_t(4 * kRate), 0.0);
  song.play(16, cut);
  t.expect(song.stop() == joined(kUp, kUp), "a bar that has been emptied loses its notes");

  song.play(40, bars(kDown, 4));
  t.expect(song.stop() == joined(joined(kUp, kUp), kDown), "a part further on is added",
           song.message());
  song.play(0, bars(kHigh, 4));
  t.expect(song.stop() == joined(kHigh, joined(joined(kUp, kUp), kDown)),
           "and so is one from before", song.message());
}

// Where one take ends and the next begins.
static void testEdges(Bench& t) {
  const Audio tune = bars(kUp, 4);
  Playback fresh;
  fresh.play(16, tune);
  fresh.stop();
  Playback after;
  after.play(200, noise(0.5, kRate, 0.9));
  after.play(16, tune);
  after.stop();
  t.expect(fresh.scenario.plugin->listener().save() == after.scenario.plugin->listener().save(),
           "a take holds nothing of the sound from before a jump");

  Playback late;
  late.play(16, tune);
  late.stop();
  late.play(16.05, bars(kHigh, 3.9));
  t.expect(late.stop() == kHigh, "a bar still counts when the host starts and stops 25 ms off");

  Audio wholeBar = play({}, {{0, 8, 57, 0.8}}, 4);  // sounding from start to end
  for (auto& channel : wholeBar)
    channel =
        std::vector<double>(channel.begin() + size_t(kRate), channel.begin() + size_t(3 * kRate));
  Playback apart;
  apart.play(16, wholeBar);
  apart.play(40, wholeBar);
  t.expect(apart.stop() == std::vector<int>{57, 57}, "no note crosses a part never played");
  apart.play(29, bars({64, 65}, 2.5));
  t.expect(apart.stop() == std::vector<int>{57, 64, 65, 57},
           "and even part of a bar is caught if nothing was there before");
}

static void testOtherBars(Bench& t) {
  // Bars of three beats.
  Playback song;
  const auto params = song.scenario.params;
  auto playFrom = [&](double beat, const std::vector<int>& pitches) {
    song.scenario.host.startBeat = beat;
    stream(*song.scenario.plugin, bars(pitches, double(pitches.size())), params,
           song.scenario.host);
    song.scenario.host.playing = false;
    stream(*song.scenario.plugin, silence(2, 0.05, kRate), params, song.scenario.host);
    song.scenario.host.playing = true;
    song.scenario.plugin->finish(params.data(), 3);
    return pitchesOf(song.scenario.plugin->listener().caught());
  };
  playFrom(3, {60, 62, 64, 65, 67, 65});
  const bool one = playFrom(6, {72, 71, 69}) == std::vector<int>{60, 62, 64, 72, 71, 69};
  const bool two = playFrom(4, {55, 55, 55, 55}) == std::vector<int>{60, 62, 64, 72, 71, 69};
  t.expect(one && two, "bars follow the time signature", song.message());
}

static void testCycles(Bench& t) {
  const std::vector<int> first = joined(kUp, kDown);
  const std::vector<int> second = joined(kDown, kHigh);
  const std::vector<int> third = joined(kHigh, kUp);
  Playback song;
  const bool one = song.play(16, bars(first, 8)) == first;
  song.play(16, bars(second, 8));
  Audio partial = bars(third, 8);
  for (auto& channel : partial)
    channel.resize(size_t(3 * kRate));
  song.play(16, partial);
  const std::vector<int> stopped = song.stop();
  t.expect(one && stopped == joined(kHigh, kHigh),
           "in a cycle, each bar is refreshed once it has been played through", song.message());

  Playback odd;
  odd.play(16, bars(joined(kUp, kUp), 8));
  odd.stop();
  // From the third beat to the second beat of the next bar, three times.
  for (int i = 0; i < 3; ++i)
    odd.play(18, bars(kHigh, 4));
  t.expect(odd.stop() == std::vector<int>{60, 62, 72, 71, 69, 67, 64, 65},
           "a cycle that starts and ends in the middle of a bar is refreshed too");

  Playback tiny;
  for (int i = 0; i < 6; ++i)
    tiny.play(18, play({}, {{0.1, 0.8, 64, 0.8}}, 0.5));
  t.expect(tiny.stop() == std::vector<int>{64}, "a cycle of half a second is caught");

  // Playing from bar 5, and clicking back once from the middle of bar 6.
  Playback clicked;
  clicked.play(16, bars(joined(kUp, kUp), 8));
  clicked.stop();
  clicked.play(16, bars(joined(kUp, kHigh), 6.5));
  clicked.play(16, bars(kUp, 4));
  t.expect(clicked.stop() == joined(kUp, kUp), "clicking back once is not a cycle");

  // One note of six bars, with a cycle around its middle.
  Playback held;
  const Audio longNote = play({}, {{0, 24, 57, 0.8}}, 12);
  held.play(16, longNote);
  held.stop();
  Audio middle = longNote;
  for (auto& channel : middle)
    channel = std::vector<double>(channel.begin() + size_t(4 * kRate),
                                  channel.begin() + size_t(8 * kRate));
  for (int i = 0; i < 6; ++i)
    held.play(24, middle);
  held.stop();
  const auto& notes = held.scenario.result().notes;
  const double length = notes.empty() ? 0 : notes.front().length;
  t.expect(notes.size() == 1 && length > 23.8, "a long note stays whole when a cycle cuts it",
           fmt("%d notes, the first of %.2f beats", int(notes.size()), length));
}

static void testStopping(Bench& t) {
  Playback song;
  song.play(16, bars(kUp, 4));
  song.stop();
  song.scenario.host.playing = false;
  song.play(16, bars(kHigh, 4));
  const bool kept = song.pitches() == kUp && !song.scenario.plugin->isRecording();
  song.scenario.host.playing = true;
  t.expect(kept, "nothing is caught while the song is stopped");

  song.scenario.plugin->reset(48000, 512);
  t.expect(song.pitches() == kUp, "a reset from the host loses nothing");
  song.scenario.plugin->reset(kRate, 256);
  Scenario shut;  // nobody listens until after the reset
  stream(*shut.plugin, bars(kUp, 4), shut.params, shut.host);
  shut.plugin->reset(kRate, 256);
  t.expect(pitchesOf(shut.result()) == kUp, "even if the window side was busy the whole time");
}

static void testHolding(Bench& t) {
  Playback song;
  song.play(16, bars(kUp, 4));
  song.stop();
  song.scenario.set(NC::kHold, 1);
  song.play(16, bars(kHigh, 4));
  const bool isStill = song.stop() == kUp && !song.scenario.plugin->isRecording();
  const std::string status = song.status();
  song.scenario.set(NC::kHold, 0);
  song.play(16, bars(kHigh, 4));
  t.expect(isStill && song.stop() == kHigh, "Hold notes keeps them until it is turned off", status);
}

static void testClearing(Bench& t) {
  Playback song;
  song.play(16, bars(kUp, 4));
  song.scenario.plugin->listener().clear();
  const bool isAtOnce = song.scenario.plugin->listener().caught().notes.empty();
  const bool isEmpty = song.pitches().empty();
  // The song never stopped.
  song.play(20, bars(kDown, 4));
  t.expect(isAtOnce && isEmpty && song.stop() == kDown,
           "Clear forgets the notes, and goes on listening from there", song.message());
}

static void testTempoChange(Bench& t) {
  // Four notes at 120, then four at 90, one on every beat.
  Player fast = playerAtBar9();
  Player slow = fast;
  slow.bpm = 90;
  slow.startBeat = 36;
  Scenario scenario(fast);
  scenario.hear(play(fast, tuneOf({60, 62, 64, 65}, 32.25, 1, 0.7), 2));
  scenario.host.bpm = 90;
  const auto& caught = scenario.hear(play(slow, tuneOf({67, 65, 64, 62}, 36.25, 1, 0.7), 4));
  const auto wanted = tuneOf({60, 62, 64, 65, 67, 65, 64, 62}, 32.25, 1, 1);
  Marks marks = compare(caught.notes, wanted, 120);
  t.expect(isRight(marks), "notes stay on their beats through a change of tempo", describe(marks));

  // The bar after the change, played on its own.
  scenario.stop();
  scenario.host.startBeat = 36;
  scenario.hear(play(slow, tuneOf({67, 65, 64, 62}, 36.25, 1, 0.7), 4));
  scenario.stop();
  marks = compare(caught.notes, wanted, 120);
  t.expect(isRight(marks), "also when only a part is played again", describe(marks));
}

static void testNoSongPosition(Bench& t) {
  const Audio audio = render({}, eightNotes(0, 1));
  std::string messages;
  bool isEmpty = true;
  for (bool saysPlaying : {false, true}) {
    // One host never plays. The other says it does, but its song position stands still.
    NC plugin;
    plugin.reset(kRate, 256);
    const auto params = with({});
    for (size_t at = 0; at + 256 <= audio[0].size(); at += 256) {
      Audio out = silence(2, 0.01, kRate);
      const double* in[2] = {audio[0].data() + at, audio[1].data() + at};
      double* to[2] = {out[0].data(), out[1].data()};
      plugin.process({in, to, 2, 256, params.data(), {120, 7, saysPlaying}, nullptr, 0});
    }
    finishWork(plugin, params);
    isEmpty = isEmpty && plugin.listener().caught().isEmpty && !plugin.isRecording();
    messages += plugin.listener().message() + " ";
  }
  t.expect(isEmpty, "with no song position, nothing is caught", messages);

  Playback song;
  song.play(16, bars(kUp, 4));
  auto& scenario = song.scenario;
  scenario.host.startBeat = 20;
  for (int i = 0; i < 400; ++i)  // the song hangs, and goes on
    song.play(20, noise(256 / kRate, kRate, 0.3));
  scenario.stop();
  const size_t heard = scenario.plugin->listener().save().size();
  Playback plain;
  plain.play(16, bars(kUp, 4));
  plain.stop();
  const size_t expected = plain.scenario.plugin->listener().save().size();
  constexpr size_t kOneFrame = 6;  // the first block after the song hangs looks like any other
  t.expect(heard <= expected + kOneFrame, "nor is anything after the song has hung");
  song.play(20, bars(kDown, 4));
  t.expect(song.stop() == joined(kUp, kDown), "a song that hangs for a moment loses nothing");
}

// ---- Long songs, and the work it takes ----

static void testLongSongs(Bench& t) {
  Player player;
  const Audio audio = play(player, tuneOf(kEight, 0, 0.5, 0.45), 2);
  Scenario scenario;
  scenario.host.block = 1024;
  double slowest = 0;
  double total = 0;
  auto workOnce = [&] {
    // Time on the processor, so that a busy computer does not fail the test.
    const std::clock_t start = std::clock();
    const bool more = scenario.plugin->work(scenario.params.data());
    const double ms = 1000.0 * (std::clock() - start) / CLOCKS_PER_SEC;
    slowest = std::max(slowest, ms);
    total += ms;
    return more;
  };
  auto playBars = [&](int first, int count) {
    for (int i = first; i < first + count; ++i) {
      scenario.host.startBeat = 4 * i;
      stream(*scenario.plugin, audio, scenario.params, scenario.host);
      while (workOnce()) {
      }
    }
  };
  playBars(0, 460);  // a little over 15 minutes
  const auto& caught = scenario.plugin->listener().caught();
  scenario.stop();
  scenario.result();
  const double seconds = caught.notes.empty() ? 0 : caught.notes.back().start / 2;
  const size_t count = caught.notes.size();
  t.expect(caught.isFull && count >= 3600 && seconds > 900 && seconds < 910,
           "15 minutes fit, and it says so when a song is longer",
           scenario.plugin->listener().message());
  t.expect(total / 920 < 30, "keeping up with a song takes little work",
           fmt("%.1f ms for every second of the longest song", total / 920));

  total = 0;
  playBars(100, 10);
  scenario.stop();
  scenario.result();
  t.expect(caught.notes.size() == count && total / 20 < 40,
           "and so does playing a part of it again, which still works when it is full",
           fmt("%.1f ms a second", total / 20));
  playBars(600, 2);
  scenario.stop();
  scenario.result();
  const Bytes saved = scenario.plugin->listener().save();
  NC reopened;
  t.expect(caught.lastBar < 460 && reopened.listener().load(saved.data(), saved.size()),
           "a part further on is left out then, and the song can still be saved and opened");
  total = 0;
  for (int i = 0; i < 50; ++i)
    workOnce();
  t.expect(total / 50 < 0.05, "there is no work at all while the song is stopped",
           fmt("%.3f ms", total / 50));

  scenario.params[NC::kSensitivity] = 80;
  while (workOnce()) {
  }
  scenario.params[NC::kHarmony] = 3;
  while (workOnce()) {
  }
  t.expect(slowest < 5, "no slice of work holds up the window, even with the longest song",
           fmt("%.1f ms at worst", slowest));
}

static void testFastExport(Bench& t) {
  // Exporting a song plays it as fast as the computer can, and the window side cannot keep up.
  Playback song;
  const Audio audio = bars(joined(kUp, kDown), 8);
  auto& scenario = song.scenario;
  for (int i = 0; i < 60; ++i) {
    scenario.host.startBeat = 8 * i;
    stream(*scenario.plugin, audio, scenario.params, scenario.host);
    scenario.plugin->work(scenario.params.data());
  }
  scenario.stop();
  const auto& notes = scenario.result().notes;
  bool right = notes.size() >= 80;
  for (const auto& note : notes) {
    const int beat = int(std::floor(note.start));
    right = right && note.pitch == joined(kUp, kDown)[beat % 8];
    right = right && std::abs(note.start - beat - 0.25) < 0.06;
  }
  t.expect(right, "a fast export catches what it can, and all of it is right",
           fmt("%d of 480 notes", int(notes.size())));
  for (int i = 0; i < 60; ++i)
    song.play(8 * i, audio);
  t.expect(song.stop().size() == 480, "and playing the song fills in the rest");
}

// ---- Saving inside the song ----

static void testSaving(Bench& t) {
  const Player player = playerAtBar9(kVoice);
  Scenario scenario(player);
  scenario.hear(render(player, eightNotes()));
  const Bytes saved = scenario.plugin->listener().save();
  const Bytes file = scenario.plugin->listener().midiFile();

  Scenario reopened;
  const bool loaded = reopened.plugin->listener().load(saved.data(), saved.size());
  reopened.result();
  t.expect(loaded && reopened.plugin->listener().midiFile() == file && !file.empty(),
           "notes come back after the song is saved and opened",
           fmt("%d bytes a second", int(saved.size() / 5)));
  scenario.set(NC::kSensitivity, 90);
  reopened.set(NC::kSensitivity, 90);
  scenario.set(NC::kHarmony, 3);
  reopened.set(NC::kHarmony, 3);
  t.expect(reopened.plugin->listener().midiFile() == scenario.plugin->listener().midiFile(),
           "and every control still works on them");

  const Bytes before = reopened.plugin->listener().midiFile();
  std::mt19937 random(5);
  int accepted = 0;
  for (size_t size = 0; size < saved.size(); size += 1 + size / 9) {
    if (size != 4)
      accepted += reopened.plugin->listener().load(saved.data(), size);
  }
  reopened.result();
  t.expect(accepted == 0 && reopened.plugin->listener().midiFile() == before,
           "a damaged save is refused and changes nothing");
  bool survived = true;
  for (int i = 0; i < 200; ++i) {
    Bytes damaged = saved;
    for (int k = 0; k < 8; ++k)
      damaged[random() % (k < 4 ? 60 : damaged.size())] = random() % 256;
    reopened.plugin->listener().load(damaged.data(), damaged.size());
    reopened.result();
    const Bytes result = reopened.plugin->listener().midiFile();
    survived = survived && (result.empty() || MidiReader::read(result).isGood);
  }
  t.expect(survived, "200 scrambled saves never lead to a broken MIDI file");
}

// Notes on their way in and out of a song, when things happen in an awkward order.

static void testSavingUnheardSound(Bench& t) {
  // The window has never been opened, and nothing has called work().
  const Player player = playerAtBar9();
  Scenario scenario(player);
  stream(*scenario.plugin, render(player, eightNotes()), scenario.params, scenario.host);
  scenario.params[NC::kOctave] = 4;
  scenario.plugin->finish(scenario.params.data());
  const ReadFile file = MidiReader::read(scenario.plugin->listener().midiFile());
  const Bytes saved = scenario.plugin->listener().save();
  bool right = file.isGood && file.notes.size() == 8;
  for (int i = 0; right && i < 8; ++i)
    right = file.notes[i].pitch == kEight[i] + 12;

  Scenario reopened;
  reopened.plugin->listener().load(saved.data(), saved.size());
  right = right && pitchesOf(reopened.result()) == kEight;
  t.expect(right, "finish() makes notes and saves whole, with a window that was never opened");
}

static Bytes savedTune(const Player& player, const std::vector<Note>& tune) {
  Scenario scenario(player);
  scenario.hear(render(player, tune));
  return scenario.plugin->listener().save();
}

static void testLoadingEarly(Bench& t) {
  const Player player = playerAtBar9();
  const Bytes saved = savedTune(player, eightNotes());
  NC plugin;
  const bool loaded = plugin.listener().load(saved.data(), saved.size());
  auto params = with({{NC::kHold, 1}, {NC::kPreview, 1}});
  plugin.finish(params.data());
  plugin.reset(kRate, 256);
  Run host;
  host.bpm = 120;
  host.startBeat = 32;
  const double level = peak(stream(plugin, silence(2, 5, kRate), params, host));
  t.expect(loaded && level > 0.01, "notes loaded before the first reset are still previewed",
           fmt("peak %.1f dB", toDb(level)));
}

static void testLoadedNotes(Bench& t) {
  Playback before;
  before.play(16, bars(joined(kUp, kDown), 8));
  before.stop();
  const Bytes saved = before.scenario.plugin->listener().save();

  Playback reopened;
  auto& listener = reopened.scenario.plugin->listener();
  listener.load(saved.data(), saved.size());
  reopened.play(16, bars(joined(kUp, kDown), 8));
  t.expect(reopened.stop() == joined(kUp, kDown),
           "opening a song and playing it gives the same notes", reopened.message());
  listener.load(saved.data(), saved.size());
  reopened.play(20, bars(kHigh, 4));
  t.expect(reopened.stop() == joined(kUp, kHigh),
           "playing one bar of a song that was opened refreshes only that bar");
  listener.load(saved.data(), saved.size());
  reopened.play(21, bars(kHigh, 1.5));
  reopened.stop();
  reopened.play(16, silence(2, 4, kRate));
  t.expect(reopened.stop() == joined(kUp, kDown), "less than a bar, or silence, changes nothing");

  Playback empty;
  const Bytes nothing = NC().listener().save();
  const bool loaded = empty.scenario.plugin->listener().load(nothing.data(), nothing.size());
  t.expect(loaded && empty.play(0, bars(kUp, 4)) == kUp,
           "a song saved with no notes catches straight away");
}

// Builds saves by hand, from the layout in saving.h.
struct HandMadeSave {
  std::vector<catcher::Place> places = {{0, 0, 120, 0.02}};
  int frames = 100;

  static void add(Bytes& bytes, const void* data, size_t size) {
    const auto* from = static_cast<const std::uint8_t*>(data);
    bytes.insert(bytes.end(), from, from + size);
  }
  static void addDecimal(Bytes& bytes, double value) { add(bytes, &value, sizeof value); }
  static void addCount(Bytes& bytes, size_t count) {
    const std::uint32_t value = std::uint32_t(count);
    add(bytes, &value, sizeof value);
  }

  Bytes bytes() const {
    Bytes result = {'N', 't', 'C', '2'};
    addCount(result, places.size());
    for (const catcher::Place& place : places) {
      addCount(result, size_t(place.frame));
      addDecimal(result, place.beat);
      addDecimal(result, place.bpm);
      addDecimal(result, place.beatsPerFrame);
    }
    addCount(result, size_t(frames));
    // One long A, loud and clear.
    const std::uint8_t frame[6] = {0, 69, 0, 100, 255, 200};
    for (int i = 0; i < frames; ++i)
      add(result, frame, sizeof frame);
    return result;
  }
  bool isAccepted() const {
    NC plugin;
    const Bytes save = bytes();
    return plugin.listener().load(save.data(), save.size());
  }
  static bool isAccepted(const std::vector<catcher::Place>& places) {
    HandMadeSave save;
    save.places = places;
    return save.isAccepted();
  }
};

static void testLoadLimits(Bench& t) {
  HandMadeSave tooLong;
  tooLong.frames = 91001;
  const bool good = HandMadeSave::isAccepted({{0, 0, 120, 0.02}, {50, 1.02, 90, 0.015}});
  const bool refused = !tooLong.isAccepted() && !HandMadeSave::isAccepted({}) &&
                       !HandMadeSave::isAccepted({{0, 0, 120, 0.02}, {50, 0.5, 120, 0.02}}) &&
                       !HandMadeSave::isAccepted({{0, 0, 120, 0.02}, {0, 1, 120, 0.02}}) &&
                       !HandMadeSave::isAccepted({{0, 0, 120, 0.02}, {200, 9, 120, 0.02}}) &&
                       !HandMadeSave::isAccepted({{0, 0, 120, 0.9}}) &&
                       !HandMadeSave::isAccepted({{3, 0, 120, 0.02}}) &&
                       !HandMadeSave::isAccepted({{0, 0, 120, 0.02}, {50, 5e6, 120, 0.02}});
  // The same gap, hidden in a break that is not silent.
  const bool alsoRefused =
      !HandMadeSave::isAccepted({{0, 0, 120, 0.02}, {50, 1, 120, 0}, {62, 5e6, 120, 0.02}});
  t.expect(good && refused && alsoRefused, "a save no real song could make is refused");

  HandMadeSave leaping;  // forward in steps, under one unbroken sound
  leaping.places.clear();
  for (int i = 0; i < 8; ++i)
    leaping.places.push_back({10 * i, 14 * 0.1665 * i, 999, 0.1665});
  NC plugin;
  const Bytes save = leaping.bytes();
  const bool loaded = plugin.listener().load(save.data(), save.size());
  plugin.finish(with({}).data());
  double longest = 0;
  double shortest = 1e9;
  for (const auto& note : plugin.listener().caught().notes) {
    longest = std::max(longest, note.length);
    shortest = std::min(shortest, note.length);
  }
  t.expect(loaded && shortest > 0 && longest > 10 && longest <= 999 / 60.0 + 0.01,
           "no loaded note is longer than its sound allows", fmt("%.1f beats at most", longest));
}

// ---- Two threads, as in a real host ----

static void testTwoThreads(Bench& t) {
  NC plugin;
  plugin.reset(kRate, 256);
  const Audio audio = render({}, eightNotes(0, 0.1, 0.5, 0.45));
  std::atomic<bool> isDone{false};
  double loudest = 0;
  // Goes round a cycle quickly, with the preview on, while this thread listens, saves and loads.
  std::thread player([&] {
    constexpr int kBlock = 256;
    const auto params = with({{NC::kPreview, 1}});
    std::vector<double> left(kBlock);
    std::vector<double> right(kBlock);
    double* out[2] = {left.data(), right.data()};
    const int blocks = int(audio[0].size()) / kBlock;
    for (int i = 0; i < 60 * blocks; ++i) {
      const int at = i % blocks * kBlock;
      const double* in[2] = {audio[0].data() + at, audio[1].data() + at};
      const gs::Transport song{120, at * 2 / kRate, true};
      plugin.process({in, out, 2, kBlock, params.data(), song, nullptr, 0});
      for (double y : left)
        loudest = std::max(loudest, std::abs(y));
    }
    isDone = true;
  });

  bool isGood = true;
  auto params = with({{NC::kPreview, 1}});
  for (int i = 0; !isDone; ++i) {
    params[NC::kHarmony] = i % 6;
    params[NC::kHold] = i % 50 == 0;
    plugin.work(params.data());
    if (i % 40 == 0) {
      const Bytes saved = plugin.listener().save();
      isGood = isGood && plugin.listener().load(saved.data(), saved.size());
    }
    const Bytes file = plugin.listener().midiFile();
    isGood = isGood && (file.empty() || MidiReader::read(file).isGood);
  }
  player.join();

  // Whatever the two threads did to each other, the next take is right.
  params[NC::kHold] = 0;
  plugin.finish(params.data());
  plugin.listener().clear();
  params[NC::kHarmony] = 0;
  Run song;
  song.bpm = 120;
  song.startBeat = 32;
  stream(plugin, audio, params, song);
  plugin.finish(params.data());
  t.expect(isGood && pitchesOf(plugin.listener().caught()) == kEight && loudest < 1,
           "playing, listening, saving and loading at once never break each other",
           fmt("peak %.1f dB", toDb(loudest)));
}

// ---- Preview ----

static void testPreview(Bench& t) {
  const Player player = playerAtBar9();
  const auto tune = eightNotes();
  const Audio track = render(player, tune);
  Scenario scenario(player);
  scenario.hear(track);
  scenario.stop();
  scenario.params[NC::kHold] = 1;

  const Audio nothing = silence(2, 5, kRate);
  auto listenTo = [&](const Audio& in) {
    scenario.host.startBeat = 32;
    return stream(*scenario.plugin, in, scenario.params, scenario.host);
  };
  t.expect(peak(listenTo(nothing)) == 0, "Preview is silent until it is turned on");

  scenario.params[NC::kPreview] = 1;
  const Audio normal = listenTo(nothing);
  bool inTune = true;
  for (const Note& note : tune) {
    const size_t from = size_t((note.beat - 32 + 0.2) * 0.5 * kRate);
    const double hz = 440 * std::exp2((note.note - 69) / 12.0);
    const double right = toneLevel(normal[0], hz, kRate, from, from + size_t(0.25 * kRate));
    inTune = inTune && right > 0.7 * peak(normal);
  }
  t.expect(inTune, "then it plays the caught notes in their places");

  scenario.params[NC::kHarmony] = 5;
  scenario.params[NC::kPreviewLevel] = -12;
  scenario.result();
  const Audio loudest = listenTo(nothing);
  t.expect(peak(normal) < gs::dbToGain(-24) && peak(loudest) < gs::dbToGain(-12), "it is quiet",
           fmt("peak %.1f dB, and %.1f dB turned right up with a harmony", toDb(peak(normal)),
               toDb(peak(loudest))));
  t.expect(biggestStep(loudest) < 0.04, "and has no clicks",
           fmt("largest step %.4f", biggestStep(loudest)));

  Audio loudTrack = track;
  const double trackPeak = peak(track);
  for (auto& channel : loudTrack) {
    for (double& v : channel)
      v /= trackPeak;
  }
  const double together = peak(listenTo(loudTrack));
  t.expect(together < 1.005, "it makes room for a loud track, without the limiter",
           fmt("peak %.2f dB", toDb(together)));

  // Stop in the middle of a note.
  Audio beginning = silence(2, 0.8, kRate);
  scenario.host.startBeat = 32;
  const double playing = peak(stream(*scenario.plugin, beginning, scenario.params, scenario.host));
  scenario.host.playing = false;
  const Audio after =
      stream(*scenario.plugin, silence(2, 1, kRate), scenario.params, scenario.host);
  scenario.host.playing = true;
  const double left = rms(after, size_t(0.15 * kRate));
  t.expect(playing > 0.05 && left == 0, "it stops when playback stops",
           fmt("%.0f dB after 150 ms", toDb(left)));

  Audio jumpy = silence(2, 0, kRate);
  for (int i = 0; i < 40; ++i) {
    scenario.host.startBeat = 32 + (i * 7 % 12) * 0.77;
    const Audio part =
        stream(*scenario.plugin, silence(2, 0.13, kRate), scenario.params, scenario.host);
    for (int c = 0; c < 2; ++c)
      jumpy[c].insert(jumpy[c].end(), part[c].begin(), part[c].end());
  }
  t.expect(peak(jumpy) < gs::dbToGain(-12) && biggestStep(jumpy) < 0.04,
           "jumping about never makes it click or get louder",
           fmt("peak %.1f dB, largest step %.4f", toDb(peak(jumpy)), biggestStep(jumpy)));
}

static void testPreviewStandingStill(Bench& t) {
  // The host says it is playing, but the position stays in the middle of a note.
  const Bytes saved = savedTune(playerAtBar9(), eightNotes());
  bool isGood = true;
  double heard = 0;
  double left = 0;
  for (int block : {64, 1024, 4096}) {
    NC plugin;
    plugin.reset(kRate, block);
    plugin.listener().load(saved.data(), saved.size());
    auto params = with({{NC::kHold, 1}, {NC::kPreview, 1}, {NC::kPreviewLevel, -12}});
    plugin.finish(params.data());
    Audio out = silence(2, 2, kRate);
    for (size_t at = 0; at + block <= out[0].size(); at += block) {
      double* both[2] = {out[0].data() + at, out[1].data() + at};
      plugin.process({both, both, 2, block, params.data(), {120, 33.3, true}, nullptr, 0});
    }
    heard = std::max(heard, peak(out));
    left = std::max(left, rms(out, size_t(0.5 * kRate)));
    isGood = isGood && biggestStep(out) < 0.04;
  }
  t.expect(isGood && heard > 0.01 && left == 0, "it fades out when the song stops moving",
           fmt("%.0f dB after half a second", toDb(left)));
}

// ---- MIDI files ----

static void testMidiWriter(Bench& t) {
  const std::vector<catcher::Note> notes = {
      {4000, 0.5, 60, 100, false}, {4000.5, 0.5, 60, 1, false}, {4001, 900, 127, 200, false}};
  const ReadFile file = MidiReader::read(catcher::MidiFile::write(notes, 0, 5000, 5));
  const bool right = file.isGood && file.notes.size() == 3 && file.notes[0].start == 4000 &&
                     file.notes[1].start == 4000.5 && file.notes[2].length == 900;
  t.expect(right && std::abs(file.bpm - 5) < 0.001 && file.length == 5000,
           "long waits, long notes and slow tempos survive the file format");
  NC plugin;
  plugin.reset(kRate, 256);
  const auto params = with({});
  finishWork(plugin, params);
  t.expect(plugin.listener().midiFile().empty(), "there is no file before anything is caught",
           plugin.listener().message());
}

static void testOverlappingNotes(Bench& t) {
  // Overlaps within a line, between the lines, and two notes at the very same moment.
  const std::vector<catcher::Note> notes = {
      {0, 2, 60, 80, false}, {0, 4, 64, 80, true},     {1, 1, 59, 80, false}, {2, 1, 64, 80, false},
      {3, 1, 62, 80, false}, {3, 1, 62, 80, false},    {3, 9, 65, 80, true},  {4, 1, 65, 80, false},
      {6, 1, 65, 80, true},  {6, 0.0001, 65, 80, true}};
  const ReadFile file = MidiReader::read(catcher::MidiFile::write(notes, 0, 8, 120));
  bool right = file.isGood && file.notes.size() == 8;
  if (right) {
    right = file.notes[0].pitch == 60 && file.notes[0].length == 1;  // up to the next in its line
    right = right && file.notes[1].length == 1;
    right = right && file.notes[2].pitch == 64 && file.notes[2].length == 2;  // the other line
  }
  t.expect(right, "overlapping notes are trimmed, so the file is always valid",
           fmt("%d notes", int(file.notes.size())));
}

static void testTempoOfNothing(Bench& t) {
  const Audio audio = render({}, eightNotes(0, 1));
  bool right = true;
  for (double bpm : {0.0, -20.0, double(NAN)}) {
    NC plugin;
    plugin.reset(kRate, 256);
    const auto params = with({});
    for (size_t at = 0; at + 256 <= audio[0].size(); at += 256) {
      Audio out = silence(2, 0.01, kRate);
      const double* in[2] = {audio[0].data() + at, audio[1].data() + at};
      double* to[2] = {out[0].data(), out[1].data()};
      const gs::Transport song{bpm, at * 2 / kRate, true};
      plugin.process({in, to, 2, 256, params.data(), song, nullptr, 0});
    }
    finishWork(plugin, params);
    const auto& caught = plugin.listener().caught();
    right = right && caught.bpm == 120 && isRight(compare(caught.notes, eightNotes(0, 1), 120));
  }
  t.expect(right, "a host with no tempo to give counts as 120 BPM");
}

static void pluginTests(Bench& t) {
  testSoundUntouched(t);
  testMainJob(t);
  testCutOutNotes(t);
  testRatesAndTempos(t);
  testPlayingStyles(t);
  testSlidingIn(t);
  testNotSlides(t);
  testRange(t);
  testUnclearSounds(t);
  testKeyControls(t);
  testHarmonyAndOctave(t);
  testTimingControls(t);
  testNothingToPress(t);
  testPlayingAgain(t);
  testEdges(t);
  testOtherBars(t);
  testCycles(t);
  testStopping(t);
  testHolding(t);
  testClearing(t);
  testTempoChange(t);
  testNoSongPosition(t);
  testLongSongs(t);
  testFastExport(t);
  testSaving(t);
  testSavingUnheardSound(t);
  testLoadingEarly(t);
  testLoadedNotes(t);
  testLoadLimits(t);
  testTwoThreads(t);
  testPreview(t);
  testPreviewStandingStill(t);
  testMidiWriter(t);
  testOverlappingNotes(t);
  testTempoOfNothing(t);
}

static void pluginDemos(Bench&) {}
