// Truly slows the sound, like a record, and catches up with the song at the start of each cycle.
//
// Everything that comes in is always being recorded. A "voice" is a slow read of that
// recording. It never runs faster than the recording, so it can never catch it up. Each
// restart fades from one voice to the next, with weights that add up to one.
#pragma once
#include "between_samples.h"

namespace slowed {

// Works out where each cycle starts. It follows the song when the host says where that is,
// and counts at the song's tempo when it does not.
class CycleClock {
public:
  void reset() { *this = CycleClock{}; }

  // Returns true when sound from before this moment should no longer be heard.
  bool begin(const gs::Transport& host, double sampleRate) {
    const bool hasTempo = std::isfinite(host.bpm) && host.bpm >= 5 && host.bpm <= 999;
    const bool hasBeat = std::isfinite(host.beat) && std::abs(host.beat) < 1e9;
    if (hasTempo)
      mBpm = host.bpm;
    mBeatsPerSample = mBpm / 60 / sampleRate;

    const bool started = host.playing && !mPlaying;
    const bool stopped = !host.playing && mPlaying;
    const bool isMoving = hasBeat && host.beat != mHostBeat;
    bool jumped = started || stopped;
    if (host.playing && isMoving && !started)
      jumped = hasJumped(host.beat, hasTempo);
    if (stopped)
      mBeat = 0;
    if (host.playing && hasBeat && (isMoving || started)) {
      mBeat = host.beat;
      mExpected = host.beat;
    }
    if (hasBeat)
      mHostBeat = host.beat;
    mPlaying = host.playing;
    return jumped;
  }

  void end(int frames) {
    mBeat += frames * mBeatsPerSample;
    mExpected += frames * mBeatsPerSample;
  }

  double beat(int frame) const { return mBeat + frame * mBeatsPerSample; }
  double bpm() const { return mBpm; }
  double beatsPerSample() const { return mBeatsPerSample; }

private:
  static constexpr double kJump = 0.03;  // in beats: a bigger surprise than this is a jump

  // With no tempo there is no telling how far it should have gone, but it can only go forwards.
  bool hasJumped(double beat, bool hasTempo) const {
    if (!hasTempo)
      return beat < mHostBeat - kJump;
    return std::abs(beat - mExpected) > kJump;
  }

  double mBpm = 120;
  double mBeatsPerSample = 120.0 / 60 / 44100;
  double mBeat = 0;
  double mExpected = 0;
  double mHostBeat = -1;
  bool mPlaying = false;
};

class SlowLoop {
public:
  static constexpr double kLongestCycle = 16;  // seconds: four bars at 60 BPM
  static constexpr double kSlowest = 0.6;

  void reset(double sampleRate) {
    mSampleRate = sampleRate;
    const double furthestBehind = kLongestCycle * (1 - kSlowest) + 0.5;
    long long frames = 1;
    while (frames < (long long)(furthestBehind * sampleRate))
      frames *= 2;
    mTape.assign(size_t(2 * frames), 0.0f);
    mMask = frames - 1;
    mFurthestBehind = double(frames) - kSpareSeconds * sampleRate;
    mReader.prepare();
    mClock.reset();
    mNow = 0;
    mFloor = 0;
    mCycle = 0;
    mCycleNumber = kNoCycle;
    mHere = 0;
    mIsWaiting = true;
    mCurrent = -kBehind;
    mPrevious = -kBehind;
    mFade = 1;
    mFadeStep = 1 / (kFadeSeconds * sampleRate);
  }

  void beginBlock(const gs::Transport& host, double cycleBeats) {
    if (mClock.begin(host, mSampleRate)) {
      mFloor = mNow;
      mCycleNumber = kNoCycle;
    }
    while (cycleBeats * 60 / mClock.bpm() > kLongestCycle + 1e-6)
      cycleBeats *= 0.5;
    if (cycleBeats != mCycle)
      mCycleNumber = kNoCycle;
    mCycle = cycleBeats;
  }

  void endBlock(int frames) { mClock.end(frames); }

  void tick(const double* in, int frame, double speed, double* out) {
    float* slot = &mTape[size_t(2 * (mNow & mMask))];
    slot[0] = float(in[0]);
    slot[1] = float(in[1]);

    const double beat = mClock.beat(frame);
    const double number = std::floor(beat / mCycle + 1e-7);
    mHere = beat / mCycle - number;
    // Only ever onwards: with no tempo from the host, the count can slip back a little.
    if (number > mCycleNumber) {
      mIsWaiting = true;
      mCycleNumber = number;
    }
    if (mFade >= 1) {
      if (mIsWaiting)
        joinCycle(speed);
      else if (double(mNow) - mCurrent > mFurthestBehind)
        fadeTo(double(mNow) - kBehind);
    }

    speed = std::min(speed, 1.0);
    listen(speed, out);
    ++mNow;
  }

  double placeInCycle() const { return std::max(0.0, mHere); }

private:
  static constexpr double kFadeSeconds = 0.006;
  // The slowest reader must be moved on before new sound is recorded over what it is reading.
  // This leaves time for the fade.
  static constexpr double kSpareSeconds = 0.1;
  static constexpr double kNoCycle = -1e300;
  static constexpr double kBehind = Interpolator::kHalf + 1;  // what the reader needs ahead of it

  // Usually this is the first sample of a cycle. After a jump it can be the middle of one,
  // and then the new voice starts as far in as it would have got by now.
  void joinCycle(double speed) {
    mIsWaiting = false;
    const double played = std::max(0.0, mHere * mCycle / mClock.beatsPerSample());
    const double start = std::max(double(mFloor), double(mNow) - played);
    const double position = start - kBehind + (double(mNow) - start) * std::min(speed, 1.0);
    fadeTo(std::max(position, double(mNow) - mFurthestBehind));
  }

  void fadeTo(double position) {
    mPrevious = mCurrent;
    mCurrent = position;
    mFade = 0;
  }

  void listen(double speed, double* out) {
    const double newest = double(mNow) - kBehind;
    mReader.read(mTape.data(), mMask, mCurrent, out);
    if (mFade < 1) {
      double old[2];
      mReader.read(mTape.data(), mMask, mPrevious, old);
      mFade = std::min(1.0, mFade + mFadeStep);
      const double weight = gs::smoothstep(mFade);
      for (int c = 0; c < 2; ++c)
        out[c] = old[c] + weight * (out[c] - old[c]);
      mPrevious = std::min(mPrevious + speed, newest + 1);
    }
    mCurrent = std::min(mCurrent + speed, newest + 1);
  }

  double mSampleRate = 44100;
  CycleClock mClock;
  Interpolator mReader;
  std::vector<float> mTape;
  long long mMask = 0;
  double mFurthestBehind = 0;
  long long mNow = 0;
  long long mFloor = 0;
  double mCycle = 0;
  double mCycleNumber = kNoCycle;
  double mHere = 0;
  bool mIsWaiting = true;
  double mCurrent = 0;
  double mPrevious = 0;
  double mFade = 1;
  double mFadeStep = 1;
};

}  // namespace slowed
