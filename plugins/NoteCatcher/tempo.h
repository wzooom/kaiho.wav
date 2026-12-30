#pragma once
#include "gs.h"

namespace catcher {

constexpr double kSlowest = 5;  // beats per minute
constexpr double kFastest = 999;

// The tempo a host gives, kept to what songs can have. Zero and below mean it has none to give.
inline double usableTempo(double bpm) {
  constexpr double kUsual = 120;
  if (!std::isfinite(bpm) || bpm <= 0)
    return kUsual;
  return std::clamp(bpm, kSlowest, kFastest);
}

}  // namespace catcher
