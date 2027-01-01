// Plays one drum sound from its recipe in kits.h.
#pragma once
#include "gs.h"
#include "kits.h"

namespace beatkeys {

// How much of a level is left one sample later, when it fades by two thirds in this many seconds.
inline double fadePerSample(double seconds, double sampleRate) {
  return std::exp(-1 / (std::max(seconds, 1e-4) * sampleRate));
}

struct Stereo {
  double left = 0, right = 0;
};

// Repeatable noise: a song sounds the same each time it is played.
class Noise {
public:
  void seed(std::uint32_t value) { mState = value ? value : 1; }
  double next() {
    mState ^= mState << 13;
    mState ^= mState >> 17;
    mState ^= mState << 5;
    return (mState & 0xFFFFFFu) / double(0x800000) - 1;
  }

private:
  std::uint32_t mState = 1;
};

// A square wave with its corners rounded off (polyBLEP), so that high notes do not whistle.
inline double roundedCorner(double phase, double step) {
  if (phase < step) {
    const double t = phase / step;
    return t + t - t * t - 1;
  }
  if (phase > 1 - step) {
    const double t = (phase - 1) / step;
    return t * t + t + t + 1;
  }
  return 0;
}

inline double wrapped(double phase) {
  return phase >= 1 ? phase - 1 : phase;
}

inline double nextSquare(double& phase, double step) {
  phase = wrapped(phase + step);
  const double halfway = wrapped(phase + 0.5);
  return (phase < 0.5 ? 1.0 : -1.0) + roundedCorner(phase, step) - roundedCorner(halfway, step);
}

inline double nextWave(Shape shape, double& phase, double step) {
  if (shape == kSquare)
    return 0.6 * nextSquare(phase, step);
  phase = wrapped(phase + step);
  if (shape == kTriangle)
    return 1 - 4 * std::abs(wrapped(phase + 0.25) - 0.5);
  return std::sin(2 * gs::kPi * phase);
}

// One hit, and the knobs as they were when it was struck. Knobs moved later only reach later hits.
struct Strike {
  int drum = 0, kit = 0;
  double level = 0;
  double semitones = 0;
  double punch = 0;          // 0 to 1
  bool byHand = false;       // from a single-drum key, not from a beat
  bool fromSong = false;     // that key was pressed while the song was playing
  std::uint32_t number = 0;  // counts up, so that no two hits have quite the same noise
};

class DrumVoice {
public:
  void start(const Strike& strike, double sampleRate) {
    *this = DrumVoice{};
    mOn = true;
    mStrike = strike;
    mSound = kKits[strike.kit][strike.drum];
    mSampleRate = sampleRate;
    mNoise.seed(scrambled(strike));
    const double unevenness = 1 + 0.05 * mNoise.next();
    // A punchy hit is lifted at the start by mSnap, so it is lowered here to make room.
    mLevel = strike.level * mSound.gain * unevenness / (1 + 0.4 * strike.punch);
    mSnap = 0.9 * strike.punch;
    mSnapFade = fadePerSample(0.012, sampleRate);
    mLeftGain = std::sqrt(1 - mSound.pan);
    mRightGain = std::sqrt(1 + mSound.pan);
    const double tuning = std::pow(2.0, strike.semitones / 12);
    startTone(tuning);
    // Noise moves half as far as the pitch, or it would turn dull or piercing.
    startHiss(std::sqrt(tuning));
  }

  Stereo next() {
    Stereo out;
    if (hasTone())
      out.left = out.right = nextTone();
    if (mAge >= mHoldSamples)
      mToneLevel *= mToneFade;
    if (hasHiss())
      addHiss(out);
    const double level = nextLevel();
    out.left *= level * mLeftGain;
    out.right *= level * mRightGain;
    ++mAge;
    if (finished())
      mOn = false;
    return out;
  }

  // Asking again can only make it sooner.
  void fadeOut(double seconds) {
    mFadingOut = true;
    mFadeOutStep = std::max(mFadeOutStep, 1 / (seconds * mSampleRate));
  }

