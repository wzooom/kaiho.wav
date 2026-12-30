// Test bench shared by every plugin. A plugin adds its own tests and demos in plugins/<Name>/tests.h.
#pragma once
#include "gs.h"
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

using Audio = std::vector<std::vector<double>>;   // [channel][frame]
struct Note { double beat, length; int note; double velocity = 0.8; };

inline Audio silence(int channels, double seconds, double sr) { return Audio(channels, std::vector<double>(size_t(seconds * sr), 0.0)); }
inline double peak(const Audio& a) { double m = 0; for (auto& c : a) for (double v : c) m = std::max(m, std::abs(v)); return m; }
inline double rms(const Audio& a, size_t from = 0, size_t to = SIZE_MAX) {
  double s = 0; size_t n = 0;
  for (auto& c : a) for (size_t i = from; i < std::min(to, c.size()); ++i) { s += c[i] * c[i]; ++n; }
  return n ? std::sqrt(s / n) : 0;
}
inline bool finite(const Audio& a) { for (auto& c : a) for (double v : c) if (!std::isfinite(v)) return false; return true; }
inline double toDb(double g) { return 20 * std::log10(std::max(g, 1e-12)); }
// Largest step between neighbouring samples: a cheap click detector for smooth signals.
inline double biggestStep(const Audio& a) { double m = 0; for (auto& c : a) for (size_t i = 1; i < c.size(); ++i) m = std::max(m, std::abs(c[i] - c[i - 1])); return m; }
// Level of one frequency (Goertzel), as the amplitude of a sine.
inline double toneLevel(const std::vector<double>& x, double hz, double sr, size_t from = 0, size_t to = SIZE_MAX) {
  to = std::min(to, x.size()); double re = 0, im = 0;
  for (size_t i = from; i < to; ++i) { const double w = 2 * gs::kPi * hz * i / sr; re += x[i] * std::cos(w); im += x[i] * std::sin(w); }
  return 2 * std::sqrt(re * re + im * im) / std::max<size_t>(1, to - from);
}

// ---- Test material ----
inline Audio sine(double hz, double seconds, double sr, double gain = 0.5, int channels = 2) {
  Audio a = silence(channels, seconds, sr);
  for (auto& c : a) for (size_t i = 0; i < c.size(); ++i) c[i] = gain * std::sin(2 * gs::kPi * hz * i / sr);
  return a;
}
inline Audio noise(double seconds, double sr, double gain = 0.3, unsigned seed = 1) {
  Audio a = silence(2, seconds, sr); std::mt19937 r(seed); std::uniform_real_distribution<double> d(-gain, gain);
  for (auto& c : a) for (auto& v : c) v = d(r);
  return a;
}
inline void mix(Audio& a, const Audio& b, double g = 1) { for (size_t c = 0; c < a.size(); ++c) for (size_t i = 0; i < std::min(a[c].size(), b[c].size()); ++i) a[c][i] += g * b[c][i]; }

inline Audio kickLoop(double beats, double bpm, double sr, double every = 1.0, double gain = 0.8) {
  Audio a = silence(2, beats * 60 / bpm, sr);
  for (double b = 0; b < beats - 1e-9; b += every) {
    double ph = 0; const size_t s0 = size_t(b * 60 / bpm * sr);
    for (size_t i = 0; i < size_t(0.35 * sr) && s0 + i < a[0].size(); ++i) {
      const double t = i / sr; ph += (48 + 190 * std::exp(-t * 38)) / sr;
      const double v = gain * std::sin(2 * gs::kPi * ph) * std::exp(-t * 9) * std::min(1.0, t * 1500);
      a[0][s0 + i] += v; a[1][s0 + i] += v;
    }
  }
  return a;
}
inline Audio hatLoop(double beats, double bpm, double sr, double gain = 0.12) {
  Audio a = silence(2, beats * 60 / bpm, sr); std::mt19937 r(5); std::uniform_real_distribution<double> d(-1, 1);
  for (double b = 0.5; b < beats; b += 1) {
    const size_t s0 = size_t(b * 60 / bpm * sr); double last = 0;
    for (size_t i = 0; i < size_t(0.08 * sr) && s0 + i < a[0].size(); ++i) { const double n = d(r), h = n - last; last = n; const double v = gain * h * std::exp(-double(i) / sr * 60); a[0][s0 + i] += v; a[1][s0 + i] += v; }
  }
  return a;
}
// Supersaw-style chords over a bass, four chords of four beats each.
inline Audio chordLoop(double beats, double bpm, double sr, double gain = 0.05) {
  Audio a = silence(2, beats * 60 / bpm, sr);
  static const int prog[4][4] = {{45, 57, 60, 64}, {41, 57, 60, 65}, {48, 55, 60, 64}, {43, 55, 59, 62}};
  static const double det[5] = {-0.11, -0.05, 0.0, 0.06, 0.12};
  std::vector<double> ph(4 * 5 * 2); for (size_t i = 0; i < ph.size(); ++i) ph[i] = std::fmod(i * 0.377, 1.0);
  gs::SVF lp[2]; for (auto& f : lp) f.set(5200, 0.6, sr);
  for (size_t i = 0; i < a[0].size(); ++i) {
    const int ch = int(i / sr * bpm / 60 / 4) % 4;
    for (int c = 0; c < 2; ++c) {
      double v = 0;
      for (int n = 0; n < 4; ++n) for (int d = 0; d < 5; ++d) {
        double& p = ph[(n * 5 + d) * 2 + c];
        const double inc = 440 * std::pow(2, (prog[ch][n] - 69 + det[d] * (c ? 1.13 : 1)) / 12) / sr;
        p += inc; if (p >= 1) p -= 1;
        double s = 2 * p - 1;                                   // polyBLEP saw
        if (p < inc) { const double t = p / inc; s -= t + t - t * t - 1; } else if (p > 1 - inc) { const double t = (p - 1) / inc; s -= t * t + t + t + 1; }
        v += s * (n == 0 ? 1.6 : 1.0);
      }
      a[c][i] = gain * lp[c].tick(v).low;
    }
  }
  return a;
}

