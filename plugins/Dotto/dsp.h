#pragma once
#include "gs.h"
#include "KickBus.h"
#include "KickDetector.h"

class DottoDSP {
public:
  enum {
    kMode,
    kRate,
    kDepth,
    kAttack,
    kHold,
    kRelease,
    kCurve,
    kLowsOnly,
    kSplit,
    kSense,
    kChannel,
    kNumParams
  };
  enum { kInTime, kFollowKick, kImTheKick };

  static constexpr const char* kModes[] = {"In time", "Follow kick", "I'm the kick"};
  static constexpr const char* kRates[] = {"1 bar", "1/2", "1/4", "1/8", "1/8T", "1/16"};
  static constexpr const char* kBuses[] = {"A", "B", "C", "D"};

  static constexpr gs::Param kParams[kNumParams] = {
      gs::Param::choice(
          "Mode", 0, kModes,
          "In time ducks on every beat. Follow kick listens to a Dotto set to I'm the "
          "kick on your drum track."),
      gs::Param::choice("Rate", 2, kRates,
                        "How often it ducks. In Follow kick, how long one duck may last."),
      gs::Param::knob("Depth", 70, 0, 100, "%",
                      "How far the sound drops. Lower is gentler, 100 is silence."),
      gs::Param::knob("Attack", 4, 0.5, 60, "ms",
                      "How fast the sound drops. Raise it if you hear a click.", 2.5),
      gs::Param::knob("Hold", 8, 0, 80, "%", "How long the sound stays down."),
      gs::Param::knob("Release", 72, 5, 100, "%", "How long the sound takes to come back."),
      gs::Param::knob("Curve", 40, -100, 100, "%",
                      "Low comes back early, high comes back late and hard."),
      gs::Param::toggle("Lows only", false, "Ducks just the bass and leaves the highs alone."),
      gs::Param::knob("Split", 180, 60, 1000, "Hz", "Where the bass ends when Lows only is on.",
                      2.0),
      gs::Param::knob("Sensitivity", 50, 0, 100, "%",
                      "In I'm the kick, how quiet a hit still counts."),
      gs::Param::choice("Link", 0, kBuses, "Which kick to follow, if a song has more than one.")
          .keep(),
  };

  // clang-format off
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                          mode  rate  depth  att  hold  rel  curve  lows  split  sens  link
    {"Classic pump",           {   0,    2,    70,   4,    8,  72,    40,    0,   180,   50,    0}},
    {"Hyperpop choke",         {   0,    2,   100, 1.5,   26,  40,    80,    0,   180,   50,    0}},
    {"Gentle breathing",       {   0,    2,    45,  18,    4,  90,     0,    0,   180,   50,    0}},
    {"Make room for the kick", {   0,    2,    90,   3,   10,  35,   -20,    1,   160,   50,    0}},
    {"Eighth-note bounce",     {   0,    3,    85,   3,    6,  75,    30,    0,   180,   50,    0}},
    {"Half-time swell",        {   0,    1,   100,   6,   10,  88,    60,    0,   180,   50,    0}},
    {"Filter House Pump",      {   0,    2,    85, 0.5,    6,  70,    20,    0,   180,   50,    0}},
    {"Big Room Breath",        {   0,    2,    85,   2,    4,  90,    45,    0,   180,   50,    0}},
    {"Everything Ducks",       {   1,    2,    70,   6,   12,  60,    10,    0,   180,   50,    0}},
    {"Hat Chopper",            {   0,    5,   100, 1.5,   10,  45,    20,    0,   180,   50,    0}},
    {"Barely There",           {   0,    2,    25,   4,    4,  35,     0,    0,   180,   50,    0}},
    {"Follow the kick",        {   1,    2,    70,   3,   10,  60,    35,    0,   180,   50,    0}},
    {"I'm the kick",           {   2,    2,    70,   4,    8,  72,    40,    0,   180,   50,    0}},
  };
  // clang-format on
  static constexpr bool kInstrument = false;

  void reset(double sr, int) {
    mSampleRate = sr;
    mPrimed = false;
    mDepth.setTime(0.02, sr);
    mLowsOnly.setTime(0.02, sr);
    mSplitHz.setTime(0.03, sr);
    for (auto& filter : mLowPass)
      filter.reset();

    mDuck = 0;
    mDuckGlide = gs::onePoleCoef(0.0007, sr);
    mPlayhead = -1;

    mHit = dotto::KickBus::kNone;
    mNextHit = dotto::KickBus::kNone;
    mDuckAtHit = 0;

    mDetector.reset(sr);
    mExpectedBeat = -1;
    mSlot = kNoSlot;
    mSlotHasHit = false;
  }

  void process(const gs::Block& b) {
    const double* p = b.params;
    if (!mPrimed) {
      mDepth.snap(p[kDepth] / 100);
      mLowsOnly.snap(p[kLowsOnly]);
      mSplitHz.snap(p[kSplit]);
      mPrimed = true;
    }

    const double bpm = b.transport.usableBpm();
    const double beatsPerSample = bpm / 60.0 / mSampleRate;
    const int link = std::clamp(int(p[kChannel] + 0.5), 0, dotto::KickBus::kChannels - 1);
    if (int(p[kMode] + 0.5) == kImTheKick) {
      markKicks(b, beatsPerSample, link);
    } else {
      duck(b, makeShape(p, bpm), beatsPerSample, link);
    }
  }

  static double picture(const double* p, double x) {
    if (int(p[kMode] + 0.5) == kImTheKick)
      return 1.0;
    return 1.0 - makeShape(p, 128.0).at(x, 0.0) * p[kDepth] / 100;
  }

  double playhead() const { return mPlayhead; }

