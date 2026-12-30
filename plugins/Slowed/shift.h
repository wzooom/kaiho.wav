// Changes the pitch of a whole mix and keeps its speed.
//
// The sound is cut into overlapping frames, laid down closer together (or further apart) than
// they came in, and the result is read back at a different speed. That moves the pitch and
// leaves the time alone. Frames that are moved no longer line up, so each frequency region is
// turned until it agrees with the frame before it. One turn is shared by every bin around a
// peak and by both channels, which keeps notes solid and the stereo picture still.
#pragma once
#include "fourier.h"
#include "between_samples.h"

namespace slowed {

class PitchShifter {
public:
  static constexpr double kLowestRatio = 0.6;    // sets the delay
  static constexpr double kLowestInUse = 0.615;  // eight semitones down, with full Wobble

  // Raising the pitch slides loud middle notes up to where ears are most sensitive. When that
  // happens the treble is turned down until this range holds no more than it did going in.
  static constexpr double kTenderLow = 2000;
  static constexpr double kTenderHigh = 5000;
  static constexpr double kMostSoftening = 0.35;

  void reset(double sampleRate) {
    mAhead = std::max(64, int(kAheadSeconds * sampleRate / 16 + 0.5) * 16);
    mWindow = std::max(2 * mAhead, int(kWindowSeconds * sampleRate));
    mHop = 2 * mAhead / kOverlap;
    int length = 256;
    while (length < mWindow)
      length *= 2;
    mLength = length;
    mBins = length / 2;
    mFourier.resize(length);
    mReader.prepare();
    mDelay = int(mAhead + (mAhead + Interpolator::kHalf + 2) / kLowestRatio) + 1;
    const double wait = mAhead + Interpolator::kHalf + 1;
    mStepGap = std::max(1, int(wait / kLowestRatio - wait / kLowestInUse) - 2);
    allocate();
    makeWindows();
    mSampleRate = sampleRate;
    mSoftness = 1;
    mNow = 0;
    mFrame = 0;
    mStep = 0;
    mRead = -double(mAhead + Interpolator::kHalf + 1);
  }

  int delay() const { return mDelay; }

  void tick(const double* in, double ratio, double* out) {
    double* slot = &mHeard[size_t(2 * (mNow & mHeardMask))];
    slot[0] = in[0];
    slot[1] = in[1];
    ++mNow;
    workAhead(ratio);
    mReader.read(mLaid.data(), mLaidMask, mRead, out);
    mRead += ratio;
  }

private:
  static constexpr int kOverlap = 4;
  static constexpr int kSteps = 3;
  // Chosen by measuring: a longer window or more overlap hardly helps, and a longer look
  // ahead costs delay.
  static constexpr double kWindowSeconds = 0.085;
  static constexpr double kAheadSeconds = 0.016;
  // How much sound that has just begun counts against sound that carries on.
  static constexpr double kNewcomerPull = 0.3;

  void allocate() {
    long long heard = 1;
    while (heard < mDelay + mWindow + mHop + 8)
      heard *= 2;
    long long laid = 1;
    while (laid < 4 * mAhead)
      laid *= 2;
    mHeardMask = heard - 1;
    mLaidMask = laid - 1;
    mHeard.assign(size_t(2 * heard), 0);
    mLaid.assign(size_t(2 * laid), 0);
    mNewer.assign(size_t(mLength), {});
    mOlder.assign(size_t(mLength), {});
    mLast.assign(size_t(mLength), {});
    mPower.assign(size_t(mBins + 1), 0);
  }

