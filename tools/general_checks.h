// Checks every plugin must pass: it is complete, steady, light and behaves in any host.
#pragma once
#include <chrono>
#include "check.h"
#include "dsp.h"

namespace checks {

using Plugin = PluginDSP;
constexpr int kNumParams = int(std::size(Plugin::kParams));
constexpr int kNumPresets = int(std::size(Plugin::kPresets));

constexpr double kRate = 44100;
constexpr double kBpm = 128;
constexpr double kPhraseBeats = 8;
constexpr double kPhraseSeconds = kPhraseBeats * 60 / kBpm;

// Random knob positions. One generator serves every check, so they must run in a fixed order for
// the results to repeat.
class RandomSettings {
public:
  void fill(std::vector<double>& params) {
    for (int i = 0; i < kNumParams; ++i) {
      const gs::Param& param = Plugin::kParams[i];
      const double value = param.min + (param.max - param.min) * position();
      params[i] = param.kind == gs::Param::Knob ? value : std::round(value);
    }
  }

  std::vector<double> next() {
    auto params = defaults<Plugin>();
    fill(params);
    return params;
  }

private:
  // The ends of a knob's range come up more often, because that is where things go wrong.
  double position() {
    const double pick = mUniform(mRng);
    if (pick < 0.15) {
      return 0;
    }
    if (pick > 0.85) {
      return 1;
    }
    return mUniform(mRng);
  }

