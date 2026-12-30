#pragma once
#include <chrono>
#include <utility>

using V = RobotChoirDSP;
using Changes = std::vector<std::pair<int, double>>;

static constexpr double kRate = 44100;
static constexpr int kPresetCount = int(std::size(V::kPresets));

// ---- A made-up voice: a buzz through three mouth resonances, with consonants and gaps ----

enum Sound { kAh, kEe, kOo, kS, kT };
struct Syllable {
  double start, length;
  Sound sound;
};

static double glottalBuzz(double phase) {
  const double opening = phase < 0.6 ? 0.5 - 0.5 * std::cos(2 * gs::kPi * phase / 0.6) : 0;
  return opening - 0.24;
}

static void addVowel(Audio& audio, const Syllable& word, double level) {
  static constexpr double kResonances[3][3] = {
      {730, 1090, 2440}, {270, 2290, 3010}, {300, 870, 2240}};
  static constexpr double kLevels[3] = {1, 0.6, 0.35};
  gs::SVF mouth[3];
  for (int k = 0; k < 3; ++k) {
    const double hz = kResonances[word.sound][k];
    mouth[k].set(hz, hz / (70.0 + 30 * k), kRate);
  }
  const size_t start = size_t(word.start * kRate);
  const size_t length = size_t(word.length * kRate);
  const double trim = word.sound == kAh ? 1.7 : 1;
  double phase = 0;
  for (size_t i = 0; i < length && start + i < audio[0].size(); ++i) {
    const double t = i / kRate;
    phase += 118 * (1 + 0.04 * std::sin(9 * t)) / kRate;
    if (phase >= 1)
      phase -= 1;
    const double buzz = glottalBuzz(phase);
    double y = 0;
    for (int k = 0; k < 3; ++k)
      y += kLevels[k] * mouth[k].tick(buzz).band;
    const double fade = gs::smoothstep(t / 0.02) * gs::smoothstep((word.length - t) / 0.03);
    for (auto& channel : audio)
      channel[start + i] += level * 4 * trim * fade * y;
  }
}

static void addConsonant(Audio& audio, const Syllable& word, double level, std::mt19937& random) {
  std::uniform_real_distribution<double> noise(-1, 1);
  gs::SVF teeth;
  teeth.set(5200, 1.2, kRate);
  const size_t start = size_t(word.start * kRate);
  const size_t length = size_t(word.length * kRate);
  const bool isBurst = word.sound == kT;
  for (size_t i = 0; i < length && start + i < audio[0].size(); ++i) {
    const double t = i / kRate;
    double y = 0.45 * teeth.tick(noise(random)).high;
    if (isBurst)
      y *= std::exp(-t * 60);
    const double rise = gs::smoothstep(t / (isBurst ? 0.001 : 0.02));
    const double fall = gs::smoothstep((word.length - t) / 0.03);
    for (auto& channel : audio)
      channel[start + i] += level * 4 * rise * fall * y;
  }
}

static Audio speak(const std::vector<Syllable>& words, double seconds, double level = 0.1) {
  Audio audio = silence(2, seconds, kRate);
  std::mt19937 random(3);
  for (auto& word : words) {
    if (word.sound == kS || word.sound == kT) {
      addConsonant(audio, word, level, random);
    } else {
      addVowel(audio, word, level);
    }
  }
  return audio;
}

static std::vector<Syllable> sentence(double seconds) {
  static const Syllable kPhrase[] = {{0, 0.12, kS},  {0, 0.22, kAh}, {0, 0.05, kT},
                                     {0, 0.2, kEe},  {0, 0.24, kOo}, {0, 0.1, kS},
                                     {0, 0.18, kEe}, {0, 0.25, kAh}};
  std::vector<Syllable> words;
  double at = 0.1;
  while (at < seconds - 0.5) {
    for (auto& syllable : kPhrase) {
      if (at >= seconds - 0.3)
        break;
      words.push_back({at, syllable.length, syllable.sound});
      at += syllable.length;
    }
    at += 0.45;
  }
  return words;
}

