#pragma once
#include "gs.h"

// A vocoder that brings its own chords.
//
// The voice is split into bands and the loudness of each band is followed. A chord that is always
// running inside is split the same way, and every band of it is levelled to the same loudness. The
// voice's bands then set how much of each is heard. So the sound coming out can only be about as
// loud as the voice going in, and with no voice there is no sound.
class RobotChoirDSP {
public:
  enum {
    kKey,
    kScale,
    kChord,
    kOctave,
    kVoice,
    kClarity,
    kFormant,
    kWidth,
    kBright,
    kMix,
    kOutput,
    kNumParams
  };
  enum { kRobot, kChoir, kGlass, kGrowl };
  enum { kRootAndFifth, kOneNote, kChord1 };

  static constexpr const char* kKeys[] = {"C",  "C#", "D",  "D#", "E",  "F",
                                          "F#", "G",  "G#", "A",  "A#", "B"};
  static constexpr const char* kScales[] = {"Major", "Minor"};
  static constexpr const char* kChords[] = {"Root and fifth", "One note", "Chord 1",
                                            "Chord 2",        "Chord 3",  "Chord 4",
                                            "Chord 5",        "Chord 6",  "Chord 7"};
  static constexpr const char* kOctaves[] = {"-2", "-1", "0", "+1", "+2"};
  static constexpr const char* kVoices[] = {"Robot", "Choir", "Glass", "Growl"};

  static constexpr gs::Param kParams[kNumParams] = {
      gs::Param::choice("Key", 0, kKeys, "The key of your song. The robots sing in it.").keep(),
      gs::Param::choice("Scale", 1, kScales,
                        "Major sounds bright and happy. Minor sounds darker and sadder.")
          .keep(),
      gs::Param::choice("Chord", 0, kChords,
                        "Root and fifth fits most of a song without touching it. "
                        "Chords 1 to 7 are the chords that belong to your key.")
          .keep(),
      gs::Param::choice("Octave", 2, kOctaves,
                        "Moves the notes lower or higher. Words are clearest around 0 and below."),
      gs::Param::choice("Voice", kChoir, kVoices,
                        "Robot is plain and hard, Choir is many singers, "
                        "Glass is high and smooth, and Growl is low and rough."),
      gs::Param::knob("Clarity", 60, 0, 100, "%",
                      "Higher makes words easier to understand and adds breath. "
                      "Lower is smoother and dreamier."),
      gs::Param::knob("Formant", 0, -12, 12, "st",
                      "Low sounds like a giant, high sounds like a tiny robot. "
                      "The notes stay the same."),
      gs::Param::knob("Width", 50, 0, 100, "%",
                      "How far the choir spreads between left and right."),
      gs::Param::knob("Brightness", 60, 0, 100, "%", "Low is dark and warm, high is crisp."),
      gs::Param::knob("Mix", 100, 0, 100, "%",
                      "How much robot you hear. Turn it down to bring back the real voice."),
      gs::Param::knob("Output", -3, -24, 0, "dB",
                      "The overall volume. "
                      "At -3 the robots are about as loud as the voice going in."),
  };

