// The notes waiting for the next block, in the order the sound code needs them.
#pragma once
#include "gs.h"

namespace gs {

class EventQueue {
public:
  static constexpr int kMaxEvents = 1024;

  // Hosts may send events out of order, so this sorts them by time.
  void add(const NoteEvent& event) {
    if (mSize == kMaxEvents) {
      mSize = 0;
      mOverflowed = true;
    }
    int place = mSize;
    while (place > 0 && mEvents[place - 1].offset > event.offset) {
      mEvents[place] = mEvents[place - 1];
      --place;
    }
    mEvents[place] = event;
    ++mSize;
  }

  // True when there were too many events to keep. A lost note-off would leave its note hanging, so
  // reset the plugin before playing what is left.
  bool overflowed() const { return mOverflowed; }

  void keepWithin(int frames) {
    for (int i = 0; i < mSize; ++i)
      mEvents[i].offset = std::clamp(mEvents[i].offset, 0, frames - 1);
  }

  void clear() {
    mSize = 0;
    mOverflowed = false;
  }

  const NoteEvent* data() const { return mEvents; }
  int size() const { return mSize; }

private:
  NoteEvent mEvents[kMaxEvents];
  int mSize = 0;
  bool mOverflowed = false;
};

}  // namespace gs
