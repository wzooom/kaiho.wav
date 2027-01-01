#pragma once
#include "keys.h"

// A sampler keyboard. sounds.h makes the sounds, library.h stores them, reader.h changes their
// pitch without changing their length, voice.h plays one note, and this file runs the keyboard.
class SampleKeysDSP {
public:
  enum {
    kSound,
    kLength,
    kPlay,
    kStart,
    kEnd,
    kOctave,
    kAttack,
    kRelease,
    kTone,
    kCrush,
    kGlide,
    kOutput,
    kNumParams
  };
  enum { kSameLength, kClassic };
  enum { kWholeSound, kWhileHeld, kLoop };

  static constexpr const char* kLengths[] = {"Same length", "Classic"};
  static constexpr const char* kPlays[] = {"Whole sound", "While held", "Loop"};
  static constexpr const char* kOctaves[] = {"-2", "-1", "0", "+1", "+2"};

  static constexpr gs::Param kParams[kNumParams] = {
      gs::Param::choice("Sound", samplekeys::kSupersawChord, samplekeys::kSoundNames,
                        "The sound you play. All eight are our own."),
      gs::Param::choice(
          "Length", kSameLength, kLengths,
          "Same length: every key lasts equally long. Classic: high keys run fast and "
          "low keys run slow, like an old sampler."),
      gs::Param::choice("Play", kWhileHeld, kPlays,
                        "Whole sound plays to the end after a tap. While held stops when you let "
                        "go. Loop repeats until you let go, for up to half a minute."),
      gs::Param::knob("Start", 0, 0, 100, "%", "Where in the sound each note begins."),
      gs::Param::knob("End", 100, 0, 100, "%", "Where in the sound each note ends or loops back."),
      gs::Param::choice("Octave", 2, kOctaves, "Moves the whole keyboard up or down."),
      gs::Param::knob("Attack", 2, 0, 500, "ms", "How long each note takes to fade in.", 2.5),
      gs::Param::knob("Release", 250, 5, 3000, "ms",
                      "How long a note takes to fade out after you let go.", 2.5),
      gs::Param::knob("Tone", 20000, 200, 20000, "Hz", "Turn it down to take off the brightness.",
                      3.0),
      gs::Param::knob("Crush", 0, 0, 100, "%",
                      "Makes the sound gritty and digital, like an old game."),
      gs::Param::knob("Glide", 0, 0, 300, "ms",
                      "Overlap two keys and the pitch slides between them. Above zero, only one "
                      "note plays at a time.",
                      1.7),
      gs::Param::knob("Output", -9, -24, 0, "dB", "The overall volume."),
  };

  static constexpr gs::Preset<kNumParams> kPresets[] = {
      // sound, length, play, start, end, octave, attack, release, tone, crush, glide, output
      {"Supersaw Stack",
       {samplekeys::kSupersawChord, kSameLength, kWhileHeld, 0, 100, 2, 2, 250, 20000, 0, 0, -9}},
      {"Glass Bells",
       {samplekeys::kGlass, kSameLength, kWholeSound, 0, 100, 2, 0, 1200, 20000, 0, 0, -9}},
      {"Sliding 808", {samplekeys::k808, kClassic, kWhileHeld, 0, 100, 2, 0, 120, 6000, 0, 90, -9}},
      {"Crushed Lead",
       {samplekeys::kSquare, kSameLength, kWhileHeld, 0, 100, 2, 2, 120, 20000, 35, 40, -9}},
      {"Tiny Plucks",
       {samplekeys::kPluck, kSameLength, kWholeSound, 0, 100, 3, 0, 300, 20000, 0, 0, -9}},
      {"Endless Saw",
       {samplekeys::kSupersawNote, kSameLength, kLoop, 8, 85, 2, 8, 350, 14000, 0, 0, -9}},
      {"Riser On Any Key",
       {samplekeys::kRiser, kSameLength, kWhileHeld, 0, 100, 2, 10, 200, 20000, 0, 0, -9}},
      {"Kick Tune",
       {samplekeys::kKick, kSameLength, kWholeSound, 0, 100, 2, 0, 100, 20000, 12, 0, -9}},
  };
  static constexpr bool kInstrument = true;

