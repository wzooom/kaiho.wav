// Test material: plain tones, noise, and short loops that stand in for tracks of a song.
#pragma once
#include <random>
#include "audio.h"

inline Audio sine(double hz, double seconds, double sr, double gain = 0.5, int channels = 2) {
  Audio audio = silence(channels, seconds, sr);
  for (auto& channel : audio) {
    for (size_t i = 0; i < channel.size(); ++i) {
      channel[i] = gain * std::sin(2 * gs::kPi * hz * i / sr);
    }
  }
  return audio;
}

inline Audio noise(double seconds, double sr, double gain = 0.3, unsigned seed = 1) {
  Audio audio = silence(2, seconds, sr);
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> uniform(-gain, gain);
  for (auto& channel : audio) {
    for (double& value : channel) {
      value = uniform(rng);
    }
  }
  return audio;
}

// A kick drum every `every` beats: a sine that drops quickly from 238 Hz to 48 Hz.
inline Audio kickLoop(double beats, double bpm, double sr, double every = 1.0, double gain = 0.8) {
  constexpr double kHitSeconds = 0.35;
  Audio audio = silence(2, beats * 60 / bpm, sr);
  const size_t frames = audio[0].size();
  const size_t hitFrames = size_t(kHitSeconds * sr);

  for (double beat = 0; beat < beats - 1e-9; beat += every) {
    const size_t start = size_t(beat * 60 / bpm * sr);
    double phase = 0;
    for (size_t i = 0; i < hitFrames && start + i < frames; ++i) {
      const double seconds = i / sr;
      phase += (48 + 190 * std::exp(-seconds * 38)) / sr;
      const double fadeIn = std::min(1.0, seconds * 1500);
      const double value = gain * std::sin(2 * gs::kPi * phase) * std::exp(-seconds * 9) * fadeIn;
      audio[0][start + i] += value;
      audio[1][start + i] += value;
    }
  }
  return audio;
}

// A hi-hat between the beats: bursts of noise with the low end taken out.
inline Audio hatLoop(double beats, double bpm, double sr, double gain = 0.12) {
  constexpr double kHitSeconds = 0.08;
  Audio audio = silence(2, beats * 60 / bpm, sr);
  const size_t frames = audio[0].size();
  const size_t hitFrames = size_t(kHitSeconds * sr);
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> uniform(-1, 1);

  for (double beat = 0.5; beat < beats; beat += 1) {
    const size_t start = size_t(beat * 60 / bpm * sr);
    double last = 0;
    for (size_t i = 0; i < hitFrames && start + i < frames; ++i) {
      const double white = uniform(rng);
      const double bright = white - last;
      last = white;
      const double value = gain * bright * std::exp(-double(i) / sr * 60);
      audio[0][start + i] += value;
      audio[1][start + i] += value;
    }
  }
  return audio;
}

// One step of a sawtooth wave, with its corner rounded off (polyBLEP) so that it doesn't alias.
// `phase` runs from 0 to 1 and `step` is how far it moves each sample.
inline double sawStep(double& phase, double step) {
  phase += step;
  if (phase >= 1) {
    phase -= 1;
  }
  double value = 2 * phase - 1;
  if (phase < step) {
    const double t = phase / step;
    value -= t + t - t * t - 1;
  } else if (phase > 1 - step) {
    const double t = (phase - 1) / step;
    value -= t * t + t + t + 1;
  }
  return value;
}

// Supersaw-style chords over a bass, four chords of four beats each.
inline Audio chordLoop(double beats, double bpm, double sr, double gain = 0.05) {
  constexpr int kNotes = 4;
  constexpr int kSaws = 5;
  static const int kChords[4][kNotes] = {
      {45, 57, 60, 64}, {41, 57, 60, 65}, {48, 55, 60, 64}, {43, 55, 59, 62}};
  static const double kDetune[kSaws] = {-0.11, -0.05, 0.0, 0.06, 0.12};  // semitones
  constexpr double kRightDetune = 1.13;  // the right side is detuned further, for width
  constexpr double kBassGain = 1.6;

  Audio audio = silence(2, beats * 60 / bpm, sr);
  std::vector<double> phases(kNotes * kSaws * 2);
  for (size_t i = 0; i < phases.size(); ++i) {
    phases[i] = std::fmod(i * 0.377, 1.0);
  }
  gs::SVF lowpass[2];
  for (auto& filter : lowpass) {
    filter.set(5200, 0.6, sr);
  }

  for (size_t i = 0; i < audio[0].size(); ++i) {
    const int* chord = kChords[int(i / sr * bpm / 60 / 4) % 4];
    for (int c = 0; c < 2; ++c) {
      double sum = 0;
      for (int note = 0; note < kNotes; ++note) {
        for (int saw = 0; saw < kSaws; ++saw) {
          const double semitones = chord[note] - 69 + kDetune[saw] * (c ? kRightDetune : 1);
          const double step = 440 * std::pow(2, semitones / 12) / sr;
          double& phase = phases[(note * kSaws + saw) * 2 + c];
          sum += sawStep(phase, step) * (note == 0 ? kBassGain : 1.0);
        }
      }
      audio[c][i] = gain * lowpass[c].tick(sum).low;
    }
  }
  return audio;
}
