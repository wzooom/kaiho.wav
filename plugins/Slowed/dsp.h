#pragma once
#include "gs.h"
#include "limiter.h"
#include "loop.h"
#include "reverb.h"
#include "shift.h"

// The slowed + reverb sound, on any track.
//
// A live effect cannot slow a whole song down, because it would fall further behind for as
// long as it played. So there are two ways to get the sound: move the pitch and keep the
// speed, or truly slow each cycle and catch up at the start of the next one.
class SlowedDSP {
public:
  enum { kMode, kAmount, kReverb, kLength, kDarkness, kWobble, kCycle, kMix, kOutput, kNumParams };
  enum { kKeepTime, kSlowLoop };

  static constexpr const char* kModes[] = {"Keep time", "Slow each loop"};
  static constexpr const char* kCycles[] = {"1/2 bar", "1 bar", "2 bars", "4 bars"};

  static constexpr gs::Param kParams[kNumParams] = {
      gs::Param::choice("Mode", kKeepTime, kModes,
                        "Keep time changes the pitch and stays with your song. "
                        "Slow each loop really slows the sound and starts again every cycle."),
      gs::Param::knob("Amount", -2.8, -8, 5, "st",
                      "How far the pitch moves. -2.8 is a song at 85% speed, -3.9 is 80% and "
                      "-6.2 is 70%. Above 0 it always keeps time."),
      gs::Param::knob("Reverb", 45, 0, 100, "%", "How much echoing space is around the sound."),
      gs::Param::knob("Reverb length", 3.2, 0.5, 8, "s", "How long the reverb takes to fade away.",
                      2.0),
      gs::Param::knob("Darkness", 30, 0, 100, "%",
                      "Softens the bright part of the sound. High is like hearing it underwater."),
      gs::Param::knob("Wobble", 0, 0, 100, "%",
                      "Lets the pitch drift slowly up and down, like a worn tape."),
      gs::Param::choice("Cycle", 1, kCycles,
                        "How often Slow each loop catches up with the song and starts again."),
      gs::Param::knob("Mix", 100, 0, 100, "%",
                      "How much of the effect you hear against the normal sound."),
      gs::Param::knob("Output", -3, -24, 0, "dB", "The overall volume."),
  };

  // The first five are 85, 80, 70, 125 and 118% of normal speed.
  // clang-format off
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                     mode       amount  rev  len  dark wob cyc  mix  out
    {"Slowed + reverb",   {kKeepTime, -2.8,   45,  3.2,  30,  0,  1,  100, -3}},
    {"Just slowed",       {kKeepTime, -3.9,    0,  3.2,   0,  0,  1,  100, -3}},
    {"Underwater",        {kKeepTime, -6.2,   75,  5.0,  70, 25,  1,  100, -3}},
    {"Pitched up",        {kKeepTime,  3.9,    0,  2.0,   0,  0,  1,  100, -3}},
    {"Pitched up + air",  {kKeepTime,  2.9,   30,  1.8,   0,  0,  1,  100, -3}},
    {"Slowed loop",       {kSlowLoop, -2.8,   45,  3.2,  30,  0,  1,  100, -3}},
    {"Underwater loop",   {kSlowLoop, -6.2,   75,  5.0,  70, 25,  1,  100, -3}},
  };
  // clang-format on
  static constexpr bool kInstrument = false;

  void reset(double sampleRate, int) {
    mSampleRate = sampleRate;
    mShifter.reset(sampleRate);
    mLoop.reset(sampleRate);
    mReverb.reset(sampleRate);
    mReverbLimiter.reset(sampleRate, 0.4, 0.01, 0.25);
    mWetLimiter.reset(sampleRate, kKnee, 0.001, 0.12);
    layOutDryDelay();
    for (auto& filter : mDark)
      filter.reset();
    mLoopStep = 1 / (0.03 * sampleRate);
    mGlide = 1 - std::exp(-1 / (0.02 * sampleRate));
    mControlGlide = 1 - std::exp(-kControlEvery / (0.04 * sampleRate));
    mTick = 0;
    mQuietFor = 0;
    mSlowDrift = 0;
    mFastDrift = 0;
    mHead = -1;
    mIsPrimed = false;
  }

  void process(const gs::Block& block) {
    const Targets targets = readKnobs(block.params);
    if (!mIsPrimed)
      prime(targets);
    mIsPlaying = block.transport.playing;
    mLoop.beginBlock(block.transport, 2.0 * (1 << targets.cycle));

    for (int i = 0; i < block.frames; ++i) {
      double in[2];
      in[0] = clean(block.in[0][i]);
      in[1] = block.channels > 1 ? clean(block.in[1][i]) : in[0];
      double out[2];
      tick(in, i, targets, out);
      for (int c = 0; c < block.channels; ++c)
        block.out[c][i] = out[c];
    }
    mLoop.endBlock(block.frames);
    mHead = targets.usesLoop ? mLoop.placeInCycle() : -1;
  }

  // How far behind the song the Keep time sound is. The dry sound in Mix waits for it.
  int delayInSamples() const { return mShifter.delay(); }

  // A note ringing out: wider waves for lower pitch, and a longer tail for more reverb.
  static double picture(const double* params, double x) {
    const double waves = 9 * std::exp2(params[kAmount] / 12);
    const double body = std::exp(-7 * x);
    const double tail = std::exp(-11 * x / params[kLength]) * gs::smoothstep(8 * x);
    const double amount = params[kReverb] / 100;
    const double height = params[kMix] / 100 * ((1 - 0.4 * amount) * body + 0.5 * amount * tail);
    const double wobble = 0.02 * params[kWobble] / 100 * std::sin(12 * x);
    return 0.5 + 0.46 * height * std::cos(2 * gs::kPi * waves * (x + wobble));
  }
  double playhead() const { return mHead; }