  void reset(double sampleRate, int) {
    *this = SampleKeysDSP{};
    mLibrary = &samplekeys::Library::shared();
    mSampleRate = sampleRate;
    mLimiterRecovery = stepFor(0.12);
    mOutput.setTime(0.02, sampleRate);
    mCrushMix.setTime(0.02, sampleRate);
    for (auto* s : {&mCrush, &mToneOctaves, &mBend, &mOctave})
      s->setTime(0.015 / kControlEvery, sampleRate);
  }

  void process(const gs::Block& block) {
    readKnobs(block.params);
    followSong(block.transport, block.frames);

    int next = 0;
    for (int i = 0; i < block.frames; ++i) {
      while (next < block.nEvents && block.events[next].offset <= i)
        handle(block.events[next++]);
      if (mControlCount == 0)
        control(block.params);
      mControlCount = (mControlCount + 1) % kControlEvery;
      writeFrame(block, i);
    }
    while (next < block.nEvents)
      handle(block.events[next++]);
  }

  // The outline of the sound, with the parts outside Start and End left flat.
  static double picture(const double* params, double x) {
    const auto& sound = samplekeys::Library::shared().sound(choice(params[kSound], kNumSounds));
    const samplekeys::Region region = regionOf(sound, params);
    const double position = x * sound.frames();
    const bool played = position >= region.start && position <= region.end;
    return played ? 0.06 + 0.86 * sound.outline(position) : 0.06;
  }

  // The dot on the display is the place being read by the newest note.
  double playhead() const {
    const samplekeys::Voice* voice = newestVoice();
    return voice ? gs::clamp01(voice->place()) : -1;
  }

  // For tests.
  int soundingNotes() const {
    int count = 0;
    for (auto& voice : mVoices)
      count += voice.active();
    return count;
  }
  int joins() const {
    const samplekeys::Voice* voice = newestVoice();
    return voice ? voice->joins() : 0;
  }

private:
  using Voice = samplekeys::Voice;
  using Stereo = samplekeys::Stereo;

  static constexpr int kNumSounds = samplekeys::kNumSounds;
  static constexpr int kMostNotes = 12;
  static constexpr int kNumVoices = 64;     // leaves room for a fast run of notes being cut off
  static constexpr int kControlEvery = 16;  // samples between updates of slow-moving things
  static constexpr double kShortestRegion = 0.04;
  static constexpr double kSongStopSeconds = 0.25;
  static constexpr double kCeiling = 0.9;

  static int choice(double value, int count) { return std::clamp(int(value + 0.5), 0, count - 1); }
  double stepFor(double seconds) const {
    return 1 - std::exp(-1 / std::max(1.0, seconds * mSampleRate));
  }

  // ---- Knobs ----
  static samplekeys::Region regionOf(const samplekeys::StoredSound& sound, const double* params) {
    const double frames = sound.frames();
    const double shortest = kShortestRegion * samplekeys::kStoredRate;
    const double low = std::min(params[kStart], params[kEnd]) / 100 * frames;
    const double high = std::max(params[kStart], params[kEnd]) / 100 * frames;
    samplekeys::Region region;
    region.start = std::min(low, frames - shortest);
    region.end = std::max(high, region.start + shortest);
    region.loop = choice(params[kPlay], 3) == kLoop;
    region.sameLength = choice(params[kLength], 2) == kSameLength;
    return region;
  }

  void readKnobs(const double* params) {
    for (int i = 0; i < kNumSounds; ++i)
      mRegion[i] = regionOf(mLibrary->sound(i), params);
    mSoundChoice = choice(params[kSound], kNumSounds);
    mPlay = choice(params[kPlay], 3);
    mAttackSeconds = params[kAttack] * 0.001;
    mReleaseSeconds = params[kRelease] * 0.001;
    mOutputTarget = gs::dbToGain(params[kOutput]);
    mCrushMixTarget = gs::smoothstep(params[kCrush] / 12);
    mGliding = params[kGlide] > 0.5;
    mGlideStep = stepFor(std::max(0.002, params[kGlide] * 0.001 / 4) / kControlEvery);
    letGoOfUnheldNotes();
    if (mPrimed)
      return;

    mPrimed = true;  // start at the knobs, not on the way to them
    mOutput.snap(mOutputTarget);
    mCrushMix.snap(mCrushMixTarget);
    mCrush.snap(params[kCrush] / 100);
    mToneOctaves.snap(std::log2(params[kTone]));
    mOctave.snap(octaveShift(params));
  }
  static double octaveShift(const double* params) { return 12 * (choice(params[kOctave], 5) - 2); }

