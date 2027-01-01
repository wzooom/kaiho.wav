#pragma once
#include "check.h"
#include "dsp.h"

using Plugin = DottoDSP;

static constexpr double kRate = 44100;
static constexpr double kBpm = 120;
static constexpr double kToneSeconds = 4;  // eight beats
static constexpr double kToneBeats = kToneSeconds * kBpm / 60;

static Run songAtTestTempo() {
  Run song;
  song.bpm = kBpm;
  return song;
}

static Audio testTone(double hz) {
  return sine(hz, kToneSeconds, kRate);
}

// Ducks all the way down, so that every dip is easy to measure.
static std::vector<double> fullDepth() {
  auto params = defaults<Plugin>();
  params[Plugin::kDepth] = 100;
  return params;
}

// Level in a short window around a song position, where 1 is a test tone left alone.
static double levelAt(const Audio& audio, double beat) {
  static const double untouched = rms(testTone(441));
  constexpr size_t kHalfWindow = 200;
  const size_t centre = size_t(beat * 60 / kBpm * kRate);
  const size_t from = centre > kHalfWindow ? centre - kHalfWindow : 0;
  return rms(audio, from, centre + kHalfWindow) / untouched;
}

static void checkDucksOnEveryBeat(Bench& bench) {
  const Audio out = run<Plugin>(testTone(441), fullDepth(), songAtTestTempo());
  double loudestOnBeat = 0;
  double quietestBeforeNext = 1;
  for (int beat = 1; beat < 7; ++beat) {
    loudestOnBeat = std::max(loudestOnBeat, levelAt(out, beat + 0.05));
    quietestBeforeNext = std::min(quietestBeforeNext, levelAt(out, beat + 0.93));
  }
  bench.expect(loudestOnBeat < 0.02 && quietestBeforeNext > 0.97,
               "ducks on every beat and comes all the way back",
               fmt("%.0f dB on the beat, %.1f dB before the next", toDb(loudestOnBeat),
                   toDb(quietestBeforeNext)));
}

static void checkLeavesSoundAlone(Bench& bench) {
  const Audio tone = testTone(441);
  auto noDepth = defaults<Plugin>();
  noDepth[Plugin::kDepth] = 0;
  const Audio undipped = run<Plugin>(tone, noDepth, songAtTestTempo());
  bench.expect(largestDifference(undipped, tone) < 1e-9, "depth 0 leaves the sound untouched");

  Run stopped = songAtTestTempo();
  stopped.playing = false;
  const Audio whileStopped = run<Plugin>(tone, defaults<Plugin>(), stopped);
  bench.expect(largestDifference(whileStopped, tone) < 1e-9,
               "leaves the sound alone while the song is stopped");
}

// The website's Depth slider mixes an undipped clip with a fully dipped one.
static void checkDepthIsAnEvenMix(Bench& bench) {
  const Audio tone = testTone(441);
  const Audio full = run<Plugin>(tone, fullDepth(), songAtTestTempo());
  auto params = fullDepth();
  params[Plugin::kDepth] = 30;
  const Audio dipped = run<Plugin>(tone, params, songAtTestTempo());
  Audio mixed = tone;
  for (size_t c = 0; c < mixed.size(); ++c) {
    for (size_t i = 0; i < mixed[c].size(); ++i)
      mixed[c][i] = 0.7 * tone[c][i] + 0.3 * full[c][i];
  }
  bench.expect(largestDifference(dipped, mixed) < 1e-9, "depth mixes evenly from none to full");
}

static void checkPresetsDoNotClick(Bench& bench) {
  const Audio tone = testTone(110);
  const double plainStep = biggestStep(tone);
  double step = 0;
  for (int i = 0; i < int(std::size(Plugin::kPresets)); ++i) {
    const Audio out = run<Plugin>(tone, preset<Plugin>(i), songAtTestTempo());
    step = std::max(step, biggestStep(out));
  }
  bench.expect(step < plainStep * 2.2, "no clicks in any preset",
               fmt("largest jump %.4f, plain tone %.4f", step, plainStep));
}

static void checkLowsOnly(Bench& bench) {
  constexpr double kJustAfterBeat = 3.05;
  auto params = fullDepth();
  params[Plugin::kLowsOnly] = 1;
  params[Plugin::kSplit] = 200;
  const Run song = songAtTestTempo();
  const double highs = levelAt(run<Plugin>(testTone(6000), params, song), kJustAfterBeat);
  const double lows = levelAt(run<Plugin>(testTone(50), params, song), kJustAfterBeat);
  bench.expect(highs > 0.95 && lows < 0.35, "lows only ducks the bass and keeps the highs",
               fmt("50 Hz %.0f dB, 6 kHz %.1f dB", toDb(lows), toDb(highs)));
}

// Kicks every beat and a half, so that ducking in time with the song can't pass for following.
static constexpr double kKickEvery = 1.5;

static Audio testKicks(double every = kKickEvery) {
  return kickLoop(kToneBeats, kBpm, kRate, every);
}

static std::vector<double> settingsForMode(int mode) {
  auto params = fullDepth();
  params[Plugin::kMode] = mode;
  return params;
}

static bool ducksOnEveryKick(const Audio& out) {
  double loudestOnKick = 0;
  double quietestBetween = 1;
  for (double beat = kKickEvery; beat < 7.5; beat += kKickEvery) {
    loudestOnKick = std::max(loudestOnKick, levelAt(out, beat + 0.05));
    quietestBetween = std::min(quietestBetween, levelAt(out, beat + 1.2));
  }
  return loudestOnKick < 0.05 && quietestBetween > 0.97;
}

