// How one Dotto tells another where the kicks are.
//
// GarageBand gives plugins no sidechain input. But every Dotto in a song lives in the
// same process, so a Dotto on the kick track can write each hit, by song position, on a
// shared timeline and the Dottos on other tracks can read it. GarageBand may render a
// track before the kick track. Because the timeline is kept by song position, such a
// track still ducks exactly right from the second time a section plays.
//
// Lock-free. Slots are 1/16 of a beat; each holds the exact position of a hit, or none.
#pragma once
#include <atomic>
#include <cmath>

namespace dotto {

class KickBus {
public:
  static constexpr int kChannels = 4;
  static constexpr int kSlots = 1 << 15;  // 2048 beats, then it wraps
  static constexpr double kPerBeat = 16.0;
  static constexpr double kNone = -1.0e9;

  static KickBus& get() {
    static KickBus bus;
    return bus;
  }

  void clear() {
    for (auto& channel : mHits) {
      for (auto& hit : channel)
        hit.store(kNone, std::memory_order_relaxed);
    }
  }

  static long long slotOf(double beat) { return (long long)(std::floor(beat * kPerBeat)); }

  void write(int channel, double beat) {
    hitAt(channel, slotOf(beat)).store(beat, std::memory_order_release);
  }

  void erase(int channel, long long slot) {
    hitAt(channel, slot).store(kNone, std::memory_order_release);
  }

  // Latest hit in (beat - span, beat], or kNone.
  double latest(int channel, double beat, double span) const {
    const long long last = slotOf(beat);
    const long long first = slotOf(beat - span);
    for (long long slot = last; slot >= first; --slot) {
      const double hit = hitAt(channel, slot).load(std::memory_order_acquire);
      // The timeline wraps, so a slot can hold a hit from another part of a long song.
      const bool belongsHere = hit != kNone && slotOf(hit) == slot;
      if (belongsHere && hit <= beat && hit > beat - span)
        return hit;
    }
    return kNone;
  }

private:
  KickBus() { clear(); }

  // Also right for positions before the start of the song, which are negative.
  static int wrapped(long long slot) { return int(((slot % kSlots) + kSlots) % kSlots); }

  std::atomic<double>& hitAt(int channel, long long slot) { return mHits[channel][wrapped(slot)]; }

  const std::atomic<double>& hitAt(int channel, long long slot) const {
    return mHits[channel][wrapped(slot)];
  }

  std::atomic<double> mHits[kChannels][kSlots];
};
static_assert(std::atomic<double>::is_always_lock_free, "KickBus must be lock-free");

}  // namespace dotto
