#pragma once
#include "gs.h"
#include "Chords.h"
#include "Voice.h"

class EasyChordsDSP {
public:
  enum {
    kKey,
    kScale,
    kSound,
    kSize,
    kVoicing,
    kStrum,
    kBass,
    kBright,
    kAttack,
    kRelease,
    kWidth,
    kOutput,
    kNumParams
  };
  enum {
    kSupersaw = easychords::kSupersaw,
    kPad = easychords::kPad,
    kPluck = easychords::kPluck,
    kGlass = easychords::kGlass
  };
  enum { kClose = easychords::kClose, kWide = easychords::kWide, kSmooth = easychords::kSmooth };

  static constexpr const char* kKeys[] = {"C",  "C#", "D",  "D#", "E",  "F",
                                          "F#", "G",  "G#", "A",  "A#", "B"};
  static constexpr const char* kScales[] = {"Major", "Minor"};
  static constexpr const char* kSounds[] = {"Supersaw", "Soft pad", "Pluck", "Glass keys"};
  static constexpr const char* kSizes[] = {"3 notes", "4 notes", "5 notes"};
  static constexpr const char* kVoicings[] = {"Close", "Wide", "Smooth"};

  static constexpr gs::Param kParams[kNumParams] = {
      gs::Param::choice("Key", 0, kKeys, "The key of your song. Every note you hear stays in it.")
          .keep(),
      gs::Param::choice("Scale", 0, kScales,
                        "Major sounds bright and happy. Minor sounds darker and sadder.")
          .keep(),
      gs::Param::choice(
          "Sound", 0, kSounds,
          "The sound that plays your chords. It changes from the next key you press."),
      gs::Param::choice("Chord size", 0, kSizes,
                        "How many notes are in each chord. More notes sound richer, and black keys "
                        "always add one."),
      gs::Param::choice("Voicing", 2, kVoicings,
                        "Close stacks the notes tightly, Wide spreads them out, and Smooth moves "
                        "as little as possible between chords."),
      gs::Param::knob(
          "Strum", 0, 0, 80, "ms",
          "The gap between one note of the chord and the next, like strumming a guitar.", 1.5),
      gs::Param::toggle("Bass note", true, "Adds a low note under each chord."),
      gs::Param::knob("Brightness", 60, 0, 100, "%",
                      "Low is dark and mellow, high is bright and buzzy."),
      gs::Param::knob("Attack", 5, 1, 1000, "ms", "How long the chord takes to fade in.", 3.0),
      gs::Param::knob("Release", 250, 20, 3000, "ms",
                      "How long the chord takes to fade out after you let go.", 2.5),
      gs::Param::knob("Width", 60, 0, 100, "%",
                      "How far the sound spreads between left and right."),
      gs::Param::knob("Output", -9, -24, 0, "dB", "The overall volume."),
  };

