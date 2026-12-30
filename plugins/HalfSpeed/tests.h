#pragma once
#include "check.h"
#include "dsp.h"

using Plugin = HalfSpeedDSP;
using Settings = std::vector<double>;

static constexpr double kRate = 44100;
static constexpr double kBpm = 120;
static constexpr double kBeatFrames = kRate * 60 / kBpm;
static constexpr size_t kBarFrames = 88200;
static constexpr int kNumPresets = int(std::size(Plugin::kPresets));

static Run songAtTestTempo() {
  Run song;
  song.bpm = kBpm;
  return song;
}

// ---- Playing with a song position chosen by the test ----

// Answers what the host says at a frame. It is asked once per block and may change the knobs.
using HostReport = std::function<gs::Transport(size_t frame, Settings& params)>;

struct Host {
  HostReport report;
  int block = 64;
};

static gs::Transport playingAt(double beat) {
  return {kBpm, beat, true};
}

static Host steadySong(double firstBeat = 0) {
  return {[=](size_t frame, Settings&) { return playingAt(firstBeat + frame / kBeatFrames); }};
}

static Audio playWith(Plugin& plugin, const Audio& in, Settings params, const Host& host) {
  Audio out = in;
  const size_t totalFrames = in[0].size();
  for (size_t start = 0; start < totalFrames; start += size_t(host.block)) {
    const int frames = int(std::min(size_t(host.block), totalFrames - start));
    const gs::Transport transport = host.report(start, params);
    const double* inputs[2] = {in[0].data() + start, in[1].data() + start};
    double* outputs[2] = {out[0].data() + start, out[1].data() + start};
    processCountingAllocations(plugin,
                               {inputs, outputs, 2, frames, params.data(), transport, nullptr, 0});
  }
  return out;
}

static std::unique_ptr<Plugin> newPlugin(int block = 64) {
  auto plugin = std::make_unique<Plugin>();
  plugin->reset(kRate, block);
  return plugin;
}

static Audio playNew(const Audio& in, const Settings& params, const Host& host) {
  return playWith(*newPlugin(host.block), in, params, host);
}

// ---- Settings to try ----

static void forEachFadeCycleAndSpeed(const std::function<void(const Settings&)>& visit) {
  const double shortestFade = Plugin::kParams[Plugin::kFade].min;
  const int cycles = int(std::size(Plugin::kCycles));
  for (double fade : {shortestFade, 8., 50.}) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      for (int speed = 0; speed < 2; ++speed) {
        auto params = defaults<Plugin>();
        params[Plugin::kFade] = fade;
        params[Plugin::kCycle] = cycle;
        params[Plugin::kSpeed] = speed;
        visit(params);
      }
    }
  }
}

// ---- The job ----

static void checkSlowsTone(Bench& bench, int speed, double wantedHz, double otherHz,
                           const char* what) {
  constexpr double kToneHz = 440;
  auto params = defaults<Plugin>();
  params[Plugin::kSpeed] = speed;
  const Audio out = run<Plugin>(sine(kToneHz, 4, kRate), params, songAtTestTempo());

  double wanted = 1;
  double leak = 0;
  for (size_t bar = 0; bar < 2; ++bar) {
    const size_t from = bar * kBarFrames + 8820;  // past the crossfade at the start of the cycle
    const size_t to = from + 66150;
    auto levelOf = [&](double hz) { return toneLevel(out[0], hz, kRate, from, to); };
    wanted = std::min(wanted, levelOf(wantedHz));
    leak = std::max({leak, levelOf(kToneHz), levelOf(otherHz)});
  }
  bench.expect(wanted > 0.498 && wanted < 0.502 && leak < 0.0005, what,
               fmt("level %+.2f dB, anything else %.0f dB", toDb(wanted / 0.5), toDb(leak / 0.5)));
}

// A tick on every eighth note, quieter in the second half of each bar.
static constexpr int kTickFrames = 40;
static constexpr double kTickLevel = 0.5;

static Audio eighthNoteTicks() {
  Audio audio = silence(2, 6, kRate);
  for (int tick = 1; tick < 24; ++tick) {
    const double level = tick % 8 < 4 ? 1 : 0.5;
    const size_t start = size_t(tick * kBeatFrames / 2);
    for (int i = 0; i < kTickFrames; ++i) {
      for (auto& channel : audio) {
        channel[start + i] = kTickLevel * std::sin(gs::kPi * i / kTickFrames) * level;
      }
    }
  }
  return audio;
}