  // Key, scale and chord stay as the song needs them, so they are the same in every preset.
  // clang-format off
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                  key sc ch oct voice   clar form wid bri mix  out
    {"Robot Choir",     {0, 1, 0, 2, kChoir,  60,   0,  50, 60, 100, -3}},
    {"Lonely Android",  {0, 1, 0, 2, kRobot,  75,  -2,  10, 55, 100, -3}},
    {"Glass Angel",     {0, 1, 0, 2, kGlass,  45,   2,  90, 70, 100, -3}},
    {"Dial-Up Demon",   {0, 1, 0, 2, kGrowl,  70,  -5,  60, 65, 100, -3}},
    {"Tiny Robot",      {0, 1, 0, 3, kRobot,  70,   7,  20, 60, 100, -3}},
    {"Whisper Machine", {0, 1, 0, 2, kChoir, 100,   0,  70, 70, 100, -3}},
  };
  // clang-format on
  static constexpr bool kInstrument = false;

  // ---- Which notes the robots sing ----

  struct Notes {
    int count = 0;
    int note[4] = {};
    void add(int n) { note[count++] = foldIntoRange(n); }
  };

  static Notes notesFor(int key, int scale, int chord, int octave) {
    static constexpr int kSteps[2][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};
    const int* steps = kSteps[scale ? 1 : 0];
    const bool isTriad = chord >= kChord1;
    const int degree = isTriad ? std::min(chord - kChord1, 6) : 0;

    // Every root sits in the range of a speaking voice, where words are clearest.
    int root = 48 + (key + steps[degree]) % 12;
    if (root > 54)
      root -= 12;
    root += 12 * (octave - 2);

    auto stepsAbove = [&](int k) {
      return steps[(degree + k) % 7] + 12 * ((degree + k) / 7) - steps[degree];
    };
    Notes notes;
    notes.add(root);
    if (chord == kOneNote)
      return notes;
    if (isTriad)
      notes.add(root + stepsAbove(2));
    notes.add(root + (isTriad ? stepsAbove(4) : 7));
    notes.add(root + 12);
    return notes;
  }

  // ---- Sound ----

  void reset(double sampleRate, int) {
    *this = RobotChoirDSP{};
    mSampleRate = sampleRate;
    setTimes();
    layOutBands();
    spreadPhases();
    settleChord();
  }

  void process(const gs::Block& block) {
    const bool stereo = block.channels > 1;
    if (!mPrimed)
      prime(block.params);
    const OutputLevels levels = outputLevels(block.params);
    for (int i = 0; i < block.frames; ++i) {
      Pair dry;
      dry.left = clean(block.in[0][i]);
      if (stereo)
        dry.right = clean(block.in[1][i]);

      tick(block.params, stereo);
      const double voice = stereo ? foldToMono(dry) : dry.left;
      listen(voice);
      const Pair robots = levelled(sing(voice, stereo));
      const Pair out = mixed(dry, robots, levels, stereo);

      block.out[0][i] = out.left;
      if (stereo)
        block.out[1][i] = out.right;
    }
  }

  // An "ah" as the robots would sing it: Formant slides it, Brightness tilts it, and the notes
  // make the comb.
  static double picture(const double* params, double x) {
    const double hz = 100 * std::pow(100.0, x);
    const double shift = std::exp2(params[kFormant] / 12);
    auto bump = [&](double centre, double octavesWide) {
      const double distance = std::log2(hz / (centre * shift)) / octavesWide;
      return std::exp(-distance * distance);
    };
    double body = 0.85 * bump(220, 0.9);
    body += 0.95 * bump(760, 0.55);
    body += 0.75 * bump(1300, 0.4);
    body += 0.55 * bump(2800, 0.45);
    body += 0.35 * bump(6500, 0.6);
    body = std::min(1.0, body);

    const double comb = 0.5 + 0.5 * std::cos(2 * gs::kPi * 14 * x);
    const double tilt = 1 + 0.5 * (params[kBright] / 100 - 0.6) * (2 * x - 1);
    const double amount = 0.35 + 0.65 * params[kMix] / 100;
    return gs::clamp01(0.05 + 0.9 * body * tilt * (0.72 + 0.28 * comb) * amount);
  }

  // Follows the part of the voice that is strongest right now.
  double playhead() const { return mPlayhead; }

  // For tests.
  static constexpr int kBands = 24;
  double bandHz(int band) const { return mBandHz[band]; }
  double noteHz(int note) const { return mStep[note][0] * mSampleRate; }

