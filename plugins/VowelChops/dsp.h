#pragma once
#include "gs.h"

// A sung vowel is a buzz (the vocal cords) shaped by five resonances (the mouth and throat).
// Because both are known exactly, the loudness of every note is worked out before it is sung,
// and turned down wherever an overtone lands on a resonance. That is what stops it shrieking.
class VowelChopsDSP {
public:
  enum {
    kVowels,
    kFormant,
    kGlide,
    kLength,
    kRepeat,
    kBreath,
    kVibrato,
    kCrush,
    kDoubles,
    kOutput,
    kNumParams
  };
  enum { kAhOh, kAhEhOh, kEeOoh, kRandom, kHoldAh, kNumPatterns };
  enum { kAh, kEh, kOh, kEe, kOoh, kNumVowels };

  static constexpr const char* kPatterns[] = {"Ah-Oh", "Ah-Eh-Oh", "Ee-Ooh", "Random", "Hold Ah"};
  static constexpr const char* kRates[] = {"Off", "1/4", "1/8", "1/16"};

  static constexpr gs::Param kParams[kNumParams] = {
      gs::Param::choice("Vowels", kAhEhOh, kPatterns,
                        "The vowels the voice sings. Each new note moves on to the next one."),
      gs::Param::knob(
          "Formant", 4, -12, 12, "st",
          "The size of the singer: low is deep and large, high is tiny like a chipmunk. "
          "The tune stays the same."),
      gs::Param::knob("Glide", 40, 0, 300, "ms",
                      "How long the voice takes to slide from one note to the next.", 1.7),
      gs::Param::knob("Chop length", 180, 30, 1000, "ms",
                      "How long each chop lasts. Letting go of the key early ends it sooner.", 2.0),
      gs::Param::choice("Repeat", 0, kRates,
                        "Hold a key and the chop repeats in time with your song."),
      gs::Param::knob("Breath", 15, 0, 100, "%",
                      "Adds air to the voice, from clear to nearly whispered."),
      gs::Param::knob("Vibrato", 10, 0, 100, "%",
                      "The wobble in pitch that singers add to longer notes."),
      gs::Param::knob("Crush", 0, 0, 100, "%",
                      "Makes the voice crunchy and digital, like an old game."),
      gs::Param::knob("Doubles", 30, 0, 100, "%",
                      "Adds two more singers, slightly out of tune, on the left and right."),
      gs::Param::knob("Output", -9, -24, 0, "dB", "The overall volume."),
  };

