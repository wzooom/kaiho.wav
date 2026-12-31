// The part of Note Catcher that runs while sound is playing. It keeps a small copy of the last
// minute or so, with its place in the song, until the window side has worked through it.
#pragma once
#include "tempo.h"
#include <atomic>
#include <memory>

namespace catcher {

// Something that happened at one sample of the tape.
struct Mark {
  enum Kind {
    Begin,  // playback started here
    Move,   // the song is at a new place or tempo
    End,    // playback stopped or jumped away, and the sound of this run stops here
  };
  Kind kind = Begin;
  long long sample = 0;
  double beat = 0;
  double bpm = 120;
  double rate = 11025;
  // For an end where a cycle has just played its whole length.
  bool isCycle = false;
};

// Goes from the sound side to the window side without locks. Each side only moves its own end, and
// the sound side never writes over anything the window side has not finished with.
template <class T, int kSize>
class Pipe {
public:
  // The memory is left untouched on purpose: the system only finds real memory for what is used.
  Pipe() : mItems(new T[kSize]) {}

  // ---- Sound side ----

  int room() const { return kSize - int(mAdded - mReleased.load(std::memory_order_acquire)); }
  void add(const T& item) { mItems[mAdded++ % kSize] = item; }
  void share() { mShared.store(mAdded, std::memory_order_release); }
  long long added() const { return mAdded; }

  // ---- Window side ----

  long long shared() const { return mShared.load(std::memory_order_acquire); }
  const T& at(long long index) const { return mItems[index % kSize]; }
  // Everything before this one may be written over.
  void release(long long index) { mReleased.store(index, std::memory_order_release); }

private:
  std::unique_ptr<T[]> mItems;
  long long mAdded = 0;
  std::atomic<long long> mShared{0}, mReleased{0};
};

class Tape {
public:
  static constexpr int kSamples = 1 << 20;  // about 90 seconds, in 2 MB
  static constexpr int kMarks = 1 << 10;

  // ---- Sound side ----

  // Hosts reset plugins whenever they like, even as playback stops, so what is waiting is kept.
  void setRate(double sampleRate) {
    mFilter = {};
    if (sampleRate == mSampleRate)
      return;
    endRun();
    mSampleRate = sampleRate;
    mKeepEvery = std::max(1, int(sampleRate / 11000));
    mRate = sampleRate / mKeepEvery;
  }

  // Real time. Copies the sound while the song plays, and does nothing else.
  void record(const gs::Block& block, bool isHolding) {
    if (!block.transport.playing)
      mIsStuck = false;
    if (isHolding || !block.transport.playing) {
      endRun();
      return;
    }
    const Place place = follow(block);
    if (!mIsRunning)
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
      mSound.add(std::int16_t(std::lround(std::clamp(y * kScale, -32767.0, 32767.0))));
    }
    mFilter.dropTraces();
    mSound.share();
    mExpectedBeat = place.beat + block.frames * place.beatsPerSample;
    mLastBpm = place.bpm;
    mLastSeconds = block.frames / mSampleRate;
  }

  // ---- Window side ----

  bool isRecording() const { return mIsRecording.load(std::memory_order_relaxed); }

  // The host says the song is playing, but not where it is.
  bool hasNoPosition() const { return mHasNoPosition.load(std::memory_order_relaxed); }

  // How many samples there are. Read this before the marks, which then cover all of them.
  long long length() const { return mSound.shared(); }

  void copySound(long long from, int count, double* to) const {
    for (int i = 0; i < count; ++i)
      to[i] = mSound.at(from + i) / kScale;
  }

  void takeMarks(std::vector<Mark>& marks) {
    const long long shared = mMarks.shared();
    for (; mMarksTaken < shared; ++mMarksTaken)
      marks.push_back(mMarks.at(mMarksTaken));
    mMarks.release(mMarksTaken);
  }

  void release(long long sample) { mSound.release(sample); }

private:
  static constexpr double kScale = 8191;        // leaves room for sound up to four times full scale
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

