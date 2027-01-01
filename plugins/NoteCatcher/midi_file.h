// Writes notes as a standard MIDI file, for dragging onto a track or saving.
#pragma once
#include "music.h"

namespace catcher {

class MidiFile {
public:
  static constexpr int kTicksPerBeat = 480;

  // Beat `startBeat` of the song becomes the start of the file, and `endBeat` its end.
  static std::vector<std::uint8_t> write(const std::vector<Note>& notes, double startBeat,
                                         double endBeat, double bpm) {
    const std::vector<Event> events = eventsFor(notes, startBeat);
    Bytes track;
    addTempo(track, bpm);
    long long now = 0;
    for (const Event& event : events) {
      addTime(track, event.tick - now);
      track.push_back(event.isOn ? 0x90 : 0x80);
      track.push_back(std::uint8_t(event.pitch));
      track.push_back(std::uint8_t(event.isOn ? event.velocity : 0));
      now = event.tick;
    }
    addTime(track, std::max(0LL, ticks(endBeat - startBeat) - now));
    append(track, {0xFF, 0x2F, 0});
    return withHeaders(track);
  }

private:
  using Bytes = std::vector<std::uint8_t>;

  struct Event {
    long long tick;
    bool isOn;
    int pitch, velocity;
  };

  static constexpr long long kNever = 1LL << 62;

  static long long ticks(double beats) { return std::llround(beats * kTicksPerBeat); }

  // A note stops where the next one in its line starts, and where any other note takes over its
  // pitch: the file format has no way to hold the same pitch twice at once.
  static std::vector<Event> eventsFor(std::vector<Note> notes, double startBeat) {
    auto startTick = [&](const Note& note) { return std::max(0LL, ticks(note.start - startBeat)); };
    std::stable_sort(notes.begin(), notes.end(),
                     [&](const Note& a, const Note& b) { return startTick(a) < startTick(b); });
    long long nextInLine[2];
    long long nextAtPitch[128];
    std::fill(std::begin(nextInLine), std::end(nextInLine), kNever);
    std::fill(std::begin(nextAtPitch), std::end(nextAtPitch), kNever);

    std::vector<Event> events;
    for (auto it = notes.rbegin(); it != notes.rend(); ++it) {
      const Note& note = *it;
      const long long on = startTick(note);
      const long long wanted = std::max(on + 1, ticks(note.start + note.length - startBeat));
      long long& lineLimit = nextInLine[note.isHarmony];
      long long& pitchLimit = nextAtPitch[note.pitch & 127];
      const long long off = std::min({wanted, lineLimit, pitchLimit});
      if (off <= on)
        continue;
      lineLimit = on;
      pitchLimit = on;
      events.push_back({on, true, note.pitch, std::clamp(note.velocity, 1, 127)});
      events.push_back({off, false, note.pitch, 0});
    }
    // Notes end before others start, so that a repeated note is not cut off.
    std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
      return a.tick != b.tick ? a.tick < b.tick : a.isOn < b.isOn;
    });
    return events;
  }

  static void append(Bytes& bytes, std::initializer_list<int> more) {
    for (int byte : more)
      bytes.push_back(std::uint8_t(byte));
  }

  static void addTempo(Bytes& track, double bpm) {
    // The file format has 24 bits for this, which stops at 3.6 BPM.
    const long long wanted = std::llround(6e7 / std::max(bpm, 1.0));
    const int perBeat = int(std::min(wanted, 0xFFFFFFLL));
    append(track, {0, 0xFF, 0x51, 3, perBeat >> 16, (perBeat >> 8) & 255, perBeat & 255});
  }

  // Seven bits to a byte, and every byte but the last has its top bit set.
  static void addTime(Bytes& track, long long ticks) {
    int shift = 21;
    ticks = std::min(ticks, 0xFFFFFFFLL);
    while (shift > 0 && (ticks >> shift) == 0)
      shift -= 7;
    for (; shift > 0; shift -= 7)
      track.push_back(std::uint8_t(((ticks >> shift) & 127) | 128));
    track.push_back(std::uint8_t(ticks & 127));
  }

  static Bytes withHeaders(const Bytes& track) {
    Bytes file;
    append(file,
           {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, kTicksPerBeat >> 8, kTicksPerBeat & 255});
    append(file, {'M', 'T', 'r', 'k'});
    const std::uint32_t length = std::uint32_t(track.size());
    for (int shift = 24; shift >= 0; shift -= 8)
      file.push_back(std::uint8_t(length >> shift));
    file.insert(file.end(), track.begin(), track.end());
    return file;
  }
};

}  // namespace catcher
