// Keeps the effect's own sound below full scale, whatever comes in, and keeps silence silent.
#pragma once
#include "gs.h"

namespace slowed {

class Limiter {
public:
  void reset(double sampleRate, double threshold, double attack, double release) {
    mThreshold = threshold;
    mUp = 1 - std::exp(-1 / (attack * sampleRate));
    mDown = 1 - std::exp(-1 / (release * sampleRate));
    mLoud = 0;
  }

  void tick(double* sound) {
    const double now = std::max(std::abs(sound[0]), std::abs(sound[1]));
    mLoud += (now > mLoud ? mUp : mDown) * (now - mLoud);
    if (mLoud < 1e-15)
      mLoud = 0;
    const double gain = mLoud > mThreshold ? mThreshold / mLoud : 1;
    sound[0] *= gain;
    sound[1] *= gain;
  }

private:
  double mThreshold = 1;
  double mUp = 1;
  double mDown = 1;
  double mLoud = 0;
};

// Filters that fade towards zero for ever become very slow to work with.
inline void dropTrace(gs::SVF& filter) {
  if (std::abs(filter.s1) < 1e-15)
    filter.s1 = 0;
  if (std::abs(filter.s2) < 1e-15)
    filter.s2 = 0;
}

// Untouched up to `knee`, then bends smoothly and never reaches `ceiling`.
inline double roundOff(double x, double knee, double ceiling) {
  const double size = std::abs(x);
  if (size <= knee)
    return x;
  const double room = ceiling - knee;
  const double over = size - knee;
  return std::copysign(knee + room * over / (over + room), x);
}

}  // namespace slowed
