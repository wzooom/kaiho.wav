// The part of Note Catcher that runs while sound is playing. It keeps a small copy of the sound,
// with the song position of every stretch, for the listener to work through later.
//
// There are two reels, so that the last full pass of a cycle is safe while the next one is
// recorded. The sound side only ever writes to the reel that is not being shown.
#pragma once
#include "tempo.h"
#include <atomic>
#include <memory>

namespace catcher {

constexpr double kLongestTake = 300;  // seconds

// From one sample of a reel onwards, the song is at this place and moves at this tempo.
struct Stretch {
  double second = 0;
  double beat = 0;
  double bpm = 120;
};

// Written by the sound side and read by the window side at any moment, without locks. A reel can
// be recorded over while it is being read: the reader checks the generation afterwards, and
// throws away what it read if that has changed.
class Reel {
public:
  static constexpr int kCapacity = 4200000;  // five minutes at the highest rate used
  static constexpr int kMaxStretches = 4096;

  // The big blocks are left untouched on purpose. The system only finds real memory for the
  // parts that get written, so a reel that is never used costs next to nothing.
  void allocate() {
    if (mSound)
      return;
    mSound.reset(new std::atomic<std::int16_t>[kCapacity]);
    mStretches.reset(new SharedStretch[kMaxStretches]);
  }

  // ---- Sound side ----

  void begin(double rate, bool isPlaced) {
    mGeneration.fetch_add(1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    mLength = 0;
    mStretchCount = 0;
    mLimit = int(std::min(double(kCapacity), kLongestTake * rate));
    mRate.store(rate, std::memory_order_relaxed);
    mIsPlaced.store(isPlaced, std::memory_order_relaxed);
    mIsFull.store(false, std::memory_order_relaxed);
    mIsClosed.store(false, std::memory_order_relaxed);
    mSharedStretchCount.store(0, std::memory_order_release);
    mSharedLength.store(0, std::memory_order_release);
  }

  void addStretch(double beat, double bpm) {
    if (mStretchCount >= kMaxStretches)
      return;
    SharedStretch& stretch = mStretches[mStretchCount++];
    mLastStretch = {seconds(), beat, bpm};
    stretch.second.store(mLastStretch.second, std::memory_order_relaxed);
    stretch.beat.store(beat, std::memory_order_relaxed);
    stretch.bpm.store(bpm, std::memory_order_relaxed);
    mSharedStretchCount.store(mStretchCount, std::memory_order_release);
  }

  void push(double x) {
    if (mLength >= mLimit)
      return;
    const double scaled = std::clamp(x * kScale, -32767.0, 32767.0);
    mSound[mLength++].store(std::int16_t(std::lround(scaled)), std::memory_order_relaxed);
  }

  void publish() {
    mSharedLength.store(mLength, std::memory_order_release);
    if (mLength < mLimit)
      return;
    mIsFull.store(true, std::memory_order_relaxed);
    mIsClosed.store(true, std::memory_order_release);
  }

  // Whoever sees that a reel is closed must also see all of its sound, so the order matters.
  void close() {
    publish();
    mIsClosed.store(true, std::memory_order_release);
  }

  void losePlace() { mIsPlaced.store(false, std::memory_order_relaxed); }

  double beatNow() const {
    return mLastStretch.beat + (seconds() - mLastStretch.second) * mLastStretch.bpm / 60;
  }

  double tempoNow() const { return mLastStretch.bpm; }

  // ---- Window side ----

  std::uint32_t generation() const { return mGeneration.load(std::memory_order_acquire); }
  int length() const { return mSharedLength.load(std::memory_order_acquire); }
  double rate() const { return mRate.load(std::memory_order_relaxed); }
  bool isPlaced() const { return mIsPlaced.load(std::memory_order_relaxed); }
  bool isFull() const { return mIsFull.load(std::memory_order_relaxed); }
  bool isClosed() const { return mIsClosed.load(std::memory_order_acquire); }
  int stretchCount() const { return mSharedStretchCount.load(std::memory_order_acquire); }

  Stretch stretch(int i) const {
    const SharedStretch& from = mStretches[i];
    Stretch copy;
    copy.second = from.second.load(std::memory_order_relaxed);
    copy.beat = from.beat.load(std::memory_order_relaxed);
    copy.bpm = from.bpm.load(std::memory_order_relaxed);
    return copy;
  }

  void copySound(int from, int count, double* to) const {
    for (int i = 0; i < count; ++i) {
      to[i] = mSound[from + i].load(std::memory_order_relaxed) / kScale;
    }
  }

  // True if nothing read since this generation can have been recorded over.
  bool isStill(std::uint32_t generation) const {
    std::atomic_thread_fence(std::memory_order_acquire);
    return mGeneration.load(std::memory_order_relaxed) == generation;
  }

private:
  static constexpr double kScale = 8191;  // leaves room for sound up to four times full scale

  struct SharedStretch {
    std::atomic<double> second, beat, bpm;
  };

  double seconds() const { return mLength / mRate.load(std::memory_order_relaxed); }

  std::unique_ptr<std::atomic<std::int16_t>[]> mSound;
  std::unique_ptr<SharedStretch[]> mStretches;
  std::atomic<std::uint32_t> mGeneration{0};
  std::atomic<int> mSharedLength{0}, mSharedStretchCount{0};
  std::atomic<double> mRate{11025};
  std::atomic<bool> mIsPlaced{false}, mIsFull{false}, mIsClosed{false};

  // Only the sound side uses these.
  int mLength = 0, mStretchCount = 0, mLimit = 0;
  Stretch mLastStretch;
};

class Tape {
public:
  void setRate(double sampleRate) {
    for (Reel& reel : mReels)
      reel.allocate();
    mFilter = {};
    if (sampleRate == mSampleRate)
      return;
    // Hosts reset plugins whenever they like, even as playback stops, so takes are kept.
    closeRun();
    mSampleRate = sampleRate;
    mKeepEvery = std::max(1, int(sampleRate / 11000));
    mRate = sampleRate / mKeepEvery;
  }