  // C major and A minor share the same seven notes, so trying presets never clashes with
  // a song in either.
  // clang-format off
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                        key  sc  snd  size  voic  strum  bass  bri  att   rel  wid  out
    {"Sugar Rush Supers",    {  0,  0,   0,    1,    2,     0,    1,  72,   3,  260,  85,  -9}},
    {"Bedroom Pad",          {  0,  0,   1,    2,    2,     0,    1,  48, 260, 1500,  80,  -9}},
    {"Glass Pop",            {  0,  0,   3,    1,    2,     0,    1,  68,   2,  700,  70,  -9}},
    {"Sad Robot Keys",       {  9,  1,   3,    2,    1,    12,    1,  32,   4,  900,  45,  -9}},
    {"Festival Stabs",       {  9,  1,   0,    0,    0,     0,    1,  84,   1,  110,  70,  -9}},
    {"Slow Strum",           {  0,  0,   2,    1,    1,    65,    1,  58,   2, 1200,  65,  -9}},
    {"Mono Trance Saws",     {  9,  1,   0,    0,    0,     0,    1,  75,   3,  200,   0,  -9}},
    {"Rising Trance Chords", {  9,  1,   0,    1,    2,     0,    1,  20,   5,  250,  70,  -9}},
    {"Tiny Pluck",           {  0,  0,   2,    0,    0,     0,    0,  50,   1,  180,  55,  -9}},
  };
  // clang-format on
  static constexpr bool kInstrument = true;
  static constexpr int kVoices = 32;

  using Chord = easychords::Chord;
  static constexpr auto chordFor = easychords::chordFor;

  void reset(double sr, int) {
    mSettings = easychords::VoiceSettings{};
    mSettings.sampleRate = sr;
    mPrimed = false;
    mWidth.setTime(0.02, sr);
    mOutput.setTime(0.02, sr);
    mBrightness.setTime(0.02 / kFilterInterval, sr);
    mFilterTick = 0;
    mBend = 0;
    mBendTarget = 0;

    for (auto& slot : mSlots)
      slot = Slot{};
    mRandom = easychords::Random{};
    mPressCount = 0;
    mStealStep = 1 / (0.006 * sr);
    mRetriggerStep = 1 / (0.012 * sr);

    mLastChord = Chord{};
    mHasLastChord = false;
    mPedalDown = false;
    mWasPlaying = false;
    mExpectedBeat = 0;

    mLoadGain = 1;
    mPeakGain = 1;
    mLoadGainFall = gs::onePoleCoef(0.004, sr);
    mLoadGainRise = gs::onePoleCoef(0.08, sr);
    mPeakGainRise = gs::onePoleCoef(0.12, sr);

    mPlayhead = -1;
    mPlayheadSeconds = 0;
    mPlayheadPress = 0;
  }

  void process(const gs::Block& b) {
    readKnobs(b.params);
    followSong(b);

    int nextEvent = 0;
    int from = 0;
    while (from < b.frames) {
      while (nextEvent < b.nEvents && b.events[nextEvent].offset <= from) {
        handleEvent(b.events[nextEvent++], b.params);
      }
      if (mFilterTick == 0)
        updateFilters(b.params[kBright] / 100);

      // Run until the filters are due, the next event or the end of the block.
      int frames = std::min(kFilterInterval - mFilterTick, b.frames - from);
      if (nextEvent < b.nEvents)
        frames = std::min(frames, b.events[nextEvent].offset - from);
      easychords::Mix mix;
      for (auto& slot : mSlots)
        renderSlot(slot, mix, frames);
      writeOutput(b, from, frames, mix);

      from += frames;
      mFilterTick = (mFilterTick + frames) % kFilterInterval;
    }
    while (nextEvent < b.nEvents)
      handleEvent(b.events[nextEvent++], b.params);
    movePlayhead(b.frames);
  }

  // The loudness of one chord over time: strum, attack, a held key, then release.
  static double picture(const double* p, double x) {
    const double time = kPictureSeconds * x * x;
    const double attack = p[kAttack] * 0.001;
    const double release = p[kRelease] * 0.001 / kReleaseTimeConstants;
    const double decay = easychords::decaySeconds(choice(p, kSound), false);
    const int notes = 3 + choice(p, kSize) + (p[kBass] >= 0.5 ? 1 : 0);

    double sum = 0;
    for (int i = 0; i < notes; ++i) {
      const double heldFor = std::min(time, kPictureKeyUp) - i * p[kStrum] * 0.001;
      if (heldFor <= 0)
        continue;
      const double rise = 1 - std::exp(-kAttackTimeConstants * heldFor / attack);
      double level = std::min(1.0, easychords::kAttackAim * rise);
      if (heldFor > attack)
        level *= std::exp(-(heldFor - attack) / decay);
      if (time > kPictureKeyUp)
        level *= std::exp(-(time - kPictureKeyUp) / release);
      sum += level;
    }
    return 0.92 * sum / notes;
  }

  double playhead() const { return mPlayhead; }

  // The website lights up these notes.
  const Chord& lastChord() const { return mLastChord; }

  // For tests: notes sounding with a key or the pedal holding them, and voices in use.
  int heldVoices() const {
    int count = 0;
    for (const auto& slot : mSlots)
      count += slot.voice.isHeld() || slot.hasNext;
    return count;
  }

  int busyVoices() const {
    int count = 0;
    for (const auto& slot : mSlots)
      count += slot.voice.isOn();
    return count;
  }

