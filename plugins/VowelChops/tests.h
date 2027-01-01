#pragma once
#include <complex>
#include <initializer_list>
#include <numeric>

using P = VowelChopsDSP;
using Event = gs::NoteEvent;
using Samples = std::vector<double>;

struct Setting {
  int knob;
  double value;
};
using Settings = std::vector<Setting>;

// One held note with nothing to blur it: no glide, breath, vibrato or doubles.
static const Settings kPlain = {
    {P::kLength, 1000}, {P::kGlide, 0}, {P::kBreath, 0}, {P::kVibrato, 0}, {P::kDoubles, 0}};
// A deep, plain voice has nothing at all up high, so any click stands out there.
static const Settings kDark = {
    {P::kFormant, -12}, {P::kGlide, 0}, {P::kBreath, 0}, {P::kVibrato, 0}, {P::kDoubles, 0}};

struct TimedEvent {
  double seconds;
  Event::Type type;
  int note;
  double value = 0.8;
};
using Events = std::vector<TimedEvent>;

// Plays exact events, which the shared runner cannot: missing note-offs, stops, no tempo.
struct Player {
  P dsp;
  std::vector<double> knobs = defaults<P>();
  double sampleRate;
  double bpm = 120;
  double beat = 0;
  bool playing = true;
  bool positionMoves = true;
  int block = 256;
  std::function<void(double seconds)> beforeBlock;

  explicit Player(const Settings& settings = {}, double rate = 44100) : sampleRate(rate) {
    set(settings);
    dsp.reset(sampleRate, 4096);
  }
  void set(const Settings& settings) {
    for (auto& s : settings)
      knobs[s.knob] = s.value;
  }

  Audio play(double seconds, const Events& events = {}) {
    Audio out = silence(2, seconds, sampleRate);
    const int total = int(out[0].size());
    std::vector<Event> now;
    now.reserve(1024);
    for (int start = 0; start < total; start += block) {
      const int frames = std::min(block, total - start);
      if (beforeBlock)
        beforeBlock(start / sampleRate);
      collect(events, start, frames, now);
      double* channels[2] = {out[0].data() + start, out[1].data() + start};
      const gs::Transport song{bpm, beat, playing};
      gNoAlloc = true;
      dsp.process({nullptr, channels, 2, frames, knobs.data(), song, now.data(), int(now.size())});
      gNoAlloc = false;
      if (playing && positionMoves)
        beat += frames * bpm / 60 / sampleRate;
    }
    return out;
  }

  void collect(const Events& events, int start, int frames, std::vector<Event>& now) const {
    now.clear();
    for (auto& e : events) {
      const int offset = int(e.seconds * sampleRate) - start;
      if (offset >= 0 && offset < frames)
        now.push_back({offset, e.type, e.note, e.value});
    }
    const auto earlier = [](const Event& a, const Event& b) { return a.offset < b.offset; };
    std::stable_sort(now.begin(), now.end(), earlier);
  }
};

// ---- Measuring ----
static double hzOfNote(double note) {
  return 440 * std::pow(2.0, (note - 69) / 12.0);
}
static double centsBetween(double hz, double wanted) {
  return 1200 * std::log2(hz / wanted);
}

static double loudest(const Audio& audio, double seconds = 0.2) {
  const size_t window = size_t(seconds * 44100);
  double most = 0;
  for (size_t i = 0; i + window <= audio[0].size(); i += window / 4)
    most = std::max(most, rms(audio, i, i + window));
  return most;
}
static double lastTenth(const Audio& audio) {
  return rms(audio, audio[0].size() - 4410);
}

static Audio filtered(Audio audio, double hz, bool keepHigh) {
  for (auto& channel : audio) {
    gs::SVF stages[3];
    for (auto& stage : stages)
      stage.set(hz, 0.7, 44100);
    for (double& v : channel) {
      for (auto& stage : stages) {
        const auto out = stage.tick(v);
        v = keepHigh ? out.high : out.low;
      }
    }
  }
  return audio;
}
static double clickLevel(const Audio& audio) {
  return peak(filtered(audio, 9000, true));
}

static void append(Audio& audio, const Audio& more) {
  for (int c = 0; c < 2; ++c)
    audio[c].insert(audio[c].end(), more[c].begin(), more[c].end());
}

static void fourier(std::vector<std::complex<double>>& a) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1)
      j ^= bit;
    j ^= bit;
    if (i < j)
      std::swap(a[i], a[j]);
  }
  for (size_t length = 2; length <= n; length <<= 1) {
    const auto turn = std::polar(1.0, -2 * gs::kPi / length);
    for (size_t start = 0; start < n; start += length) {
      std::complex<double> phase = 1;
      for (size_t k = start; k < start + length / 2; ++k) {
        const auto even = a[k];
        const auto odd = a[k + length / 2] * phase;
        a[k] = even + odd;
        a[k + length / 2] = even - odd;
        phase *= turn;
      }
    }
  }
}

static constexpr size_t kSpectrumSize = 32768;
static Samples powerSpectrum(const Samples& x, size_t from) {
  std::vector<std::complex<double>> a(kSpectrumSize);
  for (size_t i = 0; i < kSpectrumSize; ++i)
    a[i] = x[from + i] * (1 - std::cos(2 * gs::kPi * i / kSpectrumSize));
  fourier(a);
  Samples power(kSpectrumSize / 2);
  for (size_t i = 0; i < power.size(); ++i)
    power[i] = std::norm(a[i]);
  return power;
}

