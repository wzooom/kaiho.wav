#pragma once
#include "gs.h"
#include <vector>

// Everything that comes in is always being recorded. A "voice" is a slow read of that
// recording: it starts at the cycle's first sample and moves at half or quarter speed, so
// it can never catch up with the recording. Every restart, jump or switch crossfades from
// one voice (or the dry sound) to the next, with weights that always add up to one.
class HalfSpeedDSP {
public:
  enum { kOn, kCycle, kSpeed, kMix, kHighs, kFade, kTone, kSource, kTempo, kOutput, kNumParams };

  static constexpr const char* kCycles[] = {"1/4 bar", "1/2 bar", "1 bar", "2 bars", "4 bars"};
  static constexpr const char* kSpeeds[] = {"Half", "Quarter"};
  static constexpr const char* kSources[] = {"Host", "Manual"};

  static constexpr gs::Param kParams[kNumParams] = {
    gs::Param::toggle("Half-time", true, "The drop. Turn it on to slow the sound down, off to go back to normal."),
    gs::Param::choice("Cycle", 2, kCycles, "How often it catches up with the song and starts slowing down again."),
    gs::Param::choice("Speed", 0, kSpeeds, "Half is one octave lower. Quarter is two octaves lower."),
    gs::Param::knob("Mix", 100, 0, 100, "%", "How much slowed sound you hear against the normal sound."),
    gs::Param::knob("Keep highs", 0, 0, 100, "%", "Swaps the slowed treble for the normal treble, so hats keep their speed."),
    gs::Param::knob("Fade", 8, 2, 50, "ms", "How smoothly each cycle blends into the next. Raise it if you hear a tick.", 2.0),
    gs::Param::knob("Tone", 20000, 500, 20000, "Hz", "Turn down to make the slowed sound darker and softer.", 3.0),
    gs::Param::choice("Tempo source", 0, kSources, "Host follows your song. Manual uses the Manual tempo knob.").keep(),
    gs::Param::knob("Manual tempo", 120, 60, 200, "BPM", "The tempo to use when Tempo source is Manual.").keep(),
    gs::Param::knob("Output", 0, -24, 0, "dB", "Turns the sound down while Half-time is on."),
  };

  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                             on cyc spd mix highs fade tone   src bpm  out
    {"Instant Drop",               {1, 2, 0, 100,   0,   8, 20000,  0, 120,  0}},
    {"Trap Loop",                  {1, 1, 0, 100,  30,   6, 12000,  0, 120,  0}},
    {"Syrup Vocal",                {1, 1, 0, 100,   0,  25,  4500,  0, 120,  0}},
    {"Half-Speed Drums with Hats", {1, 2, 0, 100,  85,   5, 16000,  0, 120,  0}},
    {"Quarter-Speed Melt",         {1, 2, 1, 100,   0,  30,  7000,  0, 120,  0}},
    {"Houston Slow",               {1, 2, 0, 100,   0,  15,  7000,  0, 120,  0}},
    {"Half-Speed Lead",            {1, 3, 0, 100,   0,  10, 20000,  0, 120,  0}},
    {"Quick Dip",                  {1, 0, 0, 100,   0,   6, 20000,  0, 120,  0}},
  };
  static constexpr bool kInstrument = false;

  void reset(double sr, int) {
    mSR = sr;
    // Room for the longest cycle (4 bars at 60 BPM) and then some. The old contents need no
    // clearing: nothing recorded before mFloor can ever be read.
    size_t n = 1; while (n < size_t((kLongest + 0.5) * sr)) n <<= 1;
    if (mTape.size() != 2 * n) mTape.assign(2 * n, 0.f);
    mMask = int64_t(n) - 1;
    mNow = mFloor = 0; mCur = mPrev = Voice{}; mG = 1; mShort = false;
    mWasPlaying = false; mLastHost = mExpect = 0; mBeat = 0; mK = 0; mCycleShown = 0; mHead = -1;
    mPrimed = false; mTick = 0; mHurryA = 1.0 / (0.004 * sr); mPaceA = 1 - std::exp(-1 / (0.0007 * sr));
    for (auto* s : {&mMix, &mHighs, &mGain}) s->setTime(0.02, sr);
    mToneHz.setTime(0.03 / 16, sr); mLowHz.setTime(0.01 / 16, sr);   // stepped once every 16 samples
    for (int c = 0; c < 2; ++c) { mTone[c].reset(); mLow[c].reset(); mHigh[c].reset(); mHigh[c].set(kSplit, 0.5, sr); }
    makeKernel();
  }

  void process(const gs::Block& b) {
    const double* p = b.params;
    const double wantMix = p[kMix] / 100, wantHighs = p[kHighs] / 100, wantGain = gs::dbToGain(std::min(0.0, p[kOutput])), wantTone = std::log(std::max(20.0, p[kTone]));
    const int step = p[kSpeed] >= 0.5 ? 1 : 2;             // quarter samples per sample
    if (!mPrimed) { mMix.snap(wantMix); mHighs.snap(wantHighs); mGain.snap(wantGain); mToneHz.snap(wantTone); mLowHz.snap(kSplit * step / 4); setTone(); mPrimed = true; }

    // Song position.
    const bool playing = b.transport.playing, on = p[kOn] >= 0.5;
    const bool haveTempo = b.transport.bpm >= 1 && b.transport.bpm < 2000, havePos = std::isfinite(b.transport.beat);
    const bool manual = p[kSource] >= 0.5 || !haveTempo;
    const double hostBpm = haveTempo ? b.transport.bpm : 120.0, bpm = manual ? std::clamp(p[kTempo], 60.0, 200.0) : hostBpm;
    const double hostPer = hostBpm / 60 / mSR, per = bpm / 60 / mSR;
    const double host = havePos ? b.transport.beat : mLastHost;
    bool jumped = playing && !mWasPlaying;                 // the song just started
    if (playing) {
      const double err = host - mExpect;
      const bool stuck = !jumped && host == mLastHost;     // position not moving: count samples instead
      if (!stuck && std::abs(err) > kJump) jumped = true;
      if (!stuck) mExpect = host;
      if (jumped) mBeat = manual ? host * bpm / hostBpm : host;
      else if (!manual && !stuck) mBeat = host;
      mLastHost = host;
    }
    if (jumped) { mFloor = mNow; mShort = true; }          // sound from before a jump is off limits
    if (!playing && mWasPlaying) mShort = true;
    mWasPlaying = playing;

    double cycle = double(1 << std::clamp(int(p[kCycle] + 0.5), 0, 4));
    while (cycle * 60 / bpm > kLongest + 1e-6) cycle *= 0.5;   // very slow song: use a shorter cycle
    bool relocate = jumped || cycle != mCycleShown || manual != mManual;
    mCycleShown = cycle; mManual = manual;
    const double cycleSamples = cycle / per, shortFade = std::min(p[kFade], 10.0);
    auto rate = [&](double ms) { return 1.0 / std::max(1.0, std::min(ms / 1000 * mSR, cycleSamples / 4)); };
    const double fadeA = rate(p[kFade]), shortA = rate(shortFade);

    for (int i = 0; i < b.frames; ++i, ++mNow) {
      double x[2] = {0, 0};
      float* tape = &mTape[size_t(2 * (mNow & mMask))];
      for (int c = 0; c < b.channels; ++c) {
        const double v = b.in[c][i];
        x[c] = std::abs(v) < 16 ? v : 0;                   // broken input (or not a number) counts as silence
      }
      tape[0] = float(x[0]); tape[1] = float(x[1]);

      // Which part of the recording should be playing?
      Voice want;
      if (playing) {
        const double beat = mBeat + i * per, k = std::floor(beat / cycle + 1e-7);
        if (relocate || k > mK) {
          relocate = false; mK = k;
          mStart = std::max(mFloor, mNow - int64_t(std::max(0.0, (beat - k * cycle) / per + 0.01)));
        }
        if (mNow - mStart > int64_t((kLongest + 0.05) * mSR)) mStart = mNow;   // never outlive the recording
        want = {on, mStart, step, mFloor};
        if (!on) want = Voice{};
      }
      if (mG >= 1 && !(want == mCur)) {
        mPrev = mCur; mCur = want; mG = 0; mUseShort = mShort; mShort = false;
        if (!mPrev.wet) for (int c = 0; c < 2; ++c) { mTone[c].reset(); mLow[c].reset(); }
      }
      if (mG >= 1) mShort = false;
      if (mG < 1) {                                        // hurry if the next change is already waiting
        const double pace = std::max(mUseShort ? shortA : fadeA, want == mCur ? 0.0 : mHurryA);
        mPace = mG > 0 ? mPace + mPaceA * (pace - mPace) : pace;
        mG = std::min(1.0, mG + mPace);
      }
      const double g = mG * mG * mG * (mG * (6 * mG - 15) + 10);        // smooth at both ends, even when very short

      // The slowed sound, and how much of the output it is allowed to be.
      double w[2] = {0, 0}, wet = 0;
      const bool old = mG < 1 && mPrev.wet;
      if (mCur.wet) { wet = g; read(mCur, old ? g : 1.0, w); }
      if (old) { wet += 1 - g; read(mPrev, mCur.wet ? 1 - g : 1.0, w); }
      if (mCur.wet && (old || mG >= 1)) wet = 1;

      const double mixNow = glide(mMix, wantMix), highs = glide(mHighs, wantHighs), gain = glide(mGain, wantGain);
      if ((mTick++ & 15) == 0) {
        const double wantLow = kSplit * step / 4;
        if (mToneHz.y != wantTone || mLowHz.y != wantLow) { glide(mToneHz, wantTone); glide(mLowHz, wantLow); setTone(); }
        for (int c = 0; c < 2; ++c) { tidy(mTone[c]); tidy(mLow[c]); tidy(mHigh[c]); }
      }
      for (int c = 0; c < b.channels; ++c) {
        const double hats = mHigh[c].tick(x[c]).high;
        double y = x[c];
        if (wet > 0) {
          double s = mTone[c].tick(w[c]).low;
          s += highs * (mLow[c].tick(s).low + hats - s);   // see kSplit
          y = gain * (x[c] + mixNow * (s - x[c]));
          y = x[c] + wet * (y - x[c]);
        }
        b.out[c][i] = y;
      }
    }
    if (playing) {
      const double at = mBeat / cycle; mHead = on ? at - std::floor(at) : -1;
      mBeat += b.frames * per; mExpect += b.frames * hostPer;
    } else mHead = -1;
  }

  // Where in the cycle's sound you are (up) against time (across). Normal speed is the full diagonal.
  static double picture(const double* p, double x) {
    const double speed = p[kSpeed] >= 0.5 ? 0.25 : 0.5;
    return p[kOn] >= 0.5 ? x * (1 - p[kMix] / 100 * (1 - speed)) : x;
  }
  double playhead() const { return mHead; }

