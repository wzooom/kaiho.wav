// One note of a chord: its oscillators, filters and envelopes.
#pragma once
#include "gs.h"

namespace easychords {

enum Sound { kSupersaw, kPad, kPluck, kGlass, kNumSounds };

constexpr int kFilterInterval = 16;  // samples between filter updates

// An attack aims past full level, 1, so that it gets there at a set time.
constexpr double kAttackAim = 1.25;

// What all voices share at the moment.
struct VoiceSettings {
  double sampleRate = 44100;
  double attackCoef = 1;     // per sample
  double releaseFactor = 0;  // per sample
  double bendRatio = 1;      // pitch wheel, as a frequency ratio
  double brightness = 0;     // 0..1
};

// Repeatable random numbers, so that a song sounds the same every time it is played.
class Random {
public:
  // From 0 up to but not including 1.
  double next() {
    mState ^= mState << 13;
    mState ^= mState >> 17;
    mState ^= mState << 5;
    return (mState & 0xFFFFFFu) / double(0x1000000);
  }

private:
  std::uint32_t mState = 0x2545F491u;
};

// A note to be played.
struct Note {
  bool fromSong = false;  // began while the song was playing, so it ends when the song stops
  bool isBass = false;
  int key = 0;  // the key that was pressed, not the note that sounds
  int sound = 0;
  int delay = 0;   // samples until it starts, for Strum
  long press = 0;  // counts key presses, so that newer notes have higher numbers
  double hz = 0;
  double level = 0;  // for the chord's size
  double touch = 1;  // for how hard the key was pressed
};

// How long a held note takes to fade to 37%. The first two sounds do not fade.
inline double decaySeconds(int sound, bool isBass) {
  switch (sound) {
    case kPluck:
      return isBass ? 0.6 : 0.42;
    case kGlass:
      return isBass ? 1.4 : 1.1;
    default:
      return 1e9;
  }
}

// ---- Oscillators. Phases are in turns: 1 is a whole cycle. ----

inline double sine(double turns) {  // for turns above -8
  // Fold onto the quarter cycles either side of zero, where a short Taylor series is exact enough.
  turns -= 0.25;
  const int nearestTurn = int(turns + 8.5) - 8;
  turns = 0.25 - std::abs(turns - nearestTurn);
  const double x = 2 * gs::kPi * turns;
  const double x2 = x * x;
  return x * (1 + x2 * (-1.0 / 6 + x2 * (1.0 / 120 + x2 * (-1.0 / 5040 + x2 / 362880))));
}

inline void advancePhase(double& phase, double step) {
  phase += step;
  if (phase >= 1)
    phase -= 1;
}

inline double saw(double& phase, double step) {
  advancePhase(phase, step);
  double out = 2 * phase - 1;
  // PolyBLEP: round off the jump, so that high notes do not whistle.
  if (phase < step) {
    const double t = phase / step;
    out -= t + t - t * t - 1;
  } else if (phase > 1 - step) {
    const double t = (phase - 1) / step;
    out -= t * t + t + t + 1;
  }
  return out;
}

// The voices added together over one stretch of samples.
struct Mix {
  double left[kFilterInterval] = {};
  double right[kFilterInterval] = {};
  double load[kFilterInterval] = {};  // power of the voices, before their sound is made
};

class Voice {
public:
  bool isOn() const { return mOn; }
  bool isHeld() const { return mHeld; }
  bool isOnPedal() const { return mOnPedal; }
  bool isWaiting() const { return mNote.delay > 0; }  // for its turn in a strum
  const Note& note() const { return mNote; }

  // How loud it is now, to find the voice that will be missed least.
  double loudness() const { return mEnvelope * mDecay * mCutGain * mNote.level; }

  void start(const Note& note, const VoiceSettings& settings, Random& random) {
    // Detuning of each oscillator, in cents.
    static constexpr double kDetune[kNumSounds][kOscillators] = {
        {0, -15.5, -10, -5, 5.5, 10.5, 16},
        {0, -8, -3, 3.4, 7.6, 0, 0},
        {0, -6, 6.4, 0, 0, 0, 0},
        {-2.5, 2.5, 0, 0, 0, 0, 0},
    };
    *this = Voice{};
    mOn = true;
    mHeld = true;
    mNote = note;
    mPhaseStep = note.hz / settings.sampleRate;
    for (int i = 0; i < kOscillators; ++i) {
      mDetune[i] = note.isBass ? 1 : std::pow(2.0, kDetune[note.sound][i] / 1200);
      mPhase[i] = random.next();
    }
    if (note.sound == kGlass)
      mPhase[1] = mPhase[0];  // both ears start together
    mSweep = random.next();

    const double sr = settings.sampleRate;
    const double highNote = std::pow(kMiddleCHz / note.hz, 0.3);  // high strings ring for less time
    const double pluckSeconds = note.sound == kSupersaw ? 0.18 : 0.13 * highNote;
    const double decay = decaySeconds(note.sound, note.isBass) * highNote;
    mDecayFactor = 1 - gs::onePoleCoef(decay, sr);
    mPluckFactor = 1 - gs::onePoleCoef(pluckSeconds, sr);
    mChimeFactor = 1 - gs::onePoleCoef(0.3 * highNote, sr);
    updateFilters(settings);
  }