// ---- Helpers ----

static std::vector<double> with(const Changes& changes) {
  auto params = defaults<V>();
  for (auto& change : changes)
    params[change.first] = change.second;
  return params;
}

static void scale(Audio& audio, double gain) {
  for (auto& channel : audio) {
    for (double& v : channel)
      v *= gain;
  }
}

static Audio fullScale(Audio audio) {
  scale(audio, 1 / peak(audio));
  return audio;
}

static void append(Audio& audio, const Audio& more) {
  for (size_t c = 0; c < audio.size(); ++c) {
    audio[c].insert(audio[c].end(), more[c].begin(), more[c].end());
  }
}

static size_t at(double seconds) {
  return size_t(seconds * kRate);
}

static double loudest(const Audio& audio, double window = 0.05) {
  const size_t length = at(window);
  double most = 0;
  for (size_t i = 0; i + length <= audio[0].size(); i += length / 2) {
    most = std::max(most, rms(audio, i, i + length));
  }
  return most;
}

// The loudness of one band over time, every 10 ms.
static std::vector<double> bandTrack(const std::vector<double>& x, double hz) {
  gs::SVF first, second;
  first.set(hz, 3, kRate);
  second.set(hz, 3, kRate);
  const double follow = 1 - std::exp(-1 / (0.012 * kRate));
  const size_t hop = at(0.01);
  double power = 0;
  std::vector<double> track;
  for (size_t i = 0; i < x.size(); ++i) {
    const double y = second.tick(first.tick(x[i]).band / 3).band / 3;
    power += follow * (y * y - power);
    if (i % hop == 0)
      track.push_back(std::sqrt(power));
  }
  return track;
}

// 1 when two tracks rise and fall together, 0 when they have nothing in common.
static double likeness(const std::vector<double>& a, const std::vector<double>& b, size_t lag) {
  const size_t n = a.size() - lag;
  double meanA = 0;
  double meanB = 0;
  for (size_t i = 0; i < n; ++i) {
    meanA += a[i] / n;
    meanB += b[i + lag] / n;
  }
  double ab = 0;
  double aa = 0;
  double bb = 0;
  for (size_t i = 0; i < n; ++i) {
    const double x = a[i] - meanA;
    const double y = b[i + lag] - meanB;
    ab += x * y;
    aa += x * x;
    bb += y * y;
  }
  return ab / std::sqrt(aa * bb + 1e-30);
}

static double wordLikeness(const Audio& voice, const Audio& robots) {
  static const double kHz[8] = {300, 500, 800, 1200, 1800, 2500, 3500, 5500};
  double sum = 0;
  for (double hz : kHz) {
    const auto in = bandTrack(voice[0], hz);
    const auto out = bandTrack(robots[0], hz);
    double best = 0;
    for (size_t lag = 0; lag < 4; ++lag)
      best = std::max(best, likeness(in, out, lag));
    sum += best / 8;
  }
  return sum;
}

// ---- Notes ----

static bool isOvertone(int note, const V::Notes& sung) {
  for (int i = 0; i < sung.count; ++i) {
    for (int h = 2; h < 9; ++h) {
      if (std::abs(note - sung.note[i] - 12 * std::log2(h)) < 0.6)
        return true;
    }
  }
  return false;
}

// How far the quietest note of the chord stands above the loudest note that is not in it.
static double chordClearance(const Audio& audio, const V::Notes& sung, size_t from) {
  double quietestRight = 1e9;
  double loudestWrong = 0;
  for (int note = 43; note < 67; ++note) {
    const double hz = 440 * std::pow(2, (note - 69) / 12.0);
    double level = 0;
    for (auto& channel : audio)
      level += toneLevel(channel, hz, kRate, from);
    if (std::count(sung.note, sung.note + sung.count, note)) {
      quietestRight = std::min(quietestRight, level);
    } else if (!isOvertone(note, sung)) {
      loudestWrong = std::max(loudestWrong, level);
    }
  }
  return toDb(quietestRight) - toDb(loudestWrong);
}

