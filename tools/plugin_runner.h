// Plays audio and notes through a plugin, block by block, the way a host does.
#pragma once
#include <functional>
#include <memory>
#include "audio.h"

// While gNoAlloc is set, every memory allocation is counted in gAllocs. The program that includes
// this defines both, and does the counting.
extern bool gNoAlloc;
extern long gAllocs;

struct Note {
  double beat, length;  // in beats
  int note;             // MIDI note number
  double velocity = 0.8;
};

// The song a plugin is played in, and how the host calls it.
struct Run {
  double sr = 44100, bpm = 128, startBeat = 0;
  bool playing = true;
  int block = 256;  // frames
  std::vector<Note> notes;
  // Called before every block. It may change the knobs.
  std::function<void(double beat, std::vector<double>& params)> automate;
};

template <class D>
std::vector<double> defaults() {
  std::vector<double> values;
  for (const auto& param : D::kParams) {
    values.push_back(param.def);
  }
  return values;
}

template <class D>
std::vector<double> preset(int index) {
  const auto& values = D::kPresets[index].values;
  return std::vector<double>(std::begin(values), std::end(values));
}

// Plays one block, counting any memory the plugin allocates.
template <class D>
void processCountingAllocations(D& plugin, const gs::Block& block) {
  gNoAlloc = true;
  plugin.process(block);
  gNoAlloc = false;
}

inline void sortByOffset(std::vector<gs::NoteEvent>& events) {
  std::stable_sort(
      events.begin(), events.end(),
      [](const gs::NoteEvent& a, const gs::NoteEvent& b) { return a.offset < b.offset; });
}

// Fills `events` with the notes that start or end in the block at `blockStart`.
inline void collectEvents(const Run& song, int blockStart, int frames,
                          std::vector<gs::NoteEvent>& events) {
  auto frameOf = [&](double beat) {
    return long(std::floor((beat - song.startBeat) * 60 / song.bpm * song.sr + 0.5));
  };
  auto isInBlock = [&](long frame) { return frame >= blockStart && frame < blockStart + frames; };

  events.clear();
  for (const Note& note : song.notes) {
    const long on = frameOf(note.beat);
    const long off = frameOf(note.beat + note.length);
    if (isInBlock(off)) {
      events.push_back({int(off - blockStart), gs::NoteEvent::Off, note.note, 0});
    }
    if (isInBlock(on)) {
      events.push_back({int(on - blockStart), gs::NoteEvent::On, note.note, note.velocity});
    }
  }
  sortByOffset(events);
}

// Streams audio through a plugin that keeps its state between calls.
template <class D>
Audio stream(D& plugin, const Audio& in, std::vector<double> params, const Run& song) {
  Audio out = in;
  const int channels = int(in.size());
  const int totalFrames = int(in[0].size());
  std::vector<gs::NoteEvent> events;

  for (int start = 0; start < totalFrames; start += song.block) {
    const int frames = std::min(song.block, totalFrames - start);
    const double beat = song.startBeat + start * song.bpm / 60 / song.sr;
    if (song.automate) {
      song.automate(beat, params);
    }
    collectEvents(song, start, frames, events);

    const double* inputs[2];
    double* outputs[2];
    for (int c = 0; c < channels; ++c) {
      inputs[c] = in[c].data() + start;
      outputs[c] = out[c].data() + start;
    }
    const gs::Transport transport{song.bpm, beat, song.playing};
    processCountingAllocations(
        plugin, {D::kInstrument ? nullptr : inputs, outputs, channels, frames, params.data(),
                 transport, events.data(), int(events.size())});
  }
  return out;
}

// Plays audio through a new plugin.
template <class D>
Audio run(const Audio& in, const std::vector<double>& params, const Run& song = {}) {
  auto plugin = std::make_unique<D>();
  plugin->reset(song.sr, song.block);
  return stream(*plugin, in, params, song);
}
