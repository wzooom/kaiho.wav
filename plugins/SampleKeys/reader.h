#pragma once
#include "library.h"

namespace samplekeys {

// Which part of a sound to play, and how. In frames of the stored sound.
struct Region {
  double start = 0;
  double end = 0;
  bool loop = false;
  bool sameLength = true;
};

// Reads a stored sound at any pitch. Two clocks run at once: `position` moves at the speed the
// pitch needs, and `time` moves at the speed the length needs. When they drift apart, reading
// jumps back into line, at a spot where the waveform matches, and crossfades over the join.
// In Classic there is only one clock, so the only joins are where a loop goes round.
class Reader {
public:
  void start(const Library& library, int sound, const Region& region, double hostRate) {
    mSound = &library.sound(sound);
    mInterpolator = &library.interpolator();
    mFramesPerSample = kStoredRate / hostRate;
    mTime = region.start;
    mOldTime = region.start;
    mPosition = region.start;
    mOldPosition = region.start;
    mJoin = 1;
    mJoinStep = 1 / std::max(1.0, mSound->info().fadeSeconds * hostRate);
    mPitchRatio = 1;
    mLevel = -1;  // chosen when the pitch is first set
  }

  void setPitch(double ratio) {
    mPitchRatio = ratio;
    if (mLevel < 0)
      mLevel = StoredSound::levelFor(ratio);
  }

  Stereo next(const Region& region) {
    if (mJoin >= 1)
      joinIfNeeded(region);

    Stereo out = mSound->read(*mInterpolator, mLevel, mPosition);
    const double speed = mPitchRatio * mFramesPerSample;
    if (mJoin < 1) {
      crossfade(out, mSound->read(*mInterpolator, mOldLevel, mOldPosition));
      mOldPosition += speed;
      mJoin += mJoinStep;
    }
    mPosition += speed;
    const double timeStep = region.sameLength ? mFramesPerSample : speed;
    mTime += timeStep;
    mOldTime += timeStep;
    return out;
  }

  // How loud the stored sound is here, from 0 to 1. Time jumps where a loop goes round, so this
  // moves from the old place to the new one at the same pace as the sound does.
  double outline() const {
    const double here = mSound->outline(mTime);
    if (mJoin >= 1)
      return here;
    const double before = mSound->outline(mOldTime);
    return before + gs::smoothstep(mJoin) * (here - before);
  }

  double time() const { return mTime; }
  int joins() const { return mJoins; }

  // Samples of output left before the region ends.
  double samplesLeft(const Region& region) const {
    return (region.end - mTime) / (region.sameLength ? mFramesPerSample : speedNow());
  }

private:
  static constexpr double kFreeSearchStep = 0.00015;  // seconds, when the cycle is not known
  static constexpr int kGlances = 40;

  double speedNow() const { return mPitchRatio * mFramesPerSample; }

  void joinIfNeeded(const Region& region) {
    if (!region.sameLength && mTime != mPosition) {  // Length has just been switched to Classic
      jumpTo(mPosition, 1);
      mTime = mPosition;
      return;
    }
    const SoundInfo& info = mSound->info();
    const double readWhileJoining = speedNow() / mJoinStep;
    const double timeWhileJoining =
        region.sameLength ? mFramesPerSample / mJoinStep : readWhileJoining;
    const double overlap = std::min(timeWhileJoining, 0.5 * (region.end - region.start));
    if (region.loop && mTime + overlap >= region.end) {
      jumpNear(region.start);
      mTime = region.sameLength ? region.start : mPosition;
      return;
    }
    if (region.sameLength && keepInTime(info, readWhileJoining, timeWhileJoining))
      return;
    if (StoredSound::levelFor(mPitchRatio) != mLevel)
      jumpTo(mPosition, 1);
  }