// How alike the sound is to itself, a given number of samples later.
static double likeness(const Samples& x, size_t from, size_t length, size_t lag) {
  double product = 0, first = 0, second = 0;
  for (size_t i = from; i < from + length; ++i) {
    product += x[i] * x[i + lag];
    first += x[i] * x[i];
    second += x[i + lag] * x[i + lag];
  }
  return product / std::sqrt(first * second + 1e-30);
}
static double peakBetweenSamples(const Samples& y, size_t i) {
  const double curve = y[i - 1] - 2 * y[i] + y[i + 1];
  return i + (curve < 0 ? 0.5 * (y[i - 1] - y[i + 1]) / curve : 0);
}

// The pitch actually heard: the shortest time after which the sound repeats itself,
// then measured over as many repeats as fit, for accuracy finer than one sample.
static double pitchOf(const Samples& x, size_t from, size_t to) {
  const size_t shortest = 15;
  const size_t n = (to - from) / 2;
  Samples alike(n, 0.0);
  for (size_t lag = shortest; lag < n; ++lag)
    alike[lag] = likeness(x, from, n, lag);
  const double best = *std::max_element(alike.begin(), alike.end());

  size_t period = 0;
  for (size_t i = shortest + 1; i + 1 < n && !period; ++i) {
    if (alike[i] > 0.93 * best && alike[i] >= alike[i - 1] && alike[i] >= alike[i + 1])
      period = i;
  }
  if (!period)
    return 0;

  double length = peakBetweenSamples(alike, period);
  for (int repeats = 2; repeats <= 40; ++repeats) {
    const size_t guess = size_t(length * repeats);
    if (guess + 4 >= n)
      break;  // the search below looks at guess + 4
    size_t at = guess;
    for (size_t i = guess - 2; i <= guess + 3; ++i) {
      if (alike[i] > alike[at])
        at = i;
    }
    length = peakBetweenSamples(alike, at) / repeats;
  }
  return 44100 / length;
}

// Roughly how loud it seems: the ear is about 6 dB sharper around 3.5 kHz.
static double earLevel(const Samples& x, size_t from, size_t to, gs::SVF& ear) {
  double sum = 0;
  for (size_t i = from; i < to; ++i) {
    const double v = x[i] + ear.tick(x[i]).band;
    sum += v * v;
  }
  return std::sqrt(sum / (to - from));
}
static gs::SVF newEar() {
  gs::SVF ear;
  ear.set(3500, 1, 44100);
  return ear;
}

// ---- The vowels ----
struct SungVowel {
  int pattern;
  int step;  // how many notes into that pattern
  const char* name;
};
static const SungVowel kSung[P::kNumVowels] = {{P::kAhEhOh, 0, "ah"},
                                               {P::kAhEhOh, 1, "eh"},
                                               {P::kAhEhOh, 2, "oh"},
                                               {P::kEeOoh, 0, "ee"},
                                               {P::kEeOoh, 1, "ooh"}};

// Power of one overtone of the vocal cords, before the mouth shapes it.
static double cordPower(int harmonic) {
  const int steps = 4096;
  std::complex<double> sum = 0;
  for (int i = 0; i < steps; ++i) {
    const double phase = (i + 0.5) / steps;
    const double open = phase / 0.62;
    if (open < 1)
      sum += open * (2 - 3 * open) * std::polar(1.0, -2 * gs::kPi * harmonic * phase);
  }
  return std::norm(sum / double(steps)) + 1e-9;
}

struct Resonance {
  double decibels;
  double hz;
};

// Sings very low, so that the overtones lie close together and trace the shape of the mouth.
// The cords have ripples of their own, divided out so they are not taken for resonances.
static std::vector<Resonance> resonancesOf(int vowel, double formant) {
  const SungVowel& sung = kSung[vowel];
  const double noteEvery = 1.1;
  Player player(kPlain);
  player.set({{P::kVowels, double(sung.pattern)}, {P::kFormant, formant}});
  Events events;
  for (int i = 0; i <= sung.step; ++i)
    events.push_back({i * noteEvery, Event::On, 24});
  const Audio audio = player.play(3 * noteEvery, events);
  const Samples power = powerSpectrum(audio[0], size_t((sung.step * noteEvery + 0.12) * 44100));

  const double hz = hzOfNote(24);
  const double binsPerHarmonic = hz * kSpectrumSize / 44100;
  Samples level;
  for (int k = 0; k * hz < 7000; ++k) {
    double sum = 1e-20;
    for (int b = int((k - 0.5) * binsPerHarmonic) + 1; b < (k + 0.5) * binsPerHarmonic; ++b)
      if (b > 0)
        sum += power[b];
    level.push_back(10 * std::log10(sum / (cordPower(k) * k * k + 1e-9)));
  }
  std::vector<Resonance> found;
  for (size_t k = 2; k + 1 < level.size(); ++k) {
    if (level[k] > level[k - 1] && level[k] >= level[k + 1])
      found.push_back({level[k], hz * peakBetweenSamples(level, k)});
  }
  return found;
}