static Audio voiceShapedNoise(double seconds) {
  Audio audio = noise(seconds, kRate);
  for (auto& channel : audio) {
    gs::SVF filter;
    filter.set(900, 0.7, kRate);
    for (double& v : channel)
      v = filter.tick(v).low;
  }
  return audio;
}

static void testChordIsSung(Bench& t) {
  const Audio in = voiceShapedNoise(3);
  double closest = 1e9;
  std::string where;
  for (int key : {0, 4, 9}) {
    for (int scale : {0, 1}) {
      for (int chord : {0, 1, 2, 5, 6}) {
        const auto params = with({{V::kKey, key},
                                  {V::kScale, scale},
                                  {V::kChord, chord},
                                  {V::kVoice, V::kRobot},
                                  {V::kClarity, 30}});
        const V::Notes sung = V::notesFor(key, scale, chord, 2);
        const double gap = chordClearance(run<V>(in, params), sung, at(1));
        if (gap >= closest)
          continue;
        closest = gap;
        where = fmt("key %d, scale %d, chord %d", key, scale, chord);
      }
    }
  }
  t.expect(closest > 8, "sings the notes of the chosen chord and no others",
           fmt("at least %.0f dB above any wrong note (%s)", closest, where.c_str()));
}

static bool chordFits(int key, int scale, int chord, int octave) {
  static const bool kInScale[2][12] = {{1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1},
                                       {1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0}};
  const V::Notes sung = V::notesFor(key, scale, chord, octave);
  const int expected = chord == V::kOneNote ? 1 : chord >= V::kChord1 ? 4 : 3;
  if (sung.count != expected)
    return false;
  for (int i = 0; i < sung.count; ++i) {
    const int note = sung.note[i];
    if (note < 24 || note > 84)
      return false;
    if (!kInScale[scale][(note - key + 120) % 12])
      return false;
  }
  return true;
}

static void testChordsStayInKey(Bench& t) {
  bool allFit = true;
  for (int key = 0; key < 12; ++key) {
    for (int scale = 0; scale < 2; ++scale) {
      for (int chord = 0; chord < 9; ++chord) {
        for (int octave = 0; octave < 5; ++octave)
          allFit &= chordFits(key, scale, chord, octave);
      }
    }
  }
  t.expect(allFit, "every chord stays in the key, in every octave");
}

// Follows the lowest note, in semitones from where it began, while the key goes from C to F.
static std::vector<double> pitchDuringKeyChange(double seconds) {
  const Changes robot = {{V::kVoice, V::kRobot}, {V::kChord, V::kOneNote}};
  auto params = with(robot);
  auto dsp = std::make_unique<V>();
  dsp->reset(kRate, 256);
  Run tiny;
  tiny.block = int(at(0.001));
  const Audio millisecond = noise(0.001, kRate);
  for (int i = 0; i < 100; ++i)
    stream(*dsp, millisecond, params, tiny);
  const double before = dsp->noteHz(0);
  params[V::kKey] = 5;
  std::vector<double> track;
  for (int i = 0; i < int(seconds * 1000); ++i) {
    stream(*dsp, millisecond, params, tiny);
    track.push_back(12 * std::log2(dsp->noteHz(0) / before));
  }
  return track;
}