static size_t loudestFrame(const std::vector<double>& samples, size_t from, size_t to) {
  size_t loudest = from;
  for (size_t i = from; i < to; ++i) {
    if (std::abs(samples[i]) > std::abs(samples[loudest])) {
      loudest = i;
    }
  }
  return loudest;
}

// The ticks from the first half of a bar must land twice as far apart, and those from the second
// half must not be heard at all.
static void checkCycleTiming(Bench& bench) {
  constexpr size_t kSearchFrames = 5000;
  const Audio out = run<Plugin>(eighthNoteTicks(), defaults<Plugin>(), songAtTestTempo());
  double worstMs = 0;
  bool allLoud = true;
  for (int bar = 0; bar < 3; ++bar) {
    for (int beat = 1; beat < 4; ++beat) {
      const size_t due = size_t(bar * 4 * kBeatFrames + beat * kBeatFrames);
      const size_t found = loudestFrame(out[0], due - kSearchFrames, due + kSearchFrames);
      allLoud &= std::abs(out[0][found]) > 0.45;
      // At half speed, the middle of a tick comes one whole tick length after its start.
      const double framesOff = double(found) - kTickFrames - double(due);
      worstMs = std::max(worstMs, std::abs(framesOff) / kRate * 1000);
    }
  }
  bench.expect(allLoud && worstMs < 1, "each cycle starts on the bar and stretches its first half",
               fmt("worst timing error %.2f ms", worstMs));
}

static void checkUntouchedSound(Bench& bench) {
  const Audio in = noise(4, kRate, 0.9);
  const Run song = songAtTestTempo();

  auto dry = defaults<Plugin>();
  dry[Plugin::kMix] = 0;
  bench.expect(largestDifference(run<Plugin>(in, dry, song), in) == 0,
               "mix 0% is exactly the sound going in");

  auto off = defaults<Plugin>();
  off[Plugin::kOn] = 0;
  off[Plugin::kOutput] = -12;
  off[Plugin::kTone] = 500;
  bench.expect(largestDifference(run<Plugin>(in, off, song), in) == 0,
               "switched off is exactly the sound going in");

  auto shaped = defaults<Plugin>();
  shaped[Plugin::kOutput] = -12;
  shaped[Plugin::kHighs] = 50;
  Run stopped = song;
  stopped.playing = false;
  bench.expect(largestDifference(run<Plugin>(in, shaped, stopped), in) == 0,
               "a stopped song is exactly the sound going in");
}

// Plays a tone and measures one frequency in the middle of a later cycle, where 1 is the level of
// the tone going in.
static double levelAfter(const Settings& params, double toneHz, double measuredHz) {
  const Audio out = run<Plugin>(sine(toneHz, 4, kRate), params, songAtTestTempo());
  return toneLevel(out[0], measuredHz, kRate, 100000, 160000) / 0.5;
}

static void checkKeepHighs(Bench& bench) {
  auto params = defaults<Plugin>();
  params[Plugin::kHighs] = 100;
  const double treble = levelAfter(params, 9000, 9000);
  const double slowedTreble = levelAfter(params, 9000, 4500);
  const double slowedBass = levelAfter(params, 300, 150);
  bench.expect(treble > 0.85 && slowedBass > 0.98 && slowedTreble < treble,
               "keep highs leaves the treble at full speed and still slows the rest",
               fmt("9 kHz %+.1f dB, 300 Hz slowed %+.1f dB", toDb(treble), toDb(slowedBass)));
}

static void checkTone(Bench& bench) {
  auto params = defaults<Plugin>();
  params[Plugin::kTone] = 500;
  const double treble = levelAfter(params, 4000, 2000);
  double loudest = 0;
  for (double hz : {200., 400., 600., 800., 1000., 1400.}) {
    loudest = std::max(loudest, levelAfter(params, hz, hz / 2));
  }
  bench.expect(treble < 0.08 && loudest < 1.001, "tone darkens and never boosts",
               fmt("2 kHz %.0f dB, loudest %+.2f dB", toDb(treble), toDb(loudest)));
}