  // ---- The song ----
  // Keys you play yourself during playback are dropped too. The host sends them exactly as it
  // sends recorded notes, so the two cannot be told apart, and a cut note is better than a stuck
  // one. Only keys pressed while the song was stopped are certain to be yours.
  void followSong(const gs::Transport& song, int frames) {
    const auto news = mSong.follow(song, frames, mSampleRate);
    if (news.dropNotes) {
      mKeys.dropSongKeys(news.keepNew);
      for (auto& voice : mVoices) {
        const bool stays = !voice.fromSong() || (news.keepNew && voice.isNew);
        if (voice.active() && !stays)
          voice.release(std::min(mReleaseSeconds, kSongStopSeconds));
      }
      letGoOfUnheldNotes();
      mBendTarget = 0;
    }
    mKeys.startBuffer();
    for (auto& voice : mVoices)
      voice.isNew = false;
  }

  // ---- Keys ----
  void handle(const gs::NoteEvent& event) {
    switch (event.type) {
      case gs::NoteEvent::On:
        if (event.value > 0)
          press({event.note, event.value, mSong.playing()});
        else
          letGo(event.note);
        break;
      case gs::NoteEvent::Off:
        letGo(event.note);
        break;
      case gs::NoteEvent::Bend:
        mBendTarget = 2 * std::clamp(event.value, -1.0, 1.0);
        break;
      case gs::NoteEvent::Control:
        handleControl(event.note, event.value);
        break;
    }
  }

  void handleControl(int controller, double value) {
    constexpr int kPedal = 64, kAllSoundOff = 120, kAllNotesOff = 123;
    if (controller == kPedal) {
      mKeys.setPedal(value >= 0.5);
      letGoOfUnheldNotes();
    } else if (controller == kAllSoundOff || controller == kAllNotesOff) {
      letGoOfEverything();
    }
  }

  void press(const Voice::Note& note) {
    const bool overlapping = mKeys.any();
    mKeys.press(note);
    if (mGliding) {
      playOneAtATime(note, overlapping);
      return;
    }
    for (auto& voice : mVoices) {
      if (voice.active() && voice.key() == note.key)
        voice.choke();
    }
    startVoice(note);
    chokeOldest();
  }

  void playOneAtATime(const Voice::Note& note, bool overlapping) {
    Voice* last = newestVoice();
    const bool slide = overlapping && last && last->canSlide() && last->sound() == mSoundChoice;
    for (auto& voice : mVoices) {
      if (voice.active() && !(slide && &voice == last))
        voice.choke();
    }
    if (slide) {
      last->slideTo(note);
      last->isNew = true;
      return;
    }
    const bool overlapsEnding = overlapping && last && last->sound() == mSoundChoice;
    const double from = last ? last->semitones() : 0;
    Voice& voice = startVoice(note);
    if (overlapsEnding)
      voice.slideFrom(from);
  }

  void letGo(int key) {
    mKeys.letGo(key);
    letGoOfUnheldNotes();
  }

  // Whole sound carries on without its key. Changing that setting must not turn such a note into
  // one that loops for ever, so this is also called when the knobs are read.
  void letGoOfUnheldNotes() {
    if (mPlay == kWholeSound)
      return;
    for (auto& voice : mVoices) {
      if (!voice.held() || mKeys.isHeld(voice.key()))
        continue;
      if (mGliding && mKeys.any() && voice.canSlide())
        voice.slideTo(mKeys.newest());
      else
        voice.release(mReleaseSeconds);
    }
  }

  void letGoOfEverything() {
    mKeys.clear();
    for (auto& voice : mVoices) {
      if (voice.active())
        voice.release(std::min(mReleaseSeconds, kSongStopSeconds));
    }
  }

  // ---- Voices ----
  const Voice* newestVoice() const {
    const Voice* newest = nullptr;
    for (auto& voice : mVoices) {
      if (voice.active() && (!newest || voice.order > newest->order))
        newest = &voice;
    }
    return newest;
  }
  Voice* newestVoice() {
    return const_cast<Voice*>(static_cast<const SampleKeysDSP*>(this)->newestVoice());
  }

  // A free voice if there is one, or else whichever is closest to silent.
  Voice& spareVoice() {
    Voice* quietest = &mVoices[0];
    for (auto& voice : mVoices) {
      if (!voice.active())
        return voice;
      if (voice.level() < quietest->level())
        quietest = &voice;
    }
    return *quietest;
  }