static void testNotesSlide(Bench& t) {
  const auto track = pitchDuringKeyChange(0.3);
  double biggestJump = track[0];
  for (size_t i = 1; i < track.size(); ++i) {
    biggestJump = std::max(biggestJump, std::abs(track[i] - track[i - 1]));
  }
  const bool isGradual = biggestJump < 0.5 && track[10] > 1 && track[10] < 4;
  const bool arrives = std::abs(track[200] - 5) < 0.02 && std::abs(track.back() - 5) < 0.001;
  t.expect(isGradual && arrives, "a change of key slides to the new note and lands on it",
           fmt("%.1f of 5 semitones after 10 ms, %.3f after 200 ms", track[10], track[200]));

  Run change;
  change.automate = [](double beat, std::vector<double>& p) { p[V::kKey] = beat < 2 ? 0 : 5; };
  const auto params = with({{V::kVoice, V::kRobot}, {V::kClarity, 30}});
  const Audio out = run<V>(voiceShapedNoise(3), params, change);
  const double gap = chordClearance(out, V::notesFor(5, 1, 0, 2), at(1.3));
  t.expect(gap > 8, "and only the new chord is heard after it",
           fmt("%.0f dB above any wrong note", gap));
}

// ---- Words ----

static double shareAbove3k(const Audio& audio) {
  gs::SVF filter;
  filter.set(3000, 0.7, kRate);
  double high = 0;
  double all = 0;
  for (double v : audio[0]) {
    const double y = filter.tick(v).high;
    high += y * y;
    all += v * v;
  }
  return high / all;
}

// How much of a sound repeats once per cycle of the note: a note does, breath does not.
static double shareSung(Sound sound) {
  const auto params = with({{V::kVoice, V::kRobot}, {V::kChord, V::kOneNote}, {V::kWidth, 0}});
  const Audio out = run<V>(speak({{0.2, 0.6, sound}}, 1), params);
  const size_t cycle = size_t(kRate / 130.813 + 0.5);
  double repeated = 0;
  double all = 0;
  for (size_t i = at(0.4); i < at(0.7); ++i) {
    repeated += out[0][i] * out[0][i + cycle];
    all += out[0][i] * out[0][i];
  }
  return repeated / all;
}

static void testWords(Bench& t) {
  const Audio talk = speak(sentence(6), 6);
  double usual = 0;
  double worst = 1;
  std::string who;
  for (int i = 0; i < kPresetCount; ++i) {
    auto params = preset<V>(i);
    params[V::kFormant] = 0;
    const double alike = wordLikeness(talk, run<V>(talk, params));
    if (i == 0)
      usual = alike;
    if (alike >= worst)
      continue;
    worst = alike;
    who = V::kPresets[i].name;
  }
  t.expect(
      usual > 0.85 && worst > 0.7, "the shape of the words comes through",
      fmt("%.0f%% alike as it opens, %.0f%% at worst (%s)", usual * 100, worst * 100, who.c_str()));

  const double hiss = shareSung(kS);
  const double note = shareSung(kAh);
  t.expect(hiss < 0.25 && note > 0.7, "consonants are breath, vowels are sung",
           fmt("%.0f%% of an \"s\" and %.0f%% of an \"ah\" follows the note",
               std::max(0.0, hiss) * 100, note * 100));

  const double inS = shareAbove3k(run<V>(speak({{0.2, 0.4, kS}}, 1), defaults<V>()));
  const double inAh = shareAbove3k(run<V>(speak({{0.2, 0.4, kAh}}, 1), defaults<V>()));
  t.expect(inS > 0.6 && inAh < 0.2, "highs stay with \"s\" and out of \"ah\"",
           fmt("%.0f%% and %.0f%% of the sound is up high", inS * 100, inAh * 100));
}

// ---- Knobs ----

// Where the middle of the sound sits, in octaves above 1 kHz.
static double centreInOctaves(const Audio& audio) {
  double total = 0;
  double weighted = 0;
  for (double octave = -2.5; octave <= 2.5; octave += 0.125) {
    const auto track = bandTrack(audio[0], 1000 * std::exp2(octave));
    double power = 0;
    for (size_t i = 50; i < track.size(); ++i)
      power += track[i] * track[i];
    total += power * power;  // squared again, so that the strongest part counts for most
    weighted += power * power * octave;
  }
  return weighted / total;
}

