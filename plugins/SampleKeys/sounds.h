#pragma once
#include "gs.h"
#include <vector>

// The built-in sounds, each made here by a short recipe. Nothing in this file is a recording.
//
// To add a recorded sound: write a maker that copies the recording into a Clip at kStoredRate
// (one or two channels, content below about 16 kHz), then add its name to kSoundNames and a row
// to kSounds. Loudness is measured when the sounds are stored, so trimDb is only for taste.
namespace samplekeys {

constexpr double kStoredRate = 44100;  // whatever rate the host uses

struct Clip {
  std::vector<float> channel[2];

  Clip(int channels, double seconds) {
    for (int c = 0; c < channels; ++c)
      channel[c].assign(std::size_t(seconds * kStoredRate), 0.0f);
  }
  int channels() const { return channel[1].empty() ? 1 : 2; }
  int frames() const { return int(channel[0].size()); }
};

struct SoundInfo {
  Clip (*make)();
  int originalKey;  // the key that plays it exactly as stored
  // How often the waveform repeats. For a chord, the time after which all its notes line up
  // again. Zero means unknown: every small shift is tried instead.
  double cycleSeconds;
  double searchSeconds;  // how far to look for a good place to join
  double onsetSeconds;   // the attack, which is never cut into
  double driftSeconds;   // how far reading may stray from normal time
  double fadeSeconds;    // how long each join takes
  double trimDb;         // loudness by ear, on top of the measured match
};

constexpr const char* kSoundNames[] = {"Supersaw chord", "Supersaw note", "808 bass",
                                       "Pluck",          "Glass key",     "Square lead",
                                       "Noise riser",    "Pitched kick"};
enum { kSupersawChord, kSupersawNote, k808, kPluck, kGlass, kSquare, kRiser, kKick, kNumSounds };

// ---- Building blocks ----
constexpr double kMiddleC = 261.6255653005986;
constexpr double kLowC = kMiddleC / 4;  // C2
constexpr double kHighestOvertone = 15500;

// A repeatable run of random numbers from -1 to 1.
class Dice {
public:
  explicit Dice(std::uint32_t seed) : mState(seed) {}
  double next() {
    mState ^= mState << 13;
    mState ^= mState >> 17;
    mState ^= mState << 5;
    return (mState & 0xFFFFFFu) / double(0x800000) - 1;
  }

private:
  std::uint32_t mState;
};

// One cycle of a waveform, built from its overtones so that none is too high to store.
class Cycle {
public:
  template <class LevelOfOvertone>
  Cycle(double hz, LevelOfOvertone level) : mTable(kSize + 1) {
    const int overtones = int(kHighestOvertone / hz);
    for (int k = 1; k <= overtones; ++k) {
      const double amount = level(k);
      if (amount == 0)
        continue;
      for (int i = 0; i <= kSize; ++i)
        mTable[i] += float(amount * std::sin(2 * gs::kPi * ((k * i) % kSize) / kSize));
    }
  }
  double at(double phase) const {  // phase from 0 to 1
    const double place = phase * kSize;
    const int i = int(place);
    return mTable[i] + (place - i) * (mTable[i + 1] - mTable[i]);
  }

private:
  static constexpr int kSize = 4096;
  std::vector<float> mTable;
};

inline double sawOvertone(int k) {
  return 0.6 / k;
}
inline double squareOvertone(int k) {
  return k % 2 ? 1.2 / k : 0;
}

inline void advance(double& phase, double cycles) {
  phase += cycles;
  if (phase >= 1)
    phase -= 1;
}

// A sound's level as it is played and then fades to nothing by the end of the clip.
inline double fadeAtEnd(double t, double seconds, double fade) {
  return gs::smoothstep((seconds - t) / fade);
}

// ---- Recipes ----
struct SawNote {
  double hz;
  double level;
};

// Seven saws a note, spread across the speakers and slightly out of tune with each other.
template <int N>
Clip supersaw(const SawNote (&notes)[N], double seconds) {
  static constexpr int kSaws = 7;
  static constexpr double kCents[kSaws] = {0, -4, 4.5, -8, 8.5, -12, 12.5};
  static constexpr double kPan[kSaws] = {0.5, 0.3, 0.7, 0.85, 0.15, 0.05, 0.95};
  Clip clip(2, seconds);
  Dice dice(0x1234567u);
  for (const SawNote& note : notes) {
    const Cycle saw(note.hz * 1.01, sawOvertone);
    for (int s = 0; s < kSaws; ++s) {
      const double step = note.hz * std::exp2(kCents[s] / 1200) / kStoredRate;
      const float left = float(note.level * std::sqrt(1 - kPan[s]));
      const float right = float(note.level * std::sqrt(kPan[s]));
      double phase = 0.5 + 0.49 * dice.next();
      for (int i = 0; i < clip.frames(); ++i) {
        const float v = float(saw.at(phase));
        clip.channel[0][i] += left * v;
        clip.channel[1][i] += right * v;
        advance(phase, step);
      }
    }
  }
  return clip;
}

// Bright at first, then settling, like a synth with its filter closing a little.
inline void shapeSupersaw(Clip& clip, double seconds) {
  for (auto& channel : clip.channel) {
    gs::SVF filter;
    for (int i = 0; i < clip.frames(); ++i) {
      const double t = i / kStoredRate;
      if (i % 32 == 0)
        filter.set(5000 + 7000 * std::exp(-t * 5), 0.7, kStoredRate);
      const double level = 0.75 + 0.25 * std::exp(-t * 4);
      channel[i] = float(filter.tick(channel[i]).low * level * fadeAtEnd(t, seconds, 0.15));
    }
  }
}

// Root, fifth, octave and ninth: neither major nor minor, so it fits more songs.
inline Clip makeSupersawChord() {
  static constexpr double kSeconds = 2.4;
  const SawNote notes[] = {
      {kMiddleC / 2, 0.9}, {kMiddleC * 0.75, 0.7}, {kMiddleC, 0.8}, {kMiddleC * 1.125, 0.6}};
  Clip clip = supersaw(notes, kSeconds);
  shapeSupersaw(clip, kSeconds);
  return clip;
}

inline Clip makeSupersawNote() {
  static constexpr double kSeconds = 2.4;
  const SawNote notes[] = {{kMiddleC, 1.0}};
  Clip clip = supersaw(notes, kSeconds);
  shapeSupersaw(clip, kSeconds);
  return clip;
}

// A sine that drops quickly to its note, pushed until it growls.
inline Clip make808() {
  static constexpr double kSeconds = 2.2;
  Clip clip(1, kSeconds);
  double phase = 0;
  for (int i = 0; i < clip.frames(); ++i) {
    const double t = i / kStoredRate;
    const double level = std::exp(-t * 1.1) * fadeAtEnd(t, kSeconds, 0.35);
    const double drive = 1.2 + 1.6 * std::exp(-t * 3);
    clip.channel[0][i] = float(level * std::tanh(drive * std::sin(2 * gs::kPi * phase)));
    advance(phase, kLowC * (1 + 3 * std::exp(-t / 0.012)) / kStoredRate);
  }
  return clip;
}

inline Clip makePluck() {
  static constexpr double kSeconds = 1.2;
  Clip clip(1, kSeconds);
  const Cycle saw(kMiddleC, sawOvertone);
  gs::SVF filter;
  double phase = 0;
  for (int i = 0; i < clip.frames(); ++i) {
    const double t = i / kStoredRate;
    if (i % 32 == 0)
      filter.set(500 + 9000 * std::exp(-t * 14), 1.1, kStoredRate);
    const double level = std::exp(-t * 4.5) * fadeAtEnd(t, kSeconds, 0.3);
    clip.channel[0][i] = float(level * filter.tick(saw.at(phase)).low);
    advance(phase, kMiddleC / kStoredRate);
  }
  return clip;
}

// A few pure overtones, the higher ones dying away sooner, drifting gently from side to side.
inline Clip makeGlass() {
  static constexpr double kSeconds = 3.0;
  struct Overtone {
    int number;
    double level, fall, pan;
  };
  // clang-format off
  static constexpr Overtone kOvertones[] = {
    {1, 1.0, 1.3, 0.0}, {2, 0.35, 2.2, 0.25}, {5, 0.30, 4.0, -0.4}, {9, 0.16, 8.0, 0.5},
    {14, 0.06, 16.0, -0.5}};
  // clang-format on
  Clip clip(2, kSeconds);
  for (const Overtone& overtone : kOvertones) {
    const double turn = 2 * gs::kPi * overtone.number * kMiddleC * 2 / kStoredRate;
    for (int i = 0; i < clip.frames(); ++i) {
      const double t = i / kStoredRate;
      const double level =
          overtone.level * std::exp(-t * overtone.fall) * fadeAtEnd(t, kSeconds, 0.6);
      const double v = level * std::sin(turn * i);
      const double pan = overtone.pan * std::sin(2 * gs::kPi * 0.8 * t);
      clip.channel[0][i] += float(v * (1 - pan));
      clip.channel[1][i] += float(v * (1 + pan));
    }
  }
  return clip;
}

inline Clip makeSquareLead() {
  static constexpr double kSeconds = 2.0;
  Clip clip(1, kSeconds);
  const Cycle square(kMiddleC, squareOvertone);
  gs::SVF filter;
  double phase = 0;
  for (int i = 0; i < clip.frames(); ++i) {
    const double t = i / kStoredRate;
    if (i % 32 == 0)
      filter.set(3500 + 5000 * std::exp(-t * 6), 0.8, kStoredRate);
    const double level = (0.8 + 0.2 * std::exp(-t * 8)) * fadeAtEnd(t, kSeconds, 0.12);
    clip.channel[0][i] = float(level * filter.tick(square.at(phase)).low);
    advance(phase, kMiddleC / kStoredRate);
  }
  return clip;
}

// Noise through a band that climbs from a rumble to a hiss, growing as it goes.
inline Clip makeRiser() {
  static constexpr double kSeconds = 3.0;
  Clip clip(2, kSeconds);
  Dice dice(0x7654321u);
  for (auto& channel : clip.channel) {
    gs::SVF band, softener;
    softener.set(9000, 0.6, kStoredRate);
    for (int i = 0; i < clip.frames(); ++i) {
      const double t = i / kStoredRate;
      const double climb = t / kSeconds;
      if (i % 32 == 0)
        band.set(250 * std::exp2(4.6 * climb), 1.6, kStoredRate);
      const double noise = softener.tick(band.tick(dice.next()).band).low;
      const double level = (0.25 + 0.75 * climb * climb) / std::exp2(1.6 * climb);
      channel[i] = float(noise * level * fadeAtEnd(t, kSeconds, 0.04));
    }
  }
  return clip;
}

inline Clip makeKick() {
  static constexpr double kSeconds = 0.8;
  Clip clip(1, kSeconds);
  double phase = 0;
  for (int i = 0; i < clip.frames(); ++i) {
    const double t = i / kStoredRate;
    const double level = std::exp(-t * 4) * fadeAtEnd(t, kSeconds, 0.3);
    clip.channel[0][i] = float(level * std::tanh(1.8 * std::sin(2 * gs::kPi * phase)));
    advance(phase, kLowC * (1 + 6 * std::exp(-t / 0.016)) / kStoredRate);
  }
  return clip;
}

// ---- The table ----
// The bass and the kick sound two octaves below their original key, to suit the keys that
// GarageBand's Musical Typing starts on.
// clang-format off
constexpr SoundInfo kSounds[] = {
  // maker, key, cycle, search, onset, drift, fade, trim
  {makeSupersawChord, 60, 8 / kMiddleC, 0.030, 0.010, 0.045, 0.030, 0},
  {makeSupersawNote,  60, 1 / kMiddleC, 0.030, 0.010, 0.045, 0.030, 0},
  {make808,           48, 1 / kLowC,    0.016, 0.060, 0.024, 0.020, 1},
  {makePluck,         60, 1 / kMiddleC, 0.004, 0.008, 0.020, 0.012, 0},
  {makeGlass,         72, 0.5 / kMiddleC, 0.004, 0.006, 0.020, 0.012, 0},
  {makeSquareLead,    60, 1 / kMiddleC, 0.004, 0.008, 0.020, 0.012, -1},
  {makeRiser,         60, 0,            0,     0,     0.080, 0.060, 0},
  {makeKick,          48, 1 / kLowC,    0.016, 0.060, 0.016, 0.012, 1},
};
// clang-format on
static_assert(std::size(kSounds) == kNumSounds && std::size(kSoundNames) == kNumSounds,
              "every sound needs a name and a row");

}  // namespace samplekeys