static void checkResonances(Bench& t) {
  double worst = 0;
  std::string where;
  for (double formant : {-12., -6., 0., 4., 8., 12.}) {
    for (int vowel = 0; vowel < P::kNumVowels; ++vowel) {
      auto found = resonancesOf(vowel, formant);
      found.resize(std::max<size_t>(found.size(), 2), {-999, 1});
      const auto louder = [](auto& a, auto& b) { return a.decibels > b.decibels; };
      std::sort(found.begin(), found.end(), louder);
      const double low = std::min(found[0].hz, found[1].hz);
      const double high = std::max(found[0].hz, found[1].hz);
      const double size = std::pow(2, formant / 12);
      const double error = std::max(std::abs(low / (P::kFormantHz[vowel][0] * size) - 1),
                                    std::abs(high / (P::kFormantHz[vowel][1] * size) - 1));
      if (error <= worst)
        continue;
      worst = error;
      where = fmt("%s at %+.0f st: %.0f and %.0f Hz", kSung[vowel].name, formant, low, high);
    }
  }
  t.expect(worst < 0.10, "the two strongest resonances of every vowel are where they should be",
           fmt("worst is %.1f%% out, ", worst * 100) + where);
}

static bool singsInOrder(int pattern, std::initializer_list<int> wanted) {
  Player player({{P::kVowels, double(pattern)}});
  bool ok = true;
  for (int vowel : wanted) {
    const int note = 60 + vowel;
    player.play(0.15, {{0, Event::On, note}, {0.1, Event::Off, note}});
    ok &= player.dsp.vowel() == vowel;
  }
  return ok;
}

static void checkVowelOrder(Bench& t) {
  bool ok = singsInOrder(P::kAhOh, {P::kAh, P::kOh, P::kAh, P::kOh});
  ok &= singsInOrder(P::kAhEhOh, {P::kAh, P::kEh, P::kOh, P::kAh, P::kEh, P::kOh, P::kAh});
  ok &= singsInOrder(P::kEeOoh, {P::kEe, P::kOoh, P::kEe});
  ok &= singsInOrder(P::kHoldAh, {P::kAh, P::kAh, P::kAh});

  Player random({{P::kVowels, P::kRandom}});
  bool used[P::kNumVowels] = {};
  int last = -1;
  for (int i = 0; i < 60; ++i) {
    random.play(0.05, {{0, Event::On, 60}, {0.04, Event::Off, 60}});
    ok &= random.dsp.vowel() != last;
    last = random.dsp.vowel();
    used[last] = true;
  }
  for (bool u : used)
    ok &= u;
  t.expect(ok, "each note steps to the next vowel, and Random uses all five without repeating one");
}

// ---- Pitch ----
static void checkPitch(Bench& t) {
  double worstHeld = 0, worstChop = 0;
  for (int note = 36; note <= 84; ++note) {
    Player held(kPlain);
    const Audio audio = held.play(1, {{0, Event::On, note}});
    const double error = centsBetween(pitchOf(audio[0], 9000, 26000), hzOfNote(note));
    worstHeld = std::max(worstHeld, std::abs(error));
  }
  for (int note = 48; note <= 84; ++note) {
    Player chop;
    const Audio audio = chop.play(0.3, {{0, Event::On, note}});
    const double error = centsBetween(pitchOf(audio[0], 2600, 6200), hzOfNote(note));
    worstChop = std::max(worstChop, std::abs(error));
  }
  t.expect(worstHeld < 12, "sings the note you play, across four octaves",
           fmt("at most %.1f cents out", worstHeld));
  t.expect(worstChop < 40, "short default chops land on the note too, doubles, vibrato and all",
           fmt("at most %.1f cents out", worstChop));
}

static void checkBend(Bench& t) {
  double worst = 0;
  for (double bend : {-1., -0.5, 0.5, 1.}) {
    Player player(kPlain);
    const Audio audio = player.play(1, {{0, Event::On, 60}, {0.1, Event::Bend, 0, bend}});
    const double cents = centsBetween(pitchOf(audio[0], 17640, 35280), hzOfNote(60));
    worst = std::max(worst, std::abs(cents - 200 * bend));
  }
  t.expect(worst < 12, "the pitch wheel bends two semitones each way",
           fmt("at most %.1f cents out", worst));
}

// Pitch in cents around middle A, every 10 ms once the vibrato has grown to full depth.
static Samples pitchTrack(double vibrato) {
  Player player(kPlain);
  player.set({{P::kVibrato, vibrato}});
  const Audio audio = player.play(1, {{0, Event::On, 69}});
  Samples cents;
  for (size_t i = 14000; i + 1764 < 39000; i += 441)
    cents.push_back(centsBetween(pitchOf(audio[0], i, i + 1764), 440));
  return cents;
}
static double spreadOf(const Samples& x) {
  const auto ends = std::minmax_element(x.begin(), x.end());
  return *ends.second - *ends.first;
}