static void testFormant(Bench& t) {
  // One tone fills one band, so where it comes out shows how far the bands moved.
  const Audio tone = sine(1000, 1.5, kRate, 0.2);
  double worst = 0;
  std::string all;
  double centre = 0;
  for (double semitones : {0., -12., -6., 6., 12.}) {
    const auto params = with({{V::kFormant, semitones}, {V::kOctave, 0}, {V::kBright, 50}});
    const double octaves = centreInOctaves(run<V>(tone, params));
    if (semitones == 0)
      centre = octaves;
    const double moved = 12 * (octaves - centre);
    worst = std::max(worst, std::abs(moved - semitones));
    all += fmt("%+.1f ", moved);
  }
  t.expect(worst < 1.5 && std::abs(centre) < 0.15, "Formant moves the voice by what it says",
           all + "semitones for 0, -12, -6, +6, +12");

  double closest = 1e9;
  for (double semitones : {-7., 7.}) {
    const auto params = with({{V::kFormant, semitones}, {V::kVoice, V::kRobot}, {V::kClarity, 30}});
    const Audio out = run<V>(voiceShapedNoise(3), params);
    closest = std::min(closest, chordClearance(out, V::notesFor(0, 1, 0, 2), at(1)));
  }
  t.expect(closest > 8, "and leaves the notes alone", fmt("%.0f dB above any wrong note", closest));
}

static double differenceBetween(Audio a, const Audio& b, double from, double to) {
  mix(a, b, -1);
  return rms(a, at(from), at(to));
}

// Turns each knob a long way at 1 second. Just after, it should still sound like
// the old setting. Once settled, it should be exactly the new one.
static void testKnobsGlide(Bench& t) {
  const Audio in = noise(5, kRate, 0.2);
  Run stillRun;
  stillRun.bpm = 60;
  stillRun.block = 100;
  double mostAtOnce = 0;
  double leastSettled = 0;
  std::string sudden;
  std::string stuck;
  for (int knob : {V::kClarity, V::kFormant, V::kWidth, V::kBright, V::kMix, V::kOutput}) {
    const gs::Param& param = V::kParams[knob];
    // A big Formant move scrambles the sound within 4 ms even when it glides, so turn it less.
    const double from = knob == V::kFormant ? 0 : param.min;
    const double to = knob == V::kFormant ? 1.5 : param.max;
    const Audio before = run<V>(in, with({{knob, from}}), stillRun);
    const Audio after = run<V>(in, with({{knob, to}}), stillRun);
    Run turning = stillRun;
    turning.automate = [&](double beat, std::vector<double>& p) { p[knob] = beat < 1 ? from : to; };
    const Audio turned = run<V>(in, defaults<V>(), turning);

    const double whole = differenceBetween(before, after, 1.0025, 1.006);
    const double atOnce = differenceBetween(turned, before, 1.0025, 1.006) / whole;
    const double left = differenceBetween(turned, after, 4.5, 5) / rms(after, at(4.5));
    if (atOnce > mostAtOnce) {
      mostAtOnce = atOnce;
      sudden = param.name;
    }
    if (left > leastSettled) {
      leastSettled = left;
      stuck = param.name;
    }
  }
  t.expect(mostAtOnce < 0.5, "every knob glides instead of jumping",
           fmt("%.0f%% of the way after 4 ms at most (%s)", mostAtOnce * 100, sudden.c_str()));
  t.expect(leastSettled < 0.01, "and ends exactly where it was turned to",
           fmt("%.0f dB away at most (%s)", toDb(leastSettled), stuck.c_str()));
}

static double peakAbove11k(const Audio& audio) {
  gs::SVF first, second;
  first.set(11000, 0.7, kRate);
  second.set(11000, 0.7, kRate);
  double power = 0;
  double most = 0;
  for (size_t i = 0; i < audio[0].size(); ++i) {
    const double y = second.tick(first.tick(audio[0][i]).high).high;
    power += 0.01 * (y * y - power);
    if (i > 4000)
      most = std::max(most, power);
  }
  return std::sqrt(most);
}

