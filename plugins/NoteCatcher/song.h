// Everything heard so far, in the order of the song. Playing a part again changes only that part.
#pragma once
#include "ear.h"

namespace catcher {

// About how long a frame lasts. Its exact length depends on the sample rate.
constexpr double kFrameSeconds = 0.01;

struct Range {
  double from = 0, to = 0;  // beats
  bool isEmpty() const { return to <= from; }
};

// From one frame onwards, the song is at this place and moves at this tempo.
struct Place {
  int frame = 0;
  double beat = 0;
  double bpm = 120;
  double beatsPerFrame = 0;  // 0 for a break, where the song was never played
};

class Song {
public:
  static constexpr int kMostFrames = 91000;  // 15 minutes, at any sample rate
  static constexpr int kBreak = 12;          // frames of silence, so that no note crosses it
  static constexpr double kNoGap = 4;        // frames: a jump this small needs no break

  // Frames next to each other in the song, with no break between them.
  struct Part {
    int first = 0, last = 0;  // up to, and not including, the last
    Range beats;
  };

  const std::vector<Frame>& frames() const { return mFrames; }
  const std::vector<Place>& places() const { return mPlaces; }
  int size() const { return int(mFrames.size()); }
  bool isEmpty() const { return mFrames.empty(); }

  // A frame that lies before the end is left out: hosts can step back by a moment.
  void add(const Frame& frame, double beat, double bpm, double beatsPerFrame) {
    const double end = beatAt(size());
    if (!isEmpty() && beat < end - 0.5 * beatsPerFrame)
      return;
    if (!isEmpty() && beat > end + kNoGap * beatsPerFrame)
      addBreak(end);
    if (isEmpty() || !carriesOn(beat, bpm, beatsPerFrame))
      mPlaces.push_back({size(), beat, bpm, beatsPerFrame});
    mFrames.push_back(frame);
  }

  void addFrom(const Song& other, int first, int last) {
    size_t next = other.placeIndex(first);
    while (first < last) {
      const Place& place = other.mPlaces[next++];
      const bool isLastPlace = next == other.mPlaces.size();
      const int end = isLastPlace ? last : std::min(last, other.mPlaces[next].frame);
      const int before = size();
      for (; first < end && size() == before; ++first) {
        const double beat = place.beat + (first - place.frame) * place.beatsPerFrame;
        add(other.mFrames[first], beat, place.bpm, place.beatsPerFrame);
      }
      // The rest follow the first one at the same speed.
      mFrames.insert(mFrames.end(), other.mFrames.begin() + first, other.mFrames.begin() + end);
      first = end;
    }
  }

  void cutTo(int count) {
    if (count >= size())
      return;
    mFrames.resize(std::max(0, count));
    while (!mPlaces.empty() && mPlaces.back().frame >= size())
      mPlaces.pop_back();
    if (!mPlaces.empty() && mPlaces.back().beatsPerFrame == 0)
      cutTo(mPlaces.back().frame);
  }

  // Leaves out everything from this beat on.
  void cutFrom(double beat) {
    const std::vector<Part> all = parts();
    for (const Part& part : all) {
      if (part.beats.to > beat) {
        cutTo(frameAt(part, beat));
        return;
      }
    }
  }

  double beatAt(int frame) const {
    if (mPlaces.empty())
      return 0;
    const Place& place = mPlaces[placeIndex(frame)];
    return place.beat + (frame - place.frame) * place.beatsPerFrame;
  }

  double tempoAt(int frame) const { return mPlaces.empty() ? 120 : mPlaces[placeIndex(frame)].bpm; }

  std::vector<Part> parts() const {
    std::vector<Part> parts;
    bool isInside = false;
    for (const Place& place : mPlaces) {
      const bool isBreak = place.beatsPerFrame == 0;
      if (isInside && isBreak)
        endPart(parts.back(), place.frame);
      if (!isInside && !isBreak)
        parts.push_back({place.frame, 0, {place.beat, 0}});
      isInside = !isBreak;
    }
    if (isInside)
      endPart(parts.back(), size());
    return parts;
  }