static void checkVibrato(Bench& t) {
  const Samples full = pitchTrack(100);
  const double off = spreadOf(pitchTrack(0));
  const double half = spreadOf(pitchTrack(50));
  int crossings = 0;
  for (size_t i = 1; i < full.size(); ++i)
    crossings += (full[i] > 0) != (full[i - 1] > 0);
  const double rate = crossings / 2.0 / (full.size() * 0.01);
  t.expect(off < 12 && half > 55 && half < 90 && spreadOf(full) > 120 && spreadOf(full) < 165,
           "Vibrato wobbles the pitch as far as the knob says",
           fmt("%.0f cents from end to end at 0%%, %.0f at 50%%, %.0f at 100%%", off, half,
               spreadOf(full)));
  t.expect(rate > 4.5 && rate < 6.5, "at the speed of a real singer", fmt("%.1f a second", rate));
}

// ---- Chops ----
static void checkLength(Bench& t) {
  double worst = 0;
  for (double wanted : {30., 60., 180., 400., 1000.}) {
    Player player(kPlain);
    player.set({{P::kLength, wanted}});
    const Audio audio = player.play(1.5, {{0, Event::On, 72}});
    const double threshold = peak(audio) * 0.05;
    size_t last = 0;
    for (size_t i = 0; i < audio[0].size(); ++i) {
      if (std::abs(audio[0][i]) > threshold)
        last = i;
    }
    worst = std::max(worst, std::abs(last / 44.1 - wanted) / wanted);
  }
  t.expect(worst < 0.2, "chops last as long as the knob says", fmt("within %.0f%%", worst * 100));
}

static int countChops(const Audio& audio) {
  int count = 0;
  bool on = false;
  for (size_t i = 0; i + 441 <= audio[0].size(); i += 220) {
    const double level = rms(audio, i, i + 441);
    if (!on && level > 0.03) {
      on = true;
      ++count;
    }
    if (level < 0.008)
      on = false;
  }
  return count;
}

struct Host {
  const char* name;
  double bpm;
  bool playing;
  bool positionMoves;
  int block;
};

static void checkRepeat(Bench& t) {
  // clang-format off
  static const Host kHosts[] = {
    {"120 BPM",           120, true,  true,  256},
    {"90 BPM",            90,  true,  true,  256},
    {"no position",       120, true,  false, 4096},
    {"no tempo",          0,   false, true,  256},
    {"no tempo, playing", 0,   true,  true,  4096},
    {"12 BPM",            12,  true,  true,  4096},
    {"5 BPM",             5,   true,  true,  4096},
    {"999 BPM",           999, true,  true,  4096},
  };
  // clang-format on
  bool ok = true;
  std::string wrong;
  for (auto& host : kHosts) {
    for (int rate = 1; rate <= 3; ++rate) {
      if (host.bpm > 900 && rate > 1)
        continue;  // 33 chops a second blur into one
      Player player({{P::kRepeat, double(rate)}, {P::kLength, 1000}, {P::kBreath, 0}});
      player.bpm = host.bpm;
      player.playing = host.playing;
      player.positionMoves = host.positionMoves;
      player.block = host.block;
      const double beatSeconds = 60 / (host.bpm > 0 ? host.bpm : 120);
      const int beats = host.bpm > 0 && host.bpm < 20 ? 2 : 8;
      const int wanted = beats << (rate - 1);
      const double lastGap = 0.1 * beatSeconds / (1 << (rate - 1));
      const Audio audio = player.play(beats * beatSeconds - lastGap, {{0, Event::On, 72}});
      const int got = countChops(audio);
      if (got == wanted)
        continue;
      ok = false;
      wrong += fmt("%s at rate %d: %d, not %d. ", host.name, rate, got, wanted);
    }
  }
  t.expect(ok, "Repeat plays the right number of chops, from 5 to 999 BPM or with no tempo", wrong);
}

// ---- Other knobs ----
static void checkDoubles(Bench& t) {
  const auto widest = [](double doubles) {
    Player player({{P::kDoubles, doubles}});
    const Audio audio = player.play(0.5, {{0, Event::On, 60}});
    double most = 0;
    for (size_t i = 0; i < audio[0].size(); ++i)
      most = std::max(most, std::abs(audio[0][i] - audio[1][i]));
    return most;
  };
  t.expect(widest(0) < 1e-12 && widest(100) > 0.05,
           "Doubles goes from exactly mono to properly wide");
}

// Two things make the crunch: fewer samples a second, which mirrors overtones to where a dark
// voice has none, and fewer levels, which adds a rough bed under the voice.
// The bed is measured below the note, where the voice itself has nothing.
static void checkCrush(Bench& t) {
  Samples mirrored, rough;
  double quietest = 1e9, loudestSeen = 0;
  for (double amount : {0., 50., 100.}) {
    Player player(kDark);
    player.set({{P::kLength, 1000}, {P::kCrush, amount}});
    const Audio audio = player.play(1, {{0, Event::On, 81}});
    mirrored.push_back(toDb(rms(filtered(audio, 5000, true), 8820, 35280)));
    const Samples power = powerSpectrum(audio[0], 5000);
    const auto powerBetween = [&](double low, double high) {
      const double bins = kSpectrumSize / 44100.0;
      return std::accumulate(&power[size_t(low * bins)], &power[size_t(high * bins)], 0.0);
    };
    rough.push_back(10 * std::log10(powerBetween(200, 600) / powerBetween(50, 5000)));
    quietest = std::min(quietest, rms(audio, 8820, 35280));
    loudestSeen = std::max(loudestSeen, rms(audio, 8820, 35280));
  }
  t.expect(mirrored[1] > mirrored[0] + 20 && mirrored[2] > mirrored[1] + 3,
           "Crush lowers the sample rate",
           fmt("above 5 kHz: %.0f, %.0f and %.0f dB at 0, 50 and 100%%", mirrored[0], mirrored[1],
               mirrored[2]));
  t.expect(rough[1] > rough[0] + 10 && rough[2] > rough[1] + 5, "and makes each step coarser",
           fmt("the bed is %.0f, %.0f and %.0f dB", rough[0], rough[1], rough[2]));
  t.expect(toDb(loudestSeen / quietest) < 2, "without changing how loud it is",
           fmt("%.1f dB", toDb(loudestSeen / quietest)));
}

