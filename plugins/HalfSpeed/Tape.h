// The recording that Half Speed reads back slowly. Positions are counted in samples since the
// plugin was reset, and wrap around inside the memory.
#pragma once
#include "gs.h"
#include <vector>

namespace halfspeed {

class Tape {
public:
  // Makes room for this many seconds. It allocates only when the size changes, and old sound is
  // not cleared: a reader never asks for anything recorded before its `oldest` position.
  void reset(double seconds, double sr) {
    size_t frames = 1;
    while (frames < size_t(seconds * sr))
      frames <<= 1;
    if (mFrames.size() != frames)
      mFrames.assign(frames, Frame{});
    mWrapMask = int64_t(frames) - 1;
    makeKernels();
  }

  void record(int64_t position, const double* channels) {
    Frame& frame = mFrames[size_t(position & mWrapMask)];
    frame.left = float(channels[0]);
    frame.right = float(channels[1]);
  }

  // Adds the sound at start + quarters / 4 samples to sum[0] and sum[1], half a kernel late so
  // that it never needs sound from the future. Before `oldest` it holds that first sample, so
  // that a reader never starts with a step.
  void addTo(double* sum, int64_t start, int64_t quarters, int64_t oldest, double level) const {
    const int64_t first = start + (quarters >> 2) - kHalfTaps - (kHalfTaps - 1);
    const double* kernel = mKernel[quarters & 3];
    double left = 0;
    double right = 0;
    for (int tap = 0; tap < kTaps; ++tap) {
      const int64_t position = std::max(oldest, first + tap);
      const Frame& frame = mFrames[size_t(position & mWrapMask)];
      left += kernel[tap] * frame.left;
      right += kernel[tap] * frame.right;
    }
    sum[0] += level * left;
    sum[1] += level * right;
  }

private:
  static constexpr int kHalfTaps = 12;
  static constexpr int kTaps = 2 * kHalfTaps;
  static constexpr int kPhases = 4;  // half and quarter speed only ever land on quarter samples

  struct Frame {
    float left = 0;
    float right = 0;
  };

  // The modified Bessel function I0, for the Kaiser window.
  static double besselI0(double x) {
    double sum = 1;
    double term = 1;
    for (int n = 1; n < 30; ++n) {
      term *= x * x / (4.0 * n * n);
      sum += term;
    }
    return sum;
  }

  // Band-limited reading between samples: a Kaiser-windowed sinc for each quarter-sample position.
  void makeKernels() {
    constexpr double kCutoff = 0.92;  // of the highest frequency the sample rate can hold
    constexpr double kKaiserBeta = 7;
    for (int phase = 0; phase < kPhases; ++phase) {
      double sum = 0;
      for (int tap = 0; tap < kTaps; ++tap) {
        const double distance = tap - (kHalfTaps - 1) - phase / 4.0;
        const double edge = distance / kHalfTaps;
        const double angle = kCutoff * gs::kPi * distance;
        const double sinc = std::abs(distance) < 1e-12 ? 1.0 : std::sin(angle) / angle;
        const double window = besselI0(kKaiserBeta * std::sqrt(std::max(0.0, 1 - edge * edge)));
        mKernel[phase][tap] = sinc * window;
        sum += mKernel[phase][tap];
      }
      for (double& weight : mKernel[phase])
        weight /= sum;
    }
  }

  std::vector<Frame> mFrames;
  int64_t mWrapMask = 0;
  double mKernel[kPhases][kTaps] = {};
};

}  // namespace halfspeed