  bool on() const { return mOn; }
  int drum() const { return mStrike.drum; }
  bool byHand() const { return mStrike.byHand; }
  bool fromSong() const { return mStrike.fromSong; }
  int age() const { return mAge; }  // in samples
  double fadeLeft() const { return mFadeLeft; }

private:
  static constexpr double kInaudible = 2e-4;
  static constexpr double kNoRiseSeconds =
      0.0004;  // even a sudden start needs this much, to not click
  static constexpr double kBurstGapSeconds = 0.0105, kBurstFadeSeconds = 0.004;
  static constexpr double kConsoleNoiseHz = 11000;
  static constexpr double kMetalHz = 317;

  static std::uint32_t scrambled(const Strike& strike) {
    std::uint32_t h = strike.number * 2654435761u + std::uint32_t(strike.drum) * 40503u + 1;
    h ^= h >> 15;
    h *= 2246822519u;
    return h ^ (h >> 13);
  }

  bool hasTone() const { return mSound.tone.level > 0; }
  bool hasHiss() const { return mHasNoise || mHasMetal; }
  // Punch also shortens the tail, so that hits stay separate.
  double tailLength() const { return 1.2 - 0.4 * mStrike.punch; }

  void startTone(double tuning) {
    Tone& tone = mSound.tone;
    tone.fastDrop *= 0.5 + mStrike.punch;
    tone.slowDrop *= 0.75 + 0.5 * mStrike.punch;
    mStep = tone.hz * tuning / mSampleRate;
    mFastDropFade = fadePerSample(tone.fastTime, mSampleRate);
    mSlowDropFade = fadePerSample(tone.slowTime, mSampleRate);
    mToneFade = fadePerSample(tone.fade * tailLength(), mSampleRate);
    mHoldSamples = int(tone.hold * mSampleRate);
    mDriveMakeup = tone.drive > 0 ? 1 / std::tanh(tone.drive) : 1;
  }

  void startHiss(double tuning) {
    Hiss& hiss = mSound.hiss;
    mHasNoise = hiss.noise > 0;
    mHasMetal = hiss.metal > 0;
    if (mStrike.drum == kKick)
      hiss.noise *= 0.4 + 1.2 * mStrike.punch;     // the click of the beater
    hiss.noise *= std::sqrt(mSampleRate / 44100);  // equally loud at any sample rate
    mHissFade = fadePerSample(hiss.fade * tailLength(), mSampleRate);
    mBurstsLeft = hiss.bursts;
    mBurstGap = int(kBurstGapSeconds * mSampleRate);
    mBurstFade = fadePerSample(kBurstFadeSeconds, mSampleRate);
    const double rise = hiss.rise > 0 ? hiss.rise : kNoRiseSeconds;
    mRiseSamples = std::max(1, int(rise * mSampleRate));
    // The Chip kit holds each noise value for a few samples, like an old game console.
    const bool steppy = mStrike.kit == kChip;
    mNoiseStep = steppy ? std::min(1.0, kConsoleNoiseHz * tuning / mSampleRate) : 1;
    mMetalStep = kMetalHz * tuning / mSampleRate;
    for (double& phase : mMetalPhase)
      phase = 0.5 + 0.5 * mNoise.next();
    if (hasHiss())
      setFilters(tuning);
  }

  void setFilters(double tuning) {
    // The limits keep the hats from getting shrill when they are tuned up.
    const double low = std::min(mSound.hiss.lowHz * tuning, 9500.0);
    const double high = std::min(std::max(mSound.hiss.highHz * tuning, low * 1.3), 12500.0);
    for (int side = 0; side < 2; ++side) {
      mLowCut[side].set(low, 0.7, mSampleRate);
      mHighCut[side].set(high, 0.6, mSampleRate);
    }
  }

  double nextTone() {
    const Tone& tone = mSound.tone;
    const double swoop = 1 + tone.fastDrop * mFastDropLeft + tone.slowDrop * mSlowDropLeft;
    const double step = std::min(0.3, mStep * swoop);
    double value = nextWave(tone.shape, mPhase, step);
    if (tone.overtoneLevel > 0) {
      const double overtoneStep = std::min(0.3, step * tone.overtoneRatio);
      const double overtone = nextWave(tone.shape, mOvertonePhase, overtoneStep);
      value = (value + tone.overtoneLevel * overtone) / (1 + tone.overtoneLevel);
    }
    if (tone.drive > 0)
      value = std::tanh(tone.drive * value) * mDriveMakeup;
    mFastDropLeft *= mFastDropFade;
    mSlowDropLeft *= mSlowDropFade;
    return value * (tone.level * mToneLevel);
  }