// A click shows up as energy above everything a held "oo" has of its own.
static void testNoClicks(Bench& t) {
  const Audio held = speak({{0.05, 3.9, kOo}}, 4);
  double worst = -1e9;
  std::string who;
  for (int i : {V::kKey, V::kChord, V::kOctave, V::kVoice, V::kMix, V::kWidth, V::kOutput}) {
    const gs::Param& param = V::kParams[i];
    double still = 1e-3;
    for (double v : {param.min, param.max}) {
      still = std::max(still, peakAbove11k(run<V>(held, with({{i, v}}))));
    }
    Run switching;
    switching.automate = [&](double beat, std::vector<double>& p) {
      p[i] = int(beat / 0.5) % 2 ? param.max : param.min;
    };
    const double excess = toDb(peakAbove11k(run<V>(held, defaults<V>(), switching)) / still);
    if (excess <= worst)
      continue;
    worst = excess;
    who = param.name;
  }
  t.expect(worst < 6, "changing any choice never clicks",
           fmt("%+.1f dB in the air band at most (%s)", worst, who.c_str()));
}

static void testMixAndWidth(Bench& t) {
  const Audio talk = speak(sentence(4), 4);
  Audio untouched = run<V>(talk, with({{V::kMix, 0}, {V::kOutput, 0}}));
  mix(untouched, talk, -1);
  t.expect(peak(untouched) < 1e-9, "Mix at 0 leaves the voice untouched");

  auto sidesAndMiddle = [&](double width) {
    const Audio out = run<V>(talk, with({{V::kWidth, width}}));
    double sides = 0;
    double middle = 0;
    for (size_t i = 0; i < out[0].size(); ++i) {
      sides += std::pow(out[0][i] - out[1][i], 2);
      middle += std::pow(out[0][i] + out[1][i], 2);
    }
    return std::make_pair(sides, middle);
  };
  const double narrow = sidesAndMiddle(0).first;
  const auto wide = sidesAndMiddle(100);
  const bool isWide = wide.first > 0.1 * wide.second;
  const bool survivesMono = wide.first < wide.second;
  t.expect(narrow < 1e-20 && isWide && survivesMono,
           "Width goes from one point to wide, and still works in mono",
           fmt("sides %.0f dB under the middle at 100", 0.5 * toDb(wide.second / wide.first)));
}

// ---- Loudness and gaps ----

static void testFollowsLoudness(Bench& t) {
  const Audio talk = speak(sentence(6), 6);
  double least = 1e9;
  double most = -1e9;
  std::string all;
  for (double db : {-46., -40., -30., -20., -12.}) {
    Audio voice = talk;
    scale(voice, gs::dbToGain(db) / rms(talk));
    for (auto& channel : voice) {
      for (double& v : channel)
        v = std::clamp(v, -1.0, 1.0);
    }
    const double change = toDb(rms(run<V>(voice, defaults<V>())) / rms(voice));
    least = std::min(least, change);
    most = std::max(most, change);
    all += fmt("%+.1f ", change);
  }
  t.expect(most - least < 4 && most < 3 && least > -5,
           "as loud as the voice, for quiet and loud singers",
           all + "dB for voices from -46 to -12 dB");
}

