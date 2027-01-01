// Works through the tape a little at a time, and turns each run of playback into a take.
#pragma once
#include "song.h"
#include "tape.h"

namespace catcher {

class Hearing {
public:
  explicit Hearing(Tape& tape) : mTape(tape) {}
  Hearing(const Hearing&) = delete;
  Hearing& operator=(const Hearing&) = delete;

  // Hears up to `budget` frames. Returns true if there is more waiting.
  bool work(int budget) {
    if (mHasEnded)
      return false;
    const long long length = mTape.length();
    mTape.takeMarks(mMarks);
    if (!mIsInRun && !startRun())
      return false;
    findEnd();
    for (; budget > 0 && canHear(length); --budget)
      hearFrame();
    if (canHear(length))
      return true;
    // The end of a run looks back a little, so not everything heard is finished with.
    mTape.release(std::max(mRunStart, mNext - mEar.needs() - mEar.hop()));
    if (mIsClosed)
      finishRun();
    return false;
  }

  // What has been heard since playback started.
  const Song& take() const { return mTake; }
  // How many frames have been heard since this was last asked.
  int newFrames() const { return mNewFrames; }
  void sawFrames() { mNewFrames = 0; }

  // Playback has stopped, or jumped. Nothing more is heard until startNext() is called.
  bool hasEnded() const { return mHasEnded; }
  // Whether it ended because a cycle has just played its whole length.
  bool isWholeCycle() const { return mHasEnded && mEnd.isCycle; }
  void startNext() {
    mHasEnded = false;
    mTake = {};
    mNewFrames = 0;
  }

  // Leaves everything that is on the tape now unheard. If the song is playing, the take starts
  // again from here.
  void skip() {
    startNext();
    const long long length = mTape.length();
    mTape.takeMarks(mMarks);
    for (const Mark& mark : mMarks) {
      mIsInRun = mark.kind != Mark::End;
      if (mIsInRun)
        followMark(mark);
    }
    mMarks.clear();
    mRunStart = std::max(length, mPlace.sample);
    mNext = mRunStart;
    mTape.release(length);
  }

private:
  bool startRun() {
    if (mMarks.empty())
      return false;
    followMark(mMarks.front());
    mMarks.erase(mMarks.begin());
    mRunStart = mPlace.sample;
    mNext = mRunStart;
    mIsInRun = true;
    return true;
  }

  void findEnd() {
    const auto isEnd = [](const Mark& mark) { return mark.kind == Mark::End; };
    const auto found = std::find_if(mMarks.begin(), mMarks.end(), isEnd);
    mIsClosed = found != mMarks.end();
    if (mIsClosed)
      mEnd = *found;
  }

  void finishRun() {
    // The song may have stood still for a moment before anyone could tell.
    mTake.cutFrom(mEnd.beat);
    while (mMarks.front().kind != Mark::End)
      mMarks.erase(mMarks.begin());
    mMarks.erase(mMarks.begin());
    mIsInRun = false;
    mHasEnded = true;
  }

  void followMark(const Mark& mark) {
    mPlace = mark;
    if (mark.kind == Mark::Begin) {
      mEar.setRate(mark.rate);
      mSound.resize(mEar.needs());
    }
  }

  // Near the end of a run there is no sound left to compare with, so the last frames hear the last
  // sound there is. That keeps a note whole when a cycle cuts through it.
  bool canHear(long long length) const {
    if (mIsClosed)
      return mNext < mEnd.sample && mEnd.sample - mRunStart >= mEar.needs();
    return windowStart() + mEar.needs() <= length;
  }

  long long windowStart() const { return std::max(mRunStart, mNext - mEar.span() / 2); }

  void hearFrame() {
    while (!mMarks.empty() && mMarks.front().kind != Mark::End && mMarks.front().sample <= mNext) {
      followMark(mMarks.front());
      mMarks.erase(mMarks.begin());
    }
    long long from = windowStart();
    if (mIsClosed)
      from = std::min(from, mEnd.sample - mEar.needs());
    mTape.copySound(from, mEar.needs(), mSound.data());
    Frame frame = mEar.hear(mSound.data());
    if (from < windowStart()) {
      // The level can be heard closer to the end than the pitch can.
      const long long levelFrom = std::min(windowStart(), mEnd.sample - mEar.span());
      frame.level = mEar.levelOf(mSound.data() + (levelFrom - from));
    }
    if (mTake.size() < Song::kMostFrames) {
      const double seconds = (mNext - mPlace.sample) / mPlace.rate;
      mTake.add(frame, mPlace.beat + seconds * mPlace.bpm / 60, mPlace.bpm,
                mEar.secondsPerFrame() * mPlace.bpm / 60);
    }
    mNext += mEar.hop();
    ++mNewFrames;
  }

  Tape& mTape;
  Ear mEar;
  std::vector<double> mSound;
  std::vector<Mark> mMarks;  // not reached yet

  bool mIsInRun = false, mIsClosed = false, mHasEnded = false;
  long long mRunStart = 0, mNext = 0;  // samples: the start of the run, and the next frame
  Mark mPlace, mEnd;
  Song mTake;
  int mNewFrames = 0;
};

}  // namespace catcher
