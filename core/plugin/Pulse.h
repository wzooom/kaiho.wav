// The soft swell that the window makes on the beat while the song plays.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#if defined(__APPLE__)
#include <objc/message.h>
#endif

// Written by the audio thread, read by the window.
struct SongPosition {
  std::atomic<double> beat{0};
  std::atomic<double> bpm{120};
  std::atomic<bool> isPlaying{false};
};

inline double secondsNow() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// Whether the person has asked their Mac to avoid movement.
inline bool wantsLessMotion() {
#if defined(__APPLE__)
  // [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion], from plain C++.
  using GetWorkspace = id (*)(Class, SEL);
  using GetAnswer = BOOL (*)(id, SEL);
  const id workspace = reinterpret_cast<GetWorkspace>(objc_msgSend)(
      objc_getClass("NSWorkspace"), sel_registerName("sharedWorkspace"));
  return reinterpret_cast<GetAnswer>(objc_msgSend)(
      workspace, sel_registerName("accessibilityDisplayShouldReduceMotion"));
#else
  return false;
#endif
}

class Pulse {
public:
  struct Now {
    double age = 1;       // how far between this swell and the next, 0 to 1
    double strength = 0;  // 0 to 1
  };

  explicit Pulse(const SongPosition& song) : mSong(song) {}

  Now now() {
    const bool isPlaying = mSong.isPlaying.load(std::memory_order_relaxed);
    if (mIsStill || !isPlaying)
      return {};
    return at(secondsNow(), mSong.beat.load(std::memory_order_relaxed),
              mSong.bpm.load(std::memory_order_relaxed));
  }

  Now at(double seconds, double beat, double bpm) {
    if (beat != mLastBeat) {
      mLastBeat = beat;
      mLastMoved = seconds;
    }
    // Hosts may stop calling a plugin without telling it that the song has stopped.
    if (seconds - mLastMoved > kStoppedAfterSeconds)
      return {};
    const double beats = beatsPerSwell(bpm);
    const double swell = std::floor(beat / beats);
    // A short section on repeat starts again more often than the tempo alone would.
    if (swell != mSwell && seconds - mSwellStarted >= kShortestSeconds) {
      mSwell = swell;
      mSwellStarted = seconds;
    }
    return shapeAt(std::min(1.0, (seconds - mSwellStarted) * bpm / 60 / beats));
  }

private:
  // More than three flashes a second can harm people with photosensitive epilepsy.
  static constexpr double kShortestSeconds = 0.34;
  static_assert(3 * kShortestSeconds > 1);
  static constexpr double kMostPerSecond = 2.5;  // at a steady tempo
  static constexpr double kRise = 0.15;          // part of a swell
  static constexpr double kStoppedAfterSeconds = 0.3;

  static double beatsPerSwell(double bpm) {
    double beats = 1;
    while (bpm / 60 / beats > kMostPerSecond)
      beats *= 2;
    return beats;
  }

  static Now shapeAt(double age) {
    const double rise = std::min(1.0, age / kRise);
    const double left = 1 - std::max(0.0, age - kRise) / (1 - kRise);
    return {age, rise * rise * (3 - 2 * rise) * left * left};
  }

  const SongPosition& mSong;
  const bool mIsStill = wantsLessMotion();
  double mLastBeat = -1e9;
  double mLastMoved = -1e9;
  double mSwell = -1e9;
  double mSwellStarted = -1e9;
};
