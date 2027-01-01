// Beat Keys: hold a key, get a beat.
//
//   beats.h   the beats and fills, as tables of hits, and which key plays which
//   kits.h    the recipe for every drum in every kit
//   drum.h    plays one drum from its recipe
//   mixer.h   levels, Crunch, and the limits that protect your ears
//   clock.h   follows the song, and says when each step is due
//   keys.h    which keys are held
//   dsp.h     this file: the knobs, the presets, and what each key does
#pragma once
#include "beats.h"
#include "clock.h"
#include "drum.h"
#include "gs.h"
#include "keys.h"
#include "mixer.h"

namespace beatkeys {

class BeatKeysDSP {
public:
  enum {
    kBeatStyle,
    kKit,
    kEnergy,
    kSwing,
    kPunch,
    kPitch,
    kCrunch,
    kKickLevel,
    kHatsLevel,
    kTempoSource,
    kManualTempo,
    kOutput,
    kNumParams
  };

  // ---- The keys. GarageBand calls note 60 C3 ----
  static constexpr int kFirstBeatKey = 60, kLastBeatKey = 71;
  enum MoveKey {  // what the next octave does to the beat, while held
    kFill = 72,
    kTomFill,
    kSnareRoll,
    kHatRoll,
    kKickOnly,
    kNoKick,
    kNoSnare,
    kHatsOnly,
    kDoubleTime,
    kHalfTime,
    kClapAlong,
    kStop
  };
  static constexpr int kFirstMoveKey = kFill, kLastMoveKey = kStop;  // other keys play one drum

  static constexpr const char* kStyleNames[] = {"Hyperpop", "Trap", "House", "Drum and bass",
                                                "Chip"};
  static constexpr const char* kTempoSources[] = {"Host", "Manual"};

  // clang-format off
  static constexpr gs::Param kParams[kNumParams] = {
    gs::Param::choice("Beats", 0, kStyleNames,
      "Which style of beats you get on C, D, E and F. The other keys always hold a mix of "
      "styles."),
    gs::Param::choice("Kit", 0, kStyleNames,
      "The set of drum sounds. Any kit works with any beat."),
    gs::Param::knob("Energy", 50, 0, 100, "%",
      "Low strips the beat back to its bones, high adds extra hits and rolls."),
    gs::Param::knob("Swing", 0, 0, 60, "%",
      "Makes every second small step late, so the beat bounces instead of marching."),
    gs::Param::knob("Punch", 50, 0, 100, "%",
      "How sharply each drum hits before it fades."),
    gs::Param::knob("Pitch", 0, -12, 12, "st",
      "Tunes all the drums lower or higher."),
    gs::Param::knob("Crunch", 20, 0, 100, "%",
      "Adds grit and distortion, from a little warmth to a blown speaker, without getting "
      "louder."),
    gs::Param::knob("Kick level", -3, -24, 0, "dB",
      "How loud the kick drum is."),
    gs::Param::knob("Hats level", -9, -24, 0, "dB",
      "How loud the hats, shaker and crash are."),
    gs::Param::choice("Tempo source", 0, kTempoSources,
      "Host follows the speed of your song. Manual uses the knob next to it.").keep(),
    gs::Param::knob("Manual tempo", 140, 60, 200, "BPM",
      "The speed of the beat when Tempo source is set to Manual.").keep(),
    gs::Param::knob("Output", -9, -24, 0, "dB",
      "The overall volume."),
  };

  // clang-format off
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    // Beats, Kit, Energy, Swing, Punch, Pitch, Crunch,
    // Kick level, Hats level, Tempo source, Manual tempo, Output
    {"Sugar Crash",
      {kHyperpop, kHyperpop, 55, 0, 60, 0, 30, -3, -9, 0, 140, -9}},
    {"Four on the Floor",
      {kHouse, kHouse, 50, 10, 55, 0, 12, -3, -9, 0, 140, -9}},
    {"Trap Bounce",
      {kTrap, kTrap, 60, 0, 50, 0, 18, -3, -10, 0, 140, -9}},
    {"Jungle Rush",
      {kDrumAndBass, kDrumAndBass, 70, 12, 65, 1, 25, -3, -10, 0, 140, -9}},
    {"Chip Party",
      {kChip, kChip, 55, 0, 50, 0, 10, -4, -11, 0, 140, -9}},
    {"Bedroom Beat",
      {kTrap, kHouse, 25, 40, 25, -3, 35, -4, -13, 0, 140, -9}},
    {"Blown Speaker",
      {kHyperpop, kTrap, 65, 0, 70, -1, 100, -3, -11, 0, 140, -9}},
  };
  // clang-format on
  // clang-format on
  static constexpr bool kInstrument = true;