static void testGaps(Bench& t) {
  Audio voice = speak(sentence(6), 6);
  append(voice, silence(2, 3, kRate));
  double worst = 0;
  for (int i = 0; i < kPresetCount; ++i) {
    worst = std::max(worst, rms(run<V>(voice, preset<V>(i)), at(6.5)));
  }
  t.expect(worst < 1e-4, "no drone after the voice stops",
           fmt("%.0f dB half a second later", toDb(worst)));
  t.expect(rms(run<V>(silence(2, 3, kRate), defaults<V>())) < 1e-5, "silence in, silence out");

  const Audio room = noise(9, kRate, 0.0017, 5);
  mix(voice, room);
  const double in = rms(room, at(6.6));
  const double out = rms(run<V>(voice, defaults<V>()), at(6.6));
  t.expect(out < in * 0.2, "room noise in the gaps is turned down, not up",
           fmt("%.0f dB of room becomes %.0f dB", toDb(in), toDb(out)));
}

static double quickestRun(const Audio& audio, const std::vector<double>& params) {
  double quickest = 1e9;
  for (int i = 0; i < 5; ++i) {
    const auto start = std::chrono::steady_clock::now();
    run<V>(audio, params);
    const auto end = std::chrono::steady_clock::now();
    quickest = std::min(quickest, std::chrono::duration<double>(end - start).count());
  }
  return quickest;
}

static void testSilenceIsCheap(Bench& t) {
  Audio voice = speak(sentence(1), 1);
  append(voice, silence(2, 9, kRate));
  const Audio busy = noise(10, kRate);
  double worst = 0;
  for (double mixKnob : {100., 50.}) {
    const auto params = with({{V::kMix, mixKnob}});
    worst = std::max(worst, quickestRun(voice, params) / quickestRun(busy, params));
  }
  t.expect(worst < 1.4, "silence costs no more than sound",
           fmt("%.2f times the work at most", worst));
}

// ---- Stereo voices ----

static void testUpsideDownStereo(Bench& t) {
  const Audio talk = speak(sentence(6), 6);
  Audio flipped = talk;
  for (double& v : flipped[1])
    v = -v;
  const double usual = rms(run<V>(talk, defaults<V>()));
  const Audio robots = run<V>(flipped, defaults<V>());
  const double change = toDb(rms(robots) / usual);
  const double alike = wordLikeness(talk, robots);
  t.expect(std::abs(change) < 1.5 && alike > 0.85,
           "a voice with one side upside down is heard as usual",
           fmt("%+.1f dB, %.0f%% alike", change, alike * 100));

  // The right side turns over every second, in the middle of a held note.
  const Audio held = speak({{0, 6, kAh}}, 6);
  Audio turning = held;
  for (size_t i = 0; i < held[0].size(); ++i) {
    turning[1][i] *= std::clamp(4 * std::sin(gs::kPi * i / kRate), -1.0, 1.0);
  }
  const Audio out = run<V>(turning, defaults<V>());
  const Audio still = run<V>(held, defaults<V>());
  double least = 1e9;
  double most = -1e9;
  for (double from = 0.5; from < 5.7; from += 0.05) {
    const double level = toDb(rms(out, at(from), at(from + 0.1)) / rms(still, at(0.5), at(5.7)));
    least = std::min(least, level);
    most = std::max(most, level);
  }
  t.expect(least > -7.5 && most < 3, "and turning over mid-note makes no jump in level",
           fmt("%+.1f to %+.1f dB against a steady voice", least, most));
}

// ---- Ears ----

using NamedSound = std::pair<std::string, Audio>;

static std::vector<NamedSound> awkwardSounds() {
  std::vector<NamedSound> sounds;
  sounds.push_back({"a shouting voice", fullScale(speak(sentence(2), 2))});

  std::vector<Syllable> bursts;
  for (int i = 0; i < 6; ++i)
    bursts.push_back({0.1 + 0.2 * i, 0.07, i % 2 ? kT : kS});
  sounds.push_back({"bursts of s and t", fullScale(speak(bursts, 1.4))});
  sounds.push_back({"noise", noise(0.8, kRate, 1.0)});

  Audio clicks = silence(2, 0.8, kRate);
  for (auto& channel : clicks) {
    for (size_t i = 2000; i < channel.size(); i += 6000)
      channel[i] = 1;
  }
  sounds.push_back({"single clicks", clicks});

  Audio upsideDown = fullScale(speak(sentence(1.5), 1.5));
  for (double& v : upsideDown[1])
    v = -v;
  sounds.push_back({"an upside-down voice", upsideDown});

  V dsp;
  dsp.reset(kRate, 64);
  for (int band : {0, 5, 10, 15, 19, 23}) {
    sounds.push_back({"a tone on a band", sine(dsp.bandHz(band), 0.5, kRate, 1.0)});
  }
  return sounds;
}

