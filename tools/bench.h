// Prints and counts the results of checks, and writes the clips a plugin renders for listening.
#pragma once
#include <cstdio>
#include <string>
#include "audio.h"

// printf into a string. Results longer than 255 characters are cut short.
template <class... Args>
std::string fmt(const char* format, Args... args) {
  char text[256];
  snprintf(text, sizeof text, format, args...);
  return text;
}

template <class T>
void writeValue(FILE* file, T value) {
  fwrite(&value, sizeof value, 1, file);
}

// Writes 16-bit samples. The WAV format is little-endian, like every machine we build on.
inline void writeWav(FILE* file, const Audio& audio, double gain, double sr) {
  const uint32_t frames = uint32_t(audio[0].size());
  const uint32_t channels = uint32_t(audio.size());
  const uint32_t rate = uint32_t(sr);
  const uint32_t bytesPerFrame = channels * sizeof(int16_t);
  const uint32_t dataBytes = frames * bytesPerFrame;
  constexpr uint32_t kFormatBytes = 16;
  constexpr uint16_t kPcm = 1;

  fwrite("RIFF", 1, 4, file);
  writeValue<uint32_t>(file, 36 + dataBytes);
  fwrite("WAVEfmt ", 1, 8, file);
  writeValue<uint32_t>(file, kFormatBytes);
  writeValue<uint16_t>(file, kPcm);
  writeValue<uint16_t>(file, uint16_t(channels));
  writeValue<uint32_t>(file, rate);
  writeValue<uint32_t>(file, rate * bytesPerFrame);
  writeValue<uint16_t>(file, uint16_t(bytesPerFrame));
  writeValue<uint16_t>(file, 16);  // bits per sample
  fwrite("data", 1, 4, file);
  writeValue<uint32_t>(file, dataBytes);

  for (uint32_t i = 0; i < frames; ++i) {
    for (uint32_t c = 0; c < channels; ++c) {
      const double value = std::clamp(audio[c][i] * gain, -1.0, 1.0);
      writeValue<int16_t>(file, int16_t(std::lround(value * 32767)));
    }
  }
}

struct Bench {
  int failed = 0, passed = 0;
  std::string demoDir;  // empty when no demos are wanted

  void expect(bool ok, const std::string& what, const std::string& detail = "") {
    if (ok) {
      ++passed;
    } else {
      ++failed;
    }
    printf("  %s %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), detail.empty() ? "" : ": ",
           detail.c_str());
  }

  // Saves a clip as a WAV file, turned down to -1 dB if it is hotter.
  void demo(const std::string& name, const Audio& audio, double sr) {
    if (demoDir.empty()) {
      return;
    }
    constexpr double kLoudestPeak = 0.89;
    const std::string path = demoDir + "/" + name + ".wav";
    FILE* file = fopen(path.c_str(), "wb");
    if (!file) {
      perror("demo");
      ++failed;
      return;
    }
    writeWav(file, audio, std::min(1.0, kLoudestPeak / std::max(peak(audio), 1e-9)), sr);
    fclose(file);
    printf("  demo %s.wav\n", name.c_str());
  }
};
