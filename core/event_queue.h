// The notes waiting for the next block, in the order the sound code needs them.
#pragma once
#include <climits>
#include "gs.h"

namespace gs {

class EventQueue {
public:
  static constexpr int kMaxEvents = 1024;

  // Hosts may send events out of order, so this sorts them by time.
  void add(const NoteEvent& event) {
    if (mSize == kMaxEvents)
      startOver();
    int place = mSize;
    while (place > 0 && mEvents[place - 1].offset > event.offset) {
      mEvents[place] = mEvents[place - 1];
      --place;
    }
    mEvents[place] = event;
    ++mSize;
  }

  void keepWithin(int frames) {
    for (int i = 0; i < mSize; ++i)
      mEvents[i].offset = std::clamp(mEvents[i].offset, 0, frames - 1);
  }

  void clear() { mSize = 0; }

  const NoteEvent* data() const { return mEvents; }
  int size() const { return mSize; }

private:
  // There are too many events to keep. A lost note-off would leave its note hanging, so forget them
  // all, and before anything else let go of every note and centre the pitch wheel.
  void startOver() {
    constexpr int kFirst = INT_MIN;  // keepWithin() moves it to the start of the block
    mEvents[0] = {kFirst, NoteEvent::Control, kSustainPedal, 0};
    mEvents[1] = {kFirst, NoteEvent::Control, kAllNotesOff, 0};
    mEvents[2] = {kFirst, NoteEvent::Bend, 0, 0};
    mSize = 3;
  }

  NoteEvent mEvents[kMaxEvents];
  int mSize = 0;
};

}  // namespace gs