private:
  static constexpr int kMaxNotes = 4;
  static constexpr int kMidSaws = 3;
  static constexpr int kSideSaws = 2;
  static constexpr int kSaws = kMidSaws + kSideSaws;
  static constexpr int kControlEvery = 16;
  static constexpr int kTopNote = 84;
  static constexpr int kBottomNote = 24;
  static constexpr double kLowestBand = 100;
  static constexpr double kHighestBand = 8500;
  static constexpr double kBandQ = 3.3;
  static constexpr double kCeiling = 0.9;
  static constexpr double kMakeUp = 1.41253754462;  // so that Output at -3 dB matches the voice
  static constexpr double kNeverAVoice = 6.3e-7;    // -62 dB, as power
  static constexpr double kGapBelowVoice = 6.3e-4;  // 32 dB under the voice is a gap, as power

  struct Pair {
    double left = 0;
    double right = 0;
  };
  struct MidSide {
    double mid = 0;
    double side = 0;
  };
  struct OutputLevels {
    double wet, dry, volume;
  };

  struct BandCoefs {
    double a1[kBands] = {};
    double a2[kBands] = {};
    double a3[kBands] = {};

    void tune(int band, double hz, double sampleRate) {
      const double g = std::tan(gs::kPi * hz / sampleRate);
      a1[band] = 1 / (1 + g * (g + 1 / kBandQ));
      a2[band] = g * a1[band];
      a3[band] = g * a2[band];
    }
  };

  // Two band-pass filters in a row, for every band. Kept as plain arrays with no overlap so that
  // a compiler can work on several bands at a time, which costs a third less.
  struct BandFilters {
    double s1[kBands] = {}, s2[kBands] = {};
    double s3[kBands] = {}, s4[kBands] = {};
    double out[kBands] = {};

    void tick(double x, const BandCoefs& coefs) {
      double first[kBands];
      pass(x, nullptr, coefs, s1, s2, first);
      pass(0, first, coefs, s3, s4, out);
    }

  private:
    static void pass(double x, const double* __restrict perBand, const BandCoefs& coefs,
                     double* __restrict p, double* __restrict q, double* __restrict y) {
      const double* __restrict a1 = coefs.a1;
      const double* __restrict a2 = coefs.a2;
      const double* __restrict a3 = coefs.a3;
      for (int b = 0; b < kBands; ++b) {
        const double v3 = (perBand ? perBand[b] : x) - q[b];
        const double v1 = a1[b] * p[b] + a2[b] * v3;
        const double v2 = q[b] + a2[b] * p[b] + a3[b] * v3;
        p[b] = 2 * v1 - p[b];
        q[b] = 2 * v2 - q[b];
        y[b] = v1 * (1 / kBandQ);
      }
    }
  };

  // Roughly how the ear weighs sound: less rumble, more of the upper middle.
  struct EarWeight {
    gs::SVF low, high;

    void setRate(double sampleRate) {
      low.set(120, 0.6, sampleRate);
      high.set(1600, 0.6, sampleRate);
    }
    double tick(double x) {
      const double v = low.tick(x).high;
      return v + 0.6 * high.tick(v).high;
    }
    void dropTraces() {
      for (double* state : {&low.s1, &low.s2, &high.s1, &high.s2})
        dropTrace(*state);
    }
  };

  // The loudness of every band of a sound that is always running, for levelling it.
  struct BandLevels {
    double sum[kBands] = {};
    double power[kBands] = {};

    void add(const double* y) {
      for (int b = 0; b < kBands; ++b)
        sum[b] += y[b] * y[b];
    }
    // The gain that brings a band to a level of 1. A band with no note in it stays quiet.
    double gainFor(int band, double floor, double fast, double slow) {
      const double mean = sum[band] / kControlEvery;
      sum[band] = 0;
      power[band] += (mean > power[band] ? fast : slow) * (mean - power[band]);
      dropTrace(power[band]);
      return 1 / std::sqrt(std::max(power[band], floor));
    }
  };

  // What makes the four voices different. Changing voice slides from one set to the other.
  struct Timbre {
    double octave;   // in semitones
    double detune;   // in cents
    double vibrato;  // in cents
    double unison;   // level of the extra singers
    double rough;    // depth of the growl
    double tilt;     // decibels per octave
    double speed;    // how fast the bands move, against the others
  };
  // clang-format off
  static constexpr Timbre kTimbres[4] = {
    //  oct  detune vib uni  rough tilt  speed
    {   0,   2.5,   0,  0.0, 0.0,  0.3,  1.0},    // Robot
    {   0,   10,    9,  0.8, 0.0,  0.0,  1.0},    // Choir
    {  12,   5,     4,  0.5, 0.0,  0.8,  0.45},   // Glass
    { -12,   16,    0,  0.7, 0.55, -0.3, 1.0},    // Growl
  };
  // clang-format on

  // ---- Small helpers ----

  template <class Number>
  static Number foldIntoRange(Number note) {
    while (note > kTopNote)
      note -= 12;
    while (note < kBottomNote)
      note += 12;
    return note;
  }

  // Numbers that fade towards zero for ever become very slow to work with. Nothing this small
  // can be heard, so call it zero.
  static void dropTrace(double& v) {
    if (std::abs(v) < 1e-18)
      v = 0;
  }

  static double clean(double x) { return std::isfinite(x) ? std::clamp(x, -8.0, 8.0) : 0.0; }

  static int choice(const double* params, int i) {
    return std::clamp(int(params[i] + 0.5), 0, int(kParams[i].max));
  }

  static Notes chosenNotes(const double* params) {
    return notesFor(choice(params, kKey), choice(params, kScale), choice(params, kChord),
                    choice(params, kOctave));
  }

  static OutputLevels outputLevels(const double* params) {
    const double mix = params[kMix] / 100;
    const double dry = mix >= 1 ? 0 : std::cos(0.5 * gs::kPi * mix);
    return {std::sin(0.5 * gs::kPi * mix), dry, gs::dbToGain(params[kOutput])};
  }

  double perSample(double seconds) const { return 1 - std::exp(-1 / (seconds * mSampleRate)); }
  double perControl(double seconds) const {
    return 1 - std::exp(-kControlEvery / (seconds * mSampleRate));
  }

  void glide(double& v, double target) const {
    v += mKnobGlide * (target - v);
    if (std::abs(target - v) < 1e-9)
      v = target;
  }

  double whiteNoise() {
    mRandom ^= mRandom << 13;
    mRandom ^= mRandom >> 17;
    mRandom ^= mRandom << 5;
    return (mRandom & 0xFFFFFFu) / double(0x800000) - 1;
  }

  // Corners are rounded off (polyBLEP), so high notes do not whistle.
  static double saw(double& phase, double step) {
    phase += step;
    if (phase >= 1)
      phase -= 1;
    double y = 2 * phase - 1;
    if (phase < step) {
      const double t = phase / step;
      y -= t + t - t * t - 1;
    } else if (phase > 1 - step) {
      const double t = (phase - 1) / step;
      y -= t * t + t + t + 1;
    }
    return y;
  }

  // ---- Getting ready ----

  void setTimes() {
    mLoudUp = perSample(0.004);
    mLoudDown = perSample(0.045);
    mAverage = perSample(0.25);
    mLimitRecover = perSample(0.12);
    mPeakFade = 1 - perSample(0.2);
    mVoiceLevelUp = perSample(0.03);
    mVoiceLevelFade = std::pow(10.0, -0.5 / 10 / mSampleRate);  // half a decibel a second
    mSidesAverage = perSample(0.02);
    mLevelFast = perControl(0.012);
    mLevelSlow = perControl(0.15);
    mKnobGlide = perControl(0.02);
    mMatchDown = perControl(0.03);
    mMatchUp = perControl(0.25);
    mWet.setTime(0.02, mSampleRate);
    mDry.setTime(0.02, mSampleRate);
    mVolume.setTime(0.02, mSampleRate);
    mEarIn.setRate(mSampleRate);
    mEarOut.setRate(mSampleRate);
  }

  void layOutBands() {
    for (int b = 0; b < kBands; ++b) {
      mBandHz[b] = kLowestBand * std::pow(kHighestBand / kLowestBand, b / double(kBands - 1));
      mVoiceCoefs.tune(b, std::min(mBandHz[b], 0.45 * mSampleRate), mSampleRate);
    }
  }

  void spreadPhases() {
    for (int i = 0; i < kMaxNotes; ++i) {
      for (int k = 0; k < kSaws; ++k) {
        mPhase[i][k] = std::fmod(0.137 + 0.618034 * (i * kSaws + k), 1.0);
      }
    }
  }

  // Runs the chord for a moment before the song starts, so that the first word is not lost.
  void settleChord() {
    double params[kNumParams];
    for (int i = 0; i < kNumParams; ++i)
      params[i] = kParams[i].def;
    prime(params);
    const int samples = int(0.12 * mSampleRate);
    for (int i = 0; i < samples; ++i) {
      tick(params, true);
      sing(0, true);
    }
    mPrimed = false;
  }

  // Starts with every knob where it is, not gliding there.
  void prime(const double* params) {
    const OutputLevels levels = outputLevels(params);
    mWet.snap(levels.wet);
    mDry.snap(levels.dry);
    mVolume.snap(levels.volume);
    mClarity = params[kClarity] / 100;
    mFormant = params[kFormant];
    mBrightness = params[kBright] / 100;
    mWidth = params[kWidth] / 100;
    mSideLevel = 0.8 * mWidth;
    mTimbre = kTimbres[choice(params, kVoice)];
    const Notes notes = chosenNotes(params);
    for (int i = 0; i < kMaxNotes; ++i) {
      const bool isOn = i < notes.count;
      mPitch[i] = notes.note[isOn ? i : 0];
      mNoteLevel[i] = isOn ? 1 : 0;
    }
    mPrimed = true;
  }

  // ---- Every 16 samples ----

  void tick(const double* params, bool stereo) {
    if (mUntilControl == 0) {
      mUntilControl = kControlEvery;
      control(params, stereo);
    }
    --mUntilControl;
  }

  void control(const double* params, bool stereo) {
    followKnobs(params);
    moveNotes(chosenNotes(params), kTimbres[choice(params, kVoice)].octave);
    tuneChordBands();
    shapeBands(stereo);
    moveGate();
    matchLoudness();
    chooseMidOrSide();
    dropTraces();
  }

  void followKnobs(const double* params) {
    glide(mClarity, params[kClarity] / 100);
    glide(mBrightness, params[kBright] / 100);
    glide(mWidth, params[kWidth] / 100);
    glide(mFormant, params[kFormant]);
    if (std::abs(mFormant - params[kFormant]) <= 1e-4)
      mFormant = params[kFormant];

    const Timbre& target = kTimbres[choice(params, kVoice)];
    glide(mTimbre.octave, target.octave);
    glide(mTimbre.detune, target.detune);
    glide(mTimbre.vibrato, target.vibrato);
    glide(mTimbre.unison, target.unison);
    glide(mTimbre.rough, target.rough);
    glide(mTimbre.tilt, target.tilt);
    glide(mTimbre.speed, target.speed);
  }

  // A change of chord slides over in a moment, so it cannot click.
  void moveNotes(const Notes& notes, double octave) {
    static constexpr double kSpread[kSaws] = {0, -1, 0.9, -0.55, 0.6};
    static constexpr double kVibratoHz[kSaws] = {4.6, 5.1, 5.5, 4.9, 5.3};
    // Every wobble fits a whole number of times into 100 seconds, so starting again is smooth.
    mSeconds += kControlEvery / mSampleRate;
    if (mSeconds >= 100)
      mSeconds -= 100;

    for (int i = 0; i < kMaxNotes; ++i) {
      const bool isOn = i < notes.count;
      glide(mNoteLevel[i], isOn ? 1 : 0);
      if (isOn)
        glide(mPitch[i], foldIntoRange(notes.note[i] + octave));
      for (int k = 0; k < kSaws; ++k) {
        const double turns = kVibratoHz[k] * mSeconds + 0.31 * k + 0.17 * i;
        const double wobble = mTimbre.vibrato * std::sin(2 * gs::kPi * turns);
        const double cents = kSpread[k] * mTimbre.detune + wobble + 0.7 * i;
        mStep[i][k] = 440 * std::exp2((mPitch[i] - 69 + 0.01 * cents) / 12) / mSampleRate;
      }
    }
    const double growl = 0.5 + 0.5 * std::sin(2 * gs::kPi * 31 * mSeconds);
    mGrowlLevel = 1 - mTimbre.rough * growl;
  }

  // Formant slides the bands of the chord away from the bands of the voice.
  void tuneChordBands() {
    if (mFormant == mTunedFormant)
      return;
    mTunedFormant = mFormant;
    mShift = std::exp2(mFormant / 12);
    for (int b = 0; b < kBands; ++b) {
      const double hz = std::min(mBandHz[b] * mShift, 0.42 * mSampleRate);
      mChordCoefs.tune(b, hz, mSampleRate);
    }
  }

  void shapeBands(bool stereo) {
    const double hiss = hissiness();
    const double followHz = (9 + 42 * mClarity) * mTimbre.speed;
    for (int b = 0; b < kBands; ++b) {
      const double bandFollowHz = followHz * (0.8 + 0.5 * b / kBands);
      mFollow[b] = 1 - std::exp(-2 * gs::kPi * bandFollowHz / mSampleRate);

      const double floor = 0.012 * std::min(1.0, 65 / (mBandHz[b] * mShift));
      const double chordGain = mChordLevels.gainFor(b, floor, mLevelFast, mLevelSlow);
      const double noiseGain = mNoiseLevels.gainFor(b, 1e-6, mLevelFast, mLevelSlow);
      const double sideGain = mSideLevels.gainFor(b, floor, mLevelFast, mLevelSlow);
      mSideGain[b] = stereo ? sideGain / chordGain : 0;

      // Neighbouring bands overlap best with alternate signs.
      const double sign = b % 2 ? -1 : 1;
      const double level = std::sqrt(mVoicePower[b]) * colour(mBandHz[b] * mShift) * sign;
      const double breath = breathShare(mBandHz[b], hiss);
      const double tone = level * std::sqrt(1 - breath * breath);
      mToneStep[b] = (tone * chordGain - mTone[b]) / kControlEvery;
      mNoiseStep[b] = (level * breath * noiseGain - mNoise[b]) / kControlEvery;
    }
    const double sideTarget = stereo ? 0.8 * mWidth : 0;
    mSidePower = sideTarget * sideTarget;
    mSideLevel += 0.2 * (sideTarget - mSideLevel);
  }

  // 1 for "s" and "t", which are nearly all highs, and 0 for sung notes, which are nearly all lows.
  double hissiness() const {
    double lows = 0;
    double highs = 0;
    for (int b = 0; b < kBands; ++b)
      (mBandHz[b] < 2000 ? lows : highs) += mVoicePower[b];
    return gs::smoothstep((highs / (lows + 1e-14) - 0.3) / 1.2);
  }

  // How loud Brightness and the kind of voice make one part of the sound.
  double colour(double hz) const {
    const double knob = mBrightness - 0.5;
    const double slope = (knob < 0 ? 12 : 5) * knob + mTimbre.tilt;  // decibels per octave
    const double octaves = std::log2(hz / 1000);
    const double db = slope * (octaves > 0 ? octaves : 0.5 * octaves);
    double gain = gs::dbToGain(std::clamp(db, -30.0, 9.0));
    // Formant can push bands very high, where they would only be piercing.
    gain *= std::min(1.0, 9000 / hz);
    gain *= 1 - gs::smoothstep((hz - 12000) / 3500);
    return gain;
  }

  // How much of a band is air instead of note.
  double breathShare(double hz, double hiss) const {
    const double high = gs::smoothstep(std::log2(hz / 1200) / 1.6);
    const double whileSinging = 0.55 * mClarity * mClarity * mClarity * (0.35 + 0.65 * high);
    const double consonant = std::min(1.0, 1.8 * mClarity) * hiss * (0.45 + 0.55 * high);
    return std::max(whileSinging, consonant);
  }

  // Fades away in the gaps. A gap is measured against how loud this voice has been, so any
  // recording level works, and room noise falls three times as fast as it otherwise would.
  void moveGate() {
    const double gap = std::max(kNeverAVoice, mVoiceLevel * kGapBelowVoice);
    const double target = mLoudness < gap ? mLoudness / gap : 1.0;
    if (target < 1e-12 && mGate < 1e-12)
      mGate = 0;
    mGateStep = target < 1e-12 && mGate == 0 ? 0 : (target - mGate) / kControlEvery;
    mPlayhead = mLoudness > gap ? strongestPart() : -1;
  }

  double strongestPart() const {
    double total = 0;
    double weighted = 0;
    for (int b = 0; b < kBands; ++b) {
      const double weight = mVoicePower[b] * mBandHz[b];
      total += weight;
      weighted += weight * b;
    }
    const double place = weighted / total / (kBands - 1);
    const double hz = kLowestBand * mShift * std::pow(kHighestBand / kLowestBand, place);
    return gs::clamp01(std::log(hz / 100) / std::log(100.0));
  }

  // Matches the loudness of the voice, slowly and by a limited amount.
  void matchLoudness() {
    const double difference = std::sqrt((mPowerIn + 1e-10) / (mPowerOut + 1e-10));
    const double target = std::clamp(difference, 0.3, 1.8);
    mMatch += (target < mMatch ? mMatchDown : mMatchUp) * (target - mMatch);
    mMatchStep = (mMatch * kMakeUp - mMatchGain) / kControlEvery;
  }

  // Left and right added together cancel out when one is upside down. Then the difference
  // between them holds the voice, so move over to that. Waits in silence, so that the next
  // word starts in the right place.
  void chooseMidOrSide() {
    const double total = mMidPower + mDifferencePower;
    if (total > kNeverAVoice) {
      const double midShare = mMidPower / total;
      mUseDifferenceTarget = 1 - gs::smoothstep((midShare - 0.06) / 0.19);
    }
    glide(mUseDifference, mUseDifferenceTarget);
  }

  void dropTraces() {
    mEarIn.dropTraces();
    mEarOut.dropTraces();
    dropTrace(mWet.y);
    dropTrace(mDry.y);
    dropTrace(mDryPeak);
    dropTrace(mLoudness);
    dropTrace(mVoiceLevel);
    dropTrace(mPowerIn);
    dropTrace(mPowerOut);
    dropTrace(mMidPower);
    dropTrace(mDifferencePower);
    dropTrace(mSideLevel);
  }

  // ---- Every sample ----

  double foldToMono(const Pair& dry) {
    const double mid = 0.5 * (dry.left + dry.right);
    const double difference = 0.5 * (dry.left - dry.right);
    mMidPower += mSidesAverage * (mid * mid - mMidPower);
    mDifferencePower += mSidesAverage * (difference * difference - mDifferencePower);
    return mid + mUseDifference * (difference - mid);
  }

  // How loud the voice is to the ear, now and over the last while.
  void listen(double voice) {
    const double heard = mEarIn.tick(voice);
    const double power = heard * heard;
    mLoudness += (power > mLoudness ? mLoudUp : mLoudDown) * (power - mLoudness);
    if (mLoudness > mVoiceLevel) {
      mVoiceLevel += mVoiceLevelUp * (mLoudness - mVoiceLevel);
    } else {
      mVoiceLevel *= mVoiceLevelFade;
    }
    mGate += mGateStep;
    mMatchGain += mMatchStep;
    mPowerIn += mAverage * (power * mGate * mGate - mPowerIn);
  }

  MidSide playChord(bool stereo) {
    MidSide chord;
    for (int i = 0; i < kMaxNotes; ++i) {
      if (mNoteLevel[i] <= 1e-4)
        continue;
      double* phase = mPhase[i];
      const double* step = mStep[i];
      const double extra = saw(phase[1], step[1]) + saw(phase[2], step[2]);
      chord.mid += mNoteLevel[i] * (saw(phase[0], step[0]) + mTimbre.unison * extra);
      if (stereo) {
        chord.side += mNoteLevel[i] * (saw(phase[3], step[3]) - saw(phase[4], step[4]));
      }
    }
    chord.mid *= mGrowlLevel;
    chord.side *= mGrowlLevel;
    return chord;
  }

  void followVoice(double voice) {
    mVoiceBands.tick(voice, mVoiceCoefs);
    for (int b = 0; b < kBands; ++b) {
      const double power = mVoiceBands.out[b] * mVoiceBands.out[b];
      mVoicePowerFirst[b] += mFollow[b] * (power - mVoicePowerFirst[b]);
      mVoicePower[b] += mFollow[b] * (mVoicePowerFirst[b] - mVoicePower[b]);
    }
    for (int b = 0; b < kBands; ++b) {
      mTone[b] += mToneStep[b];
      mNoise[b] += mNoiseStep[b];
    }
  }

  MidSide sing(double voice, bool stereo) {
    const MidSide chord = playChord(stereo);
    const double noise = whiteNoise();
    followVoice(voice + 1e-9 * noise);  // a trace of noise keeps the filters from slowing down
    mChordBands.tick(chord.mid, mChordCoefs);
    mNoiseBands.tick(noise, mChordCoefs);
    mChordLevels.add(mChordBands.out);
    mNoiseLevels.add(mNoiseBands.out);

    MidSide robots;
    for (int b = 0; b < kBands; ++b) {
      robots.mid += mChordBands.out[b] * mTone[b] + mNoiseBands.out[b] * mNoise[b];
    }
    if (!stereo)
      return robots;

    mSideBands.tick(chord.side, mChordCoefs);
    mSideLevels.add(mSideBands.out);
    for (int b = 0; b < kBands; ++b) {
      robots.side += mSideBands.out[b] * mTone[b] * mSideGain[b];
    }
    robots.side *= mSideLevel;
    return robots;
  }

  Pair levelled(MidSide robots) {
    robots.mid *= mGate;
    robots.side *= mGate;
    const double heard = mEarOut.tick(robots.mid);
    mPowerOut += mAverage * (heard * heard * (1 + mSidePower) - mPowerOut);
    robots.mid *= mMatchGain;
    robots.side *= mMatchGain;
    return {robots.mid + robots.side, robots.mid - robots.side};
  }

  Pair mixed(Pair dry, const Pair& robots, const OutputLevels& levels, bool stereo) {
    const double wetLevel = mWet.next(levels.wet);
    const double dryLevel = mDry.next(levels.dry);
    const double volume = mVolume.next(levels.volume);
    dry.left *= dryLevel;
    dry.right *= dryLevel;
    const Pair sum = {robots.left * wetLevel + dry.left, robots.right * wetLevel + dry.right};

    // The ceiling rises for a loud real voice, so the limiter never touches it on its own.
    const double dryPeak = std::max(std::abs(dry.left), std::abs(dry.right));
    mDryPeak = std::max(dryPeak, mDryPeak * mPeakFade);
    const double ceiling = std::max(kCeiling, mDryPeak);
    const double peak = std::max(std::abs(sum.left), stereo ? std::abs(sum.right) : 0.0);
    mLimit += mLimitRecover * (1 - mLimit);
    if (peak * mLimit > ceiling)
      mLimit = ceiling / peak;
    return {sum.left * mLimit * volume, sum.right * mLimit * volume};
  }

  // ---- State ----

  double mSampleRate = 44100;
  bool mPrimed = false;
  int mUntilControl = 0;
  std::uint32_t mRandom = 0x2545F491u;

  // Speeds, worked out from the sample rate.
  double mLoudUp = 0, mLoudDown = 0, mAverage = 0, mLimitRecover = 0, mPeakFade = 0;
  double mVoiceLevelUp = 0, mVoiceLevelFade = 1, mSidesAverage = 0;
  double mLevelFast = 0, mLevelSlow = 0, mKnobGlide = 0, mMatchDown = 0, mMatchUp = 0;

  // Knobs, gliding.
  double mClarity = 0.6, mFormant = 0, mBrightness = 0.6, mWidth = 0.5;
  Timbre mTimbre = kTimbres[kChoir];
  gs::Smoother mWet, mDry, mVolume;

  // The chord.
  double mPhase[kMaxNotes][kSaws] = {}, mStep[kMaxNotes][kSaws] = {};
  double mPitch[kMaxNotes] = {}, mNoteLevel[kMaxNotes] = {};
  double mSeconds = 0, mGrowlLevel = 1;

  // The bands.
  BandCoefs mVoiceCoefs, mChordCoefs;
  BandFilters mVoiceBands, mChordBands, mSideBands, mNoiseBands;
  BandLevels mChordLevels, mSideLevels, mNoiseLevels;
  double mBandHz[kBands] = {}, mFollow[kBands] = {};
  double mVoicePowerFirst[kBands] = {}, mVoicePower[kBands] = {};
  double mTone[kBands] = {}, mToneStep[kBands] = {};
  double mNoise[kBands] = {}, mNoiseStep[kBands] = {};
  double mSideGain[kBands] = {};
  double mShift = 1, mTunedFormant = 1e9;
  double mSideLevel = 0, mSidePower = 0;

  // Following the voice, and loudness.
  double mMidPower = 0, mDifferencePower = 0, mUseDifference = 0, mUseDifferenceTarget = 0;
  EarWeight mEarIn, mEarOut;
  double mLoudness = 0, mVoiceLevel = 0, mGate = 0, mGateStep = 0;
  double mPowerIn = 0, mPowerOut = 0, mMatch = 1, mMatchGain = 1, mMatchStep = 0;
  double mLimit = 1, mDryPeak = 0, mPlayhead = -1;
};
using PluginDSP = RobotChoirDSP;
