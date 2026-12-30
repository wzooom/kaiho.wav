// Where the song is, and when the next step of the beat is due. Positions are in beats.
#pragma once
#include "gs.h"

namespace beatkeys {

constexpr double kTinyBeat = 1e-6;  // rounding error, so that buffer size never moves a hit

// Compares each buffer's song position with where the last one should have led.
class SongFollower {
public:
  struct News {
    bool movedAway = false;    // stopped, looped or jumped
    bool foundPlace = false;   // locked on to a new position
    bool lostPlace = false;    // claims to play, but turned out to be frozen
    int samplesSinceWrap = 0;  // when it looped in the middle of the last buffer
  };

  void reset() { *this = SongFollower{}; }

  News update(const gs::Transport& host, int frames, double sampleRate, bool manual,
              double manualBpm) {
    const bool hasPosition = std::isfinite(host.beat) && std::abs(host.beat) < 1e9;
    const bool hasTempo = usableTempo(host.bpm) && hasPosition;
    const bool frozen = mPlaying && host.playing && hasTempo && host.beat == mLastBeat;
    mBpm = manual || !hasTempo ? manualBpm : host.bpm;
    const double songRate = (hasTempo ? host.bpm : mBpm) / 60 / sampleRate;

    News news;
    mBeat = frozen ? mExpectedBeat : host.beat;
    if (frozen) {
      noteStillness(frames, sampleRate);
    } else if (host.playing) {
      const bool jumped = mPlaying && hasPosition && hasJumped(hasTempo);
      if (jumped)
        news.samplesSinceWrap = hasTempo ? samplesSinceWrap(songRate) : 0;
      if (hasTempo && (mPlaying || host.beat != mLastBeat))
        mMoves = true;
      if (hasTempo)
        mStillSamples = 0;
      news.movedAway = jumped;
    }
    if (mPlaying && !host.playing)
      news.movedAway = true;

    const bool wasLocked = mLocked;
    mLocked = host.playing && hasTempo && !manual && mMoves;
    news.foundPlace = mLocked && (!wasLocked || news.movedAway);
    news.lostPlace = wasLocked && !mLocked && frozen;
    mPlaying = host.playing;
    mLastBeat = host.beat;
    mLastFrames = frames;
    mExpectedBeat = mBeat + frames * songRate;
    return news;
  }

  bool playing() const { return mPlaying; }
  bool locked() const { return mLocked; }  // playing, with a position worth following
  double beat() const { return mBeat; }
  double bpm() const { return mBpm; }

private:
  static bool usableTempo(double bpm) { return std::isfinite(bpm) && bpm >= 5 && bpm <= 999; }

  // Some hosts may say they are playing and never move. Allow for a few repeated positions first.
  void noteStillness(int frames, double sampleRate) {
    mStillSamples += frames;
    if (mStillSamples > int(0.06 * sampleRate))
      mMoves = false;
  }

  bool hasJumped(bool hasTempo) const {
    // With no tempo there is no telling how far it should have gone, but it can only go forwards.
    if (!hasTempo)
      return mBeat < mLastBeat - 0.05;
    const double off = mBeat - mExpectedBeat;
    return mMoves && (off < -0.05 || off > 0.25);
  }

  // How much of the last buffer came after the loop point, if it wrapped partway through.
  // Hosts do not say where a loop starts, so this assumes a whole beat. If there was none within
  // the last buffer the answer is 0, and notes are ended to be safe.
  int samplesSinceWrap(double songRate) const {
    const double pastBeat = mBeat - std::floor(mBeat + kTinyBeat);
    const double samples = pastBeat / songRate;
    if (samples < 0.5 || samples > mLastFrames)
      return 0;
    return int(samples) + 1;
  }

  bool mPlaying = false, mLocked = false, mMoves = true;
  double mBeat = 0, mLastBeat = 0, mExpectedBeat = 0, mBpm = 120;
  int mStillSamples = 0, mLastFrames = 0;
};

// Counts through the sixteenths, stopping also at the places quick double and triple hits need.
class StepClock {
public:
  static constexpr int kPartsPerStep = 12;
  static constexpr int kHalfway = 6;  // the second of two hits. 4 and 8 are the last two of three

  void reset() { *this = StepClock{}; }
  void setRate(double beatsPerSample) { mRate = beatsPerSample; }
  void setSwing(double lateness) {  // in steps
    mSwing = lateness;
    aim();
  }

  // Moves to another place, where no step has been played yet.
  void moveTo(double beat) {
    mPosition = beat;
    mLastPlayed = kNothing;
  }
  // Follows the song's own idea of the same place.
  void correct(double beat) { mPosition = beat; }

  // Gets ready for the first step from this moment on that has not been played.
  void seek(double from) {
    mStep = std::max((long long)std::floor(from * 4) - 1, mLastPlayed + 1);
    mPart = 0;
    while (timeOf(mStep) < from - kTinyBeat)
      ++mStep;
    aim();
  }

  bool due() const { return mPosition >= mDue - kTinyBeat; }
  void next() {
    mPart = mPart == 0 ? 4 : mPart == 4 ? kHalfway : mPart == kHalfway ? 8 : 0;
    if (mPart == 0)
      ++mStep;
    aim();
  }
  void tick() { mPosition += mRate; }

  void markPlayed(long long step) { mLastPlayed = std::max(mLastPlayed, step); }
  bool played(long long step) const { return step <= mLastPlayed; }
  bool playedAnything() const { return mLastPlayed != kNothing; }

  double position() const { return mPosition; }
  long long step() const { return mStep; }
  int part() const { return mPart; }

private:
  static constexpr long long kNothing = -(1LL << 40);

  double timeOf(long long step) const {
    const bool swung = step & 1;
    return step * 0.25 + (swung ? 0.25 * mSwing : 0);
  }
  void aim() {
    const double start = timeOf(mStep);
    mDue = mPart ? start + (timeOf(mStep + 1) - start) * mPart / kPartsPerStep : start;
  }

  double mPosition = 0, mRate = 0, mSwing = 0, mDue = 0;
  long long mStep = 0, mLastPlayed = kNothing;
  int mPart = 0;
};

}  // namespace beatkeys