  // The listening window leans back: a long memory tells close notes apart, and a short
  // look ahead keeps the delay down. The two windows together make an even fade in and out.
  void makeWindows() {
    mListen.resize(size_t(mWindow));
    mLay.resize(size_t(2 * mAhead));
    const int rise = mWindow - mAhead;
    for (int i = 0; i < mWindow; ++i) {
      const double angle = i < rise ? (i + 0.5) / rise : (mWindow - i - 0.5) / mAhead;
      const double s = std::sin(0.5 * gs::kPi * angle);
      mListen[size_t(i)] = i < rise ? s * s : s;
    }
    const double level = 2.0 / kOverlap / mLength;
    for (int i = 0; i < 2 * mAhead; ++i) {
      const double s = std::sin(gs::kPi * (i + 0.5) / (2 * mAhead));
      mLay[size_t(i)] = level * s * s / mListen[size_t(mWindow - 2 * mAhead + i)];
    }
  }

  // Each frame needs three transforms. They are done a little apart, so that small buffers do
  // not have to fit all of the work into one. The gap uses time the delay already allows for.
  void workAhead(double ratio) {
    double samplesLeft = samplesUntilNeeded(ratio);
    while (samplesLeft <= (kSteps - 1 - mStep) * mStepGap) {
      doStep(ratio, samplesLeft);
      samplesLeft = samplesUntilNeeded(ratio);
    }
  }

  double samplesUntilNeeded(double ratio) const {
    return (double(mFrame * mHop - mAhead) - mRead - Interpolator::kHalf - 1) / ratio;
  }

  void doStep(double ratio, double samplesLeft) {
    if (mStep == 0) {
      mCentre = centreOfFrame(ratio, samplesLeft);
      listen(mCentre - mHop, mOlder);
    } else if (mStep == 1) {
      listen(mCentre, mNewer);
      lineUp();
    } else {
      shapeTreble(ratio);
      layDown();
      ++mFrame;
    }
    mStep = (mStep + 1) % kSteps;
  }

  long long centreOfFrame(double ratio, double samplesLeft) const {
    const double untilHeard = (mAhead + Interpolator::kHalf + 1) / ratio;
    const double whenNeeded = std::ceil(std::max(0.0, samplesLeft) - 1e-6);
    return mNow - 1 + (long long)(whenNeeded + std::floor(untilHeard + 0.5)) - mDelay;
  }

  // Left and right travel as the two halves of one complex signal, which saves a transform.
  void listen(long long centre, std::vector<Complex>& spectrum) {
    const long long first = centre - (mWindow - mAhead);
    for (int i = 0; i < mWindow; ++i) {
      const double* frame = &mHeard[size_t(2 * ((first + i) & mHeardMask))];
      spectrum[size_t(i)] = {mListen[size_t(i)] * frame[0], mListen[size_t(i)] * frame[1]};
    }
    std::fill(spectrum.begin() + mWindow, spectrum.end(), Complex{});
    mFourier.forward(spectrum.data());
  }

  int mirror(int bin) const { return (mLength - bin) & (mLength - 1); }

  void lineUp() {
    for (int k = 0; k <= mBins; ++k) {
      mPower[size_t(k)] = power(mNewer[size_t(k)]) + power(mNewer[size_t(mirror(k))]);
    }
    int from = 0;
    int peak = nextPeak(0);
    while (from <= mBins) {
      const int following = peak < 0 ? -1 : nextPeak(peak + 1);
      const int to = following < 0 ? mBins : quietest(peak, following);
      turn(from, to);
      from = to + 1;
      peak = following;
    }
  }

  int nextPeak(int from) const {
    for (int k = std::max(from, 1); k < mBins; ++k) {
      const double here = mPower[size_t(k)];
      if (here > mPower[size_t(k - 1)] && here >= mPower[size_t(k + 1)])
        return k;
    }
    return -1;
  }

  int quietest(int from, int to) const {
    int best = from;
    for (int k = from; k < to; ++k) {
      if (mPower[size_t(k)] < mPower[size_t(best)])
        best = k;
    }
    return best;
  }