  // Lets go of the note, which then fades out. One still waiting to be strummed never starts.
  void release() {
    if (isWaiting()) {
      stop();
      return;
    }
    mHeld = false;
    mOnPedal = false;
  }

  void holdWithPedal() { mOnPedal = true; }

  // Fades out quickly, whatever the release time. `step` is the change in gain per sample.
  void cut(double step) {
    if (!mOn)
      return;
    release();
    if (!mOn)
      return;
    mCutting = true;
    mCutStep = std::max(mCutStep, step);
  }

  void stop() { *this = Voice{}; }

  // Call once every kFilterInterval samples.
  void updateFilters(const VoiceSettings& settings) {
    const double sr = settings.sampleRate;
    const double bright = settings.brightness;
    const double hz = mPhaseStep * sr * settings.bendRatio;
    if (mNote.isBass) {
      mFilter[0].set(std::max(hz * 1.5, 220 * std::exp2(3 * bright)), 0.6, sr);
      return;
    }

    const double pitch = std::sqrt(hz / kMiddleCHz);  // higher notes need a more open filter
    switch (mNote.sound) {
      case kSupersaw:
        setFilters(520 * std::exp2(4.6 * bright + 0.8 * mPluck) * pitch, 0.7, hz, sr);
        break;
      case kPad:
        advancePhase(mSweep, kSweepHz * kFilterInterval / sr);
        setFilters(260 * std::exp2(4.4 * bright + 0.3 * sine(mSweep)) * pitch, 0.55, hz, sr);
        break;
      case kPluck:
        setFilters(260 * std::exp2(2.2 * bright + (1.0 + 2.6 * bright) * mPluck) * pitch, 0.95, hz,
                   sr);
        break;
      default:  // Glass has no filter. Less modulation makes it darker instead.
        mModulation =
            (0.10 + 1.3 * bright) * (0.3 + 0.7 * mChime) / (2 * gs::kPi) / std::max(1.0, pitch);
        mSparkle = hz * 4 < 0.4 * sr ? 0.32 * bright * mChime * mChime : 0;
        break;
    }
  }

  // Adds samples `from` up to `to` to the mix. Returns where it got to, which is before `to` if
  // the note came to its end.
  int render(Mix& mix, int from, int to, const VoiceSettings& settings) {
    const int waited = std::min(mNote.delay, to - from);
    mNote.delay -= waited;

    const double step = mPhaseStep * settings.bendRatio;
    for (int i = from + waited; i < to; ++i) {
      if (!advanceEnvelopes(settings))
        return i;
      const double cutGain = mCutGain < 1 ? gs::smoothstep(mCutGain) : 1.0;
      const double level = mEnvelope * mDecay * cutGain * mNote.level;
      mix.load[i] += level * level;

      const Stereo sound = nextSample(step);
      const double gain = level * mNote.touch;
      mix.left[i] += sound.left * gain;
      mix.right[i] += sound.right * gain;
    }
    return to;
  }

private:
  static constexpr int kOscillators = 7;
  static constexpr double kMiddleCHz = 262;
  static constexpr double kSweepHz = 0.21;  // the pad's filter slowly opens and closes

  struct Stereo {
    double left, right;
  };

  // Moves every envelope on by one sample. Returns false once the note has ended.
  bool advanceEnvelopes(const VoiceSettings& settings) {
    if (!mHeld) {
      mEnvelope *= settings.releaseFactor;
    } else if (!mAttackDone) {
      mEnvelope += settings.attackCoef * (kAttackAim - mEnvelope);
      if (mEnvelope >= 1) {
        mEnvelope = 1;
        mAttackDone = true;
      }
    }
    if (mCutting)
      mCutGain -= mCutStep;
    if (mCutGain <= 0)
      return false;

    const bool attacking = mHeld && !mAttackDone;
    if (attacking)
      return true;
    mDecay *= mDecayFactor;
    mPluck *= mPluckFactor;
    mChime *= mChimeFactor;
    return mEnvelope * mDecay >= kSilence;
  }

