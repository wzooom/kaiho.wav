#pragma once
#include "voice.h"

namespace samplekeys {

// The keys being held, by a finger or by the pedal, oldest first. Glide needs them to slide back
// when one is let go.
class HeldKeys {
public:
  void clear() {
    mCount = 0;
    mPedal = false;
  }
  void press(const Voice::Note& note) {
    remove(note.key);
    if (mCount == kMost)
      remove(mKeys[0].note.key);
    mKeys[mCount++] = {note, true, false};
  }
  void letGo(int key) {
    if (!mPedal) {
      remove(key);
      return;
    }
    for (int i = 0; i < mCount; ++i) {
      if (mKeys[i].note.key == key)
        mKeys[i].byPedal = true;
    }
  }
  void setPedal(bool down) {
    mPedal = down;
    if (!down)
      keepIf([](const Held& held) { return !held.byPedal; });
  }
  // The pedal is let go for all keys, as nobody can tell who pressed it.
  void dropSongKeys(bool keepNew) {
    setPedal(false);
    keepIf([&](const Held& held) { return !held.note.fromSong || (keepNew && held.isNew); });
  }
  void startBuffer() {
    for (int i = 0; i < mCount; ++i)
      mKeys[i].isNew = false;
  }
  bool isHeld(int key) const {
    for (int i = 0; i < mCount; ++i) {
      if (mKeys[i].note.key == key)
        return true;
    }
    return false;
  }
  bool any() const { return mCount > 0; }
  const Voice::Note& newest() const { return mKeys[mCount - 1].note; }

private:
  static constexpr int kMost = 24;
  struct Held {
    Voice::Note note;
    bool isNew = false;    // pressed since the last buffer began
    bool byPedal = false;  // its key is up, and the pedal holds it
  };
  void remove(int key) {
    keepIf([&](const Held& held) { return held.note.key != key; });
  }
  template <class Test>
  void keepIf(Test keep) {
    int kept = 0;
    for (int i = 0; i < mCount; ++i) {
      if (keep(mKeys[i]))
        mKeys[kept++] = mKeys[i];
    }
    mCount = kept;
  }
  Held mKeys[kMost];
  int mCount = 0;
  bool mPedal = false;
};

// Notices when the song stops or jumps, because the note-offs of the notes it was playing may
// then never come.
class SongWatcher {
public:
  struct News {
    bool dropNotes = false;
    // The position is only told once per buffer, so a loop that wraps in the middle of one shows
    // up in the next, after the first notes of the new pass have begun. Those are kept.
    bool keepNew = false;
  };

  News follow(const gs::Transport& song, int frames, double hostRate) {
    const bool tempoKnown = song.bpm >= 5 && song.bpm <= 999;
    const double beatsOff = song.beat - mExpectedBeat;
    const bool positionMoves = song.beat != mLastBeat;  // some hosts never move it
    const bool stopped = mPlaying && !song.playing;
    // Without a real tempo there is no telling a jump from normal playing.
    const bool jumped = mPlaying && song.playing && positionMoves && tempoKnown &&
                        (beatsOff < -0.05 || beatsOff > 0.25);
    mPlaying = song.playing;
    mLastBeat = song.beat;
    mExpectedBeat = song.beat + (tempoKnown ? frames * song.bpm / 60 / hostRate : 0);
    return {stopped || jumped, jumped && beatsOff < 0};
  }
  bool playing() const { return mPlaying; }

private:
  bool mPlaying = false;
  double mLastBeat = 0;
  double mExpectedBeat = 0;
};

}  // namespace samplekeys