// ---- Song position ----

static void checkPoorHostReports(Bench& bench) {
  constexpr int kBlock = 256;
  const Audio in = chordLoop(16, kBpm, kRate);
  const auto params = defaults<Plugin>();
  Host normal = steadySong();
  normal.block = kBlock;
  const Audio expected = playNew(in, params, normal);
  auto matches = [&](const Settings& settings, const Host& host) {
    return largestDifference(playNew(in, settings, host), expected) < 1e-9;
  };

  const Host stuck{[](size_t, Settings&) { return playingAt(0); }, kBlock};
  bench.expect(matches(params, stuck), "a song position stuck at 0 still gives the same result");

  const Host lost{[](size_t, Settings&) { return gs::Transport{0, NAN, true}; }, kBlock};
  bench.expect(matches(params, lost),
               "no tempo or position from the host falls back to Manual tempo");

  const Host coarse{
      [](size_t frame, Settings&) { return playingAt(double(frame / 2048 * 2048) / kBeatFrames); },
      kBlock};
  bench.expect(matches(params, coarse),
               "a song position that only updates now and then gives the same result");

  // Half a bar at 60 BPM lasts as long as the default whole bar at 120 BPM.
  auto manual = params;
  manual[Plugin::kSource] = 1;
  manual[Plugin::kTempo] = 60;
  manual[Plugin::kCycle] = 1;
  bench.expect(matches(manual, normal), "manual tempo sets the cycle length");
}

// Plays on, jumps ahead, stops, loops back and carries on, in sections of 65536 frames.
static gs::Transport jumpStopAndLoop(size_t frame, Settings&) {
  double beat = frame / kBeatFrames;
  const size_t section = frame / 65536;
  if (section == 1) {
    beat += 7.3;
  } else if (section == 3) {
    beat -= 2;
  }
  return {kBpm, beat, section != 2};
}

static void checkBufferSizesWithJumps(Bench& bench) {
  const Audio in = chordLoop(16, kBpm, kRate);
  double worst = 0;
  for (int i = 0; i < kNumPresets; ++i) {
    const Audio expected = playNew(in, preset<Plugin>(i), {jumpStopAndLoop, 1});
    for (int block : {32, 2048}) {
      const Audio out = playNew(in, preset<Plugin>(i), {jumpStopAndLoop, block});
      worst = std::max(worst, largestDifference(out, expected));
    }
  }
  bench.expect(worst < 1e-6, "same result at any buffer size, with jumps, a loop and a stop",
               fmt("largest difference %.0f dB", toDb(worst)));
}

// ---- Clicks ----

// The loudest thing above 3 kHz. The test tone is far below that, so whatever is up there is a
// click. The first frames are left out while the meter's own filters settle.
static constexpr size_t kMeterSettleFrames = 2000;

static double loudestClick(const Audio& audio) {
  double loudest = 0;
  for (const auto& channel : audio) {
    gs::SVF first;
    gs::SVF second;
    first.set(3000, 0.7071, kRate);
    second.set(3000, 0.7071, kRate);
    first.s2 = channel[0];  // start settled on the first sample, so that it isn't heard as a step
    for (size_t i = 0; i < channel.size(); ++i) {
      const double treble = second.tick(first.tick(channel[i]).high).high;
      if (i >= kMeterSettleFrames) {
        loudest = std::max(loudest, std::abs(treble));
      }
    }
  }
  return loudest;
}

static constexpr double kClickToneLevel = 0.5;
static const double kClickLimit = kClickToneLevel * gs::dbToGain(-54);

static const Audio& clickTone() {
  static const Audio tone = sine(110, 12, kRate, kClickToneLevel);
  return tone;
}

// What the meter reads for a crude edit: 200 frames cut out of the middle of the tone.
static double hardCutClick() {
  static const double click = [] {
    Audio cut = clickTone();
    for (auto& channel : cut) {
      for (size_t i = 100000; i < channel.size(); ++i) {
        channel[i] = clickTone()[0][i - 200];
      }
    }
    return loudestClick(cut);
  }();
  return click;
}

