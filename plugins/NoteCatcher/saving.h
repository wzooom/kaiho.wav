// Packs what has been heard into bytes, so that it can be saved inside a song, and back again.
#pragma once
#include "song.h"
#include "tempo.h"
#include <cstring>

namespace catcher {

class Saving {
public:
  // A song with nothing in it is only the mark.
  static std::vector<std::uint8_t> pack(const Song& song) {
    std::vector<std::uint8_t> bytes(kMark, kMark + 4);
    if (song.isEmpty())
      return bytes;
    addNumber(bytes, song.places().size(), 4);
    for (const Place& place : song.places()) {
      addNumber(bytes, std::uint64_t(place.frame), 4);
      addDecimal(bytes, place.beat);
      addDecimal(bytes, place.bpm);
      addDecimal(bytes, place.beatsPerFrame);
    }
    addNumber(bytes, song.frames().size(), 4);
    for (const Frame& frame : song.frames()) {
      addNumber(bytes, frame.pitch, 2);
      addNumber(bytes, frame.level, 2);
      addNumber(bytes, frame.clarity, 1);
      addNumber(bytes, frame.fundamental, 1);
    }
    return bytes;
  }

  // Returns false, and leaves `song` alone, if the bytes are not from pack().
  static bool unpack(const std::uint8_t* bytes, std::size_t size, Song& song) {
    Unpacker from{bytes, size};
    for (std::uint8_t expected : kMark) {
      if (from.number(1) != expected)
        return false;
    }
    if (from.at == size) {
      song = Song{};
      return true;
    }
    std::vector<Place> places;
    std::vector<Frame> frames;
    if (!unpackPlaces(from, places) || !unpackFrames(from, frames))
      return false;
    if (places.back().frame >= int(frames.size()) || !hasSilentBreaks(places, frames))
      return false;
    song = Song::from(std::move(frames), std::move(places));
    return true;
  }

private:
  static constexpr std::uint8_t kMark[4] = {'N', 't', 'C', '2'};

  static void addNumber(std::vector<std::uint8_t>& bytes, std::uint64_t value, int count) {
    for (int i = 0; i < count; ++i)
      bytes.push_back(std::uint8_t(value >> (8 * i)));
  }

  static void addDecimal(std::vector<std::uint8_t>& bytes, double value) {
    std::uint64_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    addNumber(bytes, bits, 8);
  }

  struct Unpacker {
    const std::uint8_t* bytes;
    std::size_t size;
    std::size_t at = 0;
    bool isBroken = false;

    std::uint64_t number(int count) {
      if (size - at < std::size_t(count)) {
        isBroken = true;
        return 0;
      }
      std::uint64_t value = 0;
      for (int i = 0; i < count; ++i)
        value |= std::uint64_t(bytes[at++]) << (8 * i);
      return value;
    }
    double decimal(double lowest, double highest) {
      const std::uint64_t bits = number(8);
      double value;
      std::memcpy(&value, &bits, sizeof value);
      if (value >= lowest && value <= highest)
        return value;
      isBroken = true;
      return lowest;
    }
  };

  static bool unpackPlaces(Unpacker& from, std::vector<Place>& places) {
    const std::uint64_t count = from.number(4);
    if (from.isBroken || count < 1 || count > std::uint64_t(Song::kMostFrames))
      return false;
    for (std::uint64_t i = 0; i < count && !from.isBroken; ++i) {
      Place place;
      place.frame = int(std::min(from.number(4), std::uint64_t(Song::kMostFrames)));
      place.beat = from.decimal(-1e7, 1e7);
      place.bpm = from.decimal(kSlowest, kFastest);
      place.beatsPerFrame = from.decimal(0, 1);
      if (from.isBroken || !hasRightSpeed(place))
        return false;
      if (places.empty() ? place.frame != 0 : !canFollow(places.back(), place))
        return false;
      places.push_back(place);
    }
    return !from.isBroken;
  }

  // Frames are close to 10 ms, whatever the sample rate, except in a break.
  static bool hasRightSpeed(const Place& place) {
    if (place.beatsPerFrame == 0)
      return true;
    const double seconds = place.beatsPerFrame * 60 / place.bpm;
    return std::abs(seconds / kFrameSeconds - 1) < 0.05;
  }

  static bool canFollow(const Place& before, const Place& next) {
    const int frames = next.frame - before.frame;
    const double end = before.beat + frames * before.beatsPerFrame;
    const double slack = std::max(before.beatsPerFrame, next.beatsPerFrame);
    if (frames <= 0 || next.beat < end - slack)
      return false;
    // Only a break can leave a part of the song out, or one note could last for all of it.
    return before.beatsPerFrame == 0 || next.beat <= end + (Song::kNoGap + 1) * slack;
  }

  static bool hasSilentBreaks(const std::vector<Place>& places, const std::vector<Frame>& frames) {
    for (std::size_t i = 0; i < places.size(); ++i) {
      if (places[i].beatsPerFrame > 0)
        continue;
      if (i + 1 == places.size() || places[i + 1].frame - places[i].frame < Song::kBreak)
        return false;
      const auto isSilent = [](const Frame& frame) { return frame.level == 0; };
      const auto first = frames.begin() + places[i].frame;
      if (!std::all_of(first, frames.begin() + places[i + 1].frame, isSilent))
        return false;
    }
    return true;
  }

  static bool unpackFrames(Unpacker& from, std::vector<Frame>& frames) {
    const std::uint64_t count = from.number(4);
    if (from.isBroken || count > std::uint64_t(Song::kMostFrames))
      return false;
    if (from.size - from.at != count * Frame::kBytes)
      return false;
    frames.resize(std::size_t(count));
    for (Frame& frame : frames) {
      frame.pitch = std::uint16_t(from.number(2));
      frame.level = std::uint16_t(from.number(2));
      frame.clarity = std::uint8_t(from.number(1));
      frame.fundamental = std::uint8_t(from.number(1));
    }
    return true;
  }
};

}  // namespace catcher