  std::mt19937 mRng{7};
  std::uniform_real_distribution<double> mUniform{0, 1};
};

// Overlapping notes, two every half beat, from low bass to high melody.
inline std::vector<Note> tune(double beats) {
  static const int kNotes[] = {45, 57, 60, 64, 48, 55, 60, 67, 36, 72};
  std::vector<Note> notes;
  for (int i = 0; i * 0.5 < beats; ++i) {
    notes.push_back({i * 0.5, 0.75, kNotes[i % 10], 0.4 + 0.06 * (i % 10)});
    notes.push_back({i * 0.5, 1.5, kNotes[(i * 3 + 1) % 10], 0.7});
  }
  return notes;
}

inline Run songWithTune(double beats) {
  Run song;
  song.notes = tune(beats);
  return song;
}

// Two bars of music for an effect to work on. Instruments get silence, and play notes instead.
inline Audio phraseInput(double sr = kRate) {
  if (Plugin::kInstrument) {
    return silence(2, kPhraseSeconds, sr);
  }
  Audio music = chordLoop(kPhraseBeats, kBpm, sr);
  mix(music, kickLoop(kPhraseBeats, kBpm, sr), 0.6);
  return music;
}

inline Audio noiseInput(double seconds, double sr = kRate, double gain = 0.3) {
  return Plugin::kInstrument ? silence(2, seconds, sr) : noise(seconds, sr, gain);
}

inline std::unique_ptr<Plugin> newPlugin() {
  auto plugin = std::make_unique<Plugin>();
  plugin->reset(kRate, Run{}.block);
  return plugin;
}

inline void checkTables(Bench& bench) {
  bool ok = kNumPresets >= 1;
  std::string culprit;
  for (const auto& param : Plugin::kParams) {
    const bool defaultInRange = param.def >= param.min && param.def <= param.max;
    if (!(param.min < param.max && defaultInRange && *param.name && *param.help)) {
      ok = false;
      culprit = param.name;
    }
  }
  for (const auto& preset : Plugin::kPresets) {
    for (int i = 0; i < kNumParams; ++i) {
      const gs::Param& param = Plugin::kParams[i];
      if (preset.values[i] < param.min || preset.values[i] > param.max) {
        ok = false;
        culprit = std::string(preset.name) + " / " + param.name;
      }
    }
  }
  bench.expect(ok, "every knob and preset is in range and has help text", culprit);
}

// Every other check trusts these measurements, so a broken sample must never slip past them.
inline void checkMeasurements(Bench& bench) {
  Audio broken = silence(2, 1, kRate);
  broken[1][30000] = NAN;
  const bool isNoticed = !std::isfinite(peak(broken)) && !std::isfinite(rms(broken)) &&
                         !std::isfinite(biggestStep(broken)) &&
                         !std::isfinite(loudestWindow(broken, 8820, 4410));
  bench.expect(isNoticed, "the checks notice a single broken sample");
}

inline void checkRatesAndBufferSizes(Bench& bench, RandomSettings& random) {
  double loudest = 0;
  bool allFinite = true;
  int runs = 0;
  for (double sr : {44100., 48000., 96000.}) {
    const Audio in = phraseInput(sr);
    for (int block : {1, 17, 64, 512, 4096}) {
      // One frame at a time is slow, so it gets one rate and one setting.
      const bool isSlow = block == 1;
      if (isSlow && sr > 45000) {
        continue;
      }
      Run song = songWithTune(kPhraseBeats);
      song.sr = sr;
      song.block = block;
      const int settings = isSlow ? 1 : 4;
      for (int i = 0; i < settings; ++i) {
        const Audio out = run<Plugin>(in, i == 0 ? defaults<Plugin>() : random.next(), song);
        allFinite &= finite(out);
        loudest = std::max(loudest, peak(out));
        ++runs;
      }
    }
  }
  bench.expect(allFinite,
               fmt("no broken samples across %d runs of rates, buffer sizes and settings", runs));
  bench.expect(loudest < 2.0, "never far above full scale, before the safety limiter",
               fmt("loudest peak %.1f dB", toDb(loudest)));
}

inline void checkKnobsThrownAround(Bench& bench, RandomSettings& random) {
  constexpr double kBeatsBetweenChanges = 0.11;
  Run song = songWithTune(kPhraseBeats);
  song.block = 64;
  double nextChange = 0;
  song.automate = [&](double beat, std::vector<double>& params) {
    if (beat >= nextChange) {
      random.fill(params);
      nextChange += kBeatsBetweenChanges;
    }
  };
  const Audio out = run<Plugin>(phraseInput(), defaults<Plugin>(), song);
  bench.expect(finite(out) && peak(out) < 2, "survives every knob being thrown around",
               fmt("peak %.1f dB", toDb(peak(out))));
}

// Leaves the plugin used, which is what checkResetRepeats needs.
inline void checkGoesQuiet(Bench& bench, Plugin& plugin, const Audio& in, const Run& song) {
  stream(plugin, in, defaults<Plugin>(), song);
  Run later = song;
  later.notes.clear();
  later.startBeat = 4096;
  const Audio tail = stream(plugin, silence(2, 20, kRate), defaults<Plugin>(), later);
  const double lastSecond = rms(tail, tail[0].size() - size_t(kRate));
  bench.expect(lastSecond < 1e-4, "goes quiet after the sound stops",
               fmt("%.0f dB", toDb(lastSecond)));
}

inline void checkResetRepeats(Bench& bench, Plugin& used, const Audio& in, const Run& song) {
  used.reset(kRate, song.block);
  const Audio again = stream(used, in, defaults<Plugin>(), song);
  const Audio fresh = stream(*newPlugin(), in, defaults<Plugin>(), song);
  bench.expect(largestDifference(again, fresh) < 1e-9, "reset gives the same sound every time");
}

inline void checkTailAndReset(Bench& bench) {
  const Run song = songWithTune(4);
  const Audio in = noiseInput(2);
  auto plugin = newPlugin();
  checkGoesQuiet(bench, *plugin, in, song);
  checkResetRepeats(bench, *plugin, in, song);
}

inline void checkBufferSizeMakesNoDifference(Bench& bench) {
  const Audio in = phraseInput();
  Run smallBlocks = songWithTune(7);
  smallBlocks.block = 32;
  Run bigBlocks = smallBlocks;
  bigBlocks.block = 1024;

  double largest = 0;
  int worstPreset = -1;
  for (int i = 0; i < kNumPresets; ++i) {
    const double difference = largestDifference(run<Plugin>(in, preset<Plugin>(i), smallBlocks),
                                                run<Plugin>(in, preset<Plugin>(i), bigBlocks));
    if (difference > largest) {
      largest = difference;
      worstPreset = i;
    }
  }
  std::string detail = "identical";
  if (worstPreset >= 0) {
    detail =
        fmt("largest difference %.0f dB, in %s", toDb(largest), Plugin::kPresets[worstPreset].name);
  }
  bench.expect(largest < 0.02, "sounds the same at any buffer size", detail);
}

inline void checkProcessorTime(Bench& bench) {
  using Clock = std::chrono::steady_clock;
  constexpr double kSeconds = 10;
  constexpr double kSampleRate = 48000;
  const Audio in = noiseInput(kSeconds, kSampleRate);
  Run song = songWithTune(20);
  song.sr = kSampleRate;
  song.block = 128;

  double slowest = 0;  // as a share of one core
  const char* slowestPreset = "";
  for (int i = 0; i < kNumPresets; ++i) {
    const auto start = Clock::now();
    run<Plugin>(in, preset<Plugin>(i), song);
    const double share = std::chrono::duration<double>(Clock::now() - start).count() / kSeconds;
    if (share > slowest) {
      slowest = share;
      slowestPreset = Plugin::kPresets[i].name;
    }
  }
  bench.expect(slowest < 0.10, "light on the processor",
               fmt("%.2f%% of one core at worst (%s)", slowest * 100, slowestPreset));
}

inline void checkMono(Bench& bench) {
  const Audio in = Plugin::kInstrument ? silence(1, 2, kRate) : sine(200, 2, kRate, 0.5, 1);
  const Audio out = run<Plugin>(in, defaults<Plugin>(), songWithTune(4));
  bench.expect(finite(out), "works on a mono track");
}

inline void checkDisplayCurve(Bench& bench) {
  constexpr int kPoints = 200;
  bool inside = true;
  for (const auto& preset : Plugin::kPresets) {
    for (int i = 0; i <= kPoints; ++i) {
      const double y = Plugin::picture(preset.values, i / double(kPoints));
      inside &= y >= -0.001 && y <= 1.001;
    }
  }
  bench.expect(inside, "display curve stays inside the display");
}

inline void checkNoAllocations(Bench& bench) {
  bench.expect(gAllocs == 0, "never allocates memory while playing", fmt("%ld times", gAllocs));
}

inline void generalChecks(Bench& bench, RandomSettings& random) {
  checkTables(bench);
  checkMeasurements(bench);
  checkRatesAndBufferSizes(bench, random);
  checkKnobsThrownAround(bench, random);
  checkTailAndReset(bench);
  checkBufferSizeMakesNoDifference(bench);
  checkProcessorTime(bench);
  checkMono(bench);
  checkDisplayCurve(bench);
  checkNoAllocations(bench);
}

}  // namespace checks