struct KnobStep {
  int knob;
  double from, to;
  double limit;  // how much may change in the first 5 ms
};

// How much of a knob's effect has arrived 5 ms after it is slammed, against its full effect later.
// The same note is sung with and without the change, so only the change itself is left.
static double suddenness(const KnobStep& step, int note, double when, bool upwards) {
  const auto sing = [&](bool change) {
    Player player(kPlain);
    player.block = 64;
    player.set({{P::kVowels, P::kHoldAh}});
    player.beforeBlock = [&](double seconds) {
      const bool atEnd = (change && seconds >= when) == upwards;
      player.knobs[step.knob] = atEnd ? step.to : step.from;
    };
    return player.play(0.8, {{0, Event::On, note, 1}});
  };
  Audio difference = sing(false);
  mix(difference, sing(true), -1);
  const size_t at = size_t(when * 44100);
  return rms(difference, at, at + 220) / rms(difference, at + 2646, at + 4410);
}

static void checkSmoothKnobs(Bench& t) {
  // clang-format off
  static const KnobStep kSteps[] = {
    {P::kFormant, -12, 12, 0.35},
    {P::kBreath, 0, 100, 0.2},
    {P::kVibrato, 0, 100, 0.02},
    {P::kCrush, 0, 30, 0.3},
    {P::kCrush, 30, 100, 0.45},
    {P::kDoubles, 0, 100, 0.2},
    {P::kOutput, -24, 0, 0.2},
  };
  // clang-format on
  for (auto& step : kSteps) {
    double sum = 0;
    int count = 0;
    for (int note : {50, 57, 64, 71}) {
      for (double when : {0.4, 0.45, 0.5, 0.55}) {
        for (bool upwards : {false, true}) {
          sum += suddenness(step, note, when, upwards);
          ++count;
        }
      }
    }
    const char* name = P::kParams[step.knob].name;
    t.expect(sum / count < step.limit,
             fmt("slamming %s from %g to %g eases in", name, step.from, step.to),
             fmt("%.1f%% of the change in 5 ms", 100 * sum / count));
  }
}

static void checkPresetLoudness(Bench& t) {
  Run tune;
  tune.bpm = 120;
  static const int kNotes[] = {60, 64, 67, 72};
  for (int i = 0; i < 8; ++i)
    tune.notes.push_back({double(i), 0.9, kNotes[i % 4]});
  Samples levels;
  for (int i = 0; i < int(std::size(P::kPresets)); ++i)
    levels.push_back(toDb(loudest(run<P>(silence(2, 4, 44100), preset<P>(i), tune))));
  const auto ends = std::minmax_element(levels.begin(), levels.end());
  t.expect(spreadOf(levels) < 5, "presets are close to each other in loudness",
           fmt("loudest moments from %.1f to %.1f dBFS, the first preset %.1f", *ends.first,
               *ends.second, levels[0]));
}

// ---- Ear safety ----
struct SweepResult {
  double seems = 0;     // loudest 50 ms, as the ear hears it
  double bump = 0;      // loudest 50 ms against the usual for that note
  double piercing = 0;  // loudest 50 ms between 2 and 5 kHz
  double highestPeak = 0;
  std::string where;
};

// Holds a note on each vowel while Formant slides from end to end, so that every overtone passes
// slowly through every resonance, with no breath or doubles to soften it.
static void sweepNote(int note, int pattern, bool upwards, SweepResult& result) {
  const int firstVowel = pattern == P::kEeOoh ? P::kEe : P::kAh;
  const int vowels = pattern == P::kEeOoh ? 2 : 3;
  Player player(kPlain);
  player.block = 64;
  player.set({{P::kVowels, double(pattern)}});
  player.beforeBlock = [&](double seconds) {
    const double through = seconds - std::floor(seconds);
    player.knobs[P::kFormant] = upwards ? -12 + 24 * through : 12 - 24 * through;
  };
  Events events;
  for (int i = 0; i < vowels; ++i)
    events.push_back({double(i), Event::On, note, 1});
  const Audio audio = player.play(vowels, events);
  result.highestPeak = std::max(result.highestPeak, peak(audio));

  Audio band = audio;
  gs::SVF piercing[2];
  for (auto& stage : piercing)
    stage.set(3200, 1, 44100);
  for (double& v : band[0])
    v = piercing[1].tick(piercing[0].tick(v).band).band;
  band.resize(1);

  gs::SVF ear = newEar();
  const size_t window = 2205;
  for (int vowel = 0; vowel < vowels; ++vowel) {
    Samples levels;
    for (int w = 0; w < 18; ++w) {
      const size_t from = vowel * 44100 + w * window;
      levels.push_back(earLevel(audio[0], from, from + window, ear));
      result.piercing = std::max(result.piercing, rms(band, from, from + window));
      if (levels.back() <= result.seems)
        continue;
      result.seems = levels.back();
      result.where = fmt("note %d, %s", note, kSung[firstVowel + vowel].name);
    }
    Samples middle(levels.begin() + 1, levels.end() - 1);  // leave out the start and the fade
    std::sort(middle.begin(), middle.end());
    result.bump = std::max(result.bump, middle.back() / middle[middle.size() / 2]);
  }
}

