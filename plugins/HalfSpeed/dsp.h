#pragma once
#include "gs.h"
#include "Tape.h"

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
      gs::Param::toggle("Half-time", true,
                        "The drop. Turn it on to slow the sound down, off to go back to normal."),
      gs::Param::choice("Cycle", 2, kCycles,
                        "How often it catches up with the song and starts slowing down again."),
      gs::Param::choice("Speed", 0, kSpeeds,
                        "Half is one octave lower. Quarter is two octaves lower."),
      gs::Param::knob("Mix", 100, 0, 100, "%",
                      "How much slowed sound you hear against the normal sound."),
      gs::Param::knob("Keep highs", 0, 0, 100, "%",
                      "Swaps the slowed treble for the normal treble, so hats keep their speed."),
      gs::Param::knob("Fade", 8, 2, 50, "ms",
                      "How smoothly each cycle blends into the next. Raise it if you hear a tick.",
                      2.0),
      gs::Param::knob("Tone", 20000, 500, 20000, "Hz",
                      "Turn down to make the slowed sound darker and softer.", 3.0),
      gs::Param::choice("Tempo source", 0, kSources,
                        "Host follows your song. Manual uses the Manual tempo knob.")
          .keep(),
      gs::Param::knob("Manual tempo", 120, 60, 200, "BPM",
                      "The tempo to use when Tempo source is Manual.")
          .keep(),
      gs::Param::knob("Output", 0, -24, 0, "dB", "Turns the sound down while Half-time is on."),
  };

  // clang-format off
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                              on  cyc  spd  mix  highs  fade   tone  src  bpm  out
    {"Instant Drop",               { 1,   2,   0, 100,     0,    8, 20000,   0, 120,   0}},
    {"Trap Loop",                  { 1,   1,   0, 100,    30,    6, 12000,   0, 120,   0}},
    {"Syrup Vocal",                { 1,   1,   0, 100,     0,   25,  4500,   0, 120,   0}},
    {"Half-Speed Drums with Hats", { 1,   2,   0, 100,    85,    5, 16000,   0, 120,   0}},
    {"Quarter-Speed Melt",         { 1,   2,   1, 100,     0,   30,  7000,   0, 120,   0}},
    {"Houston Slow",               { 1,   2,   0, 100,     0,   15,  7000,   0, 120,   0}},
    {"Half-Speed Lead",            { 1,   3,   0, 100,     0,   10, 20000,   0, 120,   0}},
    {"Quick Dip",                  { 1,   0,   0, 100,     0,    6, 20000,   0, 120,   0}},
  };
  // clang-format on
  static constexpr bool kInstrument = false;

  void reset(double sr, int) {
    mSampleRate = sr;
    mTape.reset(kLongestCycleSeconds + 0.5, sr);
    mNow = 0;
    mOldest = 0;

    mCurrent = Voice{};
    mPrevious = Voice{};
    mFade = 1;
    mQuickFadeNext = false;
    mHurryRate = 1.0 / (kHurrySeconds * sr);
    mFadeRateCoef = gs::onePoleCoef(0.0007, sr);

    mWasPlaying = false;
    mHostBeat = 0;
    mExpectedHostBeat = 0;
    mBeat = 0;
    mCycleNumber = 0;
    mCycleBeats = 0;
    mPlayhead = -1;

    mPrimed = false;
    mFilterTick = 0;
    mMix.setTime(0.02, sr);
    mHighs.setTime(0.02, sr);
    mGain.setTime(0.02, sr);
    mLogToneHz.setTime(0.03 / kFilterInterval, sr);
    mLowHz.setTime(0.01 / kFilterInterval, sr);
    for (int c = 0; c < 2; ++c) {
      mTone[c].reset();
      mSlowedLows[c].reset();
      mDryHighs[c].reset();
      mDryHighs[c].set(kSplitHz, 0.5, sr);
    }
  }

  void process(const gs::Block& b) {
    const double* p = b.params;
    const Targets targets = readTargets(p);
    if (!mPrimed)
      snapTo(targets);

    const bool on = p[kOn] >= 0.5;
    const bool playing = b.transport.playing;
    const Tempo tempo = readTempo(b.transport, p);
    const bool jumped = followSong(b.transport, tempo);
    Cycle cycle = chooseCycle(p, tempo, jumped);

    for (int i = 0; i < b.frames; ++i) {
      double dry[2] = {0, 0};
      for (int c = 0; c < b.channels; ++c)
        dry[c] = cleanInput(b.in[c][i]);
      mTape.record(mNow, dry);

      Voice wanted;
      if (playing) {
        followCycle(mBeat + i * tempo.beatsPerSample, cycle, tempo);
        if (on)
          wanted = {true, mCycleStart, targets.quarterStep, mOldest};
      }
      advanceFade(wanted, cycle);

      double slowed[2] = {0, 0};
      const double wet = readVoices(slowed);
      glide(mMix, targets.mix);
      glide(mHighs, targets.highs);
      glide(mGain, targets.gain);
      if (mFilterTick % kFilterInterval == 0)
        updateFilters(targets);
      ++mFilterTick;
      for (int c = 0; c < b.channels; ++c)
        b.out[c][i] = applyEffect(c, dry[c], slowed[c], wet);
      ++mNow;
    }

    mPlayhead = -1;
    if (playing) {
      const double cyclesPlayed = mBeat / cycle.beats;
      if (on)
        mPlayhead = cyclesPlayed - std::floor(cyclesPlayed);
      mBeat += b.frames * tempo.beatsPerSample;
      mExpectedHostBeat += b.frames * tempo.hostBeatsPerSample;
    }
  }

  // Where in the cycle's sound you are (up) against time (across). Normal speed is the full
  // diagonal.
  static double picture(const double* p, double x) {
    if (p[kOn] < 0.5)
      return x;
    const double speed = p[kSpeed] >= 0.5 ? 0.25 : 0.5;
    return x * (1 - p[kMix] / 100 * (1 - speed));
  }

  double playhead() const { return mPlayhead; }