  // ---- Playing ----
  void reset(double sampleRate, int) {
    mSampleRate = sampleRate;
    for (DrumVoice& voice : mVoices)
      voice = DrumVoice{};
    for (long long& time : mLastHitAt)
      time = -kLongAgo;
    mKeys = HeldKeys{};
    mSong.reset();
    mClock.reset();
    mMixer.reset(sampleRate);
    mNow = mHits = 0;
    mRunning = false;
    mStoppedAt = -kLongAgo;
    mFadeBeatIn = 0;
    mBeatKey = kFirstBeatKey;
    mBeat = 0;
    mVelocity = 1;
    mBeatsSinceStart = 0;
    mRollStart = kNotRolling;
    mCrashDue = false;
  }

  void process(const gs::Block& block) {
    mKnobs = block.params;
    mMixer.aimKnobs(mixerKnobs());
    mClock.setSwing(swingOf(mKnobs));
    followSong(block);

    int event = 0;
    for (int i = 0; i < block.frames; ++i) {
      while (event < block.nEvents && block.events[event].offset <= i)
        handle(block.events[event++]);
      playDueSteps();
      tick();
      const Stereo sound = mMixer.next(mVoices, block.channels < 2);
      block.out[0][i] = sound.left;
      if (block.channels > 1)
        block.out[1][i] = sound.right;
    }
    while (event < block.nEvents)
      handle(block.events[event++]);
    if (busyVoices() == 0)
      mMixer.rest();
  }

  // ---- The display ----
  // One bar of the beat on the C key: tall for the kick, middling for the snare, small for the
  // hats.
  static double picture(const double* knobs, double x) {
    const Beat& beat = kBeatTable[beatFor(kFirstBeatKey, choice(knobs[kBeatStyle]))];
    const double position = std::min(x, 0.9999) * 16;
    const double fade = 1.6 + 2.4 * knobs[kPunch] / 100;
    double height = 0.03;
    for (const Row& row : beat.rows) {
      if (!row.steps)
        break;
      const double size = pictureSize(knobs, row.drum);
      for (int step = 0; step <= int(position); ++step) {
        const Hit hit = hitFor(row.steps[step], knobs[kEnergy]);
        const double since = position - step - (step % 2 ? swingOf(knobs) : 0);
        if (hit.level <= 0 || since < 0)
          continue;
        height = std::max(height, size * (0.4 + 0.6 * hit.level) * std::exp(-since * fade));
      }
    }
    return std::min(height, 1.0);
  }

  double playhead() const {
    if (!mRunning)
      return -1;
    const double bar = mClock.position() / 4;
    return bar - std::floor(bar);
  }

  // ---- For tests ----
  bool running() const { return mRunning; }
  int busyVoices() const {
    int count = 0;
    for (const DrumVoice& voice : mVoices)
      count += voice.on();
    return count;
  }

private:
  static constexpr int kVoicesPerDrum = 2;  // one playing, and one fading out of its way
  static constexpr long long kLongAgo = 1LL << 40, kNotRolling = 1LL << 40;
  static constexpr double kLatestPress =
      0.1;  // in beats: a key this late still gets the step it missed
  static constexpr double kSwitchGraceSeconds = 0.02;  // the same, for changing beats
  static constexpr double kRestartGapSeconds = 0.12;  // let go for longer, and the beat starts over
  static constexpr double kStopFadeSeconds = 0.04;

  // ---- Knobs ----
  static int choice(double value) {
    return std::min(std::max(int(value + 0.5), 0), kNumStyles - 1);
  }
  // The most, 60%, is a full triplet shuffle: a third of a step late.
  static double swingOf(const double* knobs) { return knobs[kSwing] / 180; }

  static double pictureSize(const double* knobs, int drum) {
    if (drum == kKick)
      return 0.62 + 0.3 * std::pow(10, knobs[kKickLevel] / 40);
    if (isHat(drum))
      return 0.15 + 0.5 * std::pow(10, knobs[kHatsLevel] / 40);
    return 0.62;
  }

  Mixer::Knobs mixerKnobs() const {
    return {gs::dbToGain(mKnobs[kKickLevel]), gs::dbToGain(mKnobs[kHatsLevel]),
            gs::dbToGain(mKnobs[kOutput]), mKnobs[kCrunch] / 100};
  }