static void checkNoShriek(Bench& t) {
  Player player(kPlain);
  const Audio middleA = player.play(0.8, {{0, Event::On, 69}});
  gs::SVF ear = newEar();
  const double normal = earLevel(middleA[0], 4410, 30870, ear);

  SweepResult result;
  for (int note = 0; note < 128; ++note) {
    for (bool upwards : {false, true}) {
      sweepNote(note, P::kAhEhOh, upwards, result);
      sweepNote(note, P::kEeOoh, upwards, result);
    }
  }
  t.expect(result.seems < normal * gs::dbToGain(4),
           "no note, vowel or formant setting ever shrieks",
           fmt("the worst moment seems %+.1f dB against a plain middle A, on ",
               toDb(result.seems / normal)) +
               result.where);
  t.expect(result.bump < gs::dbToGain(4), "an overtone passing through a resonance causes no bump",
           fmt("%+.1f dB at most over the same note's usual level", toDb(result.bump)));
  t.expect(result.piercing < 0.16 && result.highestPeak < 0.9,
           "the piercing range, 2 to 5 kHz, stays low throughout",
           fmt("%.1f dBFS at most, peak %.1f dB", toDb(result.piercing), toDb(result.highestPeak)));
}

struct Dice {
  std::mt19937 generator;
  explicit Dice(unsigned seed) : generator(seed) {}
  int below(int n) { return int(generator() % unsigned(n)); }
  double knob(int index) {
    const gs::Param& param = P::kParams[index];
    const double value = param.min + below(5) / 4.0 * (param.max - param.min);
    return param.kind == gs::Param::Knob ? value : std::round(value);
  }
};

static void checkFullVolume(Bench& t) {
  Dice dice(3);
  double level = 0, top = 0, high = 0;
  for (int i = 0; i < 160; ++i) {
    Player player;
    for (int k = 0; k < P::kNumParams; ++k)
      player.knobs[k] = dice.knob(k);
    player.knobs[P::kOutput] = 0;
    Events events;
    for (int k = 0; k < 8; ++k)
      events.push_back({k * 0.25, Event::On, dice.below(128), 1});
    const Audio audio = player.play(2, events);
    level = std::max(level, loudest(audio));
    top = std::max(top, peak(audio));
    high = std::max(high, loudest(filtered(audio, 2500, true)));
  }
  t.expect(level < gs::dbToGain(-6) && top <= 0.9 + 1e-9,
           "at full volume, the wildest settings stay under control",
           fmt("loudest %.1f dBFS, peak %.1f dB, above 2.5 kHz %.1f dBFS", toDb(level), toDb(top),
               toDb(high)));
}

static void checkFalseTones(Bench& t) {
  double worst = 0;
  for (int note : {84, 91, 96}) {
    Player player(kPlain);
    const Audio audio = player.play(0.8, {{0, Event::On, note}});
    const Audio under = filtered(audio, 500, false);
    worst = std::max(worst, rms(under, 8820, 26460) / rms(audio, 8820, 26460));
  }
  t.expect(worst < 0.02, "high notes have no false tones under them", fmt("%.0f dB", toDb(worst)));
}

static void checkNoSpikes(Bench& t) {
  double worst = 0;
  for (int note : {40, 60, 76, 90}) {
    double still = 0;
    for (double formant : {-12., 0., 12.}) {
      for (double breath : {0., 100.}) {
        Player player(kPlain);
        player.set({{P::kFormant, formant}, {P::kBreath, breath}});
        still = std::max(still, peak(player.play(1, {{0, Event::On, note}})));
      }
    }
    Player player(kPlain);
    player.block = 64;
    int blocks = 0;
    player.beforeBlock = [&](double) {
      ++blocks;
      player.knobs[P::kFormant] = (blocks / 12) % 2 ? 12 : -12;
      player.knobs[P::kBreath] = (blocks / 30) % 2 ? 100 : 0;
    };
    worst = std::max(worst, peak(player.play(1, {{0, Event::On, note}})) / still);
  }
  t.expect(worst < 1.41, "slamming Formant and Breath up and down does not spike",
           fmt("%+.1f dB against holding them still", toDb(worst)));
}

static void checkManyKeys(Bench& t) {
  Events every;
  for (int note = 0; note < 128; ++note)
    every.push_back({0, Event::On, note, 1});
  every.push_back({0, Event::On, 60, 1});
  Player one(kPlain), all(kPlain);
  const double ratio = loudest(all.play(1, every)) / loudest(one.play(1, {{0, Event::On, 60, 1}}));
  t.expect(ratio < 1.12, "all 128 keys at once is no louder than one",
           fmt("%+.1f dB", toDb(ratio)));
}