private:
  static constexpr int kControlInterval = 16;  // samples between looking for kicks and moving Split
  static constexpr long long kNoSlot = -(1LL << 40);

  // How far down the sound is over one duck. Times are fractions of one cycle.
  struct Shape {
    double beats, attack, hold, release, power;

    // 0 = open, 1 = fully down. `from` is how far down the last duck still was.
    double at(double phase, double from) const {
      if (phase < attack)
        return from + (1 - from) * gs::smoothstep(phase / attack);
      phase -= attack;
      if (phase < hold)
        return 1;
      phase -= hold;
      if (phase >= release)
        return 0;
      return 1 - std::pow(gs::smoothstep(phase / release), power);
    }
  };

  static Shape makeShape(const double* p, double bpm) {
    static constexpr double kRateBeats[] = {4, 2, 1, 0.5, 1.0 / 3.0, 0.25};
    Shape s;
    s.beats = kRateBeats[std::clamp(int(p[kRate] + 0.5), 0, 5)];
    s.attack = std::min(0.4, p[kAttack] / 1000 * bpm / 60 / s.beats);
    s.hold = std::min(p[kHold] / 100, 0.95 - s.attack);
    s.release = std::max(0.02, std::min(p[kRelease] / 100, 1 - s.attack - s.hold));
    s.power = std::pow(4.0, p[kCurve] / 100);
    return s;
  }

  // ---- In time and Follow kick ----

  void duck(const gs::Block& b, const Shape& shape, double beatsPerSample, int link) {
    const double* p = b.params;
    const bool followKick = int(p[kMode] + 0.5) != kInTime;
    const double lowsOnlyTarget = p[kLowsOnly] >= 0.5 ? 1 : 0;
    const bool rolling = b.transport.isRolling();
    mExpectedBeat = -1;
    mSlot = kNoSlot;

    for (int i = 0; i < b.frames; ++i) {
      const bool controlTick = i % kControlInterval == 0;
      double target = 0;
      mPlayhead = -1;
      if (rolling) {
        const double beat = b.transport.beat + i * beatsPerSample;
        if (followKick) {
          if (controlTick)
            findNextHit(link, beat + kControlInterval * beatsPerSample, shape.beats);
          target = duckAfterKick(shape, beat);
        } else {
          target = duckInTime(shape, beat);
        }
      }
      // A very short glide hides jumps when the song loops, stops or skips.
      mDuck += mDuckGlide * (target - mDuck);
      const double amount = mDuck * mDepth.next(p[kDepth] / 100);
      const double lowsOnly = mLowsOnly.next(lowsOnlyTarget);
      if (controlTick) {
        for (auto& filter : mLowPass)
          filter.set(mSplitHz.y, 0.707, mSampleRate);
      }
      mSplitHz.next(p[kSplit]);

      for (int c = 0; c < b.channels; ++c) {
        const double x = b.in[c][i];
        const double low = mLowPass[c].tick(x).low;
        // lowsOnly = 0 ducks everything, lowsOnly = 1 ducks only what is below the split
        b.out[c][i] = x - amount * (x + lowsOnly * (low - x));
      }
    }
  }

  double duckInTime(const Shape& shape, double beat) {
    double phase = beat / shape.beats;
    phase -= std::floor(phase);
    mPlayhead = phase;
    return shape.at(phase, 0.0);
  }

  // Looks a little ahead, so that a duck starts on the exact sample of its kick.
  void findNextHit(int link, double untilBeat, double span) {
    const double hit = dotto::KickBus::get().latest(link, untilBeat, span);
    if (hit != mHit)
      mNextHit = hit;
  }

  double duckAfterKick(const Shape& shape, double beat) {
    if (mNextHit != mHit && beat >= mNextHit) {
      mDuckAtHit = mDuck;
      mHit = mNextHit;
    }
    const double phase = (beat - mHit) / shape.beats;
    if (phase < 0 || phase >= 1)
      return 0;
    mPlayhead = phase;
    return shape.at(phase, mDuckAtHit);
  }

  // ---- I'm the kick ----

  // Passes the sound through untouched and notes where each hit lands.
  void markKicks(const gs::Block& b, double beatsPerSample, int link) {
    // The detector needs about 2 ms to be sure, so hits are dated back by that much.
    const double detectorDelayBeats = 0.002 * mSampleRate * beatsPerSample;
    const double threshold = gs::dbToGain(-12 - 0.36 * b.params[kSense]);
    const bool rolling = b.transport.isRolling();
    const bool jumped = !rolling || std::abs(b.transport.beat - mExpectedBeat) > 0.01;
    if (jumped || link != mLink)
      mSlot = kNoSlot;
    mLink = link;
    mPlayhead = -1;

    for (int i = 0; i < b.frames; ++i) {
      double sum = 0;
      for (int c = 0; c < b.channels; ++c) {
        sum += b.in[c][i];
        b.out[c][i] = b.in[c][i];
      }
      const bool hit = mDetector.hears(sum / b.channels, threshold);
      if (!rolling)
        continue;

      const double beat = b.transport.beat + i * beatsPerSample - detectorDelayBeats;
      enterSlot(dotto::KickBus::slotOf(beat));
      if (hit) {
        dotto::KickBus::get().write(mLink, beat);
        mSlotHasHit = true;
      }
    }
    mExpectedBeat = b.transport.beat + b.frames * beatsPerSample;
  }

  // Replaying a section forgets hits that are no longer there: a slot that was played from its
  // start to its end without a hit is cleared.
  void enterSlot(long long slot) {
    if (slot == mSlot)
      return;
    const bool playedToEnd = mSlot != kNoSlot && slot == mSlot + 1;
    if (playedToEnd && mSlotFromStart && !mSlotHasHit) {
      dotto::KickBus::get().erase(mLink, mSlot);
    }
    mSlotFromStart = playedToEnd;
    mSlot = slot;
    mSlotHasHit = false;
  }

  double mSampleRate = 44100;
  bool mPrimed = false;  // false until the first block has set the smoothers
  gs::Smoother mDepth, mLowsOnly, mSplitHz;
  gs::SVF mLowPass[2];

  double mDuck = 0;       // 0 = open, 1 = fully down
  double mDuckGlide = 1;  // per sample
  double mPlayhead = -1;

  // Follow kick. Positions are in beats.
  double mHit = 0;        // the kick being ducked for
  double mNextHit = 0;    // same as mHit when there is no other
  double mDuckAtHit = 0;  // mDuck when that kick landed

  // I'm the kick.
  dotto::KickDetector mDetector;
  double mExpectedBeat = -1;  // where the next block starts, unless the song jumps
  int mLink = 0;
  long long mSlot = kNoSlot;    // the KickBus slot being played
  bool mSlotHasHit = false;     // a hit was heard in it
  bool mSlotFromStart = false;  // it was played from its beginning
};
using PluginDSP = DottoDSP;