  Stereo nextSample(double step) {
    if (mNote.isBass)
      return nextBass(step);
    switch (mNote.sound) {
      case kSupersaw:
        return nextSupersaw(step);
      case kPad:
        return nextPad(step);
      case kPluck:
        return nextPluck(step);
      default:
        return nextGlass(step);
    }
  }

  Stereo nextBass(double step) {
    advancePhase(mPhase[0], step);
    const double sub = 0.62 * sine(mPhase[0]);
    const double buzz = mFilter[0].tick(0.35 * saw(mPhase[1], step)).low;
    return {sub + buzz, sub + buzz};
  }

  Stereo nextSupersaw(double step) {
    static constexpr double kLeft[kOscillators] = {0.62, 0.62, 0.14, 0.42, 0.24, 0.55, 0.05};
    static constexpr double kRight[kOscillators] = {0.62, 0.05, 0.55, 0.24, 0.42, 0.14, 0.62};
    double left = 0;
    double right = 0;
    for (int i = 0; i < kOscillators; ++i) {
      const double s = saw(mPhase[i], step * mDetune[i]);
      left += kLeft[i] * s;
      right += kRight[i] * s;
    }
    return filtered(left, right);
  }

  Stereo nextPad(double step) {
    advancePhase(mPhase[0], step);
    const double middle = 0.5 * sine(mPhase[0]);
    const double saw1 = detunedSaw(1, step);
    const double saw2 = detunedSaw(2, step);
    const double saw3 = detunedSaw(3, step);
    const double saw4 = detunedSaw(4, step);
    return filtered(middle + 0.6 * saw1 + 0.2 * saw2 + 0.5 * saw3 + 0.1 * saw4,
                    middle + 0.1 * saw1 + 0.5 * saw2 + 0.2 * saw3 + 0.6 * saw4);
  }

  Stereo nextPluck(double step) {
    const double fundamental = saw(mPhase[0], step);
    const double octaveUp = saw(mPhase[3], 2 * step);
    const double middle = 0.75 * fundamental + 0.25 * octaveUp;
    const double saw1 = detunedSaw(1, step);
    const double saw2 = detunedSaw(2, step);
    return filtered(middle + 0.6 * saw1 + 0.15 * saw2, middle + 0.15 * saw1 + 0.6 * saw2);
  }

  Stereo nextGlass(double step) {
    advancePhase(mPhase[0], step * mDetune[0]);
    advancePhase(mPhase[1], step * mDetune[1]);
    return {glassTone(mPhase[0]), glassTone(mPhase[1])};
  }

  // A sine whose phase is moved by another an octave up, with a bell two octaves up.
  double glassTone(double phase) const {
    return sine(phase + mModulation * sine(2 * phase)) + mSparkle * sine(4 * phase);
  }

  double detunedSaw(int i, double step) { return saw(mPhase[i], step * mDetune[i]); }

  Stereo filtered(double left, double right) {
    return {mFilter[0].tick(left).low, mFilter[1].tick(right).low};
  }

  // Sets both filters to the same cutoff, always above the note itself.
  void setFilters(double cutoff, double q, double noteHz, double sr) {
    const double highest = std::min(14000.0, 0.4 * sr);
    mFilter[0].set(std::min(highest, std::max(cutoff, 1.3 * noteHz)), q, sr);
    // Working out a filter is slow, so the second one copies the first and keeps its own sound.
    gs::SVF right = mFilter[0];
    right.s1 = mFilter[1].s1;
    right.s2 = mFilter[1].s2;
    mFilter[1] = right;
  }

  static constexpr double kSilence = 1e-4;  // -80 dB

  Note mNote;
  bool mOn = false;
  bool mHeld = false;     // by a key or the pedal
  bool mOnPedal = false;  // its key is up, and the pedal holds it
  bool mAttackDone = false;
  bool mCutting = false;

  // Gains, from 0 to 1.
  double mEnvelope = 0;  // attack and release
  double mDecay = 1;     // fades a held note, for sounds that do
  double mPluck = 1;     // opens the filter at the start of a note
  double mChime = 1;     // glass keys start brighter
  double mCutGain = 1;   // fades out a voice that is needed for something else

  // How the gains change per sample.
  double mDecayFactor = 1;
  double mPluckFactor = 1;
  double mChimeFactor = 1;
  double mCutStep = 0;

  double mPhaseStep = 0;  // turns per sample, before detuning and the pitch wheel
  double mPhase[kOscillators] = {};
  double mDetune[kOscillators] = {};  // frequency ratios
  double mSweep = 0;                  // phase of the pad's filter sweep
  double mModulation = 0;             // glass: how much one sine moves the other's phase, in turns
  double mSparkle = 0;                // glass: level of the bell
  gs::SVF mFilter[2];                 // left and right
};

}  // namespace easychords