  // Returns true if it jumped.
  bool keepInTime(const SoundInfo& info, double readWhileJoining, double timeWhileJoining) {
    const double onset = info.onsetSeconds * kStoredRate;
    if (mPosition < onset)
      return false;
    // A high key runs ahead even while it joins, so it jumps back a little further, to be neither
    // early nor late on average. While it waits for time to catch up with the end of the
    // attack, it repeats the moment just after it, so the attack is heard only once.
    const double drift = mPosition - std::max(mTime, onset);
    const bool tooFar = std::abs(drift) > info.driftSeconds * kStoredRate;
    const bool runningOut = drift > 0.25 * info.driftSeconds * kStoredRate &&
                            mPosition + readWhileJoining > mSound->frames();
    if (!tooFar && !runningOut)
      return false;
    const double headStart = std::max(0.0, 0.5 * (readWhileJoining - timeWhileJoining));
    jumpNear(std::max(mTime - headStart, onset));
    return true;
  }

  void jumpNear(double target) {
    const SoundInfo& info = mSound->info();
    const double reach = info.searchSeconds * kStoredRate;
    if (reach <= 0) {
      jumpTo(target, 0);
      return;
    }
    const double cycle = info.cycleSeconds > 0 ? info.cycleSeconds : kFreeSearchStep;
    const double step = cycle * kStoredRate;
    const double furthest = std::max(reach, 0.51 * step);
    const int glanceLevel = std::max(2, mLevel);
    const double span = std::max(speedNow() / mJoinStep, step);

    double bestScore = -1e9;
    double bestPlace = target;
    double bestLikeness = 0;
    const double first = std::ceil((target - furthest - mPosition) / step);
    for (double place = mPosition + first * step; place <= target + furthest; place += step) {
      if (place < 0)
        continue;
      const double alike = likeness(glanceLevel, place, span);
      const double score = alike - 0.15 * std::abs(place - target) / furthest;
      if (score <= bestScore)
        continue;
      bestScore = score;
      bestPlace = place;
      bestLikeness = alike;
    }
    jumpTo(bestPlace, bestLikeness);
  }

  // From 1, the same waveform, down to 0, nothing in common.
  double likeness(int level, double place, double span) const {
    double product = 0, here = 1e-9, there = 1e-9;
    for (int i = 0; i < kGlances; ++i) {
      const double ahead = span * i / kGlances;
      const double a = mSound->glance(level, mPosition + ahead);
      const double b = mSound->glance(level, place + ahead);
      product += a * b;
      here += a * a;
      there += b * b;
    }
    return product / std::sqrt(here * there);
  }

  void jumpTo(double place, double likeness) {
    mOldTime = mTime;
    mOldPosition = mPosition;
    mOldLevel = mLevel;
    mPosition = place;
    mLevel = StoredSound::levelFor(mPitchRatio);
    mLikeness = gs::clamp01(likeness);
    mJoin = 0;
    ++mJoins;
  }

  // Two waveforms that match add up to more than two that do not. Allowing for that keeps the
  // loudness level all the way through a join.
  void crossfade(Stereo& out, const Stereo& old) const {
    const double in = gs::smoothstep(mJoin);
    const double fading = 1 - in;
    const double power = in * in + fading * fading + 2 * mLikeness * in * fading;
    const double level = 1 / std::sqrt(power);
    out.left = level * (in * out.left + fading * old.left);
    out.right = level * (in * out.right + fading * old.right);
  }

  const StoredSound* mSound = nullptr;
  const Interpolator* mInterpolator = nullptr;
  double mFramesPerSample = 1;
  double mPitchRatio = 1;
  double mTime = 0;
  double mOldTime = 0;  // where time would be if the last join had not happened
  double mPosition = 0;
  int mLevel = 0;
  double mOldPosition = 0;
  int mOldLevel = 0;
  double mJoin = 1;  // 0 to 1 through a join, 1 when there is none
  double mJoinStep = 1;
  double mLikeness = 1;
  int mJoins = 0;
};

}  // namespace samplekeys