  // Finds the one turn that best continues the last frame. Sound that has only just begun has
  // nothing to continue, and pulls towards no turn at all, which leaves an attack as it was.
  void turn(int from, int to) {
    Complex agreement;
    double before = 0;
    double now = 0;
    for (int k = from; k <= to; ++k) {
      const size_t up = size_t(k);
      const size_t down = size_t(mirror(k));
      agreement = agreement + mLast[up] * conjugate(mOlder[up]);
      agreement = agreement + conjugate(mLast[down]) * mOlder[down];
      before += power(mOlder[up]) + power(mOlder[down]);
      now += mPower[up];
    }
    agreement.re += kNewcomerPull * std::max(0.0, now - before);
    const double size = std::sqrt(power(agreement));
    const Complex turn = size > 1e-30 ? (1 / size) * agreement : Complex{1, 0};
    for (int k = from; k <= to; ++k) {
      const size_t up = size_t(k);
      const size_t down = size_t(mirror(k));
      if (down == up) {
        // The lowest and highest bins hold left and right as plain numbers, which must not mix.
        mLast[up] = turn.re * mNewer[up];
        continue;
      }
      mLast[up] = turn * mNewer[up];
      mLast[down] = conjugate(turn) * mNewer[down];
    }
  }

  double powerBetween(double lowHz, double highHz) const {
    const int from = std::max(1, int(lowHz * mLength / mSampleRate));
    const int to = std::min(mBins, int(highHz * mLength / mSampleRate));
    double sum = 1e-20;
    for (int k = from; k <= to; ++k)
      sum += mPower[size_t(k)];
    return sum;
  }

  // Prepares the frame that will be heard: softened treble, and nothing that the faster
  // reading would push past the highest frequency there is.
  void shapeTreble(double ratio) {
    const double before = powerBetween(kTenderLow, kTenderHigh);
    const double after = powerBetween(kTenderLow / ratio, kTenderHigh / ratio);
    const double fair = std::clamp(std::sqrt(before / after), kMostSoftening, 1.0);
    const double wanted = ratio > 1 ? fair : 1;
    mSoftness += 0.5 * (wanted - mSoftness);

    const double hzPerBin = ratio * mSampleRate / mLength;
    const double top = 0.5 * mSampleRate;
    for (int k = 0; k <= mBins; ++k) {
      const double hz = k * hzPerBin;
      const double treble = gs::smoothstep((hz / kTenderLow - 0.75) / 0.25);
      double gain = 1 + treble * (mSoftness - 1);
      if (ratio > 1)
        gain *= gs::smoothstep((0.97 - hz / top) / 0.07);
      mNewer[size_t(k)] = gain * mLast[size_t(k)];
      if (k > 0 && k < mBins)
        mNewer[size_t(mirror(k))] = gain * mLast[size_t(mirror(k))];
    }
  }

  void layDown() {
    mFourier.inverse(mNewer.data());
    const long long first = mFrame * mHop - mAhead;
    for (int i = 0; i < 2 * mAhead; ++i) {
      double* slot = &mLaid[size_t(2 * ((first + i) & mLaidMask))];
      const Complex value = mLay[size_t(i)] * mNewer[size_t(mWindow - 2 * mAhead + i)];
      const bool isFresh = i >= 2 * mAhead - mHop;
      slot[0] = (isFresh ? 0 : slot[0]) + value.re;
      slot[1] = (isFresh ? 0 : slot[1]) + value.im;
    }
  }

  int mAhead = 0;
  int mWindow = 0;
  int mHop = 0;
  int mLength = 0;
  int mBins = 0;
  int mDelay = 0;
  int mStepGap = 1;
  int mStep = 0;
  long long mCentre = 0;
  Fourier mFourier;
  Interpolator mReader;
  std::vector<double> mHeard;
  std::vector<double> mLaid;
  long long mHeardMask = 0;
  long long mLaidMask = 0;
  std::vector<double> mListen;
  std::vector<double> mLay;
  std::vector<Complex> mNewer;
  std::vector<Complex> mOlder;
  std::vector<Complex> mLast;
  std::vector<double> mPower;
  double mSampleRate = 44100;
  double mSoftness = 1;
  long long mNow = 0;
  long long mFrame = 0;
  double mRead = 0;
};

}  // namespace slowed
