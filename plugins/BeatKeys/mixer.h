// Turns the drums into the finished sound: levels, Crunch, and the limits that protect your ears.
#pragma once
#include "drum.h"

namespace beatkeys {

// Soft clipping. It averages the curve between one sample and the next (first-order
// antiderivative), because clipping each sample alone adds a fizz of false high notes.
class SoftClipper {
public:
  double next(double input) {
    if (input == 0 && mLast == 0)
      return 0;
    const double area = areaUnderTanh(input);
    const double change = input - mLast;
    const bool tooClose = std::abs(change) <= 1e-4;  // dividing by it would lose all precision
    const double output = tooClose ? std::tanh(0.5 * (input + mLast)) : (area - mLastArea) / change;
    mLast = input;
    mLastArea = area;
    return output;
  }

private:
  static double areaUnderTanh(double x) {
    const double size = std::abs(x);
    return size + std::log1p(std::exp(-2 * size)) - 0.6931471805599453;
  }
  double mLast = 0, mLastArea = 0;
};

// For each setting of Crunch: how hard to drive the clipper, and the gain that makes a fading
// drum hit come out as loud as it went in. Worked out once, as it is too slow to do while playing.
class CrunchCurve {
public:
  void build(double hardestDrive, double typicalPeak, double trimAtFull) {
    for (int i = 0; i <= kPoints; ++i) {
      const double amount = double(i) / kPoints;
      mDrive[i] = 0.3 * std::pow(hardestDrive, amount);
      mMakeup[i] = matchingGain(mDrive[i], typicalPeak) * (1 - trimAtFull * amount);
    }
  }
  double drive(double amount) const { return read(mDrive, amount); }
  double makeup(double amount) const { return read(mMakeup, amount); }

private:
  static constexpr int kPoints = 64;

  static double matchingGain(double drive, double peak) {
    double before = 0, after = 0;
    for (int fade = 0; fade < 24; ++fade) {
      for (int turn = 0; turn < 16; ++turn) {
        const double wave = std::sin(2 * gs::kPi * (turn + 0.5) / 16);
        const double x = peak * std::exp(-fade / 8.0) * wave;
        const double y = std::tanh(drive * x);
        before += x * x;
        after += y * y;
      }
    }
    return std::sqrt(before / after);
  }

  static double read(const double* curve, double amount) {
    const double position = amount * kPoints;
    const int point = std::min(int(position), kPoints - 1);
    return curve[point] + (position - point) * (curve[point + 1] - curve[point]);
  }

  double mDrive[kPoints + 1] = {}, mMakeup[kPoints + 1] = {};
};

// Two limits, both before the Output knob reaches full scale. A normal beat hardly touches them.
class LoudnessGuard {
public:
  static constexpr double kHighestOutput = 0.95;

  void reset(double sampleRate) {
    mEnergyStep = 1 - std::exp(-1 / (0.12 * sampleRate));
    mRecoverStep = 1 - std::exp(-1 / (0.05 * sampleRate));
    mEnergy = 0;
    mPeakGain = 1;
  }

  void apply(Stereo& sound, double volume) {
    easeOffSteadyLoudness(sound);
    holdPeaks(sound, volume);
  }

private:
  // Before Output, so that a crowd of drums is held back at any volume.
  static constexpr double kSteadiest = 0.42, kHighestPeak = 1.4;

  // A beat has gaps in it. Frantic mashing does not, and that is what tires ears.
  void easeOffSteadyLoudness(Stereo& sound) {
    const double energy = 0.5 * (sound.left * sound.left + sound.right * sound.right);
    mEnergy += mEnergyStep * (energy - mEnergy);
    if (mEnergy <= kSteadiest * kSteadiest)
      return;
    const double gain = kSteadiest / std::sqrt(mEnergy);
    sound.left *= gain;
    sound.right *= gain;
  }

  void holdPeaks(Stereo& sound, double volume) {
    const double peak = std::max(std::abs(sound.left), std::abs(sound.right));
    const double highest = std::min(kHighestPeak, kHighestOutput / volume);
    mPeakGain += mRecoverStep * (1 - mPeakGain);
    if (peak * mPeakGain > highest)
      mPeakGain = highest / peak;
    sound.left *= mPeakGain * volume;
    sound.right *= mPeakGain * volume;
  }