  // Real time. Copies the sound, and works out where takes begin and end.
  void record(const gs::Block& block, bool isCatching) {
    if (!isCatching || isHeld()) {
      closeRun();
      return;
    }
    const Place place = follow(block);
    if (!mRunIsOpen)
      return;
    stampPlace(place);

    if (mFilter.isOutOfDate(mSampleRate))
      mFilter.tune(mSampleRate);
    for (int i = 0; i < block.frames; ++i) {
      double x = clean(block.in[0][i]);
      if (block.channels > 1)
        x = 0.5 * (x + clean(block.in[1][i]));
      const double y = mFilter.tick(x);
      if (++mSinceKept < mKeepEvery)
        continue;
      mSinceKept = 0;
      keep(y, place, i);
    }
    mFilter.dropTraces();
    finishBlock(place, block.frames);
  }

  // Stops new takes from being recorded until it is released. Main thread only.
  void hold(bool isHeld) { mIsHeld.store(isHeld, std::memory_order_relaxed); }
  bool isHeld() const { return mIsHeld.load(std::memory_order_relaxed); }

  // How much of the longest take is used, or below 0 when nothing is being recorded.
  double fill() const { return mFill.load(std::memory_order_relaxed); }
  bool isRecording() const { return fill() >= 0; }

  // The reel to listen to, or -1 before the first take.
  int shown() const { return mShown.load(std::memory_order_acquire); }
  const Reel& reel(int i) const { return mReels[i]; }

private:
  static constexpr double kAudible = 0.001;     // -60 dB: a take starts at its first sound
  static constexpr double kJump = 0.05;         // seconds
  static constexpr double kDrift = 0.002;       // seconds
  static constexpr double kTempoStep = 0.005;   // half a percent
  static constexpr double kNoticeStuck = 0.25;  // seconds

  struct Place {
    double beat = 0;
    double bpm = 120;
    double beatsPerSample = 0;
  };

  // Takes out rumble, and everything too high to matter, so that fewer samples can be kept.
  struct Filter {
    gs::SVF rumble, high1, high2;
    double tunedFor = 0;

    bool isOutOfDate(double sampleRate) const { return tunedFor != sampleRate; }
    void tune(double sampleRate) {
      rumble.set(20, 0.7, sampleRate);
      high1.set(3500, 0.541, sampleRate);
      high2.set(3500, 1.307, sampleRate);
      tunedFor = sampleRate;
    }
    void forget() {
      for (gs::SVF* filter : {&rumble, &high1, &high2})
        filter->reset();
    }
    double tick(double x) { return high2.tick(high1.tick(rumble.tick(x).high).low).low; }
    void dropTraces() {
      for (gs::SVF* filter : {&rumble, &high1, &high2}) {
        if (std::abs(filter->s1) < 1e-18)
          filter->s1 = 0;
        if (std::abs(filter->s2) < 1e-18)
          filter->s2 = 0;
      }
    }
  };

  static double clean(double x) { return std::isfinite(x) ? std::clamp(x, -8.0, 8.0) : 0.0; }

  // ---- Following the song ----

  // Works out whether this block carries on from the last one, and where it is in the song.
  Place follow(const gs::Block& block) {
    const gs::Transport& song = block.transport;
    Place place;
    place.bpm = usableTempo(song.bpm);
    place.beat = std::isfinite(song.beat) ? song.beat : mLastBeat;
    place.beatsPerSample = place.bpm / 60 / mSampleRate;

    // A host that never says it is playing may not have a song at all, so listen anyway.
    if (song.playing)
      mHostHasSong = true;
    if (!song.playing && mHostHasSong) {
      closeRun();
      return place;
    }
    if (!mRunIsOpen || song.playing != mRunHasSong) {
      closeRun();
      openRun(place.beat, song.playing);
    } else if (song.playing) {
      carryOn(place, block.frames);
    } else {
      place.beat = mExpectedBeat;
    }
    return place;
  }