private:
  static constexpr double kLongestCycleSeconds = 16.0;  // 4 bars at 60 BPM
  static constexpr double kJumpBeats = 0.03;            // a bigger surprise than this is a jump
  static constexpr double kLongestQuickFadeMs = 10.0;   // after a jump or a stop
  static constexpr double kHurrySeconds = 0.004;        // a fade while the next one is waiting
  static constexpr unsigned kFilterInterval = 16;       // samples between filter updates

  // Keep highs is a crossover on the sound going in: what was above 4 kHz stays at normal speed
  // and is removed from the slowed sound, where it sits at 2 kHz (or 1 kHz). The two filters'
  // levels add up to exactly one, so nothing is heard twice or gets louder.
  static constexpr double kSplitHz = 4000;

  // What the knobs ask for. The smoothers below move towards these.
  struct Targets {
    double mix, highs, gain;
    double logToneHz;
    double lowHz;     // where the split sits in the slowed sound
    int quarterStep;  // quarter samples of recording to play per sample
  };

  struct Tempo {
    bool manual;
    double hostBpm, bpm;
    double hostBeatsPerSample, beatsPerSample;
  };

  struct Cycle {
    double beats;
    bool restart;     // find the cycle's start again, even if its number has not changed
    double fadeRate;  // share of a crossfade per sample
    double quickFadeRate;
  };

  // A slow read of the recording, or the dry sound when `wet` is off.
  struct Voice {
    bool wet = false;
    int64_t start = 0;
    int quarterStep = 2;
    int64_t oldest = 0;  // the oldest sample it may read

    bool sameSoundAs(const Voice& other) const {
      if (!wet || !other.wet)
        return wet == other.wet;
      return start == other.start && quarterStep == other.quarterStep;
    }
  };

  // Input that is broken, or not a number, counts as silence.
  static double cleanInput(double x) { return std::abs(x) < 16 ? x : 0; }

  static Targets readTargets(const double* p) {
    Targets t;
    t.quarterStep = p[kSpeed] >= 0.5 ? 1 : 2;
    t.mix = p[kMix] / 100;
    t.highs = p[kHighs] / 100;
    t.gain = gs::dbToGain(std::min(0.0, p[kOutput]));
    t.logToneHz = std::log(std::max(20.0, p[kTone]));
    t.lowHz = kSplitHz * t.quarterStep / 4;
    return t;
  }

  void snapTo(const Targets& targets) {
    mMix.snap(targets.mix);
    mHighs.snap(targets.highs);
    mGain.snap(targets.gain);
    mLogToneHz.snap(targets.logToneHz);
    mLowHz.snap(targets.lowHz);
    setFilterCutoffs();
    mPrimed = true;
  }

  // ---- Song position ----

  Tempo readTempo(const gs::Transport& transport, const double* p) const {
    const bool hostKnowsTempo = transport.bpm >= 1 && transport.bpm < 2000;
    Tempo t;
    t.manual = p[kSource] >= 0.5 || !hostKnowsTempo;
    t.hostBpm = hostKnowsTempo ? transport.bpm : 120.0;
    t.bpm = t.manual ? std::clamp(p[kTempo], 60.0, 200.0) : t.hostBpm;
    t.hostBeatsPerSample = t.hostBpm / 60 / mSampleRate;
    t.beatsPerSample = t.bpm / 60 / mSampleRate;
    return t;
  }

  // Keeps mBeat in step with the host. Returns true if the song has just started or jumped.
  bool followSong(const gs::Transport& transport, const Tempo& tempo) {
    const bool playing = transport.playing;
    bool jumped = playing && !mWasPlaying;
    if (playing) {
      const double hostBeat = std::isfinite(transport.beat) ? transport.beat : mHostBeat;
      // Some hosts report a position that does not move. Then the samples are counted instead.
      const bool stuck = !jumped && hostBeat == mHostBeat;
      if (!stuck) {
        if (std::abs(hostBeat - mExpectedHostBeat) > kJumpBeats)
          jumped = true;
        mExpectedHostBeat = hostBeat;
      }
      if (jumped) {
        mBeat = tempo.manual ? hostBeat * tempo.bpm / tempo.hostBpm : hostBeat;
      } else if (!tempo.manual && !stuck) {
        mBeat = hostBeat;
      }
      mHostBeat = hostBeat;
    }

    if (jumped)
      mOldest = mNow;  // sound from before a jump is off limits
    const bool stopped = !playing && mWasPlaying;
    if (jumped || stopped)
      mQuickFadeNext = true;
    mWasPlaying = playing;
    return jumped;
  }

  Cycle chooseCycle(const double* p, const Tempo& tempo, bool jumped) {
    Cycle cycle;
    cycle.beats = double(1 << std::clamp(int(p[kCycle] + 0.5), 0, 4));
    // In a very slow song, use a shorter cycle than asked for: the recording is only so long.
    while (cycle.beats * 60 / tempo.bpm > kLongestCycleSeconds + 1e-6)
      cycle.beats *= 0.5;

    cycle.restart = jumped || cycle.beats != mCycleBeats || tempo.manual != mWasManual;
    mCycleBeats = cycle.beats;
    mWasManual = tempo.manual;

    const double cycleSamples = cycle.beats / tempo.beatsPerSample;
    cycle.fadeRate = fadeRate(p[kFade], cycleSamples);
    cycle.quickFadeRate = fadeRate(std::min(p[kFade], kLongestQuickFadeMs), cycleSamples);
    return cycle;
  }

  // A fade never takes more than a quarter of a cycle.
  double fadeRate(double ms, double cycleSamples) const {
    const double samples = std::min(ms / 1000 * mSampleRate, cycleSamples / 4);
    return 1.0 / std::max(1.0, samples);
  }

  // Moves mCycleStart on when a new cycle begins.
  void followCycle(double beat, Cycle& cycle, const Tempo& tempo) {
    const double number = std::floor(beat / cycle.beats + 1e-7);
    if (cycle.restart || number > mCycleNumber) {
      cycle.restart = false;
      mCycleNumber = number;
      const double samplesIn = (beat - number * cycle.beats) / tempo.beatsPerSample + 0.01;
      mCycleStart = std::max(mOldest, mNow - int64_t(std::max(0.0, samplesIn)));
    }
    // Never outlive the recording.
    if (mNow - mCycleStart > int64_t((kLongestCycleSeconds + 0.05) * mSampleRate)) {
      mCycleStart = mNow;
    }
  }

  // ---- Crossfades ----

  // Starts a crossfade when the wanted voice changes, and moves the running one on by a sample.
  // A change that comes during a crossfade waits for it to end.
  void advanceFade(const Voice& wanted, const Cycle& cycle) {
    if (mFade >= 1) {
      if (!wanted.sameSoundAs(mCurrent))
        startFade(wanted);
      mQuickFadeNext = false;
    }
    if (mFade >= 1)
      return;

    double rate = mQuickFade ? cycle.quickFadeRate : cycle.fadeRate;
    if (!wanted.sameSoundAs(mCurrent))
      rate = std::max(rate, mHurryRate);
    mFadeRate = mFade > 0 ? mFadeRate + mFadeRateCoef * (rate - mFadeRate) : rate;
    mFade = std::min(1.0, mFade + mFadeRate);
  }

  void startFade(const Voice& wanted) {
    mPrevious = mCurrent;
    mCurrent = wanted;
    mFade = 0;
    mQuickFade = mQuickFadeNext;
    if (!mPrevious.wet) {
      for (int c = 0; c < 2; ++c) {
        mTone[c].reset();
        mSlowedLows[c].reset();
      }
    }
  }

  // Reads the slowed sound, and returns how much of the output it makes up: 0 to 1.
  double readVoices(double* slowed) const {
    // Smooth at both ends, even when the fade is very short.
    const double t = mFade;
    const double fadeIn = t * t * t * (t * (6 * t - 15) + 10);

    const bool fading = mFade < 1;
    const bool previousIsWet = fading && mPrevious.wet;
    if (mCurrent.wet)
      read(mCurrent, previousIsWet ? fadeIn : 1.0, slowed);
    if (previousIsWet)
      read(mPrevious, mCurrent.wet ? 1 - fadeIn : 1.0, slowed);

    if (mCurrent.wet)
      return previousIsWet || !fading ? 1 : fadeIn;
    return previousIsWet ? 1 - fadeIn : 0;
  }

  void read(const Voice& voice, double level, double* sum) const {
    const int64_t quarters = (mNow - voice.start) * voice.quarterStep;
    mTape.addTo(sum, voice.start, quarters, voice.oldest, level);
  }

  // ---- Knobs and filters ----

  // Like Smoother::next, but lands exactly on the target.
  static void glide(gs::Smoother& smoother, double target) {
    if (smoother.y == target)
      return;
    if (std::abs(smoother.next(target) - target) < 1e-6)
      smoother.snap(target);
  }

  // One output sample. When `wet` is 0 it is exactly the sound that came in.
  double applyEffect(int channel, double dry, double slowed, double wet) {
    const double dryHighs = mDryHighs[channel].tick(dry).high;
    if (wet <= 0)
      return dry;
    double slow = mTone[channel].tick(slowed).low;
    const double slowLows = mSlowedLows[channel].tick(slow).low;
    slow += mHighs.y * (slowLows + dryHighs - slow);  // see kSplitHz
    const double effect = mGain.y * (dry + mMix.y * (slow - dry));
    return dry + wet * (effect - dry);
  }

  void updateFilters(const Targets& targets) {
    if (mLogToneHz.y != targets.logToneHz || mLowHz.y != targets.lowHz) {
      glide(mLogToneHz, targets.logToneHz);
      glide(mLowHz, targets.lowHz);
      setFilterCutoffs();
    }
    for (int c = 0; c < 2; ++c) {
      clearTinyState(mTone[c]);
      clearTinyState(mSlowedLows[c]);
      clearTinyState(mDryHighs[c]);
    }
  }

  void setFilterCutoffs() {
    const double toneHz = std::exp(mLogToneHz.y);
    for (auto& filter : mTone)
      filter.set(toneHz, 0.7071, mSampleRate);
    for (auto& filter : mSlowedLows)
      filter.set(mLowHz.y, 0.5, mSampleRate);
  }

  // A filter fading out into silence would reach denormal numbers, which are very slow to process.
  static void clearTinyState(gs::SVF& filter) {
    if (std::abs(filter.s1) < 1e-15)
      filter.s1 = 0;
    if (std::abs(filter.s2) < 1e-15)
      filter.s2 = 0;
  }

  double mSampleRate = 44100;

  // The recording. Positions are samples since reset.
  halfspeed::Tape mTape;
  int64_t mNow = 0;
  int64_t mOldest = 0;      // nothing recorded before this may be read
  int64_t mCycleStart = 0;  // where the current cycle begins

  // The crossfade from one voice to the next.
  Voice mCurrent;
  Voice mPrevious;
  double mFade = 1;      // 0 = all previous, 1 = all current
  double mFadeRate = 1;  // per sample, smoothed so that hurrying up is not heard
  double mFadeRateCoef = 1;
  double mHurryRate = 1;
  bool mQuickFade = false;
  bool mQuickFadeNext = false;

  // Song position, in beats.
  bool mWasPlaying = false;
  bool mWasManual = false;
  double mHostBeat = 0;
  double mExpectedHostBeat = 0;
  double mBeat = 0;         // at the chosen tempo
  double mCycleNumber = 0;  // cycles since the start of the song
  double mCycleBeats = 0;
  double mPlayhead = -1;

  // Knobs. Tone and the split move once every kFilterInterval samples, the rest every sample.
  bool mPrimed = false;  // false until the first block has set the smoothers
  gs::Smoother mMix, mHighs, mGain, mLogToneHz, mLowHz;
  unsigned mFilterTick = 0;
  gs::SVF mTone[2];
  gs::SVF mSlowedLows[2];
  gs::SVF mDryHighs[2];
};
using PluginDSP = HalfSpeedDSP;
