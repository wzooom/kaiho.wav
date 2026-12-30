#pragma once
#include "sounds.h"

namespace samplekeys {

struct Stereo {
  double left = 0, right = 0;
};

// Weights used to read between stored samples: a short windowed sinc.
class Interpolator {
public:
  static constexpr int kPoints = 8;
  static constexpr int kSteps = 1024;

  Interpolator() {
    for (int step = 0; step < kSteps; ++step) {
      double sum = 0;
      double weight[kPoints];
      for (int p = 0; p < kPoints; ++p) {
        weight[p] = sincAt(p - (kPoints / 2 - 1) - (step + 0.5) / kSteps);
        sum += weight[p];
      }
      for (int p = 0; p < kPoints; ++p)
        mWeight[step][p] = float(weight[p] / sum);
    }
  }
  const float* weights(double fraction) const {
    return mWeight[std::min(kSteps - 1, int(fraction * kSteps))];
  }

private:
  static double sincAt(double x) {
    const double edge = x / (kPoints / 2);
    if (std::abs(edge) >= 1)
      return 0;
    const double window = 0.5 + 0.5 * std::cos(gs::kPi * edge);
    const double softened = 0.4 * window + 0.6 * std::sqrt(window);
    if (std::abs(x) < 1e-9)
      return softened;
    return softened * std::sin(gs::kPi * x) / (gs::kPi * x);
  }
  float mWeight[kSteps][kPoints];
};

// One sound, ready to play: stored at full rate and again at half, quarter and so on, so that
// high keys can read a version with nothing in it too high to be heard properly.
class StoredSound {
public:
  static constexpr int kLevels = 5;
  static constexpr double kOutlineSeconds = 0.01;
  static constexpr int kLowestShift = -3;  // octaves over which loudness is measured
  static constexpr int kShifts = 7;

  explicit StoredSound(const SoundInfo& info) : mInfo(&info) {
    Clip clip = info.make();
    mFrames = clip.frames();
    mChannels = clip.channels();
    makeOutline(clip);
    const double scale = 0.98 / std::max(1e-9f, highest(clip));
    for (int level = 0; level < kLevels; ++level) {
      measureLoudness(clip, level, scale);
      store(clip, level, scale);
      if (level + 1 < kLevels)
        clip = halved(clip);
    }
  }

  const SoundInfo& info() const { return *mInfo; }
  int frames() const { return mFrames; }
  double seconds() const { return mFrames / kStoredRate; }

  // The version to read for a given pitch ratio. The highest stored overtone is at 0.36 of the
  // stored rate, so reading up to 1.37 times faster still leaves it below half.
  static int levelFor(double ratio) {
    int level = 0;
    while (level < kLevels - 1 && ratio > 1.37) {
      ratio *= 0.5;
      ++level;
    }
    return level;
  }

  // Position is in frames of the full-rate version, whichever one is read.
  Stereo read(const Interpolator& interpolator, int level, double position) const {
    const Version& version = mVersions[level];
    const double place = position * kLevelScale[level];
    if (!(place > -kMargin) || place >= version.frames + kMargin)
      return {};
    const int whole = int(place + kMargin) - kMargin;
    const float* weight = interpolator.weights(place - whole);
    const int first = whole + kMargin + kSpare - (Interpolator::kPoints / 2 - 1);
    const std::int16_t* x = &version.samples[std::size_t(first) * mChannels];
    return mChannels > 1 ? weighStereo(x, weight) : weighMono(x, weight);
  }

  // A rough reading, left and right together, for comparing one place with another.
  double glance(int level, double position) const {
    const Version& version = mVersions[level];
    const double place = position * kLevelScale[level];
    if (place < 0 || place >= version.frames - 1)
      return 0;
    const int whole = int(place);
    const double fraction = place - whole;
    const std::int16_t* x = &version.samples[std::size_t(whole + kMargin + kSpare) * mChannels];
    double here = x[0];
    double next = x[mChannels];
    if (mChannels > 1) {
      here += x[1];
      next += x[3];
    }
    return here + fraction * (next - here);
  }

  // The gain that makes every sound, on every key, equally loud to the ear.
  double gainFor(double semitones) const {
    const double place = std::clamp(semitones / 12 - kLowestShift, 0.0, kShifts - 1.0);
    const int whole = std::min(int(place), kShifts - 2);
    const double toNext = mGainDb[whole + 1] - mGainDb[whole];
    const double decibels = mGainDb[whole] + (place - whole) * toNext;
    return gs::dbToGain(decibels + mInfo->trimDb);
  }

  // How loud the sound is at a moment, against its loudest moment, from 0 to 1.
  double outline(double position) const {
    const double place = position / (kOutlineSeconds * kStoredRate);
    if (!(place >= 0) || place >= double(mOutline.size() - 1))
      return 0;
    const int whole = int(place);
    return mOutline[whole] + (place - whole) * (mOutline[whole + 1] - mOutline[whole]);
  }

private:
  static constexpr int kMargin = 8;  // silence read before and after the sound
  static constexpr int kSpare = 8;   // and room for the interpolator beyond that
  static constexpr double kLevelScale[kLevels] = {1, 0.5, 0.25, 0.125, 0.0625};
  static constexpr double kWantedLoudness = 0.38;
  static constexpr double kMostBoostDb = 9;

  // 16 bits, as on a CD, to keep the memory small.
  struct Version {
    std::vector<std::int16_t> samples;  // left and right taking turns, if stereo
    int frames = 0;
  };

