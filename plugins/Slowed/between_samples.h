// Reads a recording at any position between its samples, without adding whistles.
#pragma once
#include "gs.h"
#include <vector>

namespace slowed {

class Interpolator {
public:
  static constexpr int kHalf = 12;
  static constexpr int kTaps = 2 * kHalf;

  void prepare() {
    if (!mTable.empty())
      return;
    mTable.resize(size_t((kSteps + 1) * kTaps));
    for (int step = 0; step <= kSteps; ++step)
      fillRow(step);
  }

  // `ring` holds left and right side by side. `mask` is its length in frames, less one.
  template <class Number>
  void read(const Number* ring, long long mask, double position, double* out) const {
    const double whole = std::floor(position);
    const double between = (position - whole) * kSteps;
    const int step = int(between);
    const double blend = between - step;
    const double* row = &mTable[size_t(step * kTaps)];
    const double* next = row + kTaps;
    const long long first = (long long)(whole) - (kHalf - 1);
    double left = 0;
    double right = 0;
    for (int j = 0; j < kTaps; ++j) {
      const double weight = row[j] + blend * (next[j] - row[j]);
      const Number* frame = ring + 2 * ((first + j) & mask);
      left += weight * frame[0];
      right += weight * frame[1];
    }
    out[0] = left;
    out[1] = right;
  }

private:
  static constexpr int kSteps = 256;

  static double bessel(double x) {
    double sum = 1;
    double term = 1;
    for (int n = 1; n < 30; ++n) {
      term *= x * x / (4.0 * n * n);
      sum += term;
    }
    return sum;
  }

  void fillRow(int step) {
    double* row = &mTable[size_t(step * kTaps)];
    double sum = 0;
    for (int j = 0; j < kTaps; ++j) {
      const double distance = j - (kHalf - 1) - step / double(kSteps);
      const double edge = distance / kHalf;
      const double angle = 0.92 * gs::kPi * distance;
      const double sinc = std::abs(angle) < 1e-12 ? 1 : std::sin(angle) / angle;
      row[j] = sinc * bessel(7 * std::sqrt(std::max(0.0, 1 - edge * edge)));
      sum += row[j];
    }
    for (int j = 0; j < kTaps; ++j)
      row[j] /= sum;
  }

  std::vector<double> mTable;
};

}  // namespace slowed