    if (mIsRunning && !hasRoom(block.frames, kSpareMarks)) {
      endRun();
      mIsCatchingUp = true;
    }
    if (!mIsRunning)
      startRun(place, block.frames);
    else
      carryOn(place, block.frames);
    return place;
  }

  void startRun(const Place& place, int frames) {
    if (mIsStuck && place.beat == mLastBeat)
      return;
    if (!hasRoom(frames, 2 * kSpareMarks) || (mIsCatchingUp && !hasRoom(0, kMarks / 2)))
      return;
    if (mIsCatchingUp && mSound.room() < kSamples / 2)
      return;
    mIsCatchingUp = false;
    openRun(place);
  }

  void carryOn(Place& place, int frames) {
    if (place.beat == mLastBeat) {
      // The song says it is playing but does not move. A few hosts repeat a position for a
      // block or two, and others have no position to give.
      if (mStuckSeconds == 0)
        mStuckFrom = {Mark::End, mSound.added(), mExpectedBeat};
      mStuckSeconds += frames / mSampleRate;
      place.beat = mExpectedBeat;
      if (mStuckSeconds > kNoticeStuck) {
        closeRun(mStuckFrom);
        mIsStuck = true;
        mHasNoPosition.store(true, std::memory_order_relaxed);
      }
      return;
    }
    mLastBeat = place.beat;
    mStuckSeconds = 0;
    mHasNoPosition.store(false, std::memory_order_relaxed);
    const double tempoChange = std::abs(place.bpm - mLastBpm) / 60 * mLastSeconds;
    const double allowed = kJump * place.bpm / 60 + tempoChange;
    if (std::abs(place.beat - mExpectedBeat) > allowed)
      jumpTo(place);
  }

  // Making the same jump twice is how a cycle looks. Jumping back only once could be a click.
  void jumpTo(const Place& place) {
    Mark end = {Mark::End, mSound.added(), mExpectedBeat};
    const double slack = kJump * mLastBpm / 60;
    const bool isSameStart = std::abs(place.beat - mRunStart) < slack;
    const bool isSameEnd = std::abs(mExpectedBeat - mJumpedFrom) < slack;
    end.isCycle = mBeganWithJump && isSameStart && isSameEnd;
    const double jumpedFrom = mExpectedBeat;
    closeRun(end);
    openRun(place);
    mBeganWithJump = true;
    mJumpedFrom = jumpedFrom;
  }

  void openRun(const Place& place) {
    mIsRunning = true;
    mIsRecording.store(true, std::memory_order_relaxed);
    mIsStuck = false;
    mStuckSeconds = 0;
    mBeganWithJump = false;
    mRunStart = place.beat;
    mExpectedBeat = place.beat;
    mLastBeat = place.beat;
    mSinceKept = 0;
    mFilter.forget();
    addMark({Mark::Begin, mSound.added(), place.beat, place.bpm, mRate});
  }

  void endRun() {
    if (mIsRunning)
      closeRun({Mark::End, mSound.added(), mExpectedBeat});
  }

  void closeRun(const Mark& end) {
    mIsRunning = false;
    mIsRecording.store(false, std::memory_order_relaxed);
    addMark(end);
  }

  // ---- Marks ----

  // Enough for an end and a new beginning, whatever happens in a block.
  static constexpr int kSpareMarks = 4;

  bool hasRoom(int frames, int marks) const {
    return mSound.room() > frames / mKeepEvery + 1 && mMarks.room() >= marks;
  }

  void addMark(const Mark& mark) {
    if (mark.kind != Mark::End)
      mLastMark = mark;
    mMarks.add(mark);
    mMarks.share();
  }

  // A new mark is needed only when the last one no longer says where the song is.
  void stampPlace(const Place& place) {
    const double seconds = (mSound.added() - mLastMark.sample) / mRate;
    const double gap = mLastMark.beat + seconds * mLastMark.bpm / 60 - place.beat;
    const bool hasNewTempo = std::abs(place.bpm / mLastMark.bpm - 1) > kTempoStep;
    if (std::abs(gap) * 60 / place.bpm > kDrift || hasNewTempo)
      addMark({Mark::Move, mSound.added(), place.beat, place.bpm, mRate});
  }

  Pipe<std::int16_t, kSamples> mSound;
  Pipe<Mark, kMarks> mMarks;
  long long mMarksTaken = 0;  // only the window side uses this
  std::atomic<bool> mIsRecording{false}, mHasNoPosition{false};

  double mSampleRate = 0, mRate = 11025;
  int mKeepEvery = 4, mSinceKept = 0;
  Filter mFilter;

  // The stretch of playback going on now.
  bool mIsRunning = false;
  double mRunStart = 0, mExpectedBeat = 0, mLastBeat = 0, mLastBpm = 120;
  double mLastSeconds = 0, mStuckSeconds = 0;
  bool mBeganWithJump = false;
  double mJumpedFrom = 0;
  Mark mLastMark, mStuckFrom;
  bool mIsStuck = false;
  bool mIsCatchingUp = false;  // the tape was full, so wait until half of it has been heard
};

}  // namespace catcher
