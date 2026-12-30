// Which keys are held, by a finger or by the pedal.
#pragma once
#include "gs.h"

namespace beatkeys {

class HeldKeys {
public:
  void press(int key, bool fromSong, long long now) {
    mKeys[key] = {true, false, fromSong, ++mPresses, now};
  }

  // Returns false if the key was not down.
  bool release(int key) {
    if (!mKeys[key].down)
      return false;
    mKeys[key].down = false;
    mKeys[key].byPedal = mPedal;
    return true;
  }

  void setPedal(bool down) {
    mPedal = down;
    if (down)
      return;
    for (Key& key : mKeys)
      key.byPedal = false;
  }

  void releaseAll() {
    mPedal = false;
    for (Key& key : mKeys)
      key = Key{};
  }

  // The song has moved away from its note-offs and pedal-ups, so they may never come. Lets go of
  // every key it pressed, except those pressed within the last few samples: they belong to the
  // place it moved to. The pedal is let go for all keys, as nobody can tell who pressed it.
  void letGoOfSong(long long now, int samplesSinceMove) {
    setPedal(false);
    for (Key& key : mKeys) {
      const bool isNew = samplesSinceMove > 0 && now - key.pressedAt <= samplesSinceMove;
      if (key.fromSong && !isNew)
        key = Key{};
    }
  }

  // The last pressed of the held keys in a range, or -1.
  int newest(int from, int to) const {
    int best = -1;
    for (int key = from; key <= to; ++key) {
      if (!held(key))
        continue;
      if (best < 0 || mKeys[key].order > mKeys[best].order)
        best = key;
    }
    return best;
  }

private:
  struct Key {
    bool down = false, byPedal = false;
    bool fromSong = false;
    long long order = 0;
    long long pressedAt = 0;  // in samples
  };

  bool held(int key) const { return mKeys[key].down || mKeys[key].byPedal; }

  Key mKeys[128];
  long long mPresses = 0;
  bool mPedal = false;
};

}  // namespace beatkeys