private:
  static constexpr double kLongest = 16.0;                // seconds: 4 bars at 60 BPM
  static constexpr double kJump = 0.03;                   // beats: a bigger surprise than this is a jump
  // Keep highs is a crossover on the sound going in: what was above 4 kHz stays at normal speed
  // and is removed from the slowed sound, where it sits at 2 kHz (or 1 kHz). The two filters'
  // levels add up to exactly one, so nothing is heard twice or gets louder.
  static constexpr double kSplit = 4000;
  static constexpr int kHalf = 12, kTaps = 2 * kHalf;

  struct Voice {
    bool wet = false; int64_t start = 0; int step = 2; int64_t floor = 0;   // floor: the oldest sample it may read
    bool operator==(const Voice& o) const { return wet == o.wet && (!wet || (start == o.start && step == o.step)); }
  };

  static double glide(gs::Smoother& s, double target) {    // lands exactly on the target
    if (s.y == target) return target;
    if (std::abs(s.next(target) - target) < 1e-6) s.snap(target);
    return s.y;
  }
  static void tidy(gs::SVF& f) { if (std::abs(f.s1) < 1e-15) f.s1 = 0; if (std::abs(f.s2) < 1e-15) f.s2 = 0; }
  void setTone() { const double hz = std::exp(mToneHz.y); for (auto& f : mTone) f.set(hz, 0.7071, mSR); for (auto& f : mLow) f.set(mLowHz.y, 0.5, mSR); }

  // Band-limited reading between samples. Only four in-between positions ever occur.
  void makeKernel() {
    auto bessel = [](double v) { double s = 1, t = 1; for (int n = 1; n < 30; ++n) { t *= v * v / (4.0 * n * n); s += t; } return s; };
    for (int q = 0; q < 4; ++q) {
      double sum = 0;
      for (int j = 0; j < kTaps; ++j) {
        const double d = j - (kHalf - 1) - q / 4.0, r = d / kHalf, a = 0.92 * gs::kPi * d;
        sum += mKernel[q][j] = (std::abs(d) < 1e-12 ? 1.0 : std::sin(a) / a) * bessel(7 * std::sqrt(std::max(0.0, 1 - r * r)));
      }
      for (double& v : mKernel[q]) v /= sum;
    }
  }
  void read(const Voice& v, double level, double* sum) const {
    const int64_t quarters = (mNow - v.start) * v.step, centre = v.start - kHalf + (quarters >> 2);
    const double* k = mKernel[quarters & 3]; double l = 0, r = 0;
    for (int j = 0; j < kTaps; ++j) {
      const int64_t at = std::max(v.floor, centre - (kHalf - 1) + j);   // hold the first sample, so a voice never starts with a step
      const float* t = &mTape[size_t(2 * (at & mMask))]; l += k[j] * t[0]; r += k[j] * t[1];
    }
    sum[0] += level * l; sum[1] += level * r;
  }

  double mSR = 44100;
  std::vector<float> mTape; int64_t mMask = 0, mNow = 0, mFloor = 0, mStart = 0;
  double mKernel[4][kTaps] = {};
  Voice mCur, mPrev;
  double mG = 1, mHurryA = 1, mPace = 1, mPaceA = 1;
  bool mShort = false, mUseShort = false, mWasPlaying = false, mManual = false, mPrimed = false;
  double mLastHost = 0, mExpect = 0, mBeat = 0, mK = 0, mCycleShown = 0, mHead = -1;
  gs::Smoother mMix, mHighs, mGain, mToneHz, mLowHz;
  gs::SVF mTone[2], mLow[2], mHigh[2];
  unsigned mTick = 0;
};
using PluginDSP = HalfSpeedDSP;
