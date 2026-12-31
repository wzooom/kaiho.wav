// Which notes one key press plays. Notes are MIDI numbers: 60 is middle C.
#pragma once
#include <algorithm>
#include <cstdlib>
#include <limits>

namespace easychords {

enum Voicing { kClose, kWide, kSmooth };

constexpr int kMaxUpperNotes = 6;
constexpr int kMaxNotes = kMaxUpperNotes + 1;

struct Chord {
  int n = 0;
  bool bass = false;         // with a bass note, note[0] is it
  int note[kMaxNotes] = {};  // low to high

  int upper() const { return bass ? 1 : 0; }  // index of the first note above the bass
};

constexpr int kScaleNotes = 7;
constexpr int kStackSize = 4;  // the 1st, 3rd, 5th and 7th, which inversions move around
constexpr int kLowestNote = 43;
constexpr int kHighestNote = 96;

// The song's scale, counted up from the note one key stands for.
struct ScaleFromKey {
  const int* steps;  // semitones from the root to each note of the scale
  int root;          // the song's key note, in the octave that was played
  int degree;        // which note of the scale the key stands for, 0 to 6

  int noteAt(int stepsUp) const {
    const int step = degree + stepsUp;
    return root + steps[step % kScaleNotes] + 12 * (step / kScaleNotes);
  }
};

inline ScaleFromKey scaleFromKey(int key, int root, int scale) {
  static constexpr int kSteps[2][kScaleNotes] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};
  // White keys C to B are the seven notes of the scale. A black key acts like the white one below.
  static constexpr int kDegree[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
  const int octave = std::clamp(key / 12, 4, 7);  // very low or high keys fold in
  const int nearestRoot = root > 5 ? root - 12 : root;
  return {kSteps[scale ? 1 : 0], octave * 12 + nearestRoot, kDegree[key % 12]};
}

// True if a note sits a semitone above one of the stack's notes, in any octave, which is harsh.
inline bool clashesWithStack(int note, const int* stack) {
  for (int i = 0; i < kStackSize; ++i) {
    if ((note - stack[i] + 120) % 12 == 1)
      return true;
  }
  return false;
}

// Fills `tones` in the order they join a chord: 1st, 3rd, 5th, 7th, then two of the 9th, 11th
// and 13th. Harsh ones are only used when there are not enough others.
inline void listChordTones(const ScaleFromKey& scale, int* tones) {
  for (int i = 0; i < kStackSize; ++i)
    tones[i] = scale.noteAt(2 * i);
  int found = kStackSize;
  for (const bool harsh : {false, true}) {
    for (const int stepsUp : {8, 10, 12}) {
      const int note = scale.noteAt(stepsUp);
      if (found < kMaxUpperNotes && clashesWithStack(note, tones) == harsh)
        tones[found++] = note;
    }
  }
}

// Arranges the first `count` tones into notes, low to high. An inversion moves that many of the
// lowest stack notes up an octave.
inline void arrange(const int* tones, int count, int inversion, int voicing, int root, int* notes) {
  const int stacked = std::min(count, kStackSize);
  for (int i = 0; i < stacked; ++i) {
    const int from = i + inversion;
    notes[i] = from < stacked ? tones[from] : tones[from - stacked] + 12;
  }
  if (voicing == kSmooth) {
    // Start every chord within the same octave, so that chords stay close to each other.
    while (notes[0] >= root + 7) {
      for (int i = 0; i < stacked; ++i)
        notes[i] -= 12;
    }
  }
  if (voicing == kWide) {
    notes[1] += 12;
    std::sort(notes, notes + stacked);
  }

  // Extra notes go on top, where they sound like colour and not like mud.
  for (int i = stacked; i < count; ++i) {
    const int below = notes[i - 1];
    notes[i] = tones[i] % 12 + 12 * (below / 12);
    while (notes[i] <= below)
      notes[i] += 12;
  }

  for (int i = 0; i < count; ++i) {
    while (notes[i] > kHighestNote)
      notes[i] -= 12;
    while (notes[i] < kLowestNote)
      notes[i] += 12;
  }
  std::sort(notes, notes + count);
}

// Adds up how far each note is from the closest one in the other chord.
inline int distanceToNearest(const int* notes, int count, const int* others, int otherCount) {
  int total = 0;
  for (int i = 0; i < count; ++i) {
    int nearest = 128;  // further than any two MIDI notes
    for (int j = 0; j < otherCount; ++j) {
      nearest = std::min(nearest, std::abs(notes[i] - others[j]));
    }
    total += nearest;
  }
  return total;
}

// The notes one key press makes. `last` is the chord before it, used by Smooth, or null.
inline Chord chordFor(int key, int root, int scale, int size, int voicing, bool bass,
                      const Chord* last) {
  static constexpr bool kIsBlack[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
  key = std::clamp(key, 0, 127);
  const int count = 3 + std::clamp(size, 0, 2) + (kIsBlack[key % 12] ? 1 : 0);
  const ScaleFromKey fromKey = scaleFromKey(key, root, scale);
  int tones[kMaxUpperNotes];
  listChordTones(fromKey, tones);

  // Smooth picks the inversion that moves least from the last chord. On a tie, and for the first
  // chord, the lowest inversion wins, which keeps the root at the bottom.
  const int inversions = voicing == kSmooth ? std::min(count, kStackSize) : 1;
  int best[kMaxUpperNotes] = {};
  int bestMovement = std::numeric_limits<int>::max();
  for (int inversion = 0; inversion < inversions; ++inversion) {
    int notes[kMaxUpperNotes];
    arrange(tones, count, inversion, voicing, fromKey.root, notes);
    int movement = 0;
    if (voicing == kSmooth && last) {
      const int* lastNotes = last->note + last->upper();
      const int lastCount = last->n - last->upper();
      movement = distanceToNearest(notes, count, lastNotes, lastCount) +
                 distanceToNearest(lastNotes, lastCount, notes, count);
    }
    if (movement < bestMovement) {
      bestMovement = movement;
      std::copy(notes, notes + count, best);
    }
  }

  Chord chord;
  chord.bass = bass;
  if (bass) {
    int bassNote = 36 + tones[0] % 12;
    if (bassNote >= best[0])
      bassNote -= 12;
    chord.note[chord.n++] = bassNote;
  }
  for (int i = 0; i < count; ++i)
    chord.note[chord.n++] = best[i];
  return chord;
}

}  // namespace easychords
