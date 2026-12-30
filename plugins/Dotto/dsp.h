#pragma once
#include "gs.h"
#include "KickBus.h"

class DottoDSP {
public:
  enum { kMode, kRate, kDepth, kAttack, kHold, kRelease, kCurve, kLowsOnly, kSplit, kSense, kChannel, kNumParams };
  enum { kInTime, kFollowKick, kImTheKick };

  static constexpr const char* kModes[] = {"In time", "Follow kick", "I'm the kick"};
  static constexpr const char* kRates[] = {"1 bar", "1/2", "1/4", "1/8", "1/8T", "1/16"};
  static constexpr const char* kBuses[] = {"A", "B", "C", "D"};

  static constexpr gs::Param kParams[kNumParams] = {
    gs::Param::choice("Mode", 0, kModes, "In time ducks on every beat. Follow kick listens to a Dotto set to I'm the kick on your drum track."),
    gs::Param::choice("Rate", 2, kRates, "How often it ducks. In Follow kick, how long one duck may last."),
    gs::Param::knob("Depth", 100, 0, 100, "%", "How far the sound drops. 100 is silence."),
    gs::Param::knob("Attack", 4, 0.5, 60, "ms", "How fast the sound drops. Raise it if you hear a click.", 2.5),
    gs::Param::knob("Hold", 8, 0, 80, "%", "How long the sound stays down."),
    gs::Param::knob("Release", 72, 5, 100, "%", "How long the sound takes to come back."),
    gs::Param::knob("Curve", 40, -100, 100, "%", "Low comes back early, high comes back late and hard."),
    gs::Param::toggle("Lows only", false, "Ducks just the bass and leaves the highs alone."),
    gs::Param::knob("Split", 180, 60, 1000, "Hz", "Where the bass ends when Lows only is on.", 2.0),
    gs::Param::knob("Sensitivity", 50, 0, 100, "%", "In I'm the kick, how quiet a hit still counts."),
    gs::Param::choice("Link", 0, kBuses, "Which kick to follow, if a song has more than one.").keep(),
  };

  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                        mode rate depth att hold rel curve lows split sens link
    {"Classic pump",          {0,   2,  100,  4,   8,  72,   40,  0,  180,  50,  0}},
    {"Hyperpop choke",        {0,   2,  100,  1.5, 26, 40,   80,  0,  180,  50,  0}},
    {"Gentle breathing",      {0,   2,   45,  18,  4,  90,    0,  0,  180,  50,  0}},
    {"Make room for the kick",{0,   2,   90,  3,   10, 35,  -20,  1,  160,  50,  0}},
    {"Eighth-note bounce",    {0,   3,   85,  3,   6,  75,   30,  0,  180,  50,  0}},
    {"Half-time swell",       {0,   1,  100,  6,   10, 88,   60,  0,  180,  50,  0}},
    {"Filter House Pump",     {0,   2,   85,  0.5, 6,  70,   20,  0,  180,  50,  0}},
    {"Big Room Breath",       {0,   2,  100,  2,   4,  90,   45,  0,  180,  50,  0}},
    {"Everything Ducks",      {1,   2,   70,  6,   12, 60,   10,  0,  180,  50,  0}},
    {"Hat Chopper",           {0,   5,  100,  1.5, 10, 45,   20,  0,  180,  50,  0}},
    {"Barely There",          {0,   2,   25,  4,   4,  35,    0,  0,  180,  50,  0}},
    {"Follow the kick",       {1,   2,  100,  3,   10, 60,   35,  0,  180,  50,  0}},
    {"I'm the kick",          {2,   2,  100,  4,   8,  72,   40,  0,  180,  50,  0}},
  };
  static constexpr bool kInstrument = false;

  void reset(double sr, int) {
    mSR = sr;
    mDuck = 0; mHeadShown = -1; mHit = mPending = dotto::KickBus::kNone; mHitFrom = 0;
    mDepth.setTime(0.02, sr); mLows.setTime(0.02, sr); mSplit.setTime(0.03, sr);
    mPrimed = false; mExpect = -1; mOpenSlot = kNoSlot; mOpenHit = false;
    for (auto& f : mLow) f.reset();
    mKick.reset(); mKick.set(160, 0.7, sr);
    mFast = mSlow = 0; mSince = 1e9; mArmed = true;
    mFastUp = coef(0.0008); mFastDown = coef(0.045); mSlowA = coef(0.12);
    mGlide = coef(0.0007);
  }

  void process(const gs::Block& b) {
    const double* p = b.params;
    const int mode = int(p[kMode] + 0.5);
    if (!mPrimed) { mDepth.snap(p[kDepth] / 100); mLows.snap(p[kLowsOnly]); mSplit.snap(p[kSplit]); mPrimed = true; }

    const double bpm = b.transport.bpm > 1 ? b.transport.bpm : 120.0;
    const double perSample = bpm / 60.0 / mSR;             // beats per sample
    const Shape shape = makeShape(p, bpm);
    const int bus = std::clamp(int(p[kChannel] + 0.5), 0, dotto::KickBus::kChannels - 1);

    if (mode == kImTheKick) { listen(b, perSample, bus); return; }
    mExpect = -1; mOpenSlot = kNoSlot;

    double duck = 0;
    for (int i = 0; i < b.frames; ++i) {
      double target = 0;
      mHeadShown = -1;
      if (b.transport.playing) {
        const double beat = b.transport.beat + i * perSample;
        if (mode == kInTime) {
          double ph = beat / shape.beats; ph -= std::floor(ph);
          target = shape.at(ph, 0.0);
          mHeadShown = ph;
        } else {
          if (i % 16 == 0) {
            const double h = dotto::KickBus::get().latest(bus, beat + 16 * perSample, shape.beats);
            if (h != mHit) { mPending = h; }
          }
          if (mPending != mHit && beat >= mPending) { mHitFrom = mDuck; mHit = mPending; }
          const double ph = (beat - mHit) / shape.beats;
          if (ph >= 0 && ph < 1) { target = shape.at(ph, mHitFrom); mHeadShown = ph; }
        }
      }
      // A very short glide hides jumps when the song loops, stops or skips.
      mDuck += mGlide * (target - mDuck);
      duck = mDuck * mDepth.next(p[kDepth] / 100);

      const double lows = mLows.next(p[kLowsOnly] >= 0.5 ? 1 : 0);
      if (i % 16 == 0) { mHz = mSplit.y; for (auto& f : mLow) f.set(mHz, 0.707, mSR); }
      mSplit.next(p[kSplit]);
      for (int c = 0; c < b.channels; ++c) {
        const double x = b.in[c][i];
        const double low = mLow[c].tick(x).low;
        // lows = 0 ducks everything, lows = 1 ducks only what is below the split
        b.out[c][i] = x - duck * (x + lows * (low - x));
      }
    }
  }

  static double picture(const double* p, double x) {
    if (int(p[kMode] + 0.5) == kImTheKick) return 1.0;
    return 1.0 - makeShape(p, 128.0).at(x, 0.0) * p[kDepth] / 100;
  }
  double playhead() const { return mHeadShown; }

