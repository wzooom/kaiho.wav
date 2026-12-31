// Works out the pitch of one short moment of sound. Written from standard published methods, as in
// our website tool: the sound is compared with itself a little later, and the first delay at which
// it matches well is one cycle of the note.
#pragma once
#include "gs.h"
#include <complex>
#include <vector>

namespace catcher {

// One moment, packed small so that a take can be saved inside a song.
struct Frame {
  static constexpr int kBytes = 6;
  std::uint16_t pitch = 0;       // note number times 256, or 0 when nothing repeats
  std::uint16_t level = 0;       // decibels above -120, times 256
  std::uint8_t clarity = 0;      // how well the sound repeats, 0 to 255
  std::uint8_t fundamental = 0;  // how strong the note's own frequency is, 0 to 255 for 0 to 1

  bool hasPitch() const { return pitch > 0; }
  double note() const { return pitch / 256.0; }
  double db() const { return level / 256.0 - 120; }
  double amplitude() const { return level ? gs::dbToGain(db()) : 0; }
};

class Ear {
public:
  static constexpr double kHop = 0.01;  // seconds
  static constexpr double kLowestHz = 30;
  static constexpr double kHighestHz = 2000;

  // Rates from 11000 to 22000 are expected.
  void setRate(double rate) {
    if (rate == mRate)
      return;
    mRate = rate;
    mSpan = rate < 15000 ? 512 : 1024;
    mHop = int(std::lround(rate * kHop));
    makeTables();
  }

  int span() const { return mSpan; }
  int needs() const { return 2 * mSpan; }  // samples to hear one frame
  int hop() const { return mHop; }
  double secondsPerFrame() const { return mHop / mRate; }

  Frame hear(const double* x) {
    Frame frame;
    frame.level = levelOf(x);
    if (frame.level == 0)
      return frame;
    compareWithItself(x);
    const Match match = firstGoodMatch();
    if (match.strength <= 0)
      return frame;
    const double hz = mRate / match.delay;
    frame.pitch = std::uint16_t(std::lround((69 + 12 * std::log2(hz / 440)) * 256));
    frame.clarity = std::uint8_t(std::lround(255 * gs::clamp01(match.strength)));
    frame.fundamental = std::uint8_t(std::lround(255 * fundamentalShare(x, hz)));
    return frame;
  }

  // Frame::level for the first span() samples, or 0 for silence.
  std::uint16_t levelOf(const double* x) const {
    const double loudness = weightedLoudness(x);
    if (loudness < kSilence)
      return 0;
    const double db = 20 * std::log10(loudness);
    return std::uint16_t(std::clamp((db + 120) * 256, 0.0, 65535.0));
  }

private:
  static constexpr double kSilence = 1e-5;
  static constexpr double kNearlyBest = 0.93;

  struct Match {
    double delay = 0;
    double strength = 0;
  };
  using Complex = std::complex<double>;

  void makeTables() {
    const int size = needs();
    mTurns.resize(size / 2);
    for (int k = 0; k < size / 2; ++k)
      mTurns[k] = std::polar(1.0, -2 * gs::kPi * k / size);
    mOrder.assign(size, 0);
    for (int i = 1; i < size; ++i)
      mOrder[i] = (mOrder[i >> 1] >> 1) | (i & 1 ? size / 2 : 0);
    mShortWindow = hann(mSpan);
    mLongWindow = hann(size);
    mSpectrum.resize(size);
    mMatches.resize(mSpan + 2);
  }

  static std::vector<double> hann(int size) {
    std::vector<double> window(size);
    for (int i = 0; i < size; ++i)
      window[i] = 0.5 - 0.5 * std::cos(2 * gs::kPi * (i + 0.5) / size);
    return window;
  }

  double weightedLoudness(const double* x) const {
    double sum = 0;
    for (int i = 0; i < mSpan; ++i)
      sum += mShortWindow[i] * x[i] * x[i];
    return std::sqrt(sum / (0.5 * mSpan));
  }

  // Fast Fourier transform, in place.
  void transform(std::vector<Complex>& data) const {
    const int size = int(data.size());
    for (int i = 0; i < size; ++i) {
      if (i < mOrder[i])
        std::swap(data[i], data[mOrder[i]]);
    }
    for (int half = 1; half < size; half *= 2) {
      const int stride = size / (2 * half);
      for (int start = 0; start < size; start += 2 * half) {
        for (int k = 0; k < half; ++k) {
          butterfly(data[start + k], data[start + k + half], mTurns[k * stride]);
        }
      }
    }
  }

