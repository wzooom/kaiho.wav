// What happens to the notes after they have been heard: the key, the grid, octaves and harmony.
// All of it is worked out again from the heard notes whenever a control moves.
#pragma once
#include "gs.h"
#include <vector>

namespace catcher {

enum class Harmony { None, OctaveAbove, OctaveBelow, ThirdAbove, ThirdBelow, FifthAbove };

struct Settings {
  int key = -1;    // 0 to 11 for C to B, or -1 to work it out
  int scale = -1;  // 0 major, 1 minor, or -1 to work it out
  bool snapsToKey = true;
  double grid = 0;           // in beats, or 0 for none
  double shortest = 0.08;    // seconds
  double sensitivity = 0.5;  // 0 to 1
  int octave = 0;
  Harmony harmony = Harmony::None;
  double beatsPerBar = 4;  // from the time signature

  bool operator==(const Settings& other) const {
    return key == other.key && scale == other.scale && snapsToKey == other.snapsToKey &&
           grid == other.grid && shortest == other.shortest && octave == other.octave &&
           sensitivity == other.sensitivity && harmony == other.harmony &&
           beatsPerBar == other.beatsPerBar;
  }
};

// A note as it was heard, placed in the song.
struct HeardNote {
  double start = 0, end = 0;  // beats
  double seconds = 0;
  double pitch = 60;  // with the part that is out of tune
  int velocity = 80;
  bool followsOn = false;  // no gap and no new attack since the note before
};

// A note ready to use.
struct Note {
  double start = 0, length = 0;  // beats
  int pitch = 60;
  int velocity = 80;
  bool isHarmony = false;
};

struct Key {
  int root = 0;
  bool isMinor = false;

  static const int* steps(bool isMinor) {
    static constexpr int kSteps[2][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};
    return kSteps[isMinor];
  }

  // Which note of the scale this is, 0 to 6, or -1 if it does not belong to the key.
  int degreeOf(int pitch) const {
    const int above = ((pitch - root) % 12 + 12) % 12;
    for (int degree = 0; degree < 7; ++degree) {
      if (steps(isMinor)[degree] == above)
        return degree;
    }
    return -1;
  }

  int nearest(double pitch) const {
    int best = int(std::lround(pitch));
    double distance = 1e9;
    const int middle = best;
    for (int note = middle - 2; note <= middle + 2; ++note) {
      if (degreeOf(note) < 0 || std::abs(note - pitch) >= distance)
        continue;
      distance = std::abs(note - pitch);
      best = note;
    }
    return best;
  }

  // Moves by steps of the scale. A note from outside the key moves as its neighbour would.
  int moved(int pitch, int steps) const {
    const int home = nearest(pitch);
    const int degree = degreeOf(home) + steps;
    const int octave = degree >= 0 ? degree / 7 : -1;
    const int* scale = Key::steps(isMinor);
    return pitch + scale[degree - 7 * octave] + 12 * octave - scale[degreeOf(home)];
  }
};

// ---- Finding the key ----

// How much of the time each of the 12 notes sounds, matched to the Krumhansl-Kessler key profiles
// (published listening-test averages, 1982).
class KeyFinder {
public:
  explicit KeyFinder(const std::vector<HeardNote>& notes) {
    for (const HeardNote& note : notes) {
      const int pitch = int(std::lround(note.pitch));
      mTime[(pitch % 12 + 12) % 12] += note.seconds;
      mTotal += note.seconds;
    }
  }

  // Tries every key, or only those that the user has not ruled out.
  Key find(int wantedRoot, int wantedScale) const {
    Key best;
    double bestScore = -1e9;
    for (int candidate = 0; candidate < 24; ++candidate) {
      const Key key{candidate / 2, candidate % 2 == 1};
      if (wantedRoot >= 0 && key.root != wantedRoot)
        continue;
      if (wantedScale >= 0 && key.isMinor != (wantedScale == 1))
        continue;
      const double score = fit(key) - kOutsideCost * shareOutside(key);
      if (score <= bestScore)
        continue;
      bestScore = score;
      best = key;
    }
    return best;
  }

private:
  // Notes are moved into the key that is found here, so a key that leaves some of them out has to
  // be a much better match to win.
  static constexpr double kOutsideCost = 4;

  double shareOutside(const Key& key) const {
    double outside = 0;
    for (int pitch = 0; pitch < 12; ++pitch) {
      if (key.degreeOf(pitch) < 0)
        outside += mTime[pitch];
    }
    return mTotal > 0 ? outside / mTotal : 0;
  }

