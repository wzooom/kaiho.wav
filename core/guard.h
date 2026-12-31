// The last thing every plugin's sound goes through. Rule for the whole project: nothing we
// make may hurt anyone's ears. Plugins must pass the ear checks without this; it is the
// safety net for whatever the checks missed.
#pragma once
#include "gs.h"

namespace gs {

class EarGuard {
public:
  // The output never passes this, unless the sound coming in was already louder.
  static constexpr double kCeiling = 0.98;

  void reset(double sr) {
    mSampleRate = sr;
    mGainRecovery = onePoleCoef(kRecoverySeconds, sr);
    mInputDecay = std::exp(-1.0 / (kInputHoldSeconds * sr));
    mFadeStep = 1.0 / (kFadeInSeconds * sr);
    mGain = 1;
    mFade = 0;
    mInputLevel = 0;
    mHeardPeak = 0;
    mMuteSamples = 0;
  }

  // Notes how loud the sound coming in is. Call it before the plugin runs, when the plugin may
  // write its output over its input. process() is then given no input.
  void hear(const sample* const* in, int channels, int frames) {
    for (int c = 0; c < channels; ++c) {
      for (int i = 0; i < frames; ++i) {
        mHeardPeak = std::max(mHeardPeak, trustedLevel(in[c][i]));
      }
    }
  }

  // Limits the output in place. Returns false if the plugin produced broken samples: reset it.
  // `in` may be null, and must not be the same memory as `out`: see hear().
  bool process(const sample* const* in, sample* const* out, int channels, int frames) {
    bool ok = true;
    mInputLevel = std::max(mInputLevel, mHeardPeak);
    mHeardPeak = 0;
    for (int i = 0; i < frames; ++i) {
      double inputPeak = 0;
      double outputPeak = 0;
      bool broken = false;
      for (int c = 0; c < channels; ++c) {
        if (in)
          inputPeak = std::max(inputPeak, trustedLevel(in[c][i]));
        broken = broken || isBroken(out[c][i]);
        outputPeak = std::max(outputPeak, std::abs(out[c][i]));
      }
      mInputLevel = std::max(inputPeak, mInputLevel * mInputDecay);

      if (broken) {
        ok = false;
        mMuteSamples = int(kMuteSeconds * mSampleRate);
        mFade = 0;
      }
      if (mMuteSamples > 0) {
        --mMuteSamples;
        for (int c = 0; c < channels; ++c)
          out[c][i] = 0;
        continue;
      }

      mFade = std::min(1.0, mFade + mFadeStep);
      const double gain = limiterGain(outputPeak) * mFade;
      for (int c = 0; c < channels; ++c)
        out[c][i] *= gain;
    }
    return ok;
  }

private:
  static constexpr double kRecoverySeconds = 0.15;   // for the gain to come back after a peak
  static constexpr double kInputHoldSeconds = 0.25;  // for a loud input to be forgotten
  static constexpr double kFadeInSeconds = 0.02;     // after a reset or a mute
  static constexpr double kMuteSeconds = 0.05;       // after a broken sample

  // The level of an input sample. Values this large are not real sound, and must not raise the
  // ceiling. The comparison is also false for a sample that is not a number.
  static double trustedLevel(sample x) {
    const double level = std::abs(x);
    return level < 16 ? level : 0;
  }

  static bool isBroken(sample x) { return !std::isfinite(x) || std::abs(x) > 1e4; }

  // Drops at once when a peak would pass the ceiling, and recovers slowly.
  double limiterGain(double peak) {
    const double ceiling = std::max(kCeiling, mInputLevel);
    if (peak * mGain > ceiling) {
      mGain = ceiling / peak;
    } else {
      mGain += mGainRecovery * (std::min(1.0, ceiling / std::max(peak, 1e-9)) - mGain);
    }
    return std::min(mGain, peak > 0 ? ceiling / peak : 1.0);
  }

  double mSampleRate = 44100;
  double mGainRecovery = 0;  // per sample
  double mInputDecay = 0;    // per sample
  double mFadeStep = 0;      // per sample

  double mGain = 1;
  double mFade = 0;        // 0..1, rises after a reset or a mute
  double mInputLevel = 0;  // recent peak of the sound coming in
  double mHeardPeak = 0;   // loudest input since the last process()
  int mMuteSamples = 0;    // left to stay silent
};

}  // namespace gs