  // clang-format off
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    // vowels, formant, glide, length, repeat, breath, vibrato, crush, doubles, output
    {"Sugar Hook",     {kAhEhOh,  4, 40, 180, 0, 15, 10,  0, 30, -9}},
    {"Chipmunk Choir", {kEeOoh,   9, 25, 210, 0, 12, 20,  0, 90, -9}},
    {"Deep Robot",     {kAhOh,   -7,  0, 240, 0,  4,  0, 45, 20, -9}},
    {"Breathy Oh",     {kAhOh,    2, 90, 520, 0, 62, 30,  0, 55, -9}},
    {"Glitch Singer",  {kRandom,  6,  0,  70, 3, 10,  0, 30, 40, -9}},
    {"Future Drop",    {kAhEhOh,  5, 60, 330, 2, 18, 15, 10, 80, -9}},
  };
  // clang-format on
  static constexpr bool kInstrument = true;
  static constexpr int kFormants = 5;
  static constexpr int kLowKey = 24;
  static constexpr int kHighKey = 96;

  // Resonances of an average adult voice, in Hz, before the Formant knob moves them.
  // clang-format off
  static constexpr double kFormantHz[kNumVowels][kFormants] = {
    {730, 1090, 2440, 3500, 4600},   // ah
    {530, 1840, 2480, 3550, 4600},   // eh
    {500,  880, 2400, 3400, 4500},   // oh
    {270, 2290, 3010, 3650, 4650},   // ee
    {300,  870, 2240, 3350, 4500},   // ooh
  };
  // clang-format on

  void reset(double sampleRate, int) {
    *this = VowelChopsDSP{};
    mSampleRate = sampleRate;
    for (int i = 0; i < kSingers; ++i) {
      mSinger[i].phase = 0.31 * i;  // never in step, or three singers sound like one
      mSinger[i].vibratoPhase = 0.37 * i;
    }
    for (int k = 1; k <= kHarmonics; ++k)
      mBuzzLevel[k] = buzzLevel(k);
    for (int i = 0; i < kFormants; ++i)
      mLogFormant[i] = std::log2(kFormantHz[kAh][i]);
    for (auto& filter : mCrushSoftener)
      filter.set(7500, 0.6, sampleRate);

    mGainStep = stepFor(0.0015);
    mAccentFadeStep = stepFor(0.11);
    mLimiterRecovery = stepFor(0.12);
    mPresenceStep = lowpassStep(kPresenceHz);
    mHissStep = lowpassStep(kHissHz);
    mNoiseScale = std::sqrt(sampleRate / 44100);  // equally loud hiss at any sample rate

    for (auto* s : {&mOutput, &mDoubles, &mCrushMix})
      s->setTime(0.02, sampleRate);
    for (auto* s : {&mFormant, &mBreath, &mVibrato, &mCrush})
      s->setTime(0.03 / kControlEvery, sampleRate);
  }

  void process(const gs::Block& block) {
    readKnobs(block.params);
    followTempo(block.transport.bpm);
    followSong(block.transport, block.frames);

    int next = 0;
    for (int i = 0; i < block.frames; ++i) {
      while (next < block.nEvents && block.events[next].offset <= i)
        handle(block.events[next++]);
      repeatWhenDue();
      if (mControlCount == 0)
        control(block.params);
      mControlCount = (mControlCount + 1) % kControlEvery;
      writeFrame(block, i);
    }
    while (next < block.nEvents)
      handle(block.events[next++]);
  }

  // The shape of the mouth: which overtones get through, for the first vowel.
  static double picture(const double* params, double x) {
    const double hz = kShownFromHz * std::exp2(kShownOctaves * x);
    const double size = std::exp2(params[kFormant] / 12);
    const int vowel = int(params[kVowels] + 0.5) == kEeOoh ? kEe : kAh;
    double power = 1;
    for (int i = 0; i < kFormants; ++i) {
      const double centre = kFormantHz[vowel][i] * size;
      power *= resonancePower(hz, centre, centre / (kWidthHz[i] * size), kLift[i]);
    }
    const double level = 10 * std::log10(power) - 3 * std::log2(std::max(1.0, hz / 500));
    return gs::clamp01(0.62 + level / 75);
  }

  // The dot on the display is the note being sung.
  double playhead() const {
    if (!mSounding)
      return -1;
    return gs::clamp01(std::log2(hzOfKey(mPitch) / kShownFromHz) / kShownOctaves);
  }

  // For tests.
  int vowel() const { return mVowel; }
  bool sounding() const { return mSounding; }