  double fit(const Key& key) const {
    static constexpr double kProfiles[2][12] = {
        {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88},
        {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17}};
    const double* profile = kProfiles[key.isMinor];
    double profileMean = 0;
    for (int i = 0; i < 12; ++i)
      profileMean += profile[i] / 12;
    double together = 0;
    double timeSpread = 0;
    double profileSpread = 0;
    for (int i = 0; i < 12; ++i) {
      const double a = mTime[(i + key.root) % 12] - mTotal / 12;
      const double b = profile[i] - profileMean;
      together += a * b;
      timeSpread += a * a;
      profileSpread += b * b;
    }
    return together / (std::sqrt(timeSpread * profileSpread) + 1e-12);
  }

  double mTime[12] = {};
  double mTotal = 0;
};

// ---- From heard notes to finished ones ----

struct Arrangement {
  std::vector<Note> notes;  // in time order
  Key key;
};

class Arranger {
public:
  // `origin` is where the grid is counted from: the start of the song, or the first note.
  static Arrangement arrange(const std::vector<HeardNote>& heard, const Settings& settings,
                             double origin) {
    Arrangement result;
    const std::vector<HeardNote> kept = withoutShortOnes(heard, settings.shortest);
    result.key = KeyFinder(kept).find(settings.key, settings.scale);
    std::vector<Note> tune;
    for (const HeardNote& note : kept)
      tune.push_back(finish(note, result.key, settings));
    if (settings.grid > 0)
      snapToGrid(tune, settings.grid, origin);
    result.notes = withHarmony(tune, result.key, settings.harmony);
    return result;
  }

private:
  // A note too short to keep is usually a slip in the middle of a longer one, so the note before
  // it carries on over the gap.
  static std::vector<HeardNote> withoutShortOnes(const std::vector<HeardNote>& heard,
                                                 double shortest) {
    std::vector<HeardNote> kept;
    bool isJoined = false;
    for (const HeardNote& note : heard) {
      const bool continues = note.followsOn && isJoined;
      if (note.seconds < shortest) {
        if (continues)
          extend(kept.back(), note);
        isJoined = continues;
        continue;
      }
      const bool isSame = continues && std::lround(note.pitch) == std::lround(kept.back().pitch);
      if (isSame)
        extend(kept.back(), note);
      else
        kept.push_back(note);
      isJoined = true;
    }
    return kept;
  }

  static void extend(HeardNote& note, const HeardNote& over) {
    note.end = over.end;
    note.seconds += over.seconds;
  }

  static Note finish(const HeardNote& heard, const Key& key, const Settings& settings) {
    Note note;
    note.start = heard.start;
    note.length = heard.end - heard.start;
    note.velocity = heard.velocity;
    const int plain = int(std::lround(heard.pitch));
    note.pitch = settings.snapsToKey ? key.nearest(heard.pitch) : plain;
    note.pitch = intoRange(note.pitch + 12 * settings.octave);
    return note;
  }

  static int intoRange(int pitch) {
    while (pitch > 127)
      pitch -= 12;
    while (pitch < 0)
      pitch += 12;
    return pitch;
  }

  // One note at a time stays one note at a time. When two land on the same line, the longer wins.
  static void snapToGrid(std::vector<Note>& tune, double grid, double origin) {
    auto nearestLine = [&](double beat) {
      return origin + grid * std::floor((beat - origin) / grid + 0.5);
    };
    std::vector<Note> snapped;
    std::vector<double> heardLengths;
    for (Note note : tune) {
      const double heardLength = note.length;
      const double end = nearestLine(note.start + note.length);
      note.start = nearestLine(note.start);
      note.length = std::max(grid, end - note.start);
      if (!snapped.empty() && note.start <= snapped.back().start + 0.5 * grid) {
        if (heardLength <= heardLengths.back())
          continue;
        snapped.pop_back();
        heardLengths.pop_back();
      }
      if (!snapped.empty()) {
        Note& before = snapped.back();
        before.length = std::min(before.length, note.start - before.start);
      }
      snapped.push_back(note);
      heardLengths.push_back(heardLength);
    }
    tune = snapped;
  }

  static std::vector<Note> withHarmony(const std::vector<Note>& tune, const Key& key,
                                       Harmony harmony) {
    std::vector<Note> notes;
    for (const Note& note : tune) {
      notes.push_back(note);
      if (harmony == Harmony::None)
        continue;
      Note second = note;
      second.isHarmony = true;
      second.pitch = intoRange(harmonyFor(note.pitch, key, harmony));
      if (second.pitch != note.pitch)
        notes.push_back(second);
    }
    return notes;
  }

  static int harmonyFor(int pitch, const Key& key, Harmony harmony) {
    switch (harmony) {
      case Harmony::OctaveAbove:
        return pitch + 12;
      case Harmony::OctaveBelow:
        return pitch - 12;
      case Harmony::ThirdAbove:
        return key.moved(pitch, 2);
      case Harmony::ThirdBelow:
        return key.moved(pitch, -2);
      case Harmony::FifthAbove:
        return key.moved(pitch, 4);
      case Harmony::None:
        break;
    }
    return pitch;
  }
};

}  // namespace catcher