// ---- Clicks ----
static double plainClickLevel() {
  double level = 3e-4;  // about -70 dBFS, too faint to hear
  for (int note = 57; note <= 69; ++note) {
    Player player(kDark);
    player.set({{P::kLength, 1000}});
    level = std::max(level, clickLevel(player.play(0.8, {{0, Event::On, note, 1}})));
  }
  return level;
}

static void checkClicks(Bench& t) {
  double worst = 0;
  const char* where = "";
  const double plain = plainClickLevel();
  const auto listen = [&](const Audio& audio, const char* name) {
    const double ratio = clickLevel(audio) / plain;
    if (ratio <= worst)
      return;
    worst = ratio;
    where = name;
  };
  {
    Player player(kDark);
    Events events;
    for (int i = 0; i < 20; ++i)
      events.push_back({i * 0.047, Event::On, 57 + (i * 5) % 12, 1});
    listen(player.play(1.2, events), "fast notes");
  }
  {
    Player player(kDark);
    player.set({{P::kRepeat, 3}, {P::kLength, 1000}});
    listen(player.play(1.2, {{0, Event::On, 60, 1}}), "repeats");
  }
  {
    Player player(kDark);
    player.set({{P::kLength, 30}});
    Events events;
    for (int i = 0; i < 12; ++i)
      events.push_back({i * 0.08, Event::On, 57 + i, 1});
    listen(player.play(1.2, events), "the shortest chops");
  }
  {
    Player player(kDark);
    player.set({{P::kLength, 1000}});
    Audio audio = player.play(0.3, {{0, Event::On, 60, 1}});
    player.playing = false;
    append(audio, player.play(0.3));
    listen(audio, "stopping");
  }
  t.expect(worst < 2, "no clicks from fast notes, repeats, tiny chops or stopping",
           fmt("at worst %.1f times one plain chop, %s", worst, where));
}

// Compared with the same note held, at the moment of letting go, since the click was a faint one.
static void checkReleaseClicks(Bench& t) {
  double worst = 0, worstRestart = 0;
  for (int note : {48, 57, 64, 72}) {
    for (double when : {0.13, 0.2, 0.31, 0.5, 0.75}) {
      for (bool restart : {false, true}) {
        Player player(kDark);
        player.set({{P::kLength, 1000}});
        Events events = {{0, Event::On, note, 1}, {when, Event::Off, note}};
        if (restart)
          events.push_back({when + 0.02, Event::On, note, 1});
        Audio high = filtered(player.play(1, events), 9000, true);
        const size_t from = size_t((when - 0.002) * 44100);
        for (auto& c : high)
          c = Samples(c.begin() + from, c.begin() + from + 8820);
        double& most = restart ? worstRestart : worst;
        most = std::max(most, peak(high));
      }
    }
  }
  t.expect(worst < gs::dbToGain(-80), "letting go of a key never clicks",
           fmt("%.0f dBFS above 9 kHz", toDb(worst)));
  t.expect(worstRestart < gs::dbToGain(-80), "nor does playing again while it fades",
           fmt("%.0f dBFS", toDb(worstRestart)));
}

// ---- Notes that must end, and notes that must not ----
static void checkStopping(Bench& t) {
  double left = 0;
  bool stuck = false;
  for (int rate = 0; rate < 4; ++rate) {
    Player player({{P::kRepeat, double(rate)}, {P::kLength, 1000}});
    player.play(0.6, {{0, Event::On, 60}, {0.1, Event::On, 64}});
    player.playing = false;
    player.play(0.2);
    left = std::max(left, peak(player.play(3)));
    stuck |= player.dsp.sounding();
  }
  t.expect(left < 1e-9 && !stuck, "stopping the song ends every chop and repeat it was holding");
}

static void checkJumping(Bench& t) {
  Player player({{P::kRepeat, 2}});
  player.play(0.5, {{0, Event::On, 60}});
  player.beat = 64;
  player.play(0.3);
  const double old = peak(player.play(2));
  player.beat = 8;
  const double fresh = loudest(player.play(1, {{0, Event::On, 65}}));
  t.expect(old < 1e-9 && fresh > 0.03,
           "jumping to another part ends the old notes and keeps the new one");
}

// Plays one buffer that the host wraps in the middle: the old note's end and the new note's start
// both come before the plugin is told that the song has moved.
static void playWrap(Player& player, const Events& events) {
  player.beat = 15.99;
  const double seconds = 1024 / 44100.0;
  player.block = 1024;
  player.play(seconds, events);
  player.beat = 0.036;
}

static void checkLoopWrap(Bench& t) {
  const double wrap = 0.005;
  bool kept = true, ended = true;
  for (int rate : {0, 2}) {
    Player player({{P::kRepeat, double(rate)}, {P::kLength, 400}});
    player.beat = 15;
    player.play(0.4, {{0, Event::On, 60}});
    playWrap(player, {{wrap, Event::Off, 60}, {wrap, Event::On, 67}});
    const Audio after = player.play(1);
    kept &= rms(after, 4410, 8820) > 0.03;  // still singing 100 to 200 ms in
    kept &= (rms(after, 22050) > 0.03) == (rate > 0);
    kept &= player.dsp.vowel() == (rate ? P::kAh + 4 % 3 : P::kAh);
    player.beat = 0;  // the next wrap, and still no note-off
    player.play(0.2);
    ended &= peak(player.play(1)) < 1e-9;
  }
  // A key already held before the wrap, whose note-off is lost, must not be the one that is kept.
  Player player({{P::kRepeat, 2}});
  player.beat = 15;
  player.play(0.4, {{0, Event::On, 60}});
  playWrap(player, {{wrap, Event::On, 67}, {wrap + 0.01, Event::Off, 67}});
  player.play(0.4);
  ended &= peak(player.play(1)) < 1e-9;
  t.expect(kept, "a note that starts where a loop wraps mid-buffer is not cut off");
  t.expect(ended, "and nothing older hangs on, even if note-offs are lost");
}