  void addHiss(Stereo& out) {
    double sides[2] = {};
    if (mHasNoise)
      addNoise(sides);
    if (mHasMetal)
      addMetal(sides);
    const double level = nextHissLevel();
    for (int side = 0; side < 2; ++side) {
      sides[side] = mHighCut[side].tick(mLowCut[side].tick(sides[side]).high).low;
    }
    out.left += level * sides[0];
    out.right += level * sides[1];
  }

  void addNoise(double* sides) {
    mNoisePhase += mNoiseStep;
    if (mNoisePhase >= 1) {
      mNoisePhase -= 1;
      mHeldNoise[0] = mNoise.next();
      mHeldNoise[1] = mNoise.next();
    }
    const double middle = 0.7071 * (mHeldNoise[0] + mHeldNoise[1]);
    for (int side = 0; side < 2; ++side) {
      const double mixed = (1 - mSound.width) * middle + mSound.width * mHeldNoise[side];
      sides[side] += mSound.hiss.noise * mixed;
    }
  }

  // Six clashing squares, the classic way to fake a cymbal. Three go to each side.
  void addMetal(double* sides) {
    constexpr double kRatios[6] = {1, 1.342, 1.7116, 1.5304, 2.1523, 2.6917};
    double sums[2] = {};
    for (int i = 0; i < 6; ++i)
      sums[i % 2] += nextSquare(mMetalPhase[i], mMetalStep * kRatios[i]);
    for (int side = 0; side < 2; ++side) {
      const double mixed = sums[side] + (1 - mSound.width) * sums[1 - side];
      sides[side] += mSound.hiss.metal * 0.4 * mixed;
    }
  }

  double nextHissLevel() {
    const double level = mHissLevel;
    if (mBurstsLeft == 0) {
      mHissLevel *= mHissFade;
      return level;
    }
    mHissLevel *= mBurstFade;
    if ((mAge + 1) % mBurstGap == 0) {
      mHissLevel = 1;
      --mBurstsLeft;
    }
    return level;
  }

  double nextLevel() {
    double level = mLevel * (1 + mSnap);
    mSnap *= mSnapFade;
    if (mAge < mRiseSamples)
      level *= gs::smoothstep((mAge + 1.0) / mRiseSamples);
    if (mFadingOut) {
      mFadeLeft -= mFadeOutStep;
      level *= gs::smoothstep(mFadeLeft);
    }
    return level;
  }

  bool finished() const {
    if (mFadeLeft <= 0)
      return true;
    const bool toneDone = !hasTone() || mToneLevel < kInaudible;
    const bool hissDone = !hasHiss() || (mBurstsLeft == 0 && mHissLevel < kInaudible);
    return toneDone && hissDone;
  }

  bool mOn = false;
  Strike mStrike;
  Sound mSound{};
  double mSampleRate = 44100;
  int mAge = 0;
  Noise mNoise;

  // The whole sound.
  double mLevel = 0, mLeftGain = 1, mRightGain = 1;
  double mSnap = 0, mSnapFade = 0;  // the extra level at the start, from Punch
  int mRiseSamples = 1;
  bool mFadingOut = false;
  double mFadeLeft = 1, mFadeOutStep = 0;

  // The tone. Phases and steps are in turns of the wave.
  double mPhase = 0, mOvertonePhase = 0, mStep = 0;
  double mFastDropLeft = 1, mFastDropFade = 0;
  double mSlowDropLeft = 1, mSlowDropFade = 0;
  double mToneLevel = 1, mToneFade = 0;
  int mHoldSamples = 0;
  double mDriveMakeup = 1;

  // The hiss.
  bool mHasNoise = false, mHasMetal = false;
  double mHissLevel = 1, mHissFade = 0;
  int mBurstsLeft = 0, mBurstGap = 1;
  double mBurstFade = 0;
  double mNoisePhase = 1, mNoiseStep = 1, mHeldNoise[2] = {};
  double mMetalPhase[6] = {}, mMetalStep = 0;
  gs::SVF mLowCut[2], mHighCut[2];
};

}  // namespace beatkeys