  int chosenBeat() const { return beatFor(mBeatKey, choice(mKnobs[kBeatStyle])); }

  // ---- The song ----
  void followSong(const gs::Block& block) {
    const bool manual = mKnobs[kTempoSource] >= 0.5;
    const SongFollower::News news =
        mSong.update(block.transport, block.frames, mSampleRate, manual, mKnobs[kManualTempo]);
    mClock.setRate(mSong.bpm() / 60 / mSampleRate);
    if (news.movedAway)
      endSongNotes(news.samplesSinceWrap);
    if (news.foundPlace) {
      moveClock(mSong.beat(), kTinyBeat);
    } else if (mSong.locked()) {
      mClock.correct(mSong.beat());
    } else if (news.lostPlace && mRunning) {
      // Count from the key press instead. If nothing has been heard yet, step one still can be.
      moveClock(mBeatsSinceStart, mClock.playedAnything() ? kTinyBeat : kLatestPress);
    }
  }

  void moveClock(double beat, double lateness) {
    mClock.moveTo(beat);
    mRollStart = kNotRolling;
    if (mRunning)
      mClock.seek(beat - lateness);
  }

  // Also cuts a key you are holding yourself, if you pressed it while the song was playing. A host
  // sends live and recorded notes alike, so there is no telling them apart. Cutting a live beat
  // when the song loops is a small annoyance. A recorded beat that never stops, because the loop
  // skipped its note-off, would be far worse. Keys pressed before the song started are certainly
  // live.
  void endSongNotes(int samplesSinceWrap) {
    const bool wasRunning = mRunning;
    mKeys.letGoOfSong(mNow, samplesSinceWrap);
    keysChanged();
    if (wasRunning && !mRunning) {
      mFadeBeatIn = 0;
      fadeBeat();
    }
    for (DrumVoice& voice : mVoices) {
      const bool isNew = samplesSinceWrap > 0 && voice.age() <= samplesSinceWrap;
      if (voice.on() && voice.fromSong() && !isNew)
        voice.fadeOut(kStopFadeSeconds);
    }
  }

  // ---- Keys ----
  void handle(const gs::NoteEvent& event) {
    if (event.type == gs::NoteEvent::Control) {
      handleControl(event.note, event.value);
      return;
    }
    if (event.type == gs::NoteEvent::Bend || event.note < 0 || event.note > 127)
      return;
    if (event.type == gs::NoteEvent::On && event.value > 0) {
      press(event.note, std::min(1.0, event.value));
    } else if (mKeys.release(event.note)) {
      keysChanged();
    }
  }

  void handleControl(int controller, double value) {
    constexpr int kPedal = 64, kAllSoundOff = 120, kAllNotesOff = 123;
    if (controller == kPedal) {
      mKeys.setPedal(value >= 0.5);
      if (value < 0.5)
        keysChanged();
    } else if (controller == kAllSoundOff || controller == kAllNotesOff) {
      mKeys.releaseAll();
      keysChanged();
      if (controller == kAllSoundOff)
        fadeEverything();
    }
  }

  void press(int key, double velocity) {
    if (key < kFirstBeatKey || key > kLastMoveKey) {
      hitByHand(key % 12, velocity);
      return;
    }
    mKeys.press(key, mSong.playing(), mNow);
    const bool isBeat = key <= kLastBeatKey;
    if (isBeat) {
      mBeatKey = key;
      mVelocity = 0.6 + 0.4 * velocity;
    }
    if (isFill(key))
      mRollStart = kNotRolling;
    if (key == kStop && mRunning)
      fadeBeat();
    if (!mRunning) {
      startBeat();
    } else if (isBeat) {
      switchLate();
    }
  }

  void startBeat() {
    const bool longGap = mNow - mStoppedAt > int(kRestartGapSeconds * mSampleRate);
    if (!mSong.locked() && longGap)
      mClock.moveTo(0);
    mRunning = true;
    mFadeBeatIn = 0;
    mBeatsSinceStart = 0;
    mBeat = chosenBeat();
    mClock.seek(mClock.position() - kLatestPress);
  }

  // A new beat waits for the next beat of the bar. If one has only just gone by, it was meant for
  // that one: add the hits that were missed.
  void switchLate() {
    const double beat = std::floor(mClock.position() + kTinyBeat);
    const double late = (mClock.position() - beat) * 60 / mSong.bpm();
    const long long step = (long long)beat * 4;
    if (late < kSwitchGraceSeconds && mClock.played(step))
      playStep(step, 0);
  }