static void checkClickMeterWorks(Bench& bench) {
  const double plain = loudestClick(clickTone());
  bench.expect(hardCutClick() > 8 * kClickLimit, "the click meter hears a hard cut",
               fmt("%.0f dB against a limit of %.0f dB (plain tone %.0f dB)",
                   toDb(hardCutClick() / kClickToneLevel), toDb(kClickLimit / kClickToneLevel),
                   toDb(plain / kClickToneLevel)));
}

static void expectNoClicks(Bench& bench, double click, const char* what) {
  bench.expect(click < kClickLimit, what,
               fmt("loudest click %.0f dB below the sound, a hard cut is %.0f dB",
                   -toDb(click / kClickToneLevel), -toDb(hardCutClick() / kClickToneLevel)));
}

static void checkClicksAtRestarts(Bench& bench) {
  double worst = 0;
  forEachFadeCycleAndSpeed([&](const Settings& params) {
    for (double tempo : {93.7, 171.3}) {
      Run song;
      song.bpm = tempo;
      worst = std::max(worst, loudestClick(run<Plugin>(clickTone(), params, song)));
    }
  });
  expectNoClicks(bench, worst, "no clicks at cycle restarts, at any cycle, speed or fade");
}

// Each setting gets a fresh copy of `report`, along with any state it keeps.
static void checkClicksDuring(Bench& bench, const char* what, const HostReport& report) {
  double worst = 0;
  forEachFadeCycleAndSpeed([&](const Settings& params) {
    worst = std::max(worst, loudestClick(playNew(clickTone(), params, {report})));
  });
  expectNoClicks(bench, worst, what);
}

static gs::Transport jumpingSong(size_t frame, Settings&) {
  const size_t jump = frame / 14080;
  return playingAt(frame / kBeatFrames + double(jump * 37 % 23) * 0.77);
}

static gs::Transport loopingSection(size_t frame, Settings&) {
  return playingAt(3 + std::fmod(frame / kBeatFrames, 1.37));
}

static gs::Transport switchingOnAndOff(size_t frame, Settings& params) {
  params[Plugin::kOn] = frame / 9024 % 2;
  return playingAt(frame / kBeatFrames);
}

static gs::Transport stoppingAndStarting(size_t frame, Settings&) {
  return {kBpm, frame / kBeatFrames, frame / 11008 % 3 != 2};
}

static gs::Transport changingCycleAndSpeed(size_t frame, Settings& params) {
  const int change = int(frame / 9024);
  params[Plugin::kSpeed] = change % 2;
  params[Plugin::kCycle] = (change / 2 * 3) % 5;
  return playingAt(frame / kBeatFrames);
}

// The host's tempo, the manual tempo and which of them counts all change, each at its own pace.
static HostReport changingTempo() {
  return [beat = 0.0](size_t frame, Settings& params) mutable {
    const double tempo = 90 + 80 * (frame / 20032 % 2);
    params[Plugin::kSource] = frame / 50048 % 2;
    params[Plugin::kTempo] = 60 + double(frame / 6016 * 53 % 140);
    const gs::Transport transport{tempo, beat, true};
    beat += Host{}.block * tempo / 60 / kRate;
    return transport;
  };
}

static gs::Transport changingEveryBuffer(size_t frame, Settings& params) {
  const int buffer = int(frame / 64);
  params[Plugin::kOn] = buffer % 3 != 0;
  params[Plugin::kSpeed] = buffer % 2;
  return {kBpm, buffer * 1.9, buffer % 7 != 0};
}

static gs::Transport jumpingKnobs(size_t frame, Settings& params) {
  const int change = int(frame / 5056);
  params[Plugin::kMix] = change % 2 * 100;
  params[Plugin::kHighs] = change / 2 % 2 * 100;
  params[Plugin::kTone] = change % 3 ? 20000 : 500;
  params[Plugin::kOutput] = change % 5 ? 0 : -24;
  params[Plugin::kFade] = change % 4 ? 2 : 50;
  return playingAt(frame / kBeatFrames);
}

static void checkClicksWhenKnobsJump(Bench& bench) {
  const double click = loudestClick(playNew(clickTone(), defaults<Plugin>(), {jumpingKnobs}));
  expectNoClicks(bench, click, "no clicks when the other knobs jump from end to end");
}