private:
  static constexpr int kSingers = 3;  // the lead, then two doubles
  static constexpr int kHarmonics = 96;
  static constexpr int kMaxKeys = 16;
  static constexpr int kControlEvery = 16;  // samples between updates of slow-moving things
  static constexpr double kNever = 1e9;

  static constexpr double kOpenPart = 0.62;  // how much of each cycle the cords are open
  static constexpr double kWidthHz[kFormants] = {80, 105, 160, 230, 320};
  // Stands in for the brightness that the resonances above the fifth would add.
  static constexpr double kLift[kFormants] = {0.22, 0.35, 0.7, 0.9, 1.0};
  // A close microphone: brighter words, and a little air past the lips.
  static constexpr double kPresence = 2.2;
  static constexpr double kPresenceHz = 3000;
  static constexpr double kSpray = 0.10;
  static constexpr double kHissHz = 800;
  static constexpr double kBreathBetweenPuffs = 0.22;
  static constexpr double kPuffPower = 0.11;  // average power of the breath, puffs included

  static constexpr double kLoudness = 0.55;
  static constexpr double kCeiling = 0.9;
  static constexpr double kShownFromHz = 60;
  static constexpr double kShownOctaves = 7;
  static constexpr std::uint32_t kDiceSeed = 0x9E3779B9u;

  struct Singer {
    double phase = 0;  // 0 to 1 through one cycle of the vocal cords
    double cyclesPerSample = 0;
    double roughness = 1;  // no two cycles of a real voice are the same
    double shimmer = 1;
    double softBuzz = 0;
    double lowNoise = 0;
    double lowVoice = 0;
    double vibratoPhase = 0;
    double drift = 0;
    double driftTarget = 0;
    int ticksToNewDrift = 0;
    gs::SVF formant[kFormants];
  };
  struct Key {
    int note = 0;
    bool fromSong = false;
    bool isNew = false;  // pressed since the last buffer began
    double touch = 1;
  };
  struct Mouth {
    double hz[kFormants];
    double q[kFormants];
  };
  struct Stereo {
    double left = 0, right = 0;
  };

  // ---- Small helpers ----
  static double hzOfKey(double key) { return 440 * std::exp2((key - 69) / 12); }

  // The very top and bottom of the keyboard fold in by octaves.
  static int foldKey(int key) {
    while (key > kHighKey)
      key -= 12;
    while (key < kLowKey)
      key += 12;
    return key;
  }

  // How far to move towards a target at each sample, or at each control tick.
  double stepFor(double seconds) const {
    return 1 - std::exp(-1 / std::max(1e-9, seconds * mSampleRate));
  }
  double tickSeconds() const { return kControlEvery / mSampleRate; }
  double tickStepFor(double seconds) const { return 1 - std::exp(-tickSeconds() / seconds); }
  double lowpassStep(double hz) const { return 1 - std::exp(-2 * gs::kPi * hz / mSampleRate); }

  static double randomFrom(std::uint32_t& state) {  // -1 to 1
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return (state & 0xFFFFFFu) / double(0x800000) - 1;
  }

  // The larger of the two, with a smooth bend where one takes over from the other.
  static double smoothMax(double value, double floor) {
    const double ratio = floor / value;
    const double squared = ratio * ratio;
    const double fourth = squared * squared;
    return value * std::sqrt(std::sqrt(std::sqrt(1 + fourth * fourth)));
  }

  // How much power one resonance lets through at a frequency.
  static double resonancePower(double hz, double centre, double q, double lift) {
    const double ratio = hz / centre;
    const double squared = ratio * ratio;
    const double offCentre = 1 - squared;
    return (1 + lift * lift * squared) / (offCentre * offCentre + squared / (q * q));
  }

  // Exact level of one overtone of the pulse in buzz(): the integral of
  // (2u - 3u^2) e^(-i angle u) over u from 0 to 1, by parts.
  static double buzzLevel(int harmonic) {
    const double angle = 2 * gs::kPi * harmonic * kOpenPart;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    const double inv1 = 1 / angle;
    const double inv2 = inv1 * inv1;
    const double inv3 = inv2 * inv1;
    const double endRe = 4 * inv2;
    const double endIm = inv1 - 6 * inv3;
    const double startRe = -2 * inv2;
    const double startIm = -6 * inv3;
    const double re = startRe - (c * endRe + s * endIm);
    const double im = startIm - (c * endIm - s * endRe);
    return 2 * kOpenPart * std::sqrt(re * re + im * im);
  }

  // ---- Knobs, tempo and song position ----
  void readKnobs(const double* params) {
    mOutputTarget = gs::dbToGain(params[kOutput]);
    mDoublesTarget = 0.9 * params[kDoubles] / 100;
    mCrushMixTarget = gs::smoothstep(params[kCrush] / 100 / 0.12);
    mPattern = std::clamp(int(params[kVowels] + 0.5), 0, kNumPatterns - 1);
    mChopSeconds = std::max(0.03, params[kLength] * 0.001);
    mGlideStep = stepFor(std::max(0.003, params[kGlide] * 0.001 / 4) / kControlEvery);
    const int rate = std::clamp(int(params[kRepeat] + 0.5), 0, 3);
    mRepeatBeats = rate ? 2.0 / (1 << rate) : 0;
    if (mPrimed)
      return;

    mPrimed = true;  // start at the knobs, not on the way to them
    mOutput.snap(mOutputTarget);
    mDoubles.snap(mDoublesTarget);
    mCrushMix.snap(mCrushMixTarget);
    mFormant.snap(params[kFormant]);
    mBreath.snap(params[kBreath] / 100);
    mVibrato.snap(params[kVibrato] / 100);
    mCrush.snap(params[kCrush] / 100);
  }

  void followTempo(double hostBpm) {
    mTempoKnown = hostBpm >= 5 && hostBpm <= 999;
    const double bpm = mTempoKnown ? hostBpm : 120;
    mBeatsPerSample = bpm / 60 / mSampleRate;
    // Always leave a gap between repeats.
    if (mRepeatBeats > 0)
      mChopSeconds = std::min(mChopSeconds, 0.85 * mRepeatBeats * 60 / bpm);
  }

  // When the song stops or jumps, the note-offs of the notes it was playing may never come.
  void followSong(const gs::Transport& song, int frames) {
    const double beatsOff = song.beat - mExpectedBeat;
    const bool positionMoves = song.beat != mLastBeat;  // some hosts never move it
    const bool stopped = mSongPlaying && !song.playing;
    const bool started = !mSongPlaying && song.playing;
    // Without a real tempo, a jump forward looks the same as normal playing.
    const bool wentBack = mTempoKnown ? beatsOff < -0.05 : song.beat < mLastBeat - 0.05;
    const bool wentForward = mTempoKnown && beatsOff > 0.25;
    const bool jumped = mSongPlaying && song.playing && positionMoves && (wentBack || wentForward);
    const bool keepNew = jumped && wentBack;

    if (stopped || jumped)
      dropSongKeys(keepNew);
    if (jumped || started) {  // a section sounds the same every time round
      mPatternStep = -1;
      mDice = kDiceSeed;
      if (keepNew && mChopIsNew)
        stepVowel();
    }
    mSongPlaying = song.playing;
    mLastBeat = song.beat;
    mExpectedBeat = song.beat + frames * mBeatsPerSample;
    mChopIsNew = false;
    for (int i = 0; i < mNumKeys; ++i)
      mKeys[i].isNew = false;
  }

  // Keys you play yourself during playback are dropped too. The host sends them exactly as it
  // sends recorded notes, so the two cannot be told apart, and a cut note is better than a stuck
  // one. Only keys pressed while the song was stopped are certain to be yours.
  //
  // The song position is only told once per buffer, so a loop that wraps in the middle of one
  // shows up in the next, after the first note of the new pass has begun. The newest note is
  // therefore kept if it is that fresh. If it really began just before the wrap and the host lost
  // its note-off, it can go on repeating, but only until the next wrap or stop.
  void dropSongKeys(bool keepNew) {
    int kept = 0;
    for (int i = 0; i < mNumKeys; ++i) {
      const bool freshest = i == mNumKeys - 1 && mKeys[i].isNew;
      if (!mKeys[i].fromSong || (keepNew && freshest))
        mKeys[kept++] = mKeys[i];
    }
    mNumKeys = kept;
    mHeld = mHeld && mNumKeys > 0;
    if (mChopFromSong && !(keepNew && mChopIsNew))
      mEndsBy = 0;
    mBendTarget = 0;
  }

  // ---- Keys ----
  void handle(const gs::NoteEvent& event) {
    switch (event.type) {
      case gs::NoteEvent::On:
        if (event.value > 0)
          press(event.note, event.value);
        else
          letGo(event.note);
        break;
      case gs::NoteEvent::Off:
        letGo(event.note);
        break;
      case gs::NoteEvent::Bend:
        mBendTarget = std::clamp(event.value, -1.0, 1.0);
        break;
      case gs::NoteEvent::Control:
        if (event.note == 120 || event.note == 123)
          letGoOfEverything();
        break;
    }
  }

  void press(int note, double velocity) {
    removeKey(note);
    if (mNumKeys == kMaxKeys)
      removeKey(mKeys[0].note);
    mKeys[mNumKeys++] = {note, mSongPlaying, true, std::min(1.0, velocity)};
    mChopIsNew = true;
    startChop(mKeys[mNumKeys - 1], false);
    mBeatsSinceChop = 0;
  }

  void letGo(int note) {
    removeKey(note);
    // With Repeat on, letting go of the newest key goes back to one still held.
    const bool othersCarryOn = mNumKeys > 0 && (note != mCurrentNote || mRepeatBeats > 0);
    if (!mHeld || othersCarryOn)
      return;
    mHeld = false;
    mEndsBy = std::min(0.12, mChopSeconds);  // a quick tap still says a whole vowel
  }

  void letGoOfEverything() {
    mNumKeys = 0;
    mHeld = false;
    mEndsBy = 0;
  }

  void removeKey(int note) {
    int kept = 0;
    for (int i = 0; i < mNumKeys; ++i) {
      if (mKeys[i].note != note)
        mKeys[kept++] = mKeys[i];
    }
    mNumKeys = kept;
  }

  // ---- One chop ----
  void repeatWhenDue() {
    mBeatsSinceChop += mBeatsPerSample;
    if (mRepeatBeats <= 0 || !mHeld || mBeatsSinceChop < mRepeatBeats - 1e-9)
      return;
    const double late = mBeatsSinceChop - mRepeatBeats;
    startChop(mKeys[mNumKeys - 1], true);
    mBeatsSinceChop = late < mRepeatBeats ? late : 0;
  }

  void startChop(Key key, bool isRepeat) {
    const bool pressedTogether = !isRepeat && mAge <= 0.004 && mPatternStep >= 0;
    if (!pressedTogether)
      stepVowel();

    mCurrentNote = key.note;
    mPitchTarget = foldKey(key.note);
    mChopFromSong = key.fromSong;
    mHeld = true;
    if (!mSounding && mSilentSeconds > 0.5) {  // too long ago to slide from the last note
      mPitch = mPitchTarget;
      for (int i = 0; i < kFormants; ++i)
        mLogFormant[i] = std::log2(kFormantHz[mVowel][i]);
    }
    mTouchTarget = key.touch;
    if (!mSounding)
      mTouch = mTouchTarget;
    // Singers reach up to a note, and further when it is the same note again.
    mScoopTarget = std::abs(mPitchTarget - mPitch) < 0.5 ? -1.2 : -0.5;
    if (mEnvelope > 0.02) {
      mDuckSeconds = 0.011;  // dip for a moment, so that chops stay separate
    } else {
      mDuckSeconds = 0;
      mScoop = mScoopTarget;
      mOpening = 1;
      mAccent = 1;
      mRelaxed = 0;
    }
    mAge = 0;
    mEndsBy = kNever;
    mFadeAt = kNever;
    mSounding = true;
    mControlCount = 0;
  }

  void stepVowel() {
    static constexpr int kTwo[2] = {kAh, kOh};
    static constexpr int kThree[3] = {kAh, kEh, kOh};
    static constexpr int kHigh[2] = {kEe, kOoh};
    mPatternStep = (mPatternStep + 1) % 6;
    switch (mPattern) {
      case kAhOh:
        mVowel = kTwo[mPatternStep % 2];
        break;
      case kAhEhOh:
        mVowel = kThree[mPatternStep % 3];
        break;
      case kEeOoh:
        mVowel = kHigh[mPatternStep % 2];
        break;
      case kRandom:
        mVowel = otherRandomVowel();
        break;
      default:
        mVowel = kAh;
    }
  }

  int otherRandomVowel() {
    const int jump = 1 + std::min(kNumVowels - 2, int((randomFrom(mDice) + 1) * 2));
    return (mVowel + jump) % kNumVowels;
  }

  // ---- Everything that moves slowly, every 16 samples ----
  void control(const double* params) {
    mFormant.next(params[kFormant]);
    mBreath.next(params[kBreath] / 100);
    mVibrato.next(params[kVibrato] / 100);
    mCrush.next(params[kCrush] / 100);
    mCrushSamplesPerSample = std::min(1.0, 22000 * std::exp2(-1.9 * mCrush.y) / mSampleRate);
    mCrushLevels = std::exp2(9 - 5 * mCrush.y);
    mBend += 0.05 * (mBendTarget - mBend);
    if (!mSounding) {
      mSilentSeconds += tickSeconds();
      return;
    }
    mSilentSeconds = 0;

    moveTowardsNote();
    shapeEnvelope();
    const double semitones = mPitch + mScoop - 0.35 * mRelaxed + 2 * mBend;
    const double hz = hzOfKey(semitones);
    const Mouth mouth = shapeMouth(hz);
    shapeSource();
    for (int i = 0; i < kSingers; ++i)
      tuneSinger(i, hz, mouth);
    const bool chopJustBegan = mAge < 0.004;
    if (mLoudnessCount++ % 4 == 0 || chopJustBegan)
      mGainTarget = gainFor(hz, mouth);
  }

  void moveTowardsNote() {
    const double settle = tickStepFor(std::min(0.022, mChopSeconds / 7));
    const double prepare = tickStepFor(0.003);
    mPitch += mGlideStep * (mPitchTarget - mPitch);
    if (mAge < mDuckSeconds) {
      mScoop += prepare * (mScoopTarget - mScoop);
      mOpening += prepare * (1 - mOpening);
    } else {
      mScoop -= settle * mScoop;
      mOpening -= settle * mOpening;
    }
    mTouch += tickStepFor(0.004) * (mTouchTarget - mTouch);
    for (int i = 0; i < kFormants; ++i)
      mLogFormant[i] += settle * (std::log2(kFormantHz[mVowel][i]) - mLogFormant[i]);
  }

  void shapeEnvelope() {
    const double end = std::min(mChopSeconds, mEndsBy);
    const double release = std::clamp(0.35 * end, 0.010, 0.090);
    mFadeAt = end - release;
    mFallStep = stepFor(release / 6);
    mRiseStep = stepFor(std::min(0.0035, mChopSeconds / 14));

    // The voice sinks a little as it fades. Letting go of a key puts the fade in the past, and a
    // new chop puts it in the future, so without a speed limit pitch and vowel would jump.
    // The limit is never slower than a chop that ends by itself.
    const double target = gs::smoothstep((mAge - mFadeAt) / release);
    const double furthest = tickSeconds() * std::max(1.5 / release, 1 / 0.015);
    mRelaxed += std::clamp(target - mRelaxed, -furthest, furthest);
  }

  Mouth shapeMouth(double hz) const {
    const double size = std::exp2(mFormant.y / 12);
    const double highest = highestFormant();
    Mouth mouth;
    for (int i = 0; i < kFormants; ++i)
      mouth.hz[i] = std::exp2(mLogFormant[i]) * size;
    // The mouth starts each chop nearly closed, and closes a little at the end.
    mouth.hz[0] *= (1 - 0.30 * mOpening) * (1 - 0.12 * mRelaxed);
    // Like a real high singer, open wider so the note never sits above the lowest resonances.
    mouth.hz[0] = smoothMax(mouth.hz[0], 0.95 * hz);
    mouth.hz[1] = smoothMax(mouth.hz[1], 1.1 * hz);
    for (int i = 0; i < kFormants; ++i) {
      mouth.hz[i] = std::min(mouth.hz[i], highest);
      // Resonances widen as notes rise, so none can ring.
      mouth.q[i] = mouth.hz[i] / std::max(kWidthHz[i] * size, 0.22 * hz);
    }
    return mouth;
  }
  double highestFormant() const { return 0.42 * mSampleRate; }

  void shapeSource() {
    const double breath = mBreath.y;
    mBuzzHz = (2000 + 5000 * mTouch) * (1 - 0.45 * breath);  // a harder touch is brighter
    mBuzzStep = lowpassStep(mBuzzHz);
    mBuzzAmount = 1 - 0.72 * breath * breath;
    mAirAmount = 0.75 * breath * (1 + 1.2 * mOpening);
  }

  void tuneSinger(int index, double hz, const Mouth& mouth) {
    static constexpr double kSize[kSingers] = {1, 0.965, 1.03};
    static constexpr double kCents[kSingers] = {0, -9, 10};
    static constexpr double kDriftCents[kSingers] = {4, 9, 9};
    Singer& singer = mSinger[index];
    if (--singer.ticksToNewDrift <= 0) {
      singer.ticksToNewDrift = int(0.09 * mSampleRate / kControlEvery);
      singer.driftTarget = randomFrom(mNoise);
    }
    singer.drift += tickStepFor(0.12) * (singer.driftTarget - singer.drift);
    singer.vibratoPhase += (5.5 + 0.23 * index) * tickSeconds();
    if (singer.vibratoPhase >= 1)
      singer.vibratoPhase -= 1;

    // Vibrato grows once a note has settled, as it does for a real singer.
    const double vibrato = 75 * mVibrato.y * gs::smoothstep((mAge - 0.09) / 0.2);
    const double cents = kCents[index] + kDriftCents[index] * singer.drift +
                         vibrato * std::sin(2 * gs::kPi * singer.vibratoPhase);
    singer.cyclesPerSample = std::min(0.2, hz * std::exp2(cents / 1200) / mSampleRate);
    for (int i = 0; i < kFormants; ++i) {
      const double centre = std::min(mouth.hz[i] * kSize[index], highestFormant());
      singer.formant[i].set(centre, mouth.q[i], mSampleRate);
    }
  }

  // ---- Loudness, worked out in advance ----
  // The gain that makes this note, on this vowel, exactly as loud as any other.
  double gainFor(double hz, const Mouth& mouth) const {
    const double highest = std::min(14000.0, 0.45 * mSampleRate);
    double power = 0;
    for (int k = 1; k <= kHarmonics && k * hz < highest; ++k) {
      const double overtone = k * hz;
      const double softening = overtone / mBuzzHz;
      const double level = mBuzzAmount * mBuzzLevel[k];
      power += 0.5 * level * level / (1 + softening * softening) * mouthPower(overtone, mouth) *
               earWeight(overtone);
    }
    if (mAirAmount > 0)
      power += breathPower(highest, mouth);

    double registerGain = 1;
    if (hz > 440)
      registerGain = std::exp2(-0.4 * std::log2(hz / 440));
    if (hz < 110)
      registerGain = std::sqrt(std::sqrt(hz / 110));  // very low notes are all peaks
    return kLoudness * registerGain / std::sqrt(power + 1e-6);
  }

  double breathPower(double highest, const Mouth& mouth) const {
    double sum = 0;
    for (double hz = 200; hz < highest; hz *= 1.11) {
      const double ratio = hz / kHissHz;
      const double squared = ratio * ratio;
      const double bandwidth = hz * 0.1045;  // from this step to the next
      sum += squared / (1 + squared) * (mouthPower(hz, mouth) + kSpray * kSpray) * earWeight(hz) *
             bandwidth;
    }
    return sum * mAirAmount * mAirAmount * kPuffPower / 22050;
  }

  // Sound between 2 and 5 kHz counts for more, because ears are sharpest there.
  static double earWeight(double hz) {
    const double rise = hz / 3000;
    const double fall = hz / 5000;
    return 1 + 3 * rise * rise / (1 + fall * fall * fall * fall);
  }

  static double mouthPower(double hz, const Mouth& mouth) {
    const double ratio = hz / kPresenceHz;
    const double squared = ratio * ratio;
    double power = (1 + (1 + kPresence) * (1 + kPresence) * squared) / (1 + squared);
    for (int i = 0; i < kFormants; ++i)
      power *= resonancePower(hz, mouth.hz[i], mouth.q[i], kLift[i]);
    return power;
  }

  // ---- Every sample ----
  void writeFrame(const gs::Block& block, int i) {
    const double output = mOutput.next(mOutputTarget);
    const double doubles = mDoubles.next(mDoublesTarget);
    const double crushMix = mCrushMix.next(mCrushMixTarget);
    Stereo out;
    if (mSounding)
      moveEnvelope();
    if (mSounding)
      out = voices(doubles, crushMix);
    out.left *= output;
    out.right *= output;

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

  // Smoothed twice over, so that it has no corners to click.
  void moveEnvelope() {
    mAge += 1 / mSampleRate;
    const bool ducking = mAge < mDuckSeconds;
    const bool fading = !ducking && mAge >= mFadeAt;
    const double target = ducking || fading ? 0 : 1;
    const double step = fading ? mFallStep : mRiseStep;
    mAccent += ducking ? mRiseStep * (1 - mAccent) : mAccentFadeStep * (0 - mAccent);
    mSmoothedGate += step * (target - mSmoothedGate);
    mEnvelope += step * (mSmoothedGate - mEnvelope);
    if (fading && mEnvelope < 1e-5 && mSmoothedGate < 1e-5) {
      mSounding = false;
      mEnvelope = 0;
      mSmoothedGate = 0;
    }
  }

  Stereo voices(double doubles, double crushMix) {
    mGain += mGainStep * (mGainTarget - mGain);
    // Always all three, so that Doubles can fade in.
    const double lead = sing(mSinger[0]);
    const double leftDouble = sing(mSinger[1]);
    const double rightDouble = sing(mSinger[2]);
    const double gain = mGain / std::sqrt(1 + doubles * doubles * 1.09);
    Stereo out;
    out.left = (lead + doubles * (leftDouble + 0.3 * rightDouble)) * gain;
    out.right = (lead + doubles * (0.3 * leftDouble + rightDouble)) * gain;
    if (crushMix > 1e-4)
      crush(out, crushMix);
    // Crushed before it is faded, so that the end of a chop is not chewed into steps.
    const double level = mEnvelope * (0.85 + 0.15 * mAccent) * (0.4 + 0.6 * mTouch);
    out.left *= level;
    out.right *= level;
    return out;
  }

  // Fewer samples and fewer levels, with the harshest edge filtered off.
  void crush(Stereo& sound, double mix) {
    mCrushClock += mCrushSamplesPerSample;
    if (mCrushClock >= 1) {
      mCrushClock -= 1;
      mCrushHeld.left = std::round(sound.left * mCrushLevels) / mCrushLevels;
      mCrushHeld.right = std::round(sound.right * mCrushLevels) / mCrushLevels;
    }
    sound.left += mix * (mCrushSoftener[0].tick(mCrushHeld.left).low - sound.left);
    sound.right += mix * (mCrushSoftener[1].tick(mCrushHeld.right).low - sound.right);
  }

  double sing(Singer& singer) {
    const double step = singer.cyclesPerSample * singer.roughness;
    singer.phase += step;
    if (singer.phase >= 1) {
      singer.phase -= 1;
      singer.roughness = 1 + 0.004 * randomFrom(mNoise);
      singer.shimmer = 1 + 0.05 * randomFrom(mNoise);
    }
    const double pulse = buzz(singer.phase, step) * singer.shimmer;
    singer.softBuzz += mBuzzStep * (pulse - singer.softBuzz);
    const double air = breath(singer);
    double sound = mBuzzAmount * singer.softBuzz + air;
    singer.lowVoice += mPresenceStep * (sound - singer.lowVoice);
    sound += kPresence * (sound - singer.lowVoice);
    for (int i = 0; i < kFormants; ++i) {
      const auto filtered = singer.formant[i].tick(sound);
      sound = filtered.low + kLift[i] * filtered.band;
    }
    return sound + kSpray * air;
  }

  // Breath comes in puffs, while the vocal cords are open.
  double breath(Singer& singer) {
    const double noise = mNoiseScale * randomFrom(mNoise);
    singer.lowNoise += mHissStep * (noise - singer.lowNoise);
    const double open = singer.phase / kOpenPart;
    const double flow = open < 1 ? 6.75 * open * open * (1 - open) : 0;
    const double puff = kBreathBetweenPuffs + (1 - kBreathBetweenPuffs) * flow;
    return mAirAmount * puff * (noise - singer.lowNoise);
  }

  // The vocal cords open gently, then snap shut. The snap and both corners are rounded off
  // over a sample either side (polyBLEP and polyBLAMP), so high notes have no false tones.
  static double buzz(double phase, double step) {
    const double open = phase / kOpenPart;
    double pulse = open < 1 ? open * (2 - 3 * open) : 0;

    const double fromSnap = (phase - kOpenPart) / step;
    if (std::abs(fromSnap) < 1) {
      const double nearness = 1 - std::abs(fromSnap);
      const double side = fromSnap >= 0 ? -0.5 : 0.5;
      pulse += side * nearness * nearness + cornerFix(nearness, 4 / kOpenPart, step);
    }
    const double fromStart = phase > 0.5 ? phase / step - 1 / step : phase / step;
    if (std::abs(fromStart) < 1)
      pulse += cornerFix(1 - std::abs(fromStart), 2 / kOpenPart, step);
    return pulse;
  }
  static double cornerFix(double nearness, double bend, double step) {
    return nearness * nearness * nearness / 6 * bend * step;
  }

  double mSampleRate = 44100;

  // Knobs
  double mOutputTarget = 0, mDoublesTarget = 0, mCrushMixTarget = 0;
  gs::Smoother mOutput, mDoubles, mCrushMix;         // move every sample
  gs::Smoother mFormant, mBreath, mVibrato, mCrush;  // move every control tick
  int mPattern = 0;
  double mChopSeconds = 0.18;
  double mGlideStep = 1;
  double mRepeatBeats = 0;  // 0 when Repeat is off
  bool mPrimed = false;

  // Song
  bool mSongPlaying = false;
  bool mTempoKnown = false;
  double mBeatsPerSample = 0;
  double mExpectedBeat = 0;
  double mLastBeat = -kNever;

  // Keys, oldest first
  Key mKeys[kMaxKeys];
  int mNumKeys = 0;
  int mCurrentNote = 69;
  bool mHeld = false;
  double mBend = 0, mBendTarget = 0;

  // The chop being sung. Times are in seconds from its start.
  bool mSounding = false;
  bool mChopFromSong = false;
  bool mChopIsNew = false;  // begun since the last buffer
  double mAge = kNever;
  double mDuckSeconds = 0;
  double mFadeAt = 0;
  double mEndsBy = 0;
  double mBeatsSinceChop = 0;
  double mSilentSeconds = kNever;
  int mVowel = kAh;
  int mPatternStep = -1;
  double mTouch = 1, mTouchTarget = 1;
  double mPitch = 69, mPitchTarget = 69;
  double mScoop = 0, mScoopTarget = 0;  // semitones below the note
  double mOpening = 0;                  // 1 as the mouth opens, then 0
  double mRelaxed = 0;                  // 0, then 1 as the voice fades
  double mAccent = 0, mAccentFadeStep = 0;
  double mSmoothedGate = 0, mEnvelope = 0;
  double mRiseStep = 1, mFallStep = 1;
  double mLogFormant[kFormants] = {};

  // The voice
  Singer mSinger[kSingers];
  double mBuzzLevel[kHarmonics + 1] = {};
  double mBuzzHz = 3000, mBuzzStep = 1, mBuzzAmount = 1;
  double mAirAmount = 0, mHissStep = 0, mNoiseScale = 1;
  double mPresenceStep = 0;
  double mGain = 0, mGainTarget = 0, mGainStep = 1;
  double mLimiter = 1, mLimiterRecovery = 0;
  std::uint32_t mNoise = 0x2545F491u;
  std::uint32_t mDice = kDiceSeed;

  // Crush
  double mCrushClock = 1, mCrushSamplesPerSample = 1, mCrushLevels = 512;
  Stereo mCrushHeld;
  gs::SVF mCrushSoftener[2];

  int mControlCount = 0;
  unsigned mLoudnessCount = 0;
};
using PluginDSP = VowelChopsDSP;
