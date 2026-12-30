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
  static constexpr int kSlots = 1 << 15;          // 2048 beats, then it wraps
  static constexpr double kPerBeat = 16.0;
  static constexpr double kNone = -1.0e9;

  static KickBus& get() { static KickBus bus; return bus; }

  void clear() { for (auto& c : mSlot) for (auto& s : c) s.store(kNone, std::memory_order_relaxed); }
  static long long slotOf(double beat) { return (long long)(std::floor(beat * kPerBeat)); }

  void write(int ch, double beat) { at(ch, slotOf(beat)).store(beat, std::memory_order_release); }
  void erase(int ch, long long slot) { at(ch, slot).store(kNone, std::memory_order_release); }

  // Latest hit in (beat - span, beat], or kNone.
  double latest(int ch, double beat, double span) const {
    const long long last = slotOf(beat), first = slotOf(beat - span);
    for (long long s = last; s >= first; --s) {
      const double v = at(ch, s).load(std::memory_order_acquire);
      if (v != kNone && slotOf(v) == s && v <= beat && v > beat - span) return v;
    }
    return kNone;
  }

private:
  KickBus() { clear(); }
  static int index(long long s) { return int(((s % kSlots) + kSlots) % kSlots); }
  std::atomic<double>& at(int ch, long long s) { return mSlot[ch][index(s)]; }
  const std::atomic<double>& at(int ch, long long s) const { return mSlot[ch][index(s)]; }
  std::atomic<double> mSlot[kChannels][kSlots];
};
static_assert(std::atomic<double>::is_always_lock_free, "KickBus must be lock-free");

} // namespace dotto
