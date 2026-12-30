// A plugin's real sound code, built to run in a browser. web/kaiho-worklet.js is the other half.
#include "gs.h"
#include "guard.h"
#include "dsp.h"
#include <type_traits>
#include <utility>

#define EXPORT(name) __attribute__((export_name(#name))) name

namespace {

constexpr int kMaxFrames = 1024;
constexpr int kMaxEvents = 256;
constexpr int kMaxNote = 127;
constexpr int kNumParams = int(std::size(PluginDSP::kParams));
constexpr int kNumPresets = int(std::size(PluginDSP::kPresets));

PluginDSP dsp;
gs::EarGuard guard;
double sampleRate = 0;  // 0 until init
double params[kNumParams];
gs::Transport transport;
gs::NoteEvent events[kMaxEvents];
int numEvents = 0;

// The browser's sound is 32-bit, and the plugin's is 64-bit.
float browserInput[2][kMaxFrames];
float browserOutput[2][kMaxFrames];
double pluginInput[2][kMaxFrames];
double pluginOutput[2][kMaxFrames];

bool isParam(int index) {
  return index >= 0 && index < kNumParams;
}

template <class DSP, class = void>
struct MakesChords : std::false_type {};
template <class DSP>
struct MakesChords<DSP, std::void_t<decltype(std::declval<const DSP&>().lastChord())>>
    : std::true_type {};

template <class DSP>
int lastChordNote(const DSP& plugin, int index) {
  if constexpr (MakesChords<DSP>::value) {
    const auto& chord = plugin.lastChord();
    if (index < 0)
      return chord.n;
    return index < chord.n ? chord.note[index] : -1;
  }
  return 0;
}

}  // namespace

extern "C" {

void EXPORT(init)(double rate) {
  sampleRate = rate;
  numEvents = 0;
  for (int i = 0; i < kNumParams; ++i)
    params[i] = PluginDSP::kParams[i].def;
  dsp.reset(rate, kMaxFrames);
  guard.reset(rate);
}

void EXPORT(setParam)(int index, double value) {
  if (!isParam(index) || !std::isfinite(value))
    return;
  const gs::Param& param = PluginDSP::kParams[index];
  params[index] = std::clamp(value, param.min, param.max);
}

// As in the plugin: settings about the song, not the sound, stay as they are.
void EXPORT(choosePreset)(int preset) {
  if (preset < 0 || preset >= kNumPresets)
    return;
  for (int i = 0; i < kNumParams; ++i) {
    if (!PluginDSP::kParams[i].mine)
      params[i] = PluginDSP::kPresets[preset].values[i];
  }
}

double EXPORT(getParam)(int index) {
  return isParam(index) ? params[index] : 0;
}

// `type` is a gs::NoteEvent::Type. Send events in time order; `offset` is in samples from the
// start of the next block.
void EXPORT(event)(int type, int note, double value, int offset) {
  if (type < gs::NoteEvent::On || type > gs::NoteEvent::Control)
    return;
  if (note < 0 || note > kMaxNote || !std::isfinite(value))
    return;
  if (numEvents == kMaxEvents) {
    // Dropping an event could lose a note-off and leave a note hanging, so stop everything.
    numEvents = 0;
    dsp.reset(sampleRate, kMaxFrames);
  }
  gs::NoteEvent& event = events[numEvents++];
  event.type = gs::NoteEvent::Type(type);
  event.offset = std::max(0, offset);
  event.note = note;
  event.value = std::clamp(value, event.type == gs::NoteEvent::Bend ? -1.0 : 0.0, 1.0);
}

void EXPORT(setTransport)(double bpm, double beat, int playing) {
  if (bpm >= 20 && bpm <= 400)
    transport = {bpm, beat, playing != 0};
}

float* EXPORT(input)(int channel) {
  return browserInput[channel & 1];
}

float* EXPORT(output)(int channel) {
  return browserOutput[channel & 1];
}

// The notes the last key press played, for plugins that build chords. chordNote(-1) is how many
// there are.
int EXPORT(chordNote)(int index) {
  return lastChordNote(dsp, index);
}

double EXPORT(playhead)() {
  return dsp.playhead();
}

void EXPORT(process)(int frames) {
  frames = std::clamp(frames, 0, kMaxFrames);
  if (frames == 0 || sampleRate <= 0)
    return;
  for (int c = 0; c < 2; ++c)
    std::copy_n(browserInput[c], frames, pluginInput[c]);
  for (int i = 0; i < numEvents; ++i)
    events[i].offset = std::min(events[i].offset, frames - 1);

  const double* in[2] = {pluginInput[0], pluginInput[1]};
  double* out[2] = {pluginOutput[0], pluginOutput[1]};
  if (!PluginDSP::kInstrument)
    guard.hear(in, 2, frames);

  gs::Block block{};
  block.in = PluginDSP::kInstrument ? nullptr : in;
  block.out = out;
  block.channels = 2;
  block.frames = frames;
  block.params = params;
  block.transport = transport;
  block.events = events;
  block.nEvents = numEvents;
  dsp.process(block);
  numEvents = 0;
  if (!guard.process(nullptr, out, 2, frames))
    dsp.reset(sampleRate, kMaxFrames);

  for (int c = 0; c < 2; ++c) {
    for (int i = 0; i < frames; ++i)
      browserOutput[c][i] = float(pluginOutput[c][i]);
  }
  if (transport.playing)
    transport.beat += frames * transport.bpm / 60 / sampleRate;
}

}  // extern "C"