  // The library's own multiplication checks for infinities, which is several times slower.
  static Complex times(const Complex& a, const Complex& b) {
    return {a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()};
  }

  static void butterfly(Complex& a, Complex& b, const Complex& turn) {
    const Complex turned = times(b, turn);
    b = a - turned;
    a += turned;
  }

  // Fills mMatches: 1 where the sound repeats exactly after that delay, 0 where it does not at all.
  void compareWithItself(const double* x) {
    const int size = needs();
    // Two real transforms for the price of one: the first half as the real part, all of it as
    // the imaginary part.
    for (int i = 0; i < size; ++i)
      mSpectrum[i] = {i < mSpan ? x[i] : 0.0, x[i]};
    transform(mSpectrum);
    separateAndMultiply();
    transform(mSpectrum);

    double here = 0;
    for (int i = 0; i < mSpan; ++i)
      here += x[i] * x[i];
    double later = here;
    for (int delay = 0; delay < mSpan; ++delay) {
      mMatches[delay] = 2 * mSpectrum[delay].real() / size / (here + later + 1e-9);
      later += x[delay + mSpan] * x[delay + mSpan] - x[delay] * x[delay];
    }
  }

  void separateAndMultiply() {
    const int size = needs();
    for (int k = 0; k <= size / 2; ++k) {
      const int mirror = (size - k) % size;
      const Complex z = mSpectrum[k];
      const Complex w = std::conj(mSpectrum[mirror]);
      const Complex shortPart = 0.5 * (z + w);
      const Complex longPart = Complex(0, -0.5) * (z - w);
      const Complex product = times(shortPart, std::conj(longPart));
      mSpectrum[k] = product;
      mSpectrum[mirror] = std::conj(product);
    }
  }

  // Later peaks match just as well, because two cycles repeat too. The first one is the note.
  Match firstGoodMatch() const {
    const int from = std::max(2, int(mRate / kHighestHz));
    const int to = std::min(mSpan - 2, int(std::ceil(mRate / kLowestHz)));
    double best = 0;
    for (int delay = from; delay <= to; ++delay) {
      if (isPeak(delay))
        best = std::max(best, peakAt(delay).strength);
    }
    for (int delay = from; delay <= to; ++delay) {
      if (!isPeak(delay))
        continue;
      const Match match = peakAt(delay);
      if (match.strength > kNearlyBest * best)
        return match;
    }
    return {};
  }

  bool isPeak(int delay) const {
    return mMatches[delay] > 0 && mMatches[delay] > mMatches[delay - 1] &&
           mMatches[delay] >= mMatches[delay + 1];
  }

  // The true top lies between samples: fit a curve through three points.
  Match peakAt(int delay) const {
    const double before = mMatches[delay - 1];
    const double here = mMatches[delay];
    const double after = mMatches[delay + 1];
    const double bend = before - 2 * here + after;
    const double offset = bend < 0 ? 0.5 * (before - after) / bend : 0;
    return {delay + offset, here - 0.25 * (before - after) * offset};
  }

  // The notes of a chord often repeat together at one low frequency that none of them is playing.
  // A real note nearly always has some sound at its own frequency.
  double fundamentalShare(const double* x, double hz) const {
    const Complex step = std::polar(1.0, -2 * gs::kPi * hz / mRate);
    Complex turn = 1;
    Complex sum = 0;
    double power = 0;
    for (int i = 0; i < needs(); ++i) {
      const double windowed = mLongWindow[i] * x[i];
      sum += windowed * turn;
      power += windowed * x[i];
      turn = times(turn, step);
    }
    const double amplitude = 2 * std::abs(sum) / (0.5 * needs());
    const double loudness = std::sqrt(2 * power / (0.5 * needs()));
    return gs::clamp01(amplitude / (loudness + 1e-9));
  }

  double mRate = 0;
  int mSpan = 512, mHop = 110;
  std::vector<Complex> mTurns, mSpectrum;
  std::vector<int> mOrder;
  std::vector<double> mShortWindow, mLongWindow, mMatches;
};

}  // namespace catcher