  static Stereo weighStereo(const std::int16_t* x, const float* weight) {
    float left = 0, right = 0;
    for (int p = 0; p < Interpolator::kPoints; ++p) {
      left += weight[p] * x[2 * p];
      right += weight[p] * x[2 * p + 1];
    }
    return {left / 32767.0, right / 32767.0};
  }
  static Stereo weighMono(const std::int16_t* x, const float* weight) {
    float sum = 0;
    for (int p = 0; p < Interpolator::kPoints; ++p)
      sum += weight[p] * x[p];
    return {sum / 32767.0, sum / 32767.0};
  }

  static float highest(const Clip& clip) {
    float most = 0;
    for (auto& channel : clip.channel) {
      for (float v : channel)
        most = std::max(most, std::abs(v));
    }
    return most;
  }

  void store(const Clip& clip, int level, double scale) {
    Version& version = mVersions[level];
    version.frames = clip.frames();
    version.samples.assign(std::size_t(clip.frames() + 2 * (kMargin + kSpare)) * mChannels, 0);
    std::int16_t* to = &version.samples[std::size_t(kMargin + kSpare) * mChannels];
    for (int i = 0; i < clip.frames(); ++i) {
      for (int c = 0; c < mChannels; ++c) {
        const double v = std::clamp(clip.channel[c][i] * scale, -1.0, 1.0);
        *to++ = std::int16_t(std::lround(v * 32767));
      }
    }
  }

  // Half as many samples, after filtering off what would not fit.
  static Clip halved(const Clip& from) {
    static constexpr int kHalf = 16;
    static constexpr double kCutoff = 0.205;  // of the rate it comes from
    double weight[kHalf];
    double sum = 2 * kCutoff;
    for (int k = 1; k < kHalf; ++k) {
      const double window = 0.54 + 0.46 * std::cos(gs::kPi * k / kHalf);
      weight[k] = window * std::sin(2 * gs::kPi * kCutoff * k) / (gs::kPi * k);
      sum += 2 * weight[k];
    }
    Clip to = from;
    for (int c = 0; c < from.channels(); ++c) {
      const std::vector<float>& in = from.channel[c];
      const int frames = int(in.size());
      const auto at = [&](int i) { return i >= 0 && i < frames ? in[i] : 0.0f; };
      std::vector<float>& out = to.channel[c];
      out.resize(std::size_t(frames + 1) / 2);
      for (int i = 0; i < int(out.size()); ++i) {
        double v = 2 * kCutoff * in[2 * i];
        for (int k = 1; k < kHalf; ++k)
          v += weight[k] * (at(2 * i - k) + at(2 * i + k));
        out[i] = float(v / sum);
      }
    }
    return to;
  }

  // Each stored version is the sound an octave higher when played at full rate, so its loudness
  // there is the loudness of the key an octave up. Below the original key, the ear's sharpest
  // range is moved up instead, which comes to the same thing.
  void measureLoudness(const Clip& clip, int level, double scale) {
    static constexpr double kEarHz = 3500;
    if (level - kLowestShift < kShifts)
      mGainDb[level - kLowestShift] = gainDb(loudestMoment(clip, level, kEarHz) * scale);
    if (level > 0)
      return;
    for (int down = 1; down <= -kLowestShift; ++down) {
      const double earHz = kEarHz * (1 << down);
      mGainDb[-kLowestShift - down] = gainDb(loudestMoment(clip, 0, earHz) * scale);
    }
  }
  static double gainDb(double loudness) {
    const double decibels = 20 * std::log10(kWantedLoudness / std::max(loudness, 1e-9));
    return std::min(decibels, kMostBoostDb);
  }

  static double loudestMoment(const Clip& clip, int level, double earHz) {
    const int window = int(0.1 * kStoredRate) >> level;
    const bool audible = earHz < 0.45 * kStoredRate;
    double most = 0;
    for (int from = 0; from + window <= clip.frames(); from += 2 * window) {
      double power = 0;
      for (int c = 0; c < clip.channels(); ++c) {
        gs::SVF ear;
        ear.set(earHz, 1, kStoredRate);
        for (int i = from; i < from + window; ++i) {
          const double v = clip.channel[c][i];
          const double heard = audible ? v + ear.tick(v).band : v;
          power += heard * heard;
        }
      }
      most = std::max(most, power / (window * clip.channels()));
    }
    return std::sqrt(most);
  }

  void makeOutline(const Clip& clip) {
    const int step = int(kOutlineSeconds * kStoredRate);
    const int points = clip.frames() / step + 2;
    mOutline.assign(std::size_t(points), 0.0f);
    float most = 1e-9f;
    for (int p = 0; p < points; ++p) {
      const int from = std::max(0, (p - 1) * step);
      const int to = std::min(clip.frames(), (p + 1) * step);
      double power = 0;
      for (int c = 0; c < clip.channels(); ++c) {
        for (int i = from; i < to; ++i)
          power += clip.channel[c][i] * clip.channel[c][i];
      }
      mOutline[p] = float(std::sqrt(power / (std::max(1, to - from) * clip.channels())));
      most = std::max(most, mOutline[p]);
    }
    for (float& v : mOutline)
      v /= most;
  }

  const SoundInfo* mInfo;
  int mFrames = 0;
  int mChannels = 1;
  Version mVersions[kLevels];
  double mGainDb[kShifts] = {};
  std::vector<float> mOutline;
};

// Every sound, made once and then shared by every copy of the plugin in a song. They do not
// depend on the host's sample rate, so later calls to reset() have nothing to make.
class Library {
public:
  static const Library& shared() {
    static const Library library;
    return library;
  }
  const StoredSound& sound(int index) const { return mSounds[std::size_t(index)]; }
  const Interpolator& interpolator() const { return mInterpolator; }

private:
  Library() {
    mSounds.reserve(kNumSounds);
    for (const SoundInfo& info : kSounds)
      mSounds.emplace_back(info);
  }
  std::vector<StoredSound> mSounds;
  Interpolator mInterpolator;
};

}  // namespace samplekeys
