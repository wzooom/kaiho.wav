// A lush reverb that can never build up.
//
// Sixteen echoes of different lengths feed each other through a mix that keeps the total
// energy exactly the same. Each echo then loses some on every pass, and there is no setting
// at which it loses none, so whatever goes in always dies away.
#pragma once
#include "limiter.h"
#include <vector>

namespace slowed {

class Reverb {
public:
  static constexpr double kShortest = 0.3;
  static constexpr double kLongest = 8.0;

  void reset(double sampleRate) {
    mSampleRate = sampleRate;
    layOut(mLines, kLines, kLineMs, 1.0);
    layOut(mSpread, kSpreads, kSpreadMs, 0.0);
    for (auto& filter : mLowCut) {
      filter.reset();
      filter.set(220, 0.7071, sampleRate);
    }
    std::fill(std::begin(mDamped), std::end(mDamped), 0.0);
    mPhase = 0;
    mSeconds = 0;
    setLength(3);
  }

  // How long it takes to fade by 60 dB.
  void setLength(double seconds) {
    seconds = std::clamp(seconds, kShortest, kLongest);
    if (seconds == mSeconds)
      return;
    mSeconds = seconds;
    for (int i = 0; i < kLines; ++i) {
      const double kept = std::pow(10.0, -3 * mLines[i].length / (seconds * mSampleRate));
      mKeep[i] = std::min(kept, kMostKept);
      mDampen[i] = std::min(0.6, -kTrebleLoss * std::log10(kept));
    }
  }

  void tick(const double* in, double* out) {
    dropTrace(mLowCut[0]);
    dropTrace(mLowCut[1]);
    double wide[2] = {mLowCut[0].tick(in[0]).high, mLowCut[1].tick(in[1]).high};
    for (int i = 0; i < kSpreads; ++i)
      wide[i & 1] = spread(mSpread[i], wide[i & 1]);

    mPhase += kDriftHz / mSampleRate;
    if (mPhase >= 1)
      mPhase -= 1;
    const double drift = 0.5 * mDrift * (1 + std::sin(2 * gs::kPi * mPhase));

    double echo[kLines];
    out[0] = 0;
    out[1] = 0;
    for (int i = 0; i < kLines; ++i) {
      const double heard = readLine(mLines[i], i & 2 ? drift : mDrift - drift);
      mDamped[i] = quiet(heard + mDampen[i] * (mDamped[i] - heard));
      echo[i] = mKeep[i] * mDamped[i];
      out[i & 1] += (i & 4 ? -1 : 1) * echo[i];
    }
    out[0] *= kLoudness;
    out[1] *= kLoudness;
    share(echo);
    for (int i = 0; i < kLines; ++i) {
      write(mLines[i], echo[i] + (i & 8 ? -0.25 : 0.25) * wide[i & 1]);
    }
  }

private:
  static constexpr int kLines = 16;
  static constexpr int kSpreads = 8;
  static constexpr double kLineMs[kLines] = {31.3, 34.7, 37.9, 41.1, 44.9, 48.7, 52.1, 56.3,
                                             59.9, 64.3, 68.1, 72.7, 77.3, 81.7, 86.9, 91.7};
  static constexpr double kSpreadMs[kSpreads] = {4.7, 5.3, 7.9, 8.3, 11.9, 12.7, 17.3, 18.1};
  static constexpr double kMostKept = 0.998;
  static constexpr double kTrebleLoss = 3.0;
  // Set by measuring: noise through a 3.2 second reverb comes out 6.6 dB quieter.
  static constexpr double kLoudness = 0.385;
  static constexpr double kDriftHz = 0.37;
  static constexpr double kDriftMs = 0.35;

  struct Line {
    std::vector<double> sound;
    int length = 1;
    int at = 0;
  };

  template <int N>
  void layOut(Line (&lines)[N], int count, const double (&ms)[N], double hasDrift) {
    mDrift = kDriftMs / 1000 * mSampleRate;
    for (int i = 0; i < count; ++i) {
      lines[i].length = int(ms[i] / 1000 * mSampleRate);
      const int room = lines[i].length + int(hasDrift * mDrift) + 3;
      lines[i].sound.assign(size_t(room), 0.0);
      lines[i].at = 0;
    }
  }

  // Numbers that fade towards zero for ever become very slow to work with.
  static double quiet(double v) { return std::abs(v) < 1e-15 ? 0 : v; }

  static double readBehind(const Line& line, int samples) {
    int at = line.at - samples;
    if (at < 0)
      at += int(line.sound.size());
    return line.sound[size_t(at)];
  }

  static double readLine(const Line& line, double drift) {
    const int whole = int(drift);
    const double near = readBehind(line, line.length + whole);
    const double far = readBehind(line, line.length + whole + 1);
    return near + (drift - whole) * (far - near);
  }

  static void write(Line& line, double value) {
    line.sound[size_t(line.at)] = value;
    if (++line.at == int(line.sound.size()))
      line.at = 0;
  }

  // Smears a sound over time without changing its tone, so that hits do not rattle.
  static double spread(Line& line, double in) {
    const double old = readBehind(line, line.length);
    const double fresh = quiet(in - 0.6 * old);
    write(line, fresh);
    return old + 0.6 * fresh;
  }

  // Every echo reaches every line. The energy going out equals the energy coming in.
  static void share(double* v) {
    for (int half = 1; half < kLines; half *= 2) {
      for (int start = 0; start < kLines; start += 2 * half) {
        for (int i = start; i < start + half; ++i) {
          const double a = v[i];
          const double b = v[i + half];
          v[i] = a + b;
          v[i + half] = a - b;
        }
      }
    }
    for (int i = 0; i < kLines; ++i)
      v[i] *= 0.25;
  }

  double mSampleRate = 44100;
  double mSeconds = 0;
  double mDrift = 0;
  double mPhase = 0;
  Line mLines[kLines];
  Line mSpread[kSpreads];
  double mKeep[kLines] = {};
  double mDampen[kLines] = {};
  double mDamped[kLines] = {};
  gs::SVF mLowCut[2];
};

}  // namespace slowed
