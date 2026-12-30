// Checks that a plugin can't hurt anyone's ears. The rule for the whole project is that nothing we
// make ever may, so never loosen a limit or drop a case here.
#pragma once
#include "general_checks.h"
#include "guard.h"

namespace checks {

// Nothing coming in and no notes: nothing may come out, whatever moves.
inline void checkSilentInSilentOut(Bench& bench, RandomSettings& random) {
  constexpr double kBeatsBetweenChanges = 0.13;
  Run song;
  song.block = 64;
  double nextChange = 0;
  int changes = 0;
  song.automate = [&](double beat, std::vector<double>& params) {
    if (beat < nextChange) {
      return;
    }
    nextChange += kBeatsBetweenChanges;
    ++changes;
    if (changes % 2 == 0) {
      params = preset<Plugin>(changes % kNumPresets);
    } else {
      random.fill(params);
    }
  };
  const double loudest = peak(run<Plugin>(silence(2, 8, kRate), defaults<Plugin>(), song));
  bench.expect(loudest < 0.003, "silent in, silent out, with every knob and preset moving",
               fmt("%.0f dB", toDb(loudest)));
}

// The loudest fifth of a second.
inline double loudestMoment(const Audio& audio) {
  return loudestWindow(audio, 8820, 4410);
}

// How much louder a plugin plays the test phrase than it went in. Instruments have nothing going
// in, so they are compared with a typical track.
class LoudnessMeter {
public:
  double gainWith(const std::vector<double>& params) const {
    return loudestMoment(run<Plugin>(mInput, params, mSong)) / mReference;
  }

private:
  static constexpr double kTypicalTrackDb = -14;
  Audio mInput = phraseInput();
  Run mSong = songWithTune(kPhraseBeats);
  double mReference = Plugin::kInstrument ? gs::dbToGain(kTypicalTrackDb) : loudestMoment(mInput);
};

inline void checkPresetLoudness(Bench& bench, const LoudnessMeter& meter) {
  constexpr double kLimitDb = Plugin::kInstrument ? 6 : 4;
  double highestGain = 0;
  std::string loudestPreset;
  for (int i = 0; i < kNumPresets; ++i) {
    const double gain = meter.gainWith(preset<Plugin>(i));
    if (gain > highestGain) {
      highestGain = gain;
      loudestPreset = Plugin::kPresets[i].name;
    }
  }
  bench.expect(highestGain < gs::dbToGain(kLimitDb),
               "no preset is much louder than the sound going in",
               fmt("%+.1f dB at most (%s)", toDb(highestGain), loudestPreset.c_str()));
}

inline void checkRandomSettingLoudness(Bench& bench, const LoudnessMeter& meter,
                                       RandomSettings& random) {
  constexpr int kSettings = 24;
  double highestGain = 0;
  for (int i = 0; i < kSettings; ++i) {
    highestGain = std::max(highestGain, meter.gainWith(random.next()));
  }
  bench.expect(highestGain < gs::dbToGain(12), "no setting is dangerously louder",
               fmt("%+.1f dB at most", toDb(highestGain)));
}

// Switching presets mid-song must not spike above what either preset does on its own.
inline void checkPresetSwitching(Bench& bench) {
  constexpr double kBeatsPerPreset = 0.37;
  const Audio phrase = phraseInput();
  Audio in = phrase;
  for (int c = 0; c < 2; ++c) {
    in[c].insert(in[c].end(), phrase[c].begin(), phrase[c].end());
  }
  Run song = songWithTune(2 * kPhraseBeats);
  song.block = 128;

  double loudestAlone = 0;
  for (int i = 0; i < kNumPresets; ++i) {
    loudestAlone = std::max(loudestAlone, peak(run<Plugin>(in, preset<Plugin>(i), song)));
  }

  int lastSwitch = -1;
  song.automate = [&](double beat, std::vector<double>& params) {
    const int current = int(beat / kBeatsPerPreset);
    if (current != lastSwitch) {
      lastSwitch = current;
      // Steps of three, shifted each time round, so that many different pairs meet.
      params = preset<Plugin>((current * 3 + current / kNumPresets) % kNumPresets);
    }
  };
  const double switching = peak(run<Plugin>(in, preset<Plugin>(0), song));
  bench.expect(switching < loudestAlone * 1.41 + 0.01, "switching presets never spikes",
               fmt("%+.1f dB over the loudest preset", toDb(switching / loudestAlone)));
}

// The song position jumping, stopping and starting, and the tempo changing.
inline void checkJumpingAround(Bench& bench) {
  constexpr int kJumps = 60;
  const Audio in = noiseInput(0.2, kRate, 0.5);
  auto plugin = newPlugin();
  double loudest = 0;
  for (int i = 0; i < kJumps; ++i) {
    Run song;
    song.startBeat = (i * 37 % 64) * 0.73;
    song.playing = i % 5 != 0;
    song.bpm = i % 7 ? 128 : 240;
    song.notes = {{song.startBeat, 0.2, 40 + i % 40}};
    const Audio out = stream(*plugin, in, preset<Plugin>(i % kNumPresets), song);
    loudest = std::max(loudest, peak(out));
  }
  bench.expect(loudest < 1.5, "jumping around the song never spikes",
               fmt("peak %.1f dB", toDb(loudest)));
}

// Broken or absurd input must not poison the plugin once the guard has had it reset.
inline void checkBrokenInput(Bench& bench) {
  constexpr int kFrames = 256;
  Audio in = noise(1, kRate);
  in[0][5000] = NAN;
  in[1][9000] = 1e30;
  auto params = defaults<Plugin>();
  auto plugin = newPlugin();
  gs::EarGuard guard;
  guard.reset(kRate);

  double loudest = 0;
  for (size_t start = 0; start + kFrames <= in[0].size(); start += kFrames) {
    Audio out(2, std::vector<double>(kFrames));
    const double* inputs[2] = {in[0].data() + start, in[1].data() + start};
    double* outputs[2] = {out[0].data(), out[1].data()};
    const gs::Transport transport{kBpm, start / 20000.0, true};
    plugin->process({inputs, outputs, 2, kFrames, params.data(), transport, nullptr, 0});
    if (!guard.process(inputs, outputs, 2, kFrames)) {
      plugin->reset(kRate, kFrames);
    }
    loudest = std::max(loudest, finite(out) ? peak(out) : 1e9);
  }
  bench.expect(loudest < 1.0, "a broken sound going in is muted, then it recovers",
               fmt("peak %.1f dB", toDb(loudest)));
}

inline void checkSafetyLimiter(Bench& bench) {
  constexpr int kFrames = 64;
  constexpr int kBlocks = 2000;
  constexpr int kBlastBlocks = 1000;
  constexpr int kRecoveredBlock = 1900;
  constexpr double kBlastLevel = 50.0;  // 34 dB over full scale
  constexpr double kNormalLevel = 0.3;
  gs::EarGuard guard;
  guard.reset(kRate);

  double loudest = 0;
  double afterRecovery = 0;
  std::vector<double> left(kFrames);
  std::vector<double> right(kFrames);
  for (int block = 0; block < kBlocks; ++block) {
    const double level = block < kBlastBlocks ? kBlastLevel : kNormalLevel;
    for (int i = 0; i < kFrames; ++i) {
      left[i] = level * std::sin((block * kFrames + i) * 0.05);
      right[i] = left[i];
    }
    double* outputs[2] = {left.data(), right.data()};
    guard.process(nullptr, outputs, 2, kFrames);
    const double blockPeak = peak({left});
    loudest = std::max(loudest, blockPeak);
    if (block > kRecoveredBlock) {
      afterRecovery = std::max(afterRecovery, blockPeak);
    }
  }
  bench.expect(loudest <= gs::EarGuard::kCeiling + 1e-9 && afterRecovery > 0.28,
               "the safety limiter holds a 34 dB blast at full scale, then lets go");
}

inline void earSafetyChecks(Bench& bench, RandomSettings& random) {
  checkSilentInSilentOut(bench, random);
  const LoudnessMeter meter;
  checkPresetLoudness(bench, meter);
  checkRandomSettingLoudness(bench, meter, random);
  checkPresetSwitching(bench);
  checkJumpingAround(bench);
  if (!Plugin::kInstrument) {
    checkBrokenInput(bench);
  }
  checkSafetyLimiter(bench);
}

}  // namespace checks