  void carryOn(Place& place, int frames) {
    if (place.beat == mLastBeat) {
      // The song says it is playing but does not move. A few hosts repeat a position for a
      // block or two, and others have no position to give.
      mStuckSeconds += frames / mSampleRate;
      if (mStuckSeconds > kNoticeStuck)
        losePlace();
      place.beat = mExpectedBeat;
      return;
    }
    mLastBeat = place.beat;
    mStuckSeconds = 0;
    const double tempoChange = std::abs(place.bpm - mLastBpm) / 60 * mLastSeconds;
    const double allowed = kJump * place.bpm / 60 + tempoChange;
    if (std::abs(place.beat - mExpectedBeat) > allowed)
      jumpTo(place.beat);
  }

  // Going back to a place this run has already played is how a cycle looks. Then the pass just
  // finished is kept until the next one is just as complete.
  void jumpTo(double beat) {
    const double end = mExpectedBeat;
    const double slack = kJump * mLastBpm / 60;
    const bool isCycle = mRunIsPlaced && beat >= mRunStart - slack && beat < end;
    if (isCycle && mIsRecorded)
      show();
    closeRun();
    openRun(beat, true);
    mHasGoal = isCycle && shown() >= 0;
    mGoal = end;
  }

  void openRun(double beat, bool hasSong) {
    mRunIsOpen = true;
    mRunHasSong = hasSong;
    mRunIsPlaced = hasSong;
    mRunStart = beat;
    mExpectedBeat = beat;
    mLastBeat = beat;
    mStuckSeconds = 0;
    mIsRecorded = false;
    mHasGoal = false;
    mSinceKept = 0;
    mFilter.forget();
  }

  void closeRun() {
    if (mRunIsOpen && mIsRecorded)
      mReels[mWriting].close();
    mRunIsOpen = false;
    mFill.store(-1, std::memory_order_relaxed);
  }

  void losePlace() {
    mRunIsPlaced = false;
    if (mIsRecorded)
      mReels[mWriting].losePlace();
  }

  // ---- Recording ----

  void keep(double y, const Place& place, int frame) {
    Reel& writing = mReels[mWriting];
    if (mIsRecorded) {
      writing.push(y);
      return;
    }
    if (std::abs(y) < kAudible)
      return;
    beginTake(place.beat + frame * place.beatsPerSample, place.bpm);
    mReels[mWriting].push(y);
  }

  void beginTake(double beat, double bpm) {
    mWriting = shown() == 0 ? 1 : 0;
    mReels[mWriting].begin(mRate, mRunIsPlaced);
    mReels[mWriting].addStretch(beat, bpm);
    mIsRecorded = true;
    if (!mHasGoal)
      show();
  }

  void show() { mShown.store(mWriting, std::memory_order_release); }

  void finishBlock(const Place& place, int frames) {
    mExpectedBeat = place.beat + frames * place.beatsPerSample;
    mLastBpm = place.bpm;
    mLastSeconds = frames / mSampleRate;
    if (!mIsRecorded) {
      mFill.store(0, std::memory_order_relaxed);
      return;
    }
    Reel& writing = mReels[mWriting];
    writing.publish();
    const double soFar = writing.length() / (kLongestTake * mRate);
    mFill.store(writing.isFull() ? -1 : soFar, std::memory_order_relaxed);

    const double slack = 2 * kJump * place.bpm / 60;
    if (mHasGoal && mExpectedBeat >= mGoal - slack) {
      show();
      mHasGoal = false;
    }
  }

  // A new stretch is needed only when the last one no longer says where the song is.
  void stampPlace(const Place& place) {
    if (!mIsRecorded)
      return;
    Reel& writing = mReels[mWriting];
    const double gap = std::abs(writing.beatNow() - place.beat) * 60 / place.bpm;
    const bool hasNewTempo = std::abs(place.bpm / writing.tempoNow() - 1) > kTempoStep;
    if (gap > kDrift || hasNewTempo)
      writing.addStretch(place.beat, place.bpm);
  }

  Reel mReels[2];
  std::atomic<int> mShown{-1};
  std::atomic<double> mFill{-1};
  std::atomic<bool> mIsHeld{false};
  int mWriting = 0;

  double mSampleRate = 0, mRate = 11025;
  int mKeepEvery = 4, mSinceKept = 0;
  Filter mFilter;

  // The stretch of playback going on now.
  bool mRunIsOpen = false, mRunHasSong = false, mRunIsPlaced = false;
  bool mIsRecorded = false;
  double mRunStart = 0, mExpectedBeat = 0, mLastBeat = 0, mLastBpm = 120;
  double mLastSeconds = 0, mStuckSeconds = 0;
  bool mHostHasSong = false;

  // While a cycle repeats, where the pass being recorded has to get to before it is shown.
  bool mHasGoal = false;
  double mGoal = 0;
};

}  // namespace catcher