static void checkFollowsKickOnAnotherTrack(Bench& bench) {
  auto& bus = dotto::KickBus::get();
  bus.clear();
  const Audio kick = testKicks();
  const Run song = songAtTestTempo();
  const Audio kickOut = run<Plugin>(kick, settingsForMode(Plugin::kImTheKick), song);
  const Audio ducked = run<Plugin>(testTone(441), settingsForMode(Plugin::kFollowKick), song);

  bench.expect(largestDifference(kickOut, kick) == 0,
               "I'm the kick passes the kick through untouched");
  bench.expect(ducksOnEveryKick(ducked), "follows an off-grid kick on another track");

  const double beatsOff = bus.latest(0, 2.0, 1.0) - kKickEvery;
  bench.expect(std::abs(beatsOff) * 60 / kBpm < 0.004, "hears the hit in the right place",
               fmt("off by %.1f ms", beatsOff * 60000 / kBpm));
}

// The host may render the kick's track after the track that follows it. It then hears each hit
// too late, but knows them all once the song loops.
static void checkKickTrackPlayedLate(Bench& bench) {
  constexpr int kBlock = 512;
  auto& bus = dotto::KickBus::get();
  bus.clear();
  const Audio tone = testTone(441);
  const auto kickSettings = settingsForMode(Plugin::kImTheKick);
  const auto followSettings = settingsForMode(Plugin::kFollowKick);
  const Run song = songAtTestTempo();
  auto kickPlugin = std::make_unique<Plugin>();
  auto follower = std::make_unique<Plugin>();
  kickPlugin->reset(kRate, kBlock);
  follower->reset(kRate, kBlock);

  stream(*follower, tone, followSettings, song);
  stream(*kickPlugin, testKicks(), kickSettings, song);
  const Audio secondPass = stream(*follower, tone, followSettings, song);
  bench.expect(ducksOnEveryKick(secondPass),
               "follows from the second pass when the kick track is played late");

  stream(*kickPlugin, testKicks(4), kickSettings, song);
  const bool oldHitGone = bus.latest(0, 2.0, 1.0) == dotto::KickBus::kNone;
  const bool newHitThere = bus.latest(0, 4.1, 0.5) != dotto::KickBus::kNone;
  bench.expect(oldHitGone && newHitThere, "forgets hits you deleted");
}

// Needs the hits that checkKickTrackPlayedLate left on the first link.
static void checkLinksStaySeparate(Bench& bench) {
  const Audio tone = testTone(441);
  auto otherLink = settingsForMode(Plugin::kFollowKick);
  otherLink[Plugin::kChannel] = 1;
  const Audio out = run<Plugin>(tone, otherLink, songAtTestTempo());
  bench.expect(largestDifference(out, tone) < 1e-9, "links do not leak into each other");
}

static void checkCountsEachKickOnce(Bench& bench) {
  auto& bus = dotto::KickBus::get();
  bus.clear();
  run<Plugin>(testKicks(1), settingsForMode(Plugin::kImTheKick), songAtTestTempo());

  int hits = 0;
  double lastHit = -1;
  for (double beat = 0; beat < kToneBeats; beat += 0.01) {
    const double hit = bus.latest(0, beat, 0.5);
    if (hit != dotto::KickBus::kNone && hit != lastHit) {
      ++hits;
      lastHit = hit;
    }
  }
  bench.expect(hits >= 7 && hits <= 8, "counts each kick once",
               fmt("%d of 8, the first may be missed at song start", hits));
}

static void checkIgnoresHats(Bench& bench) {
  auto& bus = dotto::KickBus::get();
  bus.clear();
  const Audio hats = hatLoop(kToneBeats, kBpm, kRate);
  run<Plugin>(hats, settingsForMode(Plugin::kImTheKick), songAtTestTempo());

  int hits = 0;
  for (double beat = 0; beat < kToneBeats; beat += 0.05) {
    hits += bus.latest(0, beat, 0.05) != dotto::KickBus::kNone;
  }
  bench.expect(hits == 0, "ignores hi-hats");
  bus.clear();
}

static void pluginTests(Bench& bench) {
  checkDucksOnEveryBeat(bench);
  checkLeavesSoundAlone(bench);
  checkDepthIsAnEvenMix(bench);
  checkPresetsDoNotClick(bench);
  checkLowsOnly(bench);
  checkFollowsKickOnAnotherTrack(bench);
  checkKickTrackPlayedLate(bench);
  checkLinksStaySeparate(bench);
  checkCountsEachKickOnce(bench);
  checkIgnoresHats(bench);
}

static void pluginDemos(Bench& bench) {
  constexpr double kDemoBpm = 128;
  constexpr double kBeats = 16;
  Run song;
  song.bpm = kDemoBpm;
  const Audio music = chordLoop(kBeats, kDemoBpm, kRate, 0.075);
  Audio drums = kickLoop(kBeats, kDemoBpm, kRate, 1, 0.7);
  mix(drums, hatLoop(kBeats, kDemoBpm, kRate));

  Audio without = music;
  mix(without, drums);
  bench.demo("Dotto - 0 without", without, kRate);
  for (int i : {0, 1, 2, 4}) {
    Audio out = run<Plugin>(music, preset<Plugin>(i), song);
    mix(out, drums);
    bench.demo(fmt("Dotto - %s", Plugin::kPresets[i].name), out, kRate);
  }
}
