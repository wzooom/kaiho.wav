// Sounds and measurements used by Slowed's own checks.
#pragma once
#include "check.h"
#include "dsp.h"
#include <utility>

namespace slowedtest {

using S = SlowedDSP;
using Changes = std::vector<std::pair<int, double>>;

constexpr double kRate = 44100;

inline size_t at(double seconds) {
  return size_t(seconds * kRate);
}

inline double speedOf(double semitones) {
  return std::exp2(semitones / 12);
}

// The bare effect: no reverb, no darkening, full level. Tests add what they need.
inline std::vector<double> bare(const Changes& changes = {}) {
  auto params = defaults<S>();
  params[S::kReverb] = 0;
  params[S::kDarkness] = 0;
  params[S::kOutput] = 0;
  for (auto& change : changes)
    params[change.first] = change.second;
  return params;
}

// ---- Playing with a song position the test chooses ----

struct Moment {
  gs::Transport transport;
  std::vector<double>* params;
};
using Script = std::function<void(double seconds, Moment&)>;

inline Audio perform(S& plugin, const Audio& in, std::vector<double> params, const Script& script,
                     int blockSize = 64) {
  Audio out = in;
  const size_t length = in[0].size();
  for (size_t pos = 0; pos < length; pos += size_t(blockSize)) {
    const int frames = int(std::min(size_t(blockSize), length - pos));
    Moment moment{{120, pos / kRate * 2, true}, &params};
    script(pos / kRate, moment);
    const double* from[2] = {in[0].data() + pos, in[1].data() + pos};
    double* to[2] = {out[0].data() + pos, out[1].data() + pos};
    gNoAlloc = true;
    plugin.process({from, to, 2, frames, params.data(), moment.transport, nullptr, 0});
    gNoAlloc = false;
  }
  return out;
}

inline Audio perform(const Audio& in, const std::vector<double>& params, const Script& script,
                     int blockSize = 64) {
  auto plugin = std::make_unique<S>();
  plugin->reset(kRate, blockSize);
  return perform(*plugin, in, params, script, blockSize);
}

inline Audio play(const Audio& in, const std::vector<double>& params) {
  return perform(in, params, [](double, Moment&) {});
}

inline int delayOf(double sampleRate) {
  auto plugin = std::make_unique<S>();
  plugin->reset(sampleRate, 64);
  return plugin->delayInSamples();
}

// ---- Sounds ----

inline void scale(Audio& audio, double gain) {
  for (auto& channel : audio) {
    for (double& v : channel)
      v *= gain;
  }
}

inline Audio fullScale(Audio audio) {
  scale(audio, 1 / peak(audio));
  return audio;
}

inline Audio repeat(const Audio& audio, double seconds) {
  Audio out = silence(2, seconds, kRate);
  for (size_t c = 0; c < 2; ++c) {
    for (size_t i = 0; i < out[c].size(); ++i)
      out[c][i] = audio[c][i % audio[c].size()];
  }
  return out;
}

inline Audio fullMix(double seconds) {
  const double beats = 16;
  Audio mixed = chordLoop(beats, 120, kRate);
  mix(mixed, kickLoop(beats, 120, kRate), 0.6);
  mix(mixed, hatLoop(beats, 120, kRate), 0.7);
  return repeat(mixed, seconds);
}

// Ticks on every half beat at 120 BPM. Returns where a tick lands, looking near `due`.
inline Audio tickTrack(double seconds) {
  Audio audio = silence(2, seconds, kRate);
  for (double t = 0.25; t < seconds - 0.1; t += 0.25) {
    for (size_t k = 0; k < 40; ++k) {
      const double v = 0.5 * std::sin(gs::kPi * k / 40);
      for (auto& channel : audio)
        channel[at(t) + k] = v;
    }
  }
  return audio;
}

struct Tick {
  double seconds;
  double level;
};
inline Tick tickNear(const Audio& audio, double due) {
  Tick best{0, 0};
  for (size_t i = at(due - 0.05); i < at(due + 0.05); ++i) {
    const double level = std::abs(audio[0][i]);
    if (level > best.level)
      best = {(double(i) - 20) / kRate, level};
  }
  return best;
}

// Three notes over a bass note, as they would sound at any speed. Overtones stop at 6 kHz.
constexpr double kChordHz[4] = {55, 220, 277.18, 329.63};
inline Audio steadyChord(double seconds, double speed) {
  Audio audio = silence(2, seconds, kRate);
  for (int note = 0; note < 4; ++note) {
    for (int h = 1; h * kChordHz[note] < 6000; ++h) {
      const double step = 2 * gs::kPi * kChordHz[note] * speed * h / kRate;
      const double level = (note == 0 ? 0.12 : 0.08) / h;
      for (size_t i = 0; i < audio[0].size(); ++i) {
        audio[0][i] += level * std::sin(step * i + 0.7 * h + note);
        audio[1][i] += level * std::sin(step * i + 1.1 * h + note);
      }
    }
  }
  return audio;
}

// ---- Measurements ----

inline double loudest(const Audio& audio, double from = 0, double window = 0.05) {
  const size_t length = at(window);
  double most = 0;
  for (size_t i = at(from); i + length <= audio[0].size(); i += length / 2) {
    most = std::max(most, rms(audio, i, i + length));
  }
  return most;
}

inline double peakBetween(const Audio& audio, double from, double to) {
  double most = 0;
  for (auto& channel : audio) {
    for (size_t i = at(from); i < std::min(at(to), channel.size()); ++i) {
      most = std::max(most, std::abs(channel[i]));
    }
  }
  return most;
}

// The average level between two frequencies, with steep edges.
inline double bandLevel(const Audio& audio, double lowHz, double highHz, double from = 0) {
  double sum = 0;
  size_t count = 0;
  for (auto& channel : audio) {
    gs::SVF filters[4];
    for (int i = 0; i < 4; ++i)
      filters[i].set(i < 2 ? lowHz : highHz, i % 2 ? 1.31 : 0.54, kRate);
    for (size_t i = 0; i < channel.size(); ++i) {
      double v = channel[i];
      for (int k = 0; k < 4; ++k) {
        const auto split = filters[k].tick(v);
        v = k < 2 ? split.high : split.low;
      }
      if (i < at(from))
        continue;
      sum += v * v;
      ++count;
    }
  }
  return std::sqrt(sum / std::max<size_t>(1, count));
}

// A meter for clicks: the loudest thing above 3 kHz. The test tone sits at 110 Hz, so
// whatever is up there does not belong.
inline double clicks(const Audio& audio, double from = 0.3) {
  double most = 0;
  for (auto& channel : audio) {
    gs::SVF first, second;
    first.set(3000, 0.7071, kRate);
    second.set(3000, 0.7071, kRate);
    for (size_t i = 0; i < channel.size(); ++i) {
      const double v = second.tick(first.tick(channel[i]).high).high;
      if (i >= at(from))
        most = std::max(most, std::abs(v));
    }
  }
  return most;
}

// How rough a steady chord has become: the energy that sits between its notes, against the
// energy of the notes.
inline double roughness(const Audio& audio, double speed) {
  constexpr int kLength = 1 << 16;
  slowed::Fourier fourier;
  fourier.resize(kLength);
  std::vector<slowed::Complex> spectrum(kLength);
  for (int i = 0; i < kLength; ++i) {
    const double fade = 0.5 - 0.5 * std::cos(2 * gs::kPi * (i + 0.5) / kLength);
    spectrum[size_t(i)].re = fade * audio[0][at(1) + size_t(i)];
  }
  fourier.forward(spectrum.data());

  std::vector<bool> isNote(kLength / 2, false);
  for (double hz : kChordHz) {
    for (int h = 1; h * hz < 6000; ++h) {
      const long bin = std::lround(hz * h * speed * kLength / kRate);
      for (long k = bin - 4; k <= bin + 4; ++k)
        isNote[size_t(k)] = true;
    }
  }
  double notes = 0;
  double between = 1e-12;
  for (size_t k = 0; k < isNote.size(); ++k) {
    (isNote[k] ? notes : between) += slowed::power(spectrum[k]);
  }
  return 10 * std::log10(between / notes);
}

// How much of a sound's energy lands in its strongest 2 ms: high for a crisp hit.
inline double crispness(const Audio& audio) {
  const size_t length = at(0.002);
  double most = 0;
  double sum = 0;
  for (size_t i = 0; i < audio[0].size(); ++i) {
    sum += audio[0][i] * audio[0][i];
    if (i >= length)
      sum -= audio[0][i - length] * audio[0][i - length];
    most = std::max(most, sum);
  }
  const double level = rms(audio);
  return 10 * std::log10(most / (level * level * audio[0].size()));
}

// Seconds to fade by 60 dB, judged from the drop between two moments after the sound ends.
inline double fadeTime(const Audio& audio, double end, double expected) {
  const double first = end + 0.1 * expected;
  const double second = end + 0.5 * expected;
  const double window = 0.08 * expected;
  const double a = rms(audio, at(first), at(first + window));
  const double b = rms(audio, at(second), at(second + window));
  return 60 * (second - first) / toDb(a / b);
}

}  // namespace slowedtest
