// The interface between a plugin's sound code and everything that runs it. It needs no iPlug2
// and no macOS, so a plugin can be built and checked anywhere.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace gs {

using sample = double;
constexpr double kPi = 3.14159265358979323846;

struct Transport {
  double bpm = 120.0;  // host tempo
  double beat = 0.0;   // song position, in quarter notes, at the first sample of the block
  bool playing = false;

  // Playing, from a position that makes sense: a number, and not absurdly far away.
  bool isRolling() const { return playing && std::abs(beat) < 1e9; }

  // The host's tempo, or 120 when it reports one that makes no sense.
  double usableBpm() const { return bpm >= 1 && bpm <= 2000 ? bpm : 120.0; }
};

// Controllers every instrument must follow.
constexpr int kSustainPedal = 64;  // down from 0.5
constexpr int kAllNotesOff = 123;  // releases every note, even with the pedal down

struct NoteEvent {
  int offset = 0;  // sample offset in the block
  enum Type { On, Off, Bend, Control } type = On;
  int note = 0;        // note number, or controller number for Control
  double value = 0.0;  // velocity or controller 0..1, or bend -1..1
};

struct Param {
  enum Kind { Knob, Choice, Switch } kind;
  const char* name;
  double def, min, max;
  const char* unit = "";
  double skew = 1.0;                     // 1 = linear, above 1 gives low values more travel
  const char* const* choices = nullptr;  // Choice only
  int nChoices = 0;
  const char* help = "";  // one plain sentence, shown on the website
  bool mine = false;      // about the song, not the sound: choosing a preset leaves it alone

  static constexpr Param knob(const char* name, double def, double min, double max,
                              const char* unit, const char* help, double skew = 1.0) {
    return {Knob, name, def, min, max, unit, skew, nullptr, 0, help};
  }

  template <int N>
  static constexpr Param choice(const char* name, int def, const char* const (&choices)[N],
                                const char* help) {
    return {Choice, name, double(def), 0.0, double(N - 1), "", 1.0, choices, N, help};
  }

  static constexpr Param toggle(const char* name, bool def, const char* help) {
    return {Switch, name, def ? 1.0 : 0.0, 0.0, 1.0, "", 1.0, nullptr, 0, help};
  }

  // Marks a setting as `mine`: gs::Param::choice(...).keep()
  constexpr Param keep() const {
    Param kept = *this;
    kept.mine = true;
    return kept;
  }
};

template <int N>
struct Preset {
  const char* name;
  double values[N];
};

struct Block {
  const sample* const* in;  // null for instruments
  sample* const* out;       // may alias in
  int channels;             // 1 or 2
  int frames;
  const double* params;  // plain values, in Param order
  Transport transport;
  const NoteEvent* events;  // sorted by offset
  int nEvents;
};

inline double dbToGain(double db) {
  return std::pow(10.0, db / 20.0);
}

inline double clamp01(double x) {
  return std::min(1.0, std::max(0.0, x));
}

inline double smoothstep(double x) {
  x = clamp01(x);
  return x * x * (3.0 - 2.0 * x);
}

// How far a one-pole smoother moves towards its target each sample to cover 63% of the way in the
// given time.
inline double onePoleCoef(double seconds, double sr) {
  return 1.0 - std::exp(-1.0 / (seconds * sr));
}

// One-pole smoother: use on anything a knob moves, so that it never clicks.
struct Smoother {
  double y = 0.0;  // current value
  double a = 1.0;  // share of the remaining distance covered each step

  void setTime(double seconds, double sr) {
    a = 1.0 - std::exp(-1.0 / std::max(1.0, seconds * sr));
  }

  void snap(double value) { y = value; }

  double next(double target) {
    y += a * (target - y);
    return y;
  }
};

// Topology-preserving state variable filter, in the notation of Zavalishin, "The Art of VA Filter
// Design". Safe to modulate per sample.
struct SVF {
  double g = 0;                   // cutoff, warped to suit the sample rate
  double k = 1.414;               // damping, 1 / Q
  double a1 = 0, a2 = 0, a3 = 0;  // solved from g and k
  double s1 = 0, s2 = 0;          // memory of the two integrators

  struct Out {
    double low, band, high;
  };

  void reset() {
    s1 = 0;
    s2 = 0;
  }

  void set(double hz, double q, double sr) {
    hz = std::min(std::max(hz, 5.0), sr * 0.49);
    g = std::tan(kPi * hz / sr);
    k = 1.0 / std::max(q, 0.05);
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
  }

  Out tick(double x) {
    const double v3 = x - s2;
    const double band = a1 * s1 + a2 * v3;
    const double low = s2 + a2 * s1 + a3 * v3;
    s1 = 2 * band - s1;
    s2 = 2 * low - s2;
    return {low, band, x - k * band - low};
  }
};

// A plugin is a class with:
//   static constexpr Param kParams[];            the knobs, in order
//   static constexpr Preset<kNumParams> kPresets[];
//   static constexpr bool kInstrument;
//   void reset(double sampleRate, int maxBlock); may allocate; must return to the start state
//   void process(const Block&);                  real-time: no allocation, locks, files or logging
//   static double picture(const double* params, double x);  the curve on the display, x and y 0..1
//   double playhead() const;                     0..1 along that curve, or below 0 to hide it

}  // namespace gs