// ---- Running a plugin ----
extern bool gNoAlloc; extern long gAllocs;

struct Run {
  double sr = 44100, bpm = 128, startBeat = 0; bool playing = true; int block = 256;
  std::vector<Note> notes;
  std::function<void(double beat, std::vector<double>& params)> automate;
};

template <class D> std::vector<double> defaults() { std::vector<double> v; for (auto& p : D::kParams) v.push_back(p.def); return v; }
template <class D> std::vector<double> preset(int i) { return std::vector<double>(std::begin(D::kPresets[i].values), std::end(D::kPresets[i].values)); }

// Streams audio through a plugin that keeps its state between calls.
template <class D> Audio stream(D& d, const Audio& in, std::vector<double> params, const Run& r) {
  Audio out = in; const int nc = int(in.size()), n = int(in[0].size());
  std::vector<gs::NoteEvent> ev; ev.reserve(4096);
  for (int pos = 0; pos < n;) {
    const int f = std::min(r.block, n - pos);
    const double beat = r.startBeat + pos * r.bpm / 60 / r.sr;
    if (r.automate) r.automate(beat, params);
    const double* ip[2]; double* op[2];
    for (int c = 0; c < nc; ++c) { ip[c] = in[c].data() + pos; op[c] = out[c].data() + pos; }
    ev.clear();
    auto at = [&](double b) { return long(std::floor((b - r.startBeat) * 60 / r.bpm * r.sr + 0.5)); };
    for (auto& m : r.notes) {
      const long on = at(m.beat), off = at(m.beat + m.length);
      if (off >= pos && off < pos + f) ev.push_back({int(off - pos), gs::NoteEvent::Off, m.note, 0});
      if (on >= pos && on < pos + f) ev.push_back({int(on - pos), gs::NoteEvent::On, m.note, m.velocity});
    }
    std::stable_sort(ev.begin(), ev.end(), [](auto& a, auto& b) { return a.offset < b.offset; });
    gs::Block b{D::kInstrument ? nullptr : ip, op, nc, f, params.data(), {r.bpm, beat, r.playing}, ev.data(), int(ev.size())};
    gNoAlloc = true; d.process(b); gNoAlloc = false;
    pos += f;
  }
  return out;
}
template <class D> Audio run(const Audio& in, const std::vector<double>& params, const Run& r = {}) {
  auto d = std::make_unique<D>(); d->reset(r.sr, r.block); return stream(*d, in, params, r);
}

struct Bench {
  int failed = 0, passed = 0; std::string demoDir;
  void expect(bool ok, const std::string& what, const std::string& detail = "") {
    (ok ? passed : failed)++;
    printf("  %s %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
  }
  void demo(const std::string& name, Audio a, double sr) {   // 16-bit WAV, levelled to -1 dB if it is hotter
    if (demoDir.empty()) return;
    const double g = std::min(1.0, 0.89 / std::max(peak(a), 1e-9));
    FILE* f = fopen((demoDir + "/" + name + ".wav").c_str(), "wb"); if (!f) { perror("demo"); ++failed; return; }
    const uint32_t n = uint32_t(a[0].size()), ch = uint32_t(a.size()), rate = uint32_t(sr), data = n * ch * 2;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); u32(36 + data); fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(uint16_t(ch)); u32(rate); u32(rate * ch * 2); u16(uint16_t(ch * 2)); u16(16); fwrite("data", 1, 4, f); u32(data);
    for (uint32_t i = 0; i < n; ++i) for (uint32_t c = 0; c < ch; ++c) { const int16_t s = int16_t(std::lround(std::clamp(a[c][i] * g, -1.0, 1.0) * 32767)); fwrite(&s, 2, 1, f); }
    fclose(f); printf("  demo %s.wav\n", name.c_str());
  }
};
template <class... A> std::string fmt(const char* f, A... a) { char b[256]; snprintf(b, sizeof b, f, a...); return b; }