  double mEnergy = 0, mEnergyStep = 1;
  double mPeakGain = 1, mRecoverStep = 1;
};

class Mixer {
public:
  struct Knobs {
    double kick, hats, output;  // as gains
    double crunch;              // 0 to 1
  };

  void reset(double sampleRate) {
    *this = Mixer{};
    mSampleRate = sampleRate;
    constexpr double kKnobSeconds = 0.02;
    for (auto* knob : {&mKick, &mHats, &mOutput, &mCrunch})
      knob->setTime(kKnobSeconds, sampleRate);
    mDrumCurve.build(26, 1.25, 0.2);
    mHatCurve.build(8, 0.4, 0.25);  // gentler, or loud hats would turn to spray
    mGuard.reset(sampleRate);
  }

  // Where the knobs are heading. The first call jumps there, so that a song does not start with a
  // fade.
  void aimKnobs(const Knobs& knobs) {
    mKnobs = knobs;
    if (mReady)
      return;
    mReady = true;
    mKick.snap(knobs.kick);
    mHats.snap(knobs.hats);
    mOutput.snap(knobs.output);
    mCrunch.snap(knobs.crunch);
  }

  template <int N>
  Stereo next(DrumVoice (&voices)[N], bool mono) {
    softenTrebleNowAndThen();
    Stereo drums, hats;
    const double kickGain = mKick.next(mKnobs.kick);
    const double hatGain = mHats.next(mKnobs.hats);
    for (DrumVoice& voice : voices) {
      if (!voice.on())
        continue;
      const bool hat = isHat(voice.drum());
      const double gain = voice.drum() == kKick ? kickGain : hat ? hatGain : 1.0;
      const Stereo sound = voice.next();
      Stereo& group = hat ? hats : drums;
      group.left += gain * sound.left;
      group.right += gain * sound.right;
    }
    if (mono) {
      drums.left = drums.right = 0.5 * (drums.left + drums.right);
      hats.left = hats.right = 0.5 * (hats.left + hats.right);
    }
    Stereo mix = crunched(drums, hats);
    mGuard.apply(mix, mOutput.next(mKnobs.output));
    return mix;
  }

  // Filters left alone fade towards numbers so tiny that they slow the processor down.
  void rest() {
    for (gs::SVF& filter : mSoftener) {
      if (std::abs(filter.s1) + std::abs(filter.s2) < 1e-9)
        filter.reset();
    }
  }

private:
  static constexpr int kSamplesPerFilterUpdate = 16;

  // More Crunch means more treble, so take some of it off again.
  void softenTrebleNowAndThen() {
    if (mUntilFilterUpdate-- > 0)
      return;
    mUntilFilterUpdate = kSamplesPerFilterUpdate - 1;
    const double hz = std::min(0.45 * mSampleRate, 17000 * std::pow(0.42, mCrunch.y));
    for (gs::SVF& filter : mSoftener)
      filter.set(hz, 0.7, mSampleRate);
  }

  Stereo crunched(const Stereo& drums, const Stereo& hats) {
    const double amount = mCrunch.next(mKnobs.crunch);
    const double drumDrive = mDrumCurve.drive(amount), drumMakeup = mDrumCurve.makeup(amount);
    const double hatDrive = mHatCurve.drive(amount), hatMakeup = mHatCurve.makeup(amount);
    const double left = mDrumClip[0].next(drums.left * drumDrive) * drumMakeup +
                        mHatClip[0].next(hats.left * hatDrive) * hatMakeup;
    const double right = mDrumClip[1].next(drums.right * drumDrive) * drumMakeup +
                         mHatClip[1].next(hats.right * hatDrive) * hatMakeup;
    return {mSoftener[0].tick(left).low, mSoftener[1].tick(right).low};
  }

  double mSampleRate = 44100;
  Knobs mKnobs{1, 1, 1, 0};
  bool mReady = false;
  gs::Smoother mKick, mHats, mOutput, mCrunch;
  CrunchCurve mDrumCurve, mHatCurve;
  SoftClipper mDrumClip[2], mHatClip[2];
  gs::SVF mSoftener[2];
  int mUntilFilterUpdate = 0;
  LoudnessGuard mGuard;
};

}  // namespace beatkeys