static void checkClicks(Bench& bench) {
  checkClickMeterWorks(bench);
  checkClicksAtRestarts(bench);
  checkClicksDuring(bench, "no clicks when the song jumps", jumpingSong);
  checkClicksDuring(bench, "no clicks when a section loops", loopingSection);
  checkClicksDuring(bench, "no clicks when switching on and off mid-cycle", switchingOnAndOff);
  checkClicksDuring(bench, "no clicks when the song stops and starts", stoppingAndStarting);
  checkClicksDuring(bench, "no clicks when changing cycle or speed mid-cycle",
                    changingCycleAndSpeed);
  checkClicksDuring(bench, "no clicks when the tempo changes", changingTempo());
  checkClicksDuring(bench, "no clicks when everything changes on every buffer",
                    changingEveryBuffer);
  checkClicksWhenKnobsJump(bench);
}

// ---- Old audio ----

static const Audio& loudNoise() {
  static const Audio audio = noise(3.3, kRate, 0.9);  // 6.6 beats
  return audio;
}

static const Audio& longSilence() {
  static const Audio audio = silence(2, 12, kRate);
  return audio;
}

static void recordLoudNoise(Plugin& plugin, const Settings& params, double firstBeat = 0) {
  plugin.reset(kRate, 64);
  playWith(plugin, loudNoise(), params, steadySong(firstBeat));
}

// The peak once the effect has had time to fade out.
static double peakAfterFade(const Audio& audio) {
  const size_t fadeFrames = size_t(0.0145 * kRate);
  double loudest = 0;
  for (const auto& channel : audio) {
    for (size_t i = fadeFrames; i < channel.size(); ++i) {
      loudest = std::max(loudest, std::abs(channel[i]));
    }
  }
  return loudest;
}

// Loud sound, then the song stops or jumps and nothing more comes in. Silence must follow,
// whatever is still in the recording.
static void checkNoOldAudioAfterStopOrJump(Bench& bench) {
  const Host stopped{[](size_t, Settings&) { return gs::Transport{kBpm, 6.6, false}; }};
  const Audio shortSilence = silence(2, 0.5, kRate);
  double afterStop = 0;
  double afterRestart = 0;
  double afterJump = 0;
  forEachFadeCycleAndSpeed([&](const Settings& params) {
    auto plugin = newPlugin();
    recordLoudNoise(*plugin, params);
    const Audio stopping = playWith(*plugin, shortSilence, params, stopped);
    afterStop = std::max(afterStop, peakAfterFade(stopping));
    const Audio restarting = playWith(*plugin, longSilence(), params, steadySong(6.6));
    afterRestart = std::max(afterRestart, peak(restarting));

    for (double jumpTo : {0., 9.1}) {
      recordLoudNoise(*plugin, params);
      const Audio jumping = playWith(*plugin, longSilence(), params, steadySong(jumpTo));
      afterJump = std::max(afterJump, peakAfterFade(jumping));
    }
  });
  bench.expect(afterStop == 0, "stopping the song fades the effect out within 15 ms",
               fmt("then %.0f dB", toDb(afterStop)));
  bench.expect(afterRestart == 0, "no old audio plays when the song starts again",
               fmt("%.0f dB", toDb(afterRestart)));
  bench.expect(afterJump == 0,
               "no old audio plays after a jump, even if the plugin never saw the stop",
               fmt("%.0f dB after 15 ms", toDb(afterJump)));
}

static void checkResetWipesRecording(Bench& bench) {
  const auto params = defaults<Plugin>();
  auto plugin = newPlugin();
  recordLoudNoise(*plugin, params);
  plugin->reset(kRate, 64);
  const Audio out = playWith(*plugin, longSilence(), params, steadySong(6.6));
  bench.expect(peak(out) == 0, "reset wipes the recording");
}

static void checkSwitchingOnIgnoresEarlierCycles(Bench& bench) {
  auto off = defaults<Plugin>();
  off[Plugin::kOn] = 0;
  off[Plugin::kCycle] = 0;
  auto on = off;
  on[Plugin::kOn] = 1;

  auto plugin = newPlugin();
  recordLoudNoise(*plugin, off, 0.7);  // ends on beat 7.3, and the next cycle starts on beat 8
  playWith(*plugin, silence(2, 0.7, kRate), off, steadySong(7.3));
  const Audio out = playWith(*plugin, longSilence(), on, steadySong(8.7));
  bench.expect(peak(out) == 0, "switching on never plays sound from an earlier cycle");
}