private:
  static constexpr long long kNoSlot = -(1LL << 40);

  struct Shape {
    double beats, attack, hold, release, power;            // times as fractions of one cycle
    double at(double ph, double from) const {              // 0 = open, 1 = fully down
      if (ph < attack) return from + (1 - from) * gs::smoothstep(ph / attack);
      ph -= attack;
      if (ph < hold) return 1;
      ph -= hold;
      if (ph >= release) return 0;
      return 1 - std::pow(gs::smoothstep(ph / release), power);
    }
  };
  static Shape makeShape(const double* p, double bpm) {
    static constexpr double kBeats[] = {4, 2, 1, 0.5, 1.0 / 3.0, 0.25};
    Shape s;
    s.beats = kBeats[std::clamp(int(p[kRate] + 0.5), 0, 5)];
    s.attack = std::min(0.4, p[kAttack] / 1000 * bpm / 60 / s.beats);
    s.hold = std::min(p[kHold] / 100, 0.95 - s.attack);
    s.release = std::max(0.02, std::min(p[kRelease] / 100, 1 - s.attack - s.hold));
    s.power = std::pow(4.0, p[kCurve] / 100);
    return s;
  }
  double coef(double seconds) const { return 1 - std::exp(-1 / (seconds * mSR)); }

  // "I'm the kick": pass the sound through untouched and note where each hit lands.
  void listen(const gs::Block& b, double perSample, int bus) {
    const double thresh = gs::dbToGain(-12 - 0.36 * b.params[kSense]);
    auto& timeline = dotto::KickBus::get();
    if (bus != mBus || std::abs(b.transport.beat - mExpect) > 0.01) { mOpenSlot = kNoSlot; mBus = bus; }
    mHeadShown = -1;
    for (int i = 0; i < b.frames; ++i) {
      double x = 0;
      for (int c = 0; c < b.channels; ++c) { x += b.in[c][i]; b.out[c][i] = b.in[c][i]; }
      const double e = std::abs(mKick.tick(x / b.channels).low);
      mFast += (e > mFast ? mFastUp : mFastDown) * (e - mFast);
      mSlow += mSlowA * (mFast - mSlow);
      mSince += 1 / mSR;
      if (!mArmed && mSince > 0.07 && (mFast < 0.5 * thresh || mFast < 1.15 * mSlow)) mArmed = true;
      const bool hit = mArmed && mFast > thresh && mFast > 1.6 * mSlow;
      if (hit) { mArmed = false; mSince = 0; }
      if (!b.transport.playing) continue;

      // The detector needs about 2 ms to be sure, so date the hit back by that much.
      const double beat = b.transport.beat + i * perSample - 0.002 * mSR * perSample;
      const long long slot = dotto::KickBus::slotOf(beat);
      if (slot != mOpenSlot) {
        // Replaying a section forgets hits that are no longer there.
        if (mOpenSlot != kNoSlot && slot == mOpenSlot + 1 && !mOpenHit && mWhole) timeline.erase(bus, mOpenSlot);
        mWhole = mOpenSlot != kNoSlot && slot == mOpenSlot + 1;
        mOpenSlot = slot; mOpenHit = false;
      }
      if (hit) { timeline.write(bus, beat); mOpenHit = true; }
    }
    mExpect = b.transport.beat + b.frames * perSample;
  }

  double mSR = 44100, mDuck = 0, mHit = 0, mPending = 0, mHitFrom = 0, mGlide = 1, mHz = 180;
  double mHeadShown = -1;
  gs::Smoother mDepth, mLows, mSplit;
  gs::SVF mLow[2], mKick;
  bool mPrimed = false, mArmed = true, mOpenHit = false, mWhole = false;
  double mFast = 0, mSlow = 0, mSince = 0, mFastUp = 0, mFastDown = 0, mSlowA = 0, mExpect = -1;
  long long mOpenSlot = kNoSlot;
  int mBus = 0;
};
using PluginDSP = DottoDSP;
