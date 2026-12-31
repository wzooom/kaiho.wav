// Audio buffers and the measurements the checks make on them.
#pragma once
#include "gs.h"
#include <vector>

using Audio = std::vector<std::vector<double>>;  // [channel][frame]

inline Audio silence(int channels, double seconds, double sr) {
  return Audio(channels, std::vector<double>(size_t(seconds * sr), 0.0));
}

// Broken samples count as endlessly loud, so that no check can miss them.
inline double levelOf(double value) {
  return std::isfinite(value) ? std::abs(value) : INFINITY;
}

inline double peak(const Audio& audio) {
  double highest = 0;
  for (const auto& channel : audio) {
    for (double value : channel) {
      highest = std::max(highest, levelOf(value));
    }
  }
  return highest;
}

// Average level of the frames in [from, to), over all channels.
inline double rms(const Audio& audio, size_t from = 0, size_t to = SIZE_MAX) {
  double sum = 0;
  size_t count = 0;
  for (const auto& channel : audio) {
    for (size_t i = from; i < std::min(to, channel.size()); ++i) {
      sum += channel[i] * channel[i];
      ++count;
    }
  }
  return count ? levelOf(std::sqrt(sum / count)) : 0;
}

// The highest average level of any stretch `windowFrames` long, trying one every `hopFrames`.
inline double loudestWindow(const Audio& audio, size_t windowFrames, size_t hopFrames) {
  double loudest = 0;
  for (size_t start = 0; start + windowFrames <= audio[0].size(); start += hopFrames) {
    loudest = std::max(loudest, rms(audio, start, start + windowFrames));
  }
  return loudest;
}

inline bool finite(const Audio& audio) {
  for (const auto& channel : audio) {
    for (double value : channel) {
      if (!std::isfinite(value)) {
        return false;
      }
    }
  }
  return true;
}

// Silence reads as -240 dB instead of minus infinity.
inline double toDb(double gain) {
  return 20 * std::log10(std::max(gain, 1e-12));
}

// Largest step between neighbouring samples: a cheap click detector for smooth signals.
inline double biggestStep(const Audio& audio) {
  double biggest = 0;
  for (const auto& channel : audio) {
    for (size_t i = 1; i < channel.size(); ++i) {
      biggest = std::max(biggest, levelOf(channel[i] - channel[i - 1]));
    }
  }
  return biggest;
}

// Level of one frequency over the frames in [from, to), as the amplitude of a sine.
inline double toneLevel(const std::vector<double>& samples, double hz, double sr, size_t from = 0,
                        size_t to = SIZE_MAX) {
  to = std::min(to, samples.size());
  double real = 0;
  double imaginary = 0;
  for (size_t i = from; i < to; ++i) {
    const double phase = 2 * gs::kPi * hz * i / sr;
    real += samples[i] * std::cos(phase);
    imaginary += samples[i] * std::sin(phase);
  }
  return 2 * std::sqrt(real * real + imaginary * imaginary) / std::max<size_t>(1, to - from);
}

// Adds `gain` times `added` to `audio`, as far as both last.
inline void mix(Audio& audio, const Audio& added, double gain = 1) {
  for (size_t c = 0; c < audio.size(); ++c) {
    const size_t frames = std::min(audio[c].size(), added[c].size());
    for (size_t i = 0; i < frames; ++i) {
      audio[c][i] += gain * added[c][i];
    }
  }
}

inline double largestDifference(Audio a, const Audio& b) {
  mix(a, b, -1);
  return peak(a);
}