private:
  static constexpr int kControlEvery = 16;
  static constexpr double kKnee = 0.75;
  static constexpr double kCeiling = 0.95;

  struct Targets {
    bool usesLoop;
    double octaves;
    double direct;  // the sound itself
    double reverb;
    double logLength;
    double logTone;
    double wobble;
    int cycle;
    double mix;
    double volume;
  };

  static Targets readKnobs(const double* params) {
    Targets t;
    t.usesLoop = params[kMode] >= 0.5 && params[kAmount] <= 0;
    t.octaves = params[kAmount] / 12;
    const double reverb = params[kReverb] / 100;
    t.direct = 1 - 0.5 * reverb;
    t.reverb = 1.3 * reverb;
    t.logLength = std::log(params[kLength]);
    t.logTone = std::log(20000.0) + params[kDarkness] / 100 * std::log(900.0 / 20000);
    t.wobble = params[kWobble] / 100;
    t.cycle = std::clamp(int(params[kCycle] + 0.5), 0, 3);
    t.mix = params[kMix] / 100;
    t.volume = gs::dbToGain(std::min(0.0, params[kOutput]));
    return t;
  }

  // Numbers too small to hear can be very slow to work with, so they count as silence.
  static double clean(double x) {
    if (!std::isfinite(x) || std::abs(x) < 1e-15)
      return 0;
    return std::clamp(x, -8.0, 8.0);
  }

  static void glide(double& value, double target, double rate) {
    value += rate * (target - value);
    if (std::abs(target - value) < 1e-7)
      value = target;
  }

  void prime(const Targets& t) {
    mOctaves = t.octaves;
    mWobble = t.wobble;
    mLogLength = t.logLength;
    mLogTone = t.logTone;
    mDirect = t.direct;
    mReverbAmount = t.reverb;
    mMix = t.mix;
    mVolume = t.volume;
    mLoopShare = t.usesLoop ? 1 : 0;
    mIsPrimed = true;
  }

  void layOutDryDelay() {
    int length = 1;
    while (length <= mShifter.delay())
      length *= 2;
    mDry.assign(size_t(2 * length), 0.0);
    mDryMask = length - 1;
    mDryAt = 0;
  }

  void tick(const double* in, int frame, const Targets& t, double* out) {
    if (mTick == 0)
      updateSlowThings(t);
    mTick = (mTick + 1) % kControlEvery;
    followKnobs(t);
    noticeSilence(in);

    double shifted[2];
    double looped[2];
    mShifter.tick(in, mSpeed, shifted);
    mLoop.tick(in, frame, mSpeed, looped);
    const double loopShare = gs::smoothstep(mLoopShare);
    double sound[2];
    for (int c = 0; c < 2; ++c) {
      sound[c] = shifted[c] + loopShare * (looped[c] - shifted[c]);
    }

    double wet[2];
    addSpace(sound, wet);

    double dry[2];
    alignDry(in, loopShare, dry);
    for (int c = 0; c < 2; ++c)
      out[c] = mVolume * (1 - mMix) * dry[c] + mMix * wet[c];
  }

  void updateSlowThings(const Targets& t) {
    glide(mOctaves, t.octaves, mControlGlide);
    glide(mWobble, t.wobble, mControlGlide);
    const double blockSeconds = kControlEvery / mSampleRate;
    mSlowDrift = std::fmod(mSlowDrift + 0.55 * blockSeconds, 1.0);
    mFastDrift = std::fmod(mFastDrift + 4.3 * blockSeconds, 1.0);
    const double cents =
        32 * std::sin(2 * gs::kPi * mSlowDrift) + 4 * std::sin(2 * gs::kPi * mFastDrift);
    mSpeed = std::exp2(mOctaves + mWobble * cents / 1200);

    glide(mLogLength, t.logLength, mControlGlide);
    const double length = std::exp(mLogLength);
    mReverb.setLength(isOver() ? std::min(length, 0.8) : length);

    glide(mLogTone, t.logTone, mControlGlide);
    for (auto& filter : mDark) {
      filter.set(std::exp(mLogTone), 0.6, mSampleRate);
      slowed::dropTrace(filter);
    }
  }

  void followKnobs(const Targets& t) {
    glide(mDirect, t.direct, mGlide);
    glide(mReverbAmount, t.reverb, mGlide);
    glide(mMix, t.mix, mGlide);
    glide(mVolume, t.volume, mGlide);
    const double step = t.usesLoop ? mLoopStep : -mLoopStep;
    mLoopShare = gs::clamp01(mLoopShare + step);
  }

  // Once the song has stopped and nothing is coming in, a long reverb is hurried away.
  void noticeSilence(const double* in) {
    const bool isQuiet = std::abs(in[0]) + std::abs(in[1]) < 1e-4;
    mQuietFor = isQuiet && !mIsPlaying ? std::min(mQuietFor + 1, 1 << 30) : 0;
  }
  bool isOver() const { return mQuietFor > 0.5 * mSampleRate; }

  void addSpace(const double* sound, double* wet) {
    double space[2];
    mReverb.tick(sound, space);
    mReverbLimiter.tick(space);
    for (int c = 0; c < 2; ++c) {
      const double both = mDirect * sound[c] + mReverbAmount * space[c];
      wet[c] = mVolume * mDark[c].tick(both).low;
    }
    mWetLimiter.tick(wet);
    for (int c = 0; c < 2; ++c)
      wet[c] = slowed::roundOff(wet[c], kKnee, kCeiling);
  }

  void alignDry(const double* in, double loopShare, double* dry) {
    const size_t late = size_t(2 * ((mDryAt - mShifter.delay()) & mDryMask));
    for (size_t c = 0; c < 2; ++c) {
      mDry[size_t(2 * mDryAt) + c] = in[c];
      dry[c] = mDry[late + c] + loopShare * (in[c] - mDry[late + c]);
    }
    mDryAt = (mDryAt + 1) & mDryMask;
  }

  double mSampleRate = 44100;
  slowed::PitchShifter mShifter;
  slowed::SlowLoop mLoop;
  slowed::Reverb mReverb;
  slowed::Limiter mReverbLimiter;
  slowed::Limiter mWetLimiter;
  gs::SVF mDark[2];
  std::vector<double> mDry;
  int mDryMask = 0;
  int mDryAt = 0;

  bool mIsPrimed = false;
  bool mIsPlaying = false;
  int mTick = 0;
  int mQuietFor = 0;
  double mGlide = 1;
  double mControlGlide = 1;
  double mLoopStep = 1;
  double mSpeed = 1;
  double mOctaves = 0;
  double mWobble = 0;
  double mSlowDrift = 0;
  double mFastDrift = 0;
  double mLogLength = 0;
  double mLogTone = 0;
  double mDirect = 1;
  double mReverbAmount = 0;
  double mMix = 1;
  double mVolume = 1;
  double mLoopShare = 0;
  double mHead = -1;
};
using PluginDSP = SlowedDSP;