  Voice& startVoice(const Voice::Note& note) {
    Voice& voice = spareVoice();
    voice.start(*mLibrary, mSoundChoice, note, mRegion[mSoundChoice], mAttackSeconds, mSampleRate);
    voice.isNew = true;
    voice.order = ++mNotesPlayed;
    mControlCount = 0;  // so that its pitch is set before it sounds
    return voice;
  }

  void chokeOldest() {
    int count = 0;
    Voice* oldest = nullptr;
    for (auto& voice : mVoices) {
      if (!voice.active() || voice.choked())
        continue;
      ++count;
      if (!oldest || voice.order < oldest->order)
        oldest = &voice;
    }
    if (count > kMostNotes)
      oldest->choke();
  }

  // ---- Everything that moves slowly, every 16 samples ----
  void control(const double* params) {
    mCrush.next(params[kCrush] / 100);
    const double crushedRate = 22000 * std::exp2(-1.9 * mCrush.y);
    mCrushSetting.samplesPerSample = std::min(1.0, crushedRate / mSampleRate);
    mCrushSetting.levels = std::exp2(8 - 4.5 * mCrush.y);

    mToneOctaves.next(std::log2(params[kTone]));
    for (auto& filter : mTone)
      filter.set(std::exp2(mToneOctaves.y), 0.7, mSampleRate);

    const double extra = mBend.next(mBendTarget) + mOctave.next(octaveShift(params));
    for (auto& voice : mVoices) {
      if (voice.active())
        voice.control(mGlideStep, extra);
    }
  }

  // ---- Every sample ----
  void writeFrame(const gs::Block& block, int i) {
    mCrushSetting.mix = mCrushMix.next(mCrushMixTarget);
    Stereo out = playVoices();
    const double output = mOutput.next(mOutputTarget);
    out.left = output * mTone[0].tick(out.left).low;
    out.right = output * mTone[1].tick(out.right).low;

    const double peak = std::max(std::abs(out.left), std::abs(out.right));
    mLimiter += mLimiterRecovery * (1 - mLimiter);
    if (peak * mLimiter > kCeiling)
      mLimiter = kCeiling / peak;
    if (block.channels > 1) {
      block.out[0][i] = out.left * mLimiter;
      block.out[1][i] = out.right * mLimiter;
    } else {
      block.out[0][i] = 0.5 * (out.left + out.right) * mLimiter;
    }
  }

  // The more notes sound at once, the quieter each one is.
  Stereo playVoices() {
    Stereo sum;
    double power = 0;
    bool any = false;
    for (auto& voice : mVoices) {
      if (!voice.active())
        continue;
      const samplekeys::Region& region = mRegion[voice.sound()];
      voice.moveLevel(region);
      if (!voice.active())
        continue;
      any = true;
      power += voice.power();
      const Stereo one = voice.next(region, mCrushSetting);
      sum.left += one.left;
      sum.right += one.right;
    }
    if (!any) {
      letFiltersRest();
      return {};
    }
    const double gain = 1 / std::sqrt(1 + 0.8 * power);
    sum.left *= gain;
    sum.right *= gain;
    return sum;
  }

  // Silence would otherwise leave them working on ever smaller numbers, which is slow.
  void letFiltersRest() {
    for (auto& filter : mTone) {
      if (std::abs(filter.s1) + std::abs(filter.s2) < 1e-9)
        filter.reset();
    }
  }

  const samplekeys::Library* mLibrary = nullptr;
  double mSampleRate = 44100;

  // Knobs
  samplekeys::Region mRegion[kNumSounds];
  int mSoundChoice = 0;
  int mPlay = kWhileHeld;
  double mAttackSeconds = 0, mReleaseSeconds = 0;
  bool mGliding = false;
  double mGlideStep = 1;
  double mOutputTarget = 0, mCrushMixTarget = 0;
  gs::Smoother mOutput, mCrushMix;                    // move every sample
  gs::Smoother mCrush, mToneOctaves, mBend, mOctave;  // move every control tick
  bool mPrimed = false;

  // Keys and the song
  samplekeys::SongWatcher mSong;
  samplekeys::HeldKeys mKeys;
  double mBendTarget = 0;

  // Sound
  Voice mVoices[kNumVoices];
  long long mNotesPlayed = 0;
  int mControlCount = 0;
  samplekeys::CrushSetting mCrushSetting;
  gs::SVF mTone[2];
  double mLimiter = 1, mLimiterRecovery = 0;
};
using PluginDSP = SampleKeysDSP;
