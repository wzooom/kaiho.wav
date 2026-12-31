// Finds the start of each kick drum hit in a drum track.
#pragma once
#include "gs.h"

namespace dotto {

class KickDetector {
public:
  void reset(double sr) {
    mSampleSeconds = 1 / sr;
    mLowPass.reset();
    mLowPass.set(160, 0.7, sr);  // a kick is mostly below this, hats and snares are above
    mFastRise = gs::onePoleCoef(0.0008, sr);
    mFastFall = gs::onePoleCoef(0.045, sr);
    mSlowCoef = gs::onePoleCoef(0.12, sr);
    mFast = 0;
    mSlow = 0;
    mSecondsSinceHit = 1e9;
    mArmed = true;
  }

  // Takes the next sample, and returns true if a hit starts here. `threshold` is the quietest
  // level that counts.
  bool hears(double x, double threshold) {
    const double level = std::abs(mLowPass.tick(x).low);
    mFast += (level > mFast ? mFastRise : mFastFall) * (level - mFast);
    mSlow += mSlowCoef * (mFast - mSlow);
    mSecondsSinceHit += mSampleSeconds;

    const bool settled = mFast < 0.5 * threshold || mFast < 1.15 * mSlow;
    if (mSecondsSinceHit > kShortestGapSeconds && settled)
      mArmed = true;

    const bool hit = mArmed && mFast > threshold && mFast > 1.6 * mSlow;
    if (hit) {
      mArmed = false;
      mSecondsSinceHit = 0;
    }
    return hit;
  }

private:
  static constexpr double kShortestGapSeconds = 0.07;  // so that one kick never counts twice

  double mSampleSeconds = 0;
  gs::SVF mLowPass;
  double mFastRise = 0;
  double mFastFall = 0;
  double mSlowCoef = 0;
  double mFast = 0;  // level right now
  double mSlow = 0;  // usual level lately: a hit stands out above it
  double mSecondsSinceHit = 0;
  bool mArmed = true;  // ready for another hit
};

}  // namespace dotto
