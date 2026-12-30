// kaiho.wav plugin interface. No iPlug2, no macOS: a plugin's sound code
// depends on this header only, so it can be built and checked anywhere.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace gs {

using sample = double;
constexpr double kPi = 3.14159265358979323846;

struct Transport {
  double bpm = 120.0;   // host tempo
  double beat = 0.0;    // song position, in quarter notes, at the first sample of the block
  bool playing = false;
};

struct NoteEvent {
  int offset = 0;       // sample offset in the block
  enum Type { On, Off, Bend, Control } type = On;
  int note = 0;         // note number, or controller number for Control
  double value = 0.0;   // velocity or controller 0..1, or bend -1..1
};

struct Param {
  enum Kind { Knob, Choice, Switch } kind;
  const char* name;
  double def, min, max;
  const char* unit = "";
  double skew = 1.0;                       // 1 = linear, above 1 gives low values more travel
  const char* const* choices = nullptr;    // Choice only
  int nChoices = 0;
  const char* help = "";                   // one plain sentence, shown on the website
  bool mine = false;                       // about the song, not the sound: choosing a preset leaves it alone

  static constexpr Param knob(const char* n, double d, double lo, double hi, const char* unit, const char* help, double skew = 1.0)
  { return {Knob, n, d, lo, hi, unit, skew, nullptr, 0, help}; }
  template <int N>
  static constexpr Param choice(const char* n, int d, const char* const (&c)[N], const char* help)
  { return {Choice, n, double(d), 0.0, double(N - 1), "", 1.0, c, N, help}; }
  constexpr Param keep() const { Param p = *this; p.mine = true; return p; }
  static constexpr Param toggle(const char* n, bool d, const char* help)
  { return {Switch, n, d ? 1.0 : 0.0, 0.0, 1.0, "", 1.0, nullptr, 0, help}; }
};

template <int N> struct Preset { const char* name; double values[N]; };

struct Block {
  const sample* const* in;   // null for instruments
  sample* const* out;        // may alias in
  int channels;              // 1 or 2
  int frames;
  const double* params;      // plain values, in Param order
  Transport transport;
  const NoteEvent* events;   // sorted by offset
  int nEvents;
};

inline double dbToGain(double db) { return std::pow(10.0, db / 20.0); }
inline double clamp01(double x) { return std::min(1.0, std::max(0.0, x)); }
inline double smoothstep(double x) { x = clamp01(x); return x * x * (3.0 - 2.0 * x); }

// One-pole smoother: use on anything a knob moves, so that it never clicks.
struct Smoother {
  double y = 0.0, a = 1.0;
  void setTime(double seconds, double sr) { a = 1.0 - std::exp(-1.0 / std::max(1.0, seconds * sr)); }
  void snap(double v) { y = v; }
  double next(double target) { y += a * (target - y); return y; }
};

// Topology-preserving state variable filter (Zavalishin). Safe to modulate per sample.
struct SVF {
  double g = 0, k = 1.414, a1 = 0, a2 = 0, a3 = 0, s1 = 0, s2 = 0;
  void reset() { s1 = s2 = 0; }
  void set(double hz, double q, double sr) {
    hz = std::min(std::max(hz, 5.0), sr * 0.49);
    g = std::tan(kPi * hz / sr); k = 1.0 / std::max(q, 0.05);
    a1 = 1.0 / (1.0 + g * (g + k)); a2 = g * a1; a3 = g * a2;
  }
  struct Out { double low, band, high; };
  Out tick(double x) {
    const double v3 = x - s2;
    const double v1 = a1 * s1 + a2 * v3;
    const double v2 = s2 + a2 * s1 + a3 * v3;
    s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
    return {v2, v1, x - k * v1 - v2};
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

} // namespace gs