// The recording has room for 4 bars at 60 BPM, which would last 48 seconds at 20 BPM.
static void checkExtremeTempos(Bench& bench) {
  const Audio in = sine(110, 60, kRate);
  auto params = defaults<Plugin>();
  params[Plugin::kCycle] = 4;
  double loudest = 0;
  double click = 0;
  bool allFinite = true;
  for (double tempo : {20., 1., 0.01, 61., 999.}) {
    for (int speed = 0; speed < 2; ++speed) {
      params[Plugin::kSpeed] = speed;
      Run song;
      song.bpm = tempo;
      const Audio out = run<Plugin>(in, params, song);
      allFinite &= finite(out);
      loudest = std::max(loudest, peak(out));
      click = std::max(click, loudestClick(out));
    }
  }
  bench.expect(allFinite && loudest < 0.505 && click < kClickLimit,
               "very slow and very fast songs are safe",
               fmt("peak %+.2f dB, clicks %.0f dB below", toDb(loudest / 0.5), -toDb(click / 0.5)));
}

// ---- The longest recording it has to hold: 4 bars at 60 BPM and 96 kHz ----

static constexpr double kHighRate = 96000;
static constexpr double kCycleSeconds = 16;

// The tone rises steadily, so reading the wrong part of the recording gives the wrong pitch.
static double risingToneHz(double seconds) {
  return 100 + 10 * seconds;
}

static Audio risingTone(double seconds) {
  Audio audio = silence(2, seconds, kHighRate);
  double phase = 0;
  for (size_t i = 0; i < audio[0].size(); ++i) {
    phase += risingToneHz(i / kHighRate) / kHighRate;
    audio[0][i] = 0.5 * std::sin(2 * gs::kPi * phase);
    audio[1][i] = audio[0][i];
  }
  return audio;
}

// The average pitch of a stretch of sound, from how often it crosses zero going up.
static double pitchOf(const std::vector<double>& samples, double fromSeconds, double seconds) {
  const size_t from = size_t(fromSeconds * kHighRate);
  const size_t to = size_t((fromSeconds + seconds) * kHighRate);
  int waves = 0;
  for (size_t i = from; i < to; ++i) {
    waves += samples[i] < 0 && samples[i + 1] >= 0;
  }
  return waves / seconds;
}

static void checkLongestCycle(Bench& bench) {
  constexpr double kWindowSeconds = 0.9;
  const Audio in = risingTone(36);
  auto params = defaults<Plugin>();
  params[Plugin::kCycle] = 4;
  Run song;
  song.sr = kHighRate;
  song.bpm = 60;

  double worst = 0;
  for (int speed = 0; speed < 2; ++speed) {
    params[Plugin::kSpeed] = speed;
    const double playbackSpeed = speed ? 0.25 : 0.5;
    const Audio out = run<Plugin>(in, params, song);
    for (double from : {8., 15., 24., 31.}) {
      const double cycleStart = from >= kCycleSeconds ? kCycleSeconds : 0;
      const double middle = from + kWindowSeconds / 2;
      const double recordedAt = cycleStart + (middle - cycleStart) * playbackSpeed;
      const double expected = risingToneHz(recordedAt) * playbackSpeed;
      const double heard = pitchOf(out[0], from, kWindowSeconds);
      worst = std::max(worst, std::abs(heard - expected));
    }
  }
  bench.expect(worst < 1.6, "the longest cycle at 96 kHz reads the right part of the recording",
               fmt("pitch within %.1f Hz", worst));
}

// ---- Adding up ----

static Audio testMusic() {
  Audio music = chordLoop(16, kBpm, kRate);
  mix(music, kickLoop(16, kBpm, kRate), 0.6);
  return music;
}

static double loudestMoment(const Audio& audio) {
  return loudestWindow(audio, 2205, 1100);
}