  void keysChanged() {
    const int beatKey = mKeys.newest(kFirstBeatKey, kLastBeatKey);
    if (beatKey >= 0)
      mBeatKey = beatKey;  // back to one that is still held
    if (!mRunning || mKeys.newest(kFirstBeatKey, kLastMoveKey) >= 0)
      return;
    mRunning = false;
    mCrashDue = false;
    mStoppedAt = mNow;
    // Wait a moment before fading, in case the next note follows straight on from this one.
    mFadeBeatIn = std::max(1, int(0.006 * mSampleRate));
  }

  // Drums played by hand ring on.
  void fadeBeat() {
    for (DrumVoice& voice : mVoices) {
      if (voice.on() && !voice.byHand())
        voice.fadeOut(kStopFadeSeconds);
    }
  }
  void fadeEverything() {
    for (DrumVoice& voice : mVoices) {
      if (voice.on())
        voice.fadeOut(kStopFadeSeconds);
    }
  }

  // ---- Playing the beat ----
  void playDueSteps() {
    if (mFadeBeatIn > 0 && --mFadeBeatIn == 0)
      fadeBeat();
    if (!mRunning)
      return;
    constexpr int kMostPerSample = 8;  // a sudden change of tempo or swing cannot get stuck here
    for (int i = 0; i < kMostPerSample && mClock.due(); ++i) {
      playStep(mClock.step(), mClock.part());
      mClock.next();
    }
  }

  void tick() {
    mClock.tick();
    mBeatsSinceStart += mSong.bpm() / 60 / mSampleRate;
    ++mNow;
  }

  static bool isFill(int move) { return move == kFill || move == kTomFill || move == kSnareRoll; }

  static int stepInBeat(long long step) {
    const int place = int(step % kSteps);
    return place < 0 ? place + kSteps : place;  // a count-in has steps below zero
  }

  // Plays everything due at one part of one step.
  void playStep(long long step, int part) {
    const int place = stepInBeat(step);
    const int move = mKeys.newest(kFirstMoveKey, kLastMoveKey);
    const bool onTheBeat = part == 0 && place % 4 == 0;
    if (part == 0)
      mClock.markPlayed(step);
    if (onTheBeat)
      mBeat = chosenBeat();
    if (move == kStop)
      return;
    if (mCrashDue && onTheBeat && (!isFill(move) || place % 16 == 0))
      landFill();
    if (isFill(move)) {
      if (mRollStart == kNotRolling)
        mRollStart = step;
      mCrashDue = true;
      playFill(move, place % 16, part, step - mRollStart);
      return;
    }
    for (const Row& row : kBeatTable[mBeat].rows) {
      if (!row.steps)
        break;
      if (isPlayed(row.drum, move))
        playRow(row, move, place, part);
    }
    if (move == kHatRoll)
      playHatRoll(place, part);
    if (move == kClapAlong && onTheBeat)
      hitInBeat(kClap, 1);
  }

  static bool isPlayed(int drum, int move) {
    switch (move) {
      case kKickOnly:
        return drum == kKick;
      case kNoKick:
        return drum != kKick;
      case kNoSnare:
        return !isSnare(drum);
      case kHatsOnly:
        return isHat(drum);
      case kHatRoll:
        return drum != kClosedHat;
      default:
        return true;
    }
  }

  void playRow(const Row& row, int move, int place, int part) {
    // Half-time and double-time leave the hats alone, so that the beat still feels as fast.
    if (!isHat(row.drum) && move == kHalfTime) {
      if (place % 2 != 0 || part != 0)
        return;
      place /= 2;
    }
    if (!isHat(row.drum) && move == kDoubleTime) {
      if (part != 0 && part != StepClock::kHalfway)
        return;
      place = (place * 2 + (part != 0)) % kSteps;
      part = 0;
    }
    const Hit hit = hitFor(row.steps[place], mKnobs[kEnergy]);
    if (hit.level <= 0)
      return;
    const bool halfway = part == StepClock::kHalfway;
    if (part == 0) {
      hitInBeat(row.drum, hit.level);
    } else if ((hit.times == 2 && halfway) || (hit.times == 3 && !halfway)) {
      hitInBeat(row.drum, hit.level * 0.7);
    }
  }

  void playHatRoll(int place, int part) {
    if (part == 0)
      hitInBeat(kClosedHat, place % 2 ? 0.6 : 0.85);
    if (part == StepClock::kHalfway)
      hitInBeat(kClosedHat, 0.42);
  }