// Some hosts give no tempo. The position moving backwards must still end what the song was holding.
static void checkLoopWithoutTempo(Bench& t) {
  Player player({{P::kRepeat, 2}});
  player.bpm = 0;
  player.beat = 15;
  player.play(0.3, {{0, Event::On, 60}});
  player.beat = 15.6;
  const double beforeWrap = loudest(player.play(0.5));
  player.beat = 0;
  player.play(0.2);
  const double afterWrap = peak(player.play(2));
  t.expect(beforeWrap > 0.03 && afterWrap < 1e-9,
           "with no tempo, a repeating note whose note-off is lost ends where the loop wraps",
           fmt("%.0f dBFS before, %.0f after", toDb(beforeWrap), toDb(afterWrap)));
}

static void checkLetGo(Bench& t) {
  Player live({{P::kRepeat, 2}});
  live.playing = false;
  live.play(0.3, {{0, Event::On, 60}});
  live.playing = true;
  const double through = loudest(live.play(1));
  const double after = lastTenth(live.play(1, {{0, Event::Off, 60}}));
  t.expect(through > 0.03 && after < 1e-9,
           "a key held since before the song started carries on until you let go");

  Player two({{P::kRepeat, 2}});
  two.play(0.3, {{0, Event::On, 60}, {0.05, Event::On, 67}});
  const double back = loudest(two.play(1, {{0, Event::Off, 67}}));
  const double none = lastTenth(two.play(1, {{0, Event::Off, 60}}));
  two.play(0.4, {{0, Event::On, 60}, {0.1, Event::On, 67}, {0.2, Event::Off, 60}});
  two.play(0.2, {{0, Event::Control, 123, 0}});
  const double off = peak(two.play(1));
  t.expect(back > 0.03 && none < 1e-9 && off < 1e-9,
           "letting go of two keys in any order works, and so does All notes off");
}

static Events randomEvents(Dice& dice) {
  Events events;
  for (int k = dice.below(12); k > 0; --k) {
    const int kind = dice.below(10);
    const Event::Type type = kind < 6 ? Event::On : kind < 9 ? Event::Off : Event::Bend;
    const double value = type == Event::Bend ? dice.below(3) - 1.0 : dice.below(101) / 100.0;
    events.push_back({dice.below(100) * 0.001, type, dice.below(128), value});
  }
  return events;
}

static void checkChaos(Bench& t) {
  static const double kTempos[] = {0, 5, 60, 128, 240, 1e9};
  Dice dice(11);
  double top = 0, left = 0;
  bool ok = true;
  for (int round = 0; round < 12; ++round) {
    Player player({}, round % 3 ? 44100 : 96000);
    for (int i = 0; i < 40; ++i) {
      const int knob = dice.below(P::kNumParams);
      if (dice.below(4) == 0)
        player.knobs = preset<P>(dice.below(int(std::size(P::kPresets))));
      else
        player.knobs[knob] = dice.knob(knob);
      if (dice.below(8) == 0)
        player.playing = !player.playing;
      if (dice.below(8) == 0)
        player.beat = dice.below(64);
      if (dice.below(8) == 0)
        player.bpm = kTempos[dice.below(int(std::size(kTempos)))];
      const Audio audio = player.play(0.1, randomEvents(dice));
      top = std::max(top, peak(audio));
      ok &= finite(audio);
    }
    Events letGo;
    for (int note = 0; note < 128; ++note)
      letGo.push_back({0, Event::Off, note});
    player.playing = false;
    player.play(1.2, letGo);
    left = std::max(left, peak(player.play(1)));
    ok &= !player.dsp.sounding();
  }
  t.expect(ok && top <= 0.9 + 1e-9 && left < 1e-9,
           "random playing, knobs, tempos, stops and jumps never spike or leave a note behind",
           fmt("peak %.1f dB", toDb(top)));
}

static void pluginTests(Bench& t) {
  checkResonances(t);
  checkVowelOrder(t);
  checkPitch(t);
  checkBend(t);
  checkVibrato(t);
  checkLength(t);
  checkRepeat(t);
  checkDoubles(t);
  checkCrush(t);
  checkSmoothKnobs(t);
  checkPresetLoudness(t);
  checkNoShriek(t);
  checkFullVolume(t);
  checkFalseTones(t);
  checkNoSpikes(t);
  checkManyKeys(t);
  checkClicks(t);
  checkReleaseClicks(t);
  checkStopping(t);
  checkJumping(t);
  checkLoopWrap(t);
  checkLoopWithoutTempo(t);
  checkLetGo(t);
  checkChaos(t);
}
static void pluginDemos(Bench&) {}
