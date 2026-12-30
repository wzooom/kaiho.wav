#pragma once
#include <complex>
#include <functional>
#include "check.h"

// What the tests in tests.h are built from: playing exact events, and measuring what comes out.
using P = SampleKeysDSP;
using Event = gs::NoteEvent;
using Samples = std::vector<double>;
using samplekeys::kMiddleC;
using samplekeys::kNumSounds;
using samplekeys::kSoundNames;

struct Setting {
  int knob;
  double value;
};
using Settings = std::vector<Setting>;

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

// Holds one key, a number of semitones from the sound's original.
static Audio playKey(int sound, int shift, int length, double seconds) {
  Player player({{P::kSound, double(sound)}, {P::kLength, double(length)}});
  const int key = samplekeys::kSounds[sound].originalKey + shift;
  return player.play(seconds, {{0, Event::On, key}});
}

static double soundSeconds(int sound) {
  return samplekeys::Library::shared().sound(sound).seconds();
}

// The lowest strong tone of each sound, on its original key.
static double originalHz(int sound) {
  switch (sound) {
    case samplekeys::kSupersawChord:
      return kMiddleC / 2;
    case samplekeys::k808:
      return kMiddleC / 4;
    case samplekeys::kKick:
      return kMiddleC / 4;
    case samplekeys::kGlass:
      return kMiddleC * 2;
    default:
      return kMiddleC;
  }
}

// ---- Measuring ----
static double centsBetween(double hz, double wanted) {
  return 1200 * std::log2(hz / wanted);
}

// How long a sound lasts: until it is 40 dB below its loudest for good.
static double heardSeconds(const Audio& audio) {
  Samples levels;
  for (size_t i = 0; i + 441 <= audio[0].size(); i += 110)
    levels.push_back(rms(audio, i, i + 441));
  const double enough = 0.01 * *std::max_element(levels.begin(), levels.end());
  size_t last = 0;
  for (size_t i = 0; i < levels.size(); ++i) {
    if (levels[i] > enough)
      last = i;
  }
  return last * 110 / 44100.0;
}

static double loudest(const Audio& audio, double seconds = 0.2) {
  const size_t window = size_t(seconds * 44100);
  double most = 0;
  for (size_t i = 0; i + window <= audio[0].size(); i += window / 4)
    most = std::max(most, rms(audio, i, i + window));
  return most;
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

// What a stretch of sound looks like within 70 cents of a frequency.
struct PitchNear {
  double strongest = 0;  // where there is most sound, in cents away
  double average = 0;    // the middle of all of it, for detuned sounds
};
static PitchNear pitchNear(const Samples& x, double hz, size_t from, size_t to) {
  Samples faded(x.begin() + from, x.begin() + std::min(to, x.size()));
  for (size_t i = 0; i < faded.size(); ++i)
    faded[i] *= 1 - std::cos(2 * gs::kPi * i / faded.size());
  PitchNear result;
  double most = 0, sum = 0, total = 0;
  for (double cents = -70; cents <= 70; cents += 1) {
    const double level = toneLevel(faded, hz * std::exp2(cents / 1200), 44100);
    sum += level * level * cents;
    total += level * level;
    if (level <= most)
      continue;
    most = level;
    result.strongest = cents;
  }
  result.average = sum / (total + 1e-30);
  return result;
}

// How much sound lies between the overtones of a steady note, against all of it, in dB.
static double betweenOvertones(const Samples& x, double hz) {
  const Samples power = powerSpectrum(x, 6000);
  const double bin = 44100.0 / kSpectrumSize;
  double stray = 0, all = 0;
  for (size_t i = size_t(60 / bin); i < size_t(16000 / bin); ++i) {
    const double overtone = i * bin / hz;
    const double away = std::abs(overtone - std::round(overtone)) * hz;
    all += power[i];
    if (away > 12)
      stray += power[i];
  }
  return 10 * std::log10(stray / all);
}

// How much the loudness shakes, faster than about 15 times a second, in dB. Measured in octave
// bands, as an ear would, with the louder bands counting for more.
static double wobble(const Audio& audio, double seconds) {
  constexpr int kStep = 132;  // 3 ms
  const size_t end = std::min(audio[0].size(), size_t(seconds * 44100));
  double sum = 0, weights = 0;
  for (double hz = 125; hz < 12000; hz *= 2) {
    gs::SVF band[2];
    for (auto& stage : band)
      stage.set(hz, 1.4, 44100);
    Samples running(1, 0.0);  // power so far, for quick averages
    double power = 0;
    for (size_t i = 0; i < end; ++i) {
      const double v = band[1].tick(band[0].tick(audio[0][i]).band).band;
      power += v * v;
      if (i % kStep == kStep - 1)
        running.push_back(power);
    }
    const auto average = [&](size_t i, size_t reach) {
      return (running[i + reach + 1] - running[i - reach]) / (2 * reach + 1) + 1e-12;
    };
    double shake = 0;
    int count = 0;
    for (size_t i = std::max<size_t>(14, running.size() / 8); i + 16 < running.size(); ++i) {
      const double decibels = 10 * std::log10(average(i, 2) / average(i, 14));
      shake += decibels * decibels;
      ++count;
    }
    const double weight = std::sqrt(power);
    sum += weight * std::sqrt(shake / std::max(1, count));
    weights += weight;
  }
  return sum / weights;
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

// The loudest tenth of a second, as the ear hears it.
static double loudestToEar(const Samples& x, gs::SVF& ear) {
  double most = 0;
  for (size_t i = 0; i + 4410 <= x.size(); i += 4410)
    most = std::max(most, earLevel(x, i, i + 4410, ear));
  return most;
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