private:
  static constexpr int kFilterInterval = easychords::kFilterInterval;
  static constexpr double kFullLoad = 1.3;  // power of all voices above which they are turned down
  static constexpr double kCeiling = 0.9;   // no peak passes this
  static constexpr double kPictureSeconds = 4.0;
  static constexpr double kPictureKeyUp = 1.5;  // when the key is let go in the picture, in seconds

  // The attack reaches full level in the time shown on the knob: 1.609 is the natural log of
  // kAttackAim / (kAttackAim - 1).
  static constexpr double kAttackTimeConstants = 1.609;
  // The release is 43 dB down in the time shown on the knob.
  static constexpr double kReleaseTimeConstants = 5.0;

  // A voice, and the note that takes it over once its current one has faded out.
  struct Slot {
    easychords::Voice voice;
    bool hasNext = false;
    easychords::Note next;
  };

  static int choice(const double* p, int param) { return int(p[param] + 0.5); }

  void readKnobs(const double* p) {
    if (!mPrimed) {
      mWidth.snap(p[kWidth] / 100);
      mOutput.snap(gs::dbToGain(p[kOutput]));
      mBrightness.snap(p[kBright] / 100);
      mSettings.brightness = mBrightness.y;
      mPrimed = true;
    }
    const double sr = mSettings.sampleRate;
    const double attackSeconds = std::max(1.0, p[kAttack]) * 0.001;
    const double releaseSeconds = std::max(20.0, p[kRelease]) * 0.001;
    mSettings.attackCoef = gs::onePoleCoef(attackSeconds / kAttackTimeConstants, sr);
    mSettings.releaseFactor = 1 - gs::onePoleCoef(releaseSeconds / kReleaseTimeConstants, sr);
    mOutputTarget = gs::dbToGain(p[kOutput]);
    mWidthTarget = p[kWidth] / 100;
  }

  // ---- Keys and song position ----

  void followSong(const gs::Block& b) {
    const gs::Transport& song = b.transport;
    // A position that isn't a number says nothing, so assume the song just carried on.
    const double beat = std::isfinite(song.beat) ? song.beat : mExpectedBeat;
    const double step = beat - mExpectedBeat;
    const bool started = song.playing && !mWasPlaying;
    const bool stopped = !song.playing && mWasPlaying;
    const bool jumped = song.playing && mWasPlaying && (step < -0.05 || step > 0.25);
    if (stopped || jumped)
      endSongNotes();
    if (started || jumped)
      mHasLastChord = false;  // a section sounds the same each time
    mWasPlaying = song.playing;
    mExpectedBeat = beat + b.frames * song.usableBpm() / 60 / mSettings.sampleRate;
  }

  // The song has moved away from its note-offs, so end everything it was holding.
  void endSongNotes() {
    for (auto& slot : mSlots) {
      if (slot.next.fromSong)
        slot.hasNext = false;
      if (slot.voice.note().fromSong || slot.voice.isOnPedal())
        slot.voice.release();
    }
    mPedalDown = false;
    mBendTarget = 0;
  }

  void handleEvent(const gs::NoteEvent& event, const double* p) {
    switch (event.type) {
      case gs::NoteEvent::On:
        if (event.value > 0) {
          pressKey(event.note, event.value, p);
        } else {
          releaseKey(event.note);
        }
        break;
      case gs::NoteEvent::Off:
        releaseKey(event.note);
        break;
      case gs::NoteEvent::Bend:
        mBendTarget = std::clamp(event.value, -1.0, 1.0);
        break;
      case gs::NoteEvent::Control:
        handleControl(event.note, event.value);
        break;
    }
  }

  void handleControl(int number, double value) {
    constexpr int kAllSoundOff = 120;
    if (number == gs::kSustainPedal) {
      mPedalDown = value >= 0.5;
      if (!mPedalDown)
        releasePedalNotes();
    } else if (number == gs::kAllNotesOff || number == kAllSoundOff) {
      mPedalDown = false;
      for (auto& slot : mSlots) {
        slot.hasNext = false;
        slot.voice.release();
        if (number == kAllSoundOff)
          slot.voice.cut(mRetriggerStep);
      }
    }
  }

  void releasePedalNotes() {
    for (auto& slot : mSlots) {
      if (slot.voice.isOnPedal())
        slot.voice.release();
    }
  }

  void releaseKey(int key) {
    for (auto& slot : mSlots) {
      if (slot.next.key == key)
        slot.hasNext = false;
      easychords::Voice& voice = slot.voice;
      if (!voice.isHeld() || voice.isOnPedal() || voice.note().key != key)
        continue;
      if (mPedalDown && !voice.isWaiting()) {
        voice.holdWithPedal();
      } else {
        voice.release();
      }
    }
  }

  void pressKey(int key, double velocity, const double* p) {
    const Chord chord =
        chordFor(key, choice(p, kKey), choice(p, kScale), choice(p, kSize), choice(p, kVoicing),
                 p[kBass] >= 0.5, mHasLastChord ? &mLastChord : nullptr);
    mLastChord = chord;
    mHasLastChord = true;
    endKey(key);

    static constexpr double kSoundTrim[] = {0.75, 0.90, 1.26, 0.77};  // makes them equally loud
    ++mPressCount;
    easychords::Note note;
    note.fromSong = mWasPlaying;
    note.key = key;
    note.sound = std::clamp(choice(p, kSound), 0, easychords::kNumSounds - 1);
    note.press = mPressCount;
    note.touch = kSoundTrim[note.sound] * (0.35 + 0.65 * std::min(1.0, velocity));
    const double upperLevel = 1 / std::sqrt(double(chord.n - chord.upper()));
    for (int i = 0; i < chord.n; ++i) {
      note.isBass = i < chord.upper();
      note.level = note.isBass ? 0.5 : upperLevel;
      note.delay = int(i * p[kStrum] * 0.001 * mSettings.sampleRate);
      note.hz = 440 * std::pow(2.0, (chord.note[i] - 69) / 12.0);
      startNote(note);
    }
  }

  // The same key again: the old chord hands over to the new one, so they never pile up.
  void endKey(int key) {
    for (auto& slot : mSlots) {
      if (slot.next.key == key)
        slot.hasNext = false;
      if (slot.voice.note().key == key)
        slot.voice.cut(mRetriggerStep);
    }
  }

  void startNote(const easychords::Note& note) {
    for (auto& slot : mSlots) {
      if (!slot.voice.isOn()) {
        slot.voice.start(note, mSettings, mRandom);
        return;
      }
    }
    Slot* slot = pickToSteal();
    if (!slot)
      return;
    slot->next = note;
    slot->hasNext = true;
    slot->voice.cut(mStealStep);
    if (!slot->voice.isOn())
      startNext(*slot);
  }

  // Quietest note already let go, else the oldest one held. Never part of the chord being built.
  Slot* pickToSteal() {
    Slot* best = nullptr;
    double bestCost = 0;
    for (auto& slot : mSlots) {
      const bool isNew = slot.voice.note().press == mPressCount;
      const bool nextIsNew = slot.hasNext && slot.next.press == mPressCount;
      if (isNew || nextIsNew)
        continue;
      const double cost = costOfStealing(slot);
      if (!best || cost < bestCost) {
        best = &slot;
        bestCost = cost;
      }
    }
    return best;
  }

  static double costOfStealing(const Slot& slot) {
    if (slot.hasNext)
      return 1e12 + slot.next.press;  // the last resort
    if (slot.voice.isHeld())
      return 10 + double(slot.voice.note().press);  // loudness is below 10
    return slot.voice.loudness();
  }

  void startNext(Slot& slot) {
    slot.voice.stop();
    if (slot.hasNext)
      slot.voice.start(slot.next, mSettings, mRandom);
    slot.hasNext = false;
  }

  // ---- Sound ----

  // Moves brightness and the pitch wheel on, once every kFilterInterval samples.
  void updateFilters(double brightnessTarget) {
    mSettings.brightness = mBrightness.next(brightnessTarget);
    mBend += 0.05 * (mBendTarget - mBend);
    mSettings.bendRatio = std::pow(2.0, 2 * mBend / 12);  // two semitones each way
    for (auto& slot : mSlots) {
      if (slot.voice.isOn())
        slot.voice.updateFilters(mSettings);
    }
  }

  void renderSlot(Slot& slot, easychords::Mix& mix, int frames) {
    int from = 0;
    while (from < frames && slot.voice.isOn()) {
      from = slot.voice.render(mix, from, frames, mSettings);
      if (from < frames)
        startNext(slot);
    }
  }

  void writeOutput(const gs::Block& b, int from, int frames, const easychords::Mix& mix) {
    for (int i = 0; i < frames; ++i) {
      const double gain = nextLoadGain(mix.load[i]) * mOutput.next(mOutputTarget);
      const double width = mWidth.next(mWidthTarget);
      const double middle = 0.5 * (mix.left[i] + mix.right[i]) * gain;
      const double side = 0.5 * (mix.left[i] - mix.right[i]) * gain * width;
      const double peakGain = nextPeakGain(std::abs(middle) + std::abs(side));
      if (b.channels > 1) {
        b.out[0][from + i] = (middle + side) * peakGain;
        b.out[1][from + i] = (middle - side) * peakGain;
      } else {
        b.out[0][from + i] = middle * peakGain;
      }
    }
  }

  // Holds the total steady however many notes ring.
  double nextLoadGain(double load) {
    const double wanted = load > kFullLoad ? std::sqrt(kFullLoad / load) : 1.0;
    mLoadGain += (wanted < mLoadGain ? mLoadGainFall : mLoadGainRise) * (wanted - mLoadGain);
    return mLoadGain;
  }

  // Then catches any peak that is left.
  double nextPeakGain(double peak) {
    mPeakGain += mPeakGainRise * (1 - mPeakGain);
    if (peak * mPeakGain > kCeiling)
      mPeakGain = kCeiling / peak;
    return mPeakGain;
  }

  // Follows the newest chord along the display.
  void movePlayhead(int frames) {
    const easychords::Voice* newest = nullptr;
    for (const auto& slot : mSlots) {
      if (!slot.voice.isOn())
        continue;
      if (!newest || slot.voice.note().press > newest->note().press)
        newest = &slot.voice;
    }
    if (!newest) {
      mPlayhead = -1;
      mPlayheadPress = 0;
      return;
    }

    if (newest->note().press != mPlayheadPress) {
      mPlayheadPress = newest->note().press;
      mPlayheadSeconds = 0;
    }
    const double step = frames / mSettings.sampleRate;
    if (newest->isHeld()) {
      mPlayheadSeconds = std::min(kPictureKeyUp, mPlayheadSeconds + step);
    } else {
      mPlayheadSeconds = std::max(kPictureKeyUp, mPlayheadSeconds) + step;
    }
    const bool pastTheEnd = mPlayheadSeconds > kPictureSeconds;
    mPlayhead = pastTheEnd ? -1 : std::sqrt(mPlayheadSeconds / kPictureSeconds);
  }

  // Knobs.
  easychords::VoiceSettings mSettings;
  bool mPrimed = false;  // false until the first block has set the smoothers
  gs::Smoother mWidth, mOutput, mBrightness;
  double mWidthTarget = 0;
  double mOutputTarget = 0;
  int mFilterTick = 0;  // samples since the filters were last updated
  double mBend = 0;     // pitch wheel, -1 to 1
  double mBendTarget = 0;

  // Voices.
  Slot mSlots[kVoices];
  easychords::Random mRandom;
  long mPressCount = 0;
  double mStealStep = 1;      // fade per sample when a voice is needed for another note
  double mRetriggerStep = 1;  // and when its key is pressed again

  // Keys and song position.
  Chord mLastChord;
  bool mHasLastChord = false;  // false makes Smooth start afresh
  bool mPedalDown = false;
  bool mWasPlaying = false;
  double mExpectedBeat = 0;  // where the next block starts, unless the song jumps

  // Loudness.
  double mLoadGain = 1;
  double mPeakGain = 1;
  double mLoadGainFall = 1;
  double mLoadGainRise = 1;
  double mPeakGainRise = 1;

  // Display.
  double mPlayhead = -1;
  double mPlayheadSeconds = 0;
  long mPlayheadPress = 0;
};
using PluginDSP = EasyChordsDSP;
