// The last thing every plugin's sound goes through. Rule for the whole project: nothing we
// make may hurt anyone's ears. Plugins must pass the ear checks without this; it is the
// safety net for whatever the checks missed.
#pragma once
#include "gs.h"

namespace gs {

class EarGuard {
public:
  void reset(double sr) {
    mUp = 1.0 - std::exp(-1.0 / (0.15 * sr)); mHoldDown = std::exp(-1.0 / (0.25 * sr)); mRise = 1.0 / (0.02 * sr); mSR = sr;
    mGain = 1; mHeld = mHeard = 0; mFade = 0; mMute = 0;
  }
  // Returns false if the plugin produced broken samples: reset it.
  // Never lets the output pass full scale, unless the sound coming in was already louder than that.
  // in and out must not be the same memory here; when they might be, call hear() before the plugin runs.
  void hear(const sample* const* in, int channels, int frames) {
    for (int c = 0; c < channels; ++c) for (int i = 0; i < frames; ++i) { const double a = std::abs(in[c][i]); if (a < 16) mHeard = std::max(mHeard, a); }
  }
  bool process(const sample* const* in, sample* const* out, int channels, int frames) {
    bool ok = true; mHeld = std::max(mHeld, mHeard); mHeard = 0;
    for (int i = 0; i < frames; ++i) {
      double inPeak = 0, peak = 0;
      for (int c = 0; c < channels; ++c) {
        if (in) { const double a = std::abs(in[c][i]); if (a < 16) inPeak = std::max(inPeak, a); }
        if (!std::isfinite(out[c][i]) || std::abs(out[c][i]) > 1e4) { ok = false; mMute = int(0.05 * mSR); mFade = 0; }
      }
      mHeld = std::max(inPeak, mHeld * mHoldDown);
      if (mMute > 0) { --mMute; for (int c = 0; c < channels; ++c) out[c][i] = 0; continue; }
      mFade = std::min(1.0, mFade + mRise);
      for (int c = 0; c < channels; ++c) peak = std::max(peak, std::abs(out[c][i]));
      const double ceiling = std::max(kCeiling, mHeld), need = peak * mGain > ceiling ? ceiling / peak : 0;
      if (need > 0) mGain = need; else mGain += mUp * (std::min(1.0, ceiling / std::max(peak, 1e-9)) - mGain);
      const double g = std::min(mGain, peak > 0 ? ceiling / peak : 1.0) * mFade;
      for (int c = 0; c < channels; ++c) out[c][i] *= g;
    }
    return ok;
  }
  static constexpr double kCeiling = 0.98;
private:
  double mSR = 44100, mUp = 0, mHoldDown = 0, mRise = 0, mGain = 1, mHeld = 0, mFade = 0, mHeard = 0;
  int mMute = 0;
};

} // namespace gs