// Every combination of the ends of the knobs that shape the sound.
static std::vector<std::vector<double>> extremeSettings() {
  std::vector<std::vector<double>> settings;
  for (int voice = 0; voice < 4; ++voice) {
    for (int ends = 0; ends < 16; ++ends) {
      const bool isHigh = ends & 4;
      settings.push_back(with({{V::kVoice, voice},
                               {V::kFormant, ends & 1 ? 12 : -12},
                               {V::kBright, ends & 2 ? 100 : 0},
                               {V::kOctave, isHigh ? 4 : 0},
                               {V::kChord, isHigh ? 1 : 3},
                               {V::kClarity, ends & 8 ? 100 : 0},
                               {V::kOutput, 0}}));
    }
  }
  return settings;
}

static void testEars(Bench& t) {
  const auto sounds = awkwardSounds();
  double highestPeak = 0;
  double mostLouder = -1e9;
  std::string peakFrom;
  std::string louderFrom;
  int runs = 0;
  for (auto& params : extremeSettings()) {
    for (auto& sound : sounds) {
      const Audio out = run<V>(sound.second, params);
      ++runs;
      if (peak(out) > highestPeak) {
        highestPeak = peak(out);
        peakFrom = sound.first;
      }
      const double louder = toDb(loudest(out) / loudest(sound.second));
      if (louder > mostLouder) {
        mostLouder = louder;
        louderFrom = sound.first;
      }
    }
  }
  t.expect(highestPeak <= 0.9 + 1e-9, "full-scale sound never spikes, at any extreme",
           fmt("%d runs, peak %.1f dB (%s)", runs, toDb(highestPeak), peakFrom.c_str()));
  t.expect(mostLouder < 6, "and is never much louder than what went in",
           fmt("%+.1f dB at most over 50 ms, Output at 0 (%s)", mostLouder, louderFrom.c_str()));
}

static void testShoutAfterWhisper(Bench& t) {
  Audio voice = speak(sentence(3), 3, 0.004);
  append(voice, speak(sentence(2), 2, 0.2));
  double worst = -1e9;
  for (int i = 0; i < kPresetCount; ++i) {
    worst = std::max(worst, toDb(loudest(run<V>(voice, preset<V>(i))) / loudest(voice)));
  }
  t.expect(worst < 4, "a shout after a whisper does not jump out",
           fmt("%+.1f dB against the shout itself", worst));
}

static void testIgnoresSongPosition(Bench& t) {
  const Audio talk = speak(sentence(3), 3);
  Run stopped;
  stopped.playing = false;
  Run later;
  later.startBeat = 777;
  Audio difference = run<V>(talk, defaults<V>(), stopped);
  mix(difference, run<V>(talk, defaults<V>(), later), -1);
  t.expect(peak(difference) == 0, "sounds the same wherever the song is, playing or stopped");
}

static void pluginTests(Bench& t) {
  testChordIsSung(t);
  testChordsStayInKey(t);
  testNotesSlide(t);
  testWords(t);
  testFormant(t);
  testKnobsGlide(t);
  testNoClicks(t);
  testMixAndWidth(t);
  testFollowsLoudness(t);
  testGaps(t);
  testSilenceIsCheap(t);
  testUpsideDownStereo(t);
  testEars(t);
  testShoutAfterWhisper(t);
  testIgnoresSongPosition(t);
}

static void pluginDemos(Bench&) {}