// Up to 1 dB is allowed: a slowed kick holds its peak for longer, so a short moment can
// measure a little louder with no adding up at all.
static void checkSlowedAndNormalDoNotAddUp(Bench& bench, const Audio& music) {
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> uniform(0, 1);
  const double musicPeak = peak(music);
  const double musicMoment = loudestMoment(music);
  double peakGain = 0;
  double momentGain = 0;
  for (int i = 0; i < 60; ++i) {
    auto params = defaults<Plugin>();
    params[Plugin::kMix] = i < 11 ? i * 10 : 100 * uniform(rng);
    params[Plugin::kHighs] = i % 3 ? 100 * uniform(rng) : 0;
    params[Plugin::kTone] = i % 2 ? 20000 : 500 + 19500 * uniform(rng);
    params[Plugin::kCycle] = i % 5;
    params[Plugin::kSpeed] = i / 5 % 2;
    params[Plugin::kFade] = i % 4 ? 8 : 50;
    const Audio out = run<Plugin>(music, params, songAtTestTempo());
    peakGain = std::max(peakGain, peak(out) / musicPeak);
    momentGain = std::max(momentGain, loudestMoment(out) / musicMoment);
  }
  bench.expect(peakGain < gs::dbToGain(1) && momentGain < gs::dbToGain(1),
               "slowed and normal sound never add up to more than went in",
               fmt("peak %+.1f dB, loudest moment %+.1f dB", toDb(peakGain), toDb(momentGain)));
}

static void checkSteadyTonesDoNotGetLouder(Bench& bench) {
  double highestGain = 0;
  for (double hz : {55., 440., 3000., 4000., 5000., 8000., 15000.}) {
    const Audio tone = sine(hz, 5, kRate);
    for (double highs : {0., 50., 100.}) {
      for (double wet : {50., 100.}) {
        auto params = defaults<Plugin>();
        params[Plugin::kHighs] = highs;
        params[Plugin::kMix] = wet;
        const Audio out = run<Plugin>(tone, params, songAtTestTempo());
        highestGain = std::max(highestGain, peak(out) / 0.5);
      }
    }
  }
  bench.expect(highestGain < gs::dbToGain(1),
               "steady tones never get louder, even in the crossfade and at the treble split",
               fmt("%+.2f dB at most", toDb(highestGain)));
}

static void checkHotInputStaysAsHot(Bench& bench, const Audio& music) {
  constexpr double kHotPeak = 4;  // 12 dB over full scale
  const double gain = kHotPeak / peak(music);
  Audio hot = music;
  for (auto& channel : hot) {
    for (double& value : channel) {
      value *= gain;
    }
  }
  double highestGain = 0;
  for (int i = 0; i < kNumPresets; ++i) {
    const Audio out = run<Plugin>(hot, preset<Plugin>(i), songAtTestTempo());
    highestGain = std::max(highestGain, peak(out) / kHotPeak);
  }
  bench.expect(highestGain < gs::dbToGain(1), "a sound 12 dB too hot comes out no hotter",
               fmt("%+.1f dB", toDb(highestGain)));
}

static void checkBrokenSamples(Bench& bench) {
  Audio in = sine(110, 6, kRate);
  in[0][30000] = NAN;
  in[1][40000] = INFINITY;
  in[0][50000] = -1e30;
  const Audio out = run<Plugin>(in, defaults<Plugin>(), songAtTestTempo());
  bench.expect(finite(out) && peak(out) < 0.75,
               "broken samples become silence, now and when the recording is read back",
               fmt("peak %.1f dB", toDb(peak(out))));
}

static void pluginTests(Bench& bench) {
  checkSlowsTone(bench, 0, 220, 110, "half speed turns 440 Hz into 220 Hz");
  checkSlowsTone(bench, 1, 110, 220, "quarter speed turns 440 Hz into 110 Hz");
  checkCycleTiming(bench);
  checkUntouchedSound(bench);
  checkKeepHighs(bench);
  checkTone(bench);

  checkPoorHostReports(bench);
  checkBufferSizesWithJumps(bench);

  checkClicks(bench);

  checkNoOldAudioAfterStopOrJump(bench);
  checkResetWipesRecording(bench);
  checkSwitchingOnIgnoresEarlierCycles(bench);
  checkExtremeTempos(bench);
  checkLongestCycle(bench);

  const Audio music = testMusic();
  checkSlowedAndNormalDoNotAddUp(bench, music);
  checkSteadyTonesDoNotGetLouder(bench);
  checkHotInputStaysAsHot(bench, music);
  checkBrokenSamples(bench);
}

static void pluginDemos(Bench&) {}