  // The first frame of the part that is at this beat or later.
  int frameAt(const Part& part, double beat) const {
    constexpr double kRounding = 1e-6;
    int from = part.first;
    int to = part.last;
    while (from < to) {
      const int middle = (from + to) / 2;
      if (beatAt(middle) < beat - kRounding)
        from = middle + 1;
      else
        to = middle;
    }
    return from;
  }

  // Puts back what save() in listener.h wrote. The caller has checked that it makes sense.
  static Song from(std::vector<Frame> frames, std::vector<Place> places) {
    Song song;
    song.mFrames = std::move(frames);
    song.mPlaces = std::move(places);
    return song;
  }

private:
  bool carriesOn(double beat, double bpm, double beatsPerFrame) const {
    const Place& last = mPlaces.back();
    const bool isSameSpeed = last.bpm == bpm && last.beatsPerFrame == beatsPerFrame;
    return isSameSpeed && std::abs(beatAt(size()) - beat) < 0.1 * beatsPerFrame;
  }

  void addBreak(double beat) {
    mPlaces.push_back({size(), beat, 120, 0});
    mFrames.resize(mFrames.size() + kBreak);
  }

  void endPart(Part& part, int last) const {
    part.last = last;
    // Asked for from the last frame, because a break starts at the next one.
    const Place& place = mPlaces[placeIndex(last - 1)];
    part.beats.to = place.beat + (last - place.frame) * place.beatsPerFrame;
  }

  size_t placeIndex(int frame) const {
    const auto isAfter = [](int wanted, const Place& place) { return wanted < place.frame; };
    const auto next = std::upper_bound(mPlaces.begin(), mPlaces.end(), frame, isAfter);
    return next == mPlaces.begin() ? 0 : size_t(next - mPlaces.begin()) - 1;
  }

  std::vector<Frame> mFrames;
  std::vector<Place> mPlaces;  // in order, and the first is for frame 0
};

// Puts a new take into the song. Inside `replaced` only the take counts. Everywhere else the old
// song stays, and the take fills in what was never heard before.
class Mixer {
public:
  static Song mix(const Song& old, const Song& take, const Range& replaced) {
    std::vector<Piece> pieces;
    const std::vector<Song::Part> oldParts = old.parts();
    for (const Song::Part& part : take.parts()) {
      addPiece(pieces, take, part, overlap(part.beats, replaced));
      for (const Range& range : without({part.beats}, replaced)) {
        std::vector<Range> unheard = {range};
        for (const Song::Part& heard : oldParts)
          unheard = without(unheard, heard.beats);
        for (const Range& gap : unheard)
          addPiece(pieces, take, part, gap);
      }
    }
    for (const Song::Part& part : oldParts) {
      for (const Range& range : without({part.beats}, replaced))
        addPiece(pieces, old, part, range);
    }
    std::sort(pieces.begin(), pieces.end(),
              [](const Piece& a, const Piece& b) { return a.beat < b.beat; });
    Song mixed;
    for (const Piece& piece : pieces)
      mixed.addFrom(*piece.song, piece.first, piece.last);
    return mixed;
  }

private:
  struct Piece {
    const Song* song;
    int first, last;
    double beat;
  };

  static Range overlap(const Range& a, const Range& b) {
    return {std::max(a.from, b.from), std::min(a.to, b.to)};
  }

  static std::vector<Range> without(const std::vector<Range>& ranges, const Range& removed) {
    if (removed.isEmpty())
      return ranges;
    std::vector<Range> left;
    for (const Range& range : ranges) {
      const Range before = {range.from, std::min(range.to, removed.from)};
      const Range after = {std::max(range.from, removed.to), range.to};
      if (!before.isEmpty())
        left.push_back(before);
      if (!after.isEmpty())
        left.push_back(after);
    }
    return left;
  }

  static void addPiece(std::vector<Piece>& pieces, const Song& song, const Song::Part& part,
                       const Range& range) {
    if (range.isEmpty())
      return;
    const int first = song.frameAt(part, range.from);
    const int last = song.frameAt(part, range.to);
    if (first < last)
      pieces.push_back({&song, first, last, song.beatAt(first)});
  }
};

}  // namespace catcher