  void landFill() {
    hitInBeat(kCrash, 0.9);
    hitInBeat(kKick, 1);
    mCrashDue = false;
  }

  void playFill(int move, int place, int part, long long stepsSoFar) {
    if (move == kSnareRoll) {
      playSnareRoll(place, part, std::max(0LL, stepsSoFar));
      return;
    }
    if (part == StepClock::kHalfway && move == kFill && place >= 14)
      hitInBeat(kSnare, 0.7);
    if (part != 0)
      return;
    for (const Row& row : move == kTomFill ? kTomFillRows : kSnareFillRows) {
      const Hit hit = hitFor(row.steps[place], 100);
      if (hit.level > 0)
        hitInBeat(row.drum, hit.level * (0.85 + 0.01 * place));
    }
  }

  // Sixteenths for a bar, then twice as fast, always rising.
  void playSnareRoll(int place, int part, long long stepsSoFar) {
    const double rise = std::min(1.0, stepsSoFar / 32.0);
    const double semitones = 7 * rise;
    const bool onTheBeat = place % 4 == 0;
    if (part == 0) {
      if (onTheBeat)
        hitInBeat(kKick, 0.9);
      hitInBeat(kSnare, 0.62 + 0.3 * rise + (onTheBeat ? 0.08 : 0), semitones);
    } else if (part == StepClock::kHalfway && stepsSoFar >= 16) {
      hitInBeat(kSnare, 0.5 + 0.3 * rise, semitones);
    }
  }

  // ---- Hitting drums ----
  void hitInBeat(int drum, double level, double semitones = 0) {
    Strike strike;
    strike.drum = drum;
    strike.level = level * mVelocity;
    strike.semitones = semitones;
    hit(strike);
  }

  void hitByHand(int drum, double velocity) {
    Strike strike;
    strike.drum = drum;
    strike.level = velocity;
    strike.byHand = true;
    strike.fromSong = mSong.playing();
    hit(strike);
  }

  void hit(Strike strike) {
    // Never faster than 40 a second, whoever is asking: faster is a loud buzz, not a drum.
    if (mNow - mLastHitAt[strike.drum] < int(0.024 * mSampleRate))
      return;
    mLastHitAt[strike.drum] = mNow;
    strike.kit = choice(mKnobs[kKit]);
    strike.semitones += mKnobs[kPitch];
    strike.punch = mKnobs[kPunch] / 100;
    strike.number = std::uint32_t(++mHits);
    // A real pair of hats cannot ring open once it is shut.
    if (strike.drum == kClosedHat)
      fadeDrum(kOpenHat, 0.008);
    fadeDrum(strike.drum, 0.003);
    freestVoice(strike.drum).start(strike, mSampleRate);
  }

  void fadeDrum(int drum, double seconds) {
    for (int i = 0; i < kVoicesPerDrum; ++i) {
      DrumVoice& voice = mVoices[drum * kVoicesPerDrum + i];
      if (voice.on())
        voice.fadeOut(seconds);
    }
  }

  // A silent one, or else the one that has faded the most.
  DrumVoice& freestVoice(int drum) {
    DrumVoice& first = mVoices[drum * kVoicesPerDrum];
    DrumVoice& second = mVoices[drum * kVoicesPerDrum + 1];
    if (!second.on())
      return second;
    if (!first.on())
      return first;
    return second.fadeLeft() < first.fadeLeft() ? second : first;
  }

  double mSampleRate = 44100;
  const double* mKnobs = nullptr;  // only while processing a block
  HeldKeys mKeys;
  SongFollower mSong;
  StepClock mClock;
  Mixer mMixer;
  DrumVoice mVoices[kNumDrums * kVoicesPerDrum];
  long long mLastHitAt[kNumDrums] = {};
  long long mNow = 0;  // samples since the start
  long long mHits = 0;

  bool mRunning = false;
  long long mStoppedAt = 0;
  int mFadeBeatIn = 0;           // samples, or 0 for no fade on its way
  int mBeatKey = kFirstBeatKey;  // the beat asked for
  int mBeat = 0;                 // the beat playing now, as a place in kBeatTable
  double mVelocity = 1;
  double mBeatsSinceStart = 0;
  long long mRollStart = kNotRolling;  // the step a fill began on
  bool mCrashDue = false;              // the crash that answers a fill, on the first beat after it
};

}  // namespace beatkeys

using PluginDSP = beatkeys::BeatKeysDSP;
