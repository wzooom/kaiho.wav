// A plugin's real sound code, built to run in a browser. web/kaiho-worklet.js is the other half.
#include "gs.h"
#include "guard.h"
#include "dsp.h"
#define EXPORT(n) __attribute__((export_name(#n))) n
using D = PluginDSP;
namespace {
constexpr int kMax = 1024, kNum = int(std::size(D::kParams)), kMaxEvents = 256;
D dsp; gs::EarGuard guard; double rate = 0, params[kNum], inBuf[2][kMax], outBuf[2][kMax]; gs::Transport transport;
float inF[2][kMax], outF[2][kMax]; gs::NoteEvent events[kMaxEvents]; int nEvents = 0;
template <class T> auto noteOf(const T& d, int i, int) -> decltype(d.lastChord().n) { const auto& c = d.lastChord(); return i < 0 ? c.n : i < c.n ? c.note[i] : -1; }
template <class T> int noteOf(const T&, int, long) { return 0; }
}
extern "C" {
void EXPORT(init)(double sr) {
  rate = sr; nEvents = 0; for (int i = 0; i < kNum; ++i) params[i] = D::kParams[i].def;
  dsp.reset(sr, kMax); guard.reset(sr);
}
void EXPORT(setParam)(int i, double v) { if (i >= 0 && i < kNum && std::isfinite(v)) params[i] = std::min(D::kParams[i].max, std::max(D::kParams[i].min, v)); }
// As in the plugin: settings about the song, not the sound, stay as they are.
void EXPORT(choosePreset)(int p) { if (p >= 0 && p < int(std::size(D::kPresets))) for (int i = 0; i < kNum; ++i) if (!D::kParams[i].mine) params[i] = D::kPresets[p].values[i]; }
double EXPORT(getParam)(int i) { return i >= 0 && i < kNum ? params[i] : 0; }
// type is a gs::NoteEvent::Type. Send them in time order; offset is in samples from the start of the next block.
void EXPORT(event)(int type, int n, double value, int offset) {
  if (type < 0 || type > 3 || n < 0 || n > 127 || !std::isfinite(value)) return;
  if (nEvents == kMaxEvents) { nEvents = 0; dsp.reset(rate, kMax); }   // never lose a note-off
  gs::NoteEvent& e = events[nEvents++]; e = {std::max(0, offset), gs::NoteEvent::Type(type), n, std::min(1.0, std::max(type == gs::NoteEvent::Bend ? -1.0 : 0.0, value))};
}
void EXPORT(setTransport)(double bpm, double beat, int playing) { if (bpm >= 20 && bpm <= 400) transport = {bpm, beat, playing != 0}; }
float* EXPORT(input)(int c) { return inF[c & 1]; }
float* EXPORT(output)(int c) { return outF[c & 1]; }
// The notes the last key press played, for plugins that build chords. chordNote(-1) is how many there are.
int EXPORT(chordNote)(int i) { return noteOf(dsp, i, 0); }
double EXPORT(playhead)() { return dsp.playhead(); }
void EXPORT(process)(int frames) {
  frames = std::min(std::max(frames, 0), kMax); if (!frames || rate <= 0) return;
  for (int c = 0; c < 2; ++c) for (int i = 0; i < frames; ++i) inBuf[c][i] = inF[c][i];
  for (int i = 0; i < nEvents; ++i) events[i].offset = std::min(events[i].offset, frames - 1);
  const double* in[2] = {inBuf[0], inBuf[1]}; double* out[2] = {outBuf[0], outBuf[1]};
  if (!D::kInstrument) guard.hear(in, 2, frames);
  dsp.process({D::kInstrument ? nullptr : in, out, 2, frames, params, transport, events, nEvents}); nEvents = 0;
  if (!guard.process(nullptr, out, 2, frames)) dsp.reset(rate, kMax);
  for (int c = 0; c < 2; ++c) for (int i = 0; i < frames; ++i) outF[c][i] = float(outBuf[c][i]);
  if (transport.playing) transport.beat += frames * transport.bpm / 60 / rate;
}
}
