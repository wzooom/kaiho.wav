#pragma once
#include "test_tools.h"
#include <chrono>

namespace slowedtest {

// ---- The main job ----

inline void checkPitch(Bench& t) {
  for (int mode = 0; mode < 2; ++mode) {
    const Audio out = play(sine(440, 4, kRate), bare({{S::kMode, mode}}));
    const double wanted = 440 * speedOf(-2.8);
    // Away from the restarts at 0, 2 and 4 seconds.
    const double level = toneLevel(out[0], wanted, kRate, at(2.5), at(3.5)) / 0.5;
    const double left = toneLevel(out[0], 440, kRate, at(2.5), at(3.5)) / 0.5;
    t.expect(std::abs(wanted - 374) < 0.5 && std::abs(toDb(level)) < 0.2 && toDb(left) < -45,
             std::string("440 Hz becomes 374 Hz in ") + S::kModes[mode],
             fmt("%.1f Hz at %+.2f dB, old note %.0f dB", wanted, toDb(level), toDb(left)));
  }
  double worst = 0;
  for (double amount : {-8., -6.2, -3.9, -1., 0., 1.5, 2.9, 5.}) {
    const Audio out = play(sine(440, 3, kRate), bare({{S::kAmount, amount}}));
    const double level = toneLevel(out[0], 440 * speedOf(amount), kRate, at(1), at(3)) / 0.5;
    worst = std::max(worst, std::abs(toDb(level)));
  }
  t.expect(worst < 0.3, "every Amount lands on its pitch at full level",
           fmt("within %.2f dB", worst));
}

inline void checkPresets(Bench& t) {
  // Speed in percent, reverb and room that each preset is meant to have.
  static constexpr double kMeant[5][3] = {
      {85, 45, 3.2}, {80, 0, 3.2}, {70, 75, 5.0}, {125, 0, 2.0}, {118, 30, 1.8}};
  bool same = true;
  for (int i = 0; i < 5; ++i) {
    const double* values = S::kPresets[i].values;
    same &= std::abs(100 * speedOf(values[S::kAmount]) - kMeant[i][0]) < 0.3;
    same &= values[S::kReverb] == kMeant[i][1] && values[S::kLength] == kMeant[i][2];
  }
  t.expect(same, "presets have the speed, reverb and length they are meant to");
}

inline void checkTempo(Bench& t) {
  const Audio ticks = tickTrack(8);
  const double delay = delayOf(kRate) / kRate;
  double worst = 0;
  double quietest = 1;
  for (double amount : {-8., -2.8, 5.}) {
    const Audio out = play(ticks, bare({{S::kAmount, amount}}));
    for (double due = 0.5; due < 7.5; due += 0.25) {
      const Tick tick = tickNear(out, due + delay);
      worst = std::max(worst, std::abs(tick.seconds - due - delay));
      quietest = std::min(quietest, tick.level);
    }
  }
  t.expect(worst < 0.008 && quietest > 0.15, "a click track keeps its tempo in Keep time",
           fmt("every tick within %.1f ms, %.0f ms after the song", worst * 1000, delay * 1000));
  double longest = 0;
  for (double rate : {44100., 48000., 88200., 96000.}) {
    longest = std::max(longest, delayOf(rate) / rate);
  }
  t.expect(longest < 0.05, "the delay stays short at every sample rate",
           fmt("%.1f ms at most", longest * 1000));
}

// The first part of every bar, stretched, and never anything from the end of a bar.
inline double loopTimingError(const Audio& out, double firstBar, double lastBar) {
  const double speed = speedOf(-2.8);
  double worst = 0;
  for (double bar = firstBar; bar < lastBar; bar += 2) {
    for (int k = 1; k < 7; ++k) {
      const double due = bar + 0.25 * k / speed;
      if (due > bar + 1.9)
        break;
      const Tick tick = tickNear(out, due);
      const double error = tick.level > 0.4 ? std::abs(tick.seconds - due) : 1;
      worst = std::max(worst, error);
    }
  }
  return worst;
}

inline void checkSlowLoop(Bench& t) {
  const Audio ticks = tickTrack(8);
  const auto params = bare({{S::kMode, S::kSlowLoop}});
  const double plain = loopTimingError(play(ticks, params), 0, 8);
  t.expect(plain < 0.001, "each cycle starts on the bar and really is slower",
           fmt("within %.2f ms", plain * 1000));

  const double stuck = loopTimingError(
      perform(ticks, params, [](double, Moment& m) { m.transport.beat = 0; }), 0, 8);
  const double lost = loopTimingError(
      perform(ticks, params, [](double, Moment& m) { m.transport.beat = NAN; }), 0, 8);
  const double silent = loopTimingError(
      perform(ticks, params, [](double, Moment& m) { m.transport = {120, 0, false}; }), 0, 8);
  t.expect(std::max({stuck, lost, silent}) < 0.001,
           "and works the same when the host gives no song position",
           fmt("within %.2f ms", std::max({stuck, lost, silent}) * 1000));

  const auto fallback = bare({{S::kMode, S::kSlowLoop}, {S::kAmount, 3}});
  Audio difference = play(ticks, fallback);
  mix(difference, play(ticks, bare({{S::kAmount, 3}})), -1);
  t.expect(peak(difference) == 0, "above 0 semitones it keeps time instead");
}

inline void checkCycles(Bench& t) {
  // A rising tone tells which moment of the song is being heard.
  Audio rising = silence(2, 17, kRate);
  double phase = 0;
  for (size_t i = 0; i < rising[0].size(); ++i) {
    phase += (200 + 40 * (i / kRate)) / kRate;
    rising[0][i] = rising[1][i] = 0.5 * std::sin(2 * gs::kPi * phase);
  }
  const double speed = speedOf(-8);
  double worst = 0;
  for (int cycle = 0; cycle < 4; ++cycle) {
    const double length = 1 << cycle;  // seconds, at 120 BPM
    const Audio out = play(rising, bare({{S::kMode, 1}, {S::kAmount, -8}, {S::kCycle, cycle}}));
    const double from = length + 0.8 * length;
    int turns = 0;
    const double window = 0.19 * length;
    for (size_t i = at(from); i < at(from + window); ++i) {
      turns += out[0][i] < 0 && out[0][i + 1] >= 0;
    }
    const double heard = length + (0.8 * length + window / 2) * speed;
    const double wanted = (200 + 40 * heard) * speed;
    worst = std::max(worst, std::abs(turns / window - wanted) * window);
  }
  t.expect(worst < 1.5, "every Cycle restarts when it says and plays the right moment",
           fmt("within %.1f waves", worst));
}

// ---- How good it sounds, as far as numbers can say ----

// Hosts may report where the song is without a usable tempo, or not at all.
inline void checkMissingTempo(Bench& t) {
  auto songAt = [](double tempo) {
    return [=](double s, Moment& m) { m.transport = {0, s * tempo / 60, true}; };
  };
  // At 20 BPM four bars last 48 seconds, far longer than the recording.
  const Audio low = sine(110, 47, kRate);
  double worst = 0;
  double highest = 0;
  for (double wobble : {0., 100.}) {
    const auto params =
        bare({{S::kMode, 1}, {S::kAmount, -8}, {S::kCycle, 3}, {S::kWobble, wobble}});
    const Audio out = perform(low, params, songAt(20));
    worst = std::max(worst, clicks(out));
    highest = std::max(highest, peak(out));
  }
  t.expect(toDb(worst / 0.5) < -50 && highest < 0.51,
           "a cycle longer than the recording restarts without a click",
           fmt("%.0f dB", toDb(worst / 0.5)));

  const auto loop = bare({{S::kMode, 1}});
  // Large buffers of a fast song, where each step looks furthest from what was expected.
  const Audio slowed = perform(sine(440, 4, kRate), loop, songAt(240), 2048);
  const double level = toneLevel(slowed[0], 440 * speedOf(-2.8), kRate, at(2.1), at(2.9)) / 0.5;
  t.expect(std::abs(toDb(level)) < 0.2, "with no tempo the song moving on is not a jump",
           fmt("slowed note at %+.2f dB", toDb(level)));

  Audio in = fullMix(5);
  for (auto& channel : in)
    std::fill(channel.begin() + long(at(3)), channel.end(), 0.0);
  const auto deep = bare({{S::kMode, 1}, {S::kAmount, -8}, {S::kCycle, 3}});
  const Audio jumped = perform(
      in, deep, [](double s, Moment& m) { m.transport = {0, s < 3 ? s * 2 : s * 2 - 5, true}; });
  t.expect(toDb(peakBetween(jumped, 3.02, 5)) < -90, "but going back is",
           fmt("%.0f dB of the old sound left", toDb(peakBetween(jumped, 3.02, 5))));
}

inline void checkRoughness(Bench& t) {
  double worst = -200;
  std::string all;
  for (double amount : {-6.2, -3.9, -2.8, 2.9, 3.9}) {
    const double speed = speedOf(amount);
    const Audio out = play(steadyChord(3.2, 1), bare({{S::kAmount, amount}}));
    const double rough = roughness(out, speed);
    all += fmt(" %.0f", rough);
    worst = std::max(worst, rough);
  }
  const double ideal = roughness(steadyChord(3.2, speedOf(-2.8)), speedOf(-2.8));
  t.expect(ideal < -45, "the roughness meter reads clean for a chord that was never shifted",
           fmt("%.0f dB", ideal));
  t.expect(worst < -21, "a chord over a bass note stays smooth",
           "roughness" + all + " dB at -6.2, -3.9, -2.8, +2.9, +3.9");
}

inline void checkAttacks(Bench& t) {
  double softest = 0;
  for (double amount : {-6.2, -2.8, 3.9}) {
    Audio drums = kickLoop(8, 120, kRate);
    mix(drums, hatLoop(8, 120, kRate));
    Audio hats = hatLoop(8, 120, kRate);
    for (const Audio& hits : {drums, hats}) {
      const Audio out = play(hits, bare({{S::kAmount, amount}}));
      softest = std::min(softest, crispness(out) - crispness(hits));
    }
  }
  t.expect(softest > -2, "drum hits stay crisp",
           fmt("strongest 2 ms at most %.1f dB softer", -softest));

  // Before a hit there must be silence, not a smear leading up to it.
  Audio hit = silence(2, 2, kRate);
  mix(hit, noise(2, kRate, 0.5));
  for (auto& channel : hit) {
    for (size_t i = 0; i < channel.size(); ++i) {
      const double after = i / kRate - 1;
      channel[i] *= after < 0 ? 0 : std::exp(-20 * after);
    }
  }
  const double hitAt = 1 + delayOf(kRate) / kRate;
  double early = 0;
  for (double amount : {-6.2, -2.8, 3.9}) {
    const Audio out = play(hit, bare({{S::kAmount, amount}}));
    const double before = rms(out, at(hitAt - 0.05), at(hitAt - 0.006));
    early = std::max(early, before / rms(out, at(hitAt), at(hitAt + 0.02)));
  }
  t.expect(toDb(early) < -25, "nothing is smeared out ahead of a hit",
           fmt("%.0f dB before it", toDb(early)));
}

inline void checkStereo(Bench& t) {
  Audio oneSided = fullMix(3);
  std::fill(oneSided[1].begin(), oneSided[1].end(), 0.0);
  const Audio left = play(oneSided, bare());
  Audio middle = fullMix(3);
  middle[1] = middle[0];
  Audio centred = play(middle, bare());
  double apart = 0;
  for (size_t i = 0; i < centred[0].size(); ++i) {
    apart = std::max(apart, std::abs(centred[0][i] - centred[1][i]));
  }
  double leak = 0;
  for (double v : left[1])
    leak = std::max(leak, std::abs(v));
  t.expect(leak < 1e-9 && apart < 1e-9, "left stays left and the middle stays in the middle");

  const Audio wide = play(middle, bare({{S::kReverb, 100}}));
  double both = 0;
  double each = 0;
  for (size_t i = at(1); i < wide[0].size(); ++i) {
    both += (wide[0][i] - wide[1][i]) * (wide[0][i] - wide[1][i]);
    each += wide[0][i] * wide[0][i] + wide[1][i] * wide[1][i];
  }
  t.expect(both / each > 0.05, "the reverb spreads a mono sound to the sides",
           fmt("%.0f%% of it", 100 * both / each));
}

// ---- The other knobs ----

inline void checkMix(Bench& t) {
  const Audio in = fullMix(3);
  const size_t delay = size_t(delayOf(kRate));
  auto differenceFromInput = [&](const Audio& out, size_t late) {
    double most = 0;
    for (size_t i = at(0.5); i < out[0].size(); ++i) {
      most = std::max(most, std::abs(out[0][i] - in[0][i - late]));
    }
    return most;
  };
  const double dry = differenceFromInput(play(in, bare({{S::kMix, 0}})), delay);
  const double loop = differenceFromInput(play(in, bare({{S::kMix, 0}, {S::kMode, 1}})), 0);
  t.expect(dry < 1e-9 && loop < 1e-9, "Mix at 0 is the untouched sound",
           fmt("%.0f ms late in Keep time, not at all in Slow each loop", 1000 * delay / kRate));

  // With no change in pitch the two halves are the same sound. If they were not lined up,
  // some tones would cancel out.
  double worst = 0;
  for (double hz = 200; hz < 6000; hz *= 1.3) {
    const Audio out = play(sine(hz, 1.5, kRate), bare({{S::kMix, 50}, {S::kAmount, 0}}));
    const double level = toneLevel(out[0], hz, kRate, at(0.5), at(1.5)) / 0.5;
    worst = std::max(worst, std::abs(toDb(level)));
  }
  t.expect(worst < 0.5, "the normal and the changed sound line up in Mix",
           fmt("no tone moves more than %.2f dB", worst));
}

inline void checkReverb(Bench& t) {
  Audio burst = fullMix(9 + 2);
  for (auto& channel : burst) {
    for (size_t i = at(2); i < channel.size(); ++i)
      channel[i] = 0;
  }
  double worst = 0;
  std::string all;
  for (double seconds : {1., 3.2, 8.}) {
    const Audio out = play(burst, bare({{S::kReverb, 100}, {S::kLength, seconds}}));
    const double measured = fadeTime(out, 2.05, seconds);
    all += fmt(" %.1f", measured);
    worst = std::max(worst, std::abs(std::log2(measured / seconds)));
  }
  t.expect(worst < 0.35, "the reverb fades in the time it says",
           "measured" + all + " s for 1, 3.2 and 8");

  double last = 0;
  bool grows = true;
  for (double amount : {0., 25., 50., 100.}) {
    const Audio out = play(burst, bare({{S::kReverb, amount}}));
    const double tail = rms(out, at(2.2), at(3));
    grows &= amount == 0 ? tail < 1e-4 : tail > 1.3 * last;
    last = tail;
  }
  t.expect(grows, "more Reverb is more tail, and none is none");
}

inline void checkDarkness(Bench& t) {
  const Audio in = noise(2, kRate);
  double last = 1e9;
  bool darker = true;
  for (double amount : {0., 30., 70., 100.}) {
    const Audio out = play(in, bare({{S::kDarkness, amount}}));
    const double highs = bandLevel(out, 5000, 10000, 0.5);
    darker &= highs < 0.8 * last;
    last = highs;
  }
  double loudest = 0;
  for (double hz : {60., 200., 500., 900., 1500., 3000., 8000.}) {
    for (double amount : {0., 30., 70., 100.}) {
      const auto params = bare({{S::kDarkness, amount}, {S::kAmount, 0}});
      loudest = std::max(loudest, peakBetween(play(sine(hz, 1, kRate), params), 0.4, 1) / 0.5);
    }
  }
  t.expect(darker && toDb(loudest) < 0.3, "Darkness softens the highs and boosts nothing",
           fmt("%+.2f dB at most", toDb(loudest)));
}

inline void checkWobble(Bench& t) {
  double range[2];
  for (int on = 0; on < 2; ++on) {
    const Audio out = play(sine(440, 6, kRate), bare({{S::kWobble, 100.0 * on}}));
    double low = 1e9;
    double high = 0;
    double previous = 0;
    std::vector<double> crossings;
    for (size_t i = at(1); i + 1 < out[0].size(); ++i) {
      const double a = out[0][i];
      const double b = out[0][i + 1];
      if (a < 0 && b >= 0)
        crossings.push_back(i + a / (a - b));
    }
    for (size_t i = 20; i < crossings.size(); i += 20) {
      previous = 20 * kRate / (crossings[i] - crossings[i - 20]);
      low = std::min(low, previous);
      high = std::max(high, previous);
    }
    range[on] = 1200 * std::log2(high / low);
  }
  t.expect(range[0] < 2 && range[1] > 40 && range[1] < 90,
           "Wobble drifts the pitch, and at 0 the pitch is still",
           fmt("%.1f and %.0f cents from lowest to highest", range[0], range[1]));
}

// ---- Clicks ----

inline void checkClicks(Bench& t) {
  const Audio low = sine(110, 8, kRate);
  Audio cut = low;
  for (size_t i = at(3); i < cut[0].size(); ++i)
    cut[0][i] = low[0][i - 100];
  const double hard = clicks(cut);
  const double limit = 0.5 * gs::dbToGain(-50);
  t.expect(hard > 6 * limit, "the click meter hears a hard cut",
           fmt("%.0f dB, limit %.0f dB", toDb(hard / 0.5), toDb(limit / 0.5)));

  auto check = [&](const char* what, const Changes& start, const Script& script) {
    double most = 0;
    for (double reverb : {0., 60.}) {
      auto params = bare(start);
      params[S::kReverb] = reverb;
      most = std::max(most, clicks(perform(low, params, script)));
    }
    t.expect(most < limit, what, fmt("%.0f dB", toDb(most / 0.5)));
  };
  auto step = [](double seconds, double every) { return int(seconds / every); };

  check("turning Amount while playing never clicks", {},
        [](double s, Moment& m) { (*m.params)[S::kAmount] = -1.5 + 6.5 * std::sin(2.2 * s); });
  check("Amount jumping from end to end never clicks", {},
        [&](double s, Moment& m) { (*m.params)[S::kAmount] = step(s, 0.23) % 2 ? 5 : -8; });
  check("nor in Slow each loop", {{S::kMode, 1}},
        [&](double s, Moment& m) { (*m.params)[S::kAmount] = step(s, 0.23) % 2 ? 0 : -8; });
  check("switching Mode never clicks", {},
        [&](double s, Moment& m) { (*m.params)[S::kMode] = step(s, 0.17) % 2; });
  check("cycle restarts and changes of Cycle never click", {{S::kMode, 1}},
        [&](double s, Moment& m) { (*m.params)[S::kCycle] = step(s, 0.61) % 4; });
  check("jumping around the song never clicks", {{S::kMode, 1}},
        [&](double s, Moment& m) { m.transport.beat += step(s, 0.31) * 37 % 23 * 0.77; });
  check("stopping and starting never clicks", {{S::kMode, 1}},
        [&](double s, Moment& m) { m.transport.playing = step(s, 0.27) % 3 != 2; });
  check("the other knobs jumping never click", {}, [&](double s, Moment& m) {
    const int n = step(s, 0.13);
    (*m.params)[S::kMix] = n % 2 ? 100 : 0;
    (*m.params)[S::kOutput] = n % 3 ? 0 : -24;
    (*m.params)[S::kReverb] = n % 5 ? 0 : 100;
    (*m.params)[S::kLength] = n % 4 ? 0.5 : 8;
    (*m.params)[S::kDarkness] = n % 7 ? 0 : 100;
    (*m.params)[S::kWobble] = n % 3 ? 100 : 0;
  });
}

// ---- Ears ----

// Full-scale sound held for a minute: the last ten seconds against the second ten.
inline void checkNothingBuildsUp(Bench& t) {
  // clang-format off
  const std::vector<std::pair<const char*, Audio>> sounds = {
    {"mix", fullScale(fullMix(60))},
    {"noise", noise(60, kRate, 1)},
    {"tone", sine(311, 60, kRate, 1)},
  };
  // clang-format on
  double growth = 0;
  double highest = 0;
  std::string who;
  for (auto& sound : sounds) {
    for (double dark : {0., 100.}) {
      for (int mode = 0; mode < 2; ++mode) {
        if (mode == 1 && sound.first != sounds[0].first)
          continue;
        const auto params =
            bare({{S::kReverb, 100}, {S::kLength, 8}, {S::kDarkness, dark}, {S::kMode, mode}});
        const Audio out = play(sound.second, params);
        const double grown = rms(out, at(50), at(60)) / rms(out, at(10), at(20));
        highest = std::max(highest, peak(out));
        if (grown > growth) {
          growth = grown;
          who = sound.first;
        }
      }
    }
  }
  t.expect(toDb(growth) < 0.5, "a minute of full-scale sound in the longest reverb never grows",
           fmt("%+.2f dB at most (%s)", toDb(growth), who.c_str()));
  t.expect(highest <= 0.95, "and never passes the ceiling", fmt("peak %.1f dB", toDb(highest)));

  // The reverb alone, with no limiter anywhere near it.
  slowed::Reverb reverb;
  reverb.reset(kRate);
  reverb.setLength(100);
  double held = 0;
  double after = 0;
  const Audio loud = noise(20, kRate, 1);
  for (size_t i = 0; i < at(60); ++i) {
    const bool on = i < loud[0].size();
    const double in[2] = {on ? loud[0][i] : 0, on ? loud[1][i] : 0};
    double out[2];
    reverb.tick(in, out);
    held = std::max(held, std::abs(out[0]));
    if (i > at(50))
      after = std::max(after, std::abs(out[0]));
  }
  t.expect(held < 4 && after < 1e-6, "the bare reverb always dies away, whatever length is asked",
           fmt("%.0f dB half a minute later", toDb(after)));
}

inline void checkHarshness(Bench& t) {
  std::vector<Audio> sounds = {fullMix(3), noise(3, kRate), steadyChord(3, 1)};
  Audio buzz = silence(2, 3, kRate);
  for (int h = 1; h < 60; ++h)
    mix(buzz, sine(196 * h, 3, kRate, 0.12 / std::sqrt(h)));
  sounds.push_back(buzz);
  // A dull sound has the most to lose: it has little up there until its middle moves up.
  Audio dull = silence(2, 3, kRate);
  for (int h = 1; h < 60; ++h)
    mix(dull, sine(147 * h, 3, kRate, 0.4 / std::pow(h, 1.6)));
  sounds.push_back(dull);
  double most = 0;
  double unsoftened = 0;
  for (auto& in : sounds) {
    const double before = bandLevel(in, 2000, 5000, 0.5);
    for (double amount : {1., 3.9, 5.}) {
      for (double reverb : {0., 100.}) {
        const Audio out = play(in, bare({{S::kAmount, amount}, {S::kReverb, reverb}}));
        most = std::max(most, bandLevel(out, 2000, 5000, 0.5) / before);
      }
      const double raised = bandLevel(in, 2000 / speedOf(amount), 5000 / speedOf(amount), 0.5);
      unsoftened = std::max(unsoftened, raised / before);
    }
  }
  t.expect(
      toDb(most) < 1 && toDb(unsoftened) > 2.5,
      "pitched up is never harsher at 2 to 5 kHz, within 1 dB",
      fmt("%+.1f dB at most, %+.1f dB if nothing were softened", toDb(most), toDb(unsoftened)));
}

inline void checkCeiling(Bench& t) {
  std::mt19937 random(11);
  std::uniform_real_distribution<double> any(0, 1);
  Audio square = sine(87, 3, kRate, 1);
  for (auto& channel : square) {
    for (double& v : channel)
      v = v < 0 ? -1 : 1;
  }
  double highest = 0;
  double loudestRise = 0;
  const std::vector<Audio> sounds = {square, noise(3, kRate, 1), fullScale(fullMix(3))};
  for (int i = 0; i < 45; ++i) {
    std::vector<double> params;
    for (auto& p : S::kParams) {
      const double x = any(random);
      const double place = x < 0.25 ? 0 : x > 0.75 ? 1 : any(random);
      const double value = p.min + place * (p.max - p.min);
      params.push_back(p.kind == gs::Param::Knob ? value : std::round(value));
    }
    params[S::kOutput] = 0;
    const Audio& in = sounds[size_t(i % 3)];
    const Audio out = play(in, params);
    highest = std::max(highest, peak(out));
    loudestRise = std::max(loudestRise, loudest(out) / loudest(in));
  }
  t.expect(highest <= 1 + 1e-9, "full-scale sound never comes out above full scale, at any extreme",
           fmt("peak %+.2f dB", toDb(highest)));
  t.expect(toDb(loudestRise) < 3, "and never much louder than it went in",
           fmt("%+.1f dB at most", toDb(loudestRise)));

  double quietRise = 0;
  for (double reverb : {0., 45., 100.}) {
    for (double amount : {-8., -2.8, 5.}) {
      Audio in = fullMix(6);
      scale(in, 0.1);
      const auto params = bare({{S::kReverb, reverb}, {S::kAmount, amount}, {S::kLength, 8}});
      quietRise = std::max(quietRise, loudest(play(in, params), 0, 0.2) / loudest(in, 0, 0.2));
    }
  }
  t.expect(toDb(quietRise) < 3, "a quiet sound is not made much louder either",
           fmt("%+.1f dB at most", toDb(quietRise)));
}

inline void checkStopping(Bench& t) {
  Audio in = fullMix(10);
  for (auto& channel : in) {
    for (size_t i = at(3.1); i < channel.size(); ++i)
      channel[i] = 0;
  }
  const Script stops = [](double s, Moment& m) { m.transport.playing = s < 3.1; };
  const auto loop = bare({{S::kMode, 1}, {S::kAmount, -8}, {S::kCycle, 3}});
  const Audio out = perform(in, loop, stops);
  t.expect(toDb(peakBetween(out, 3.12, 10)) < -90,
           "stopping the song stops the slowed sound with it",
           fmt("%.0f dB after 20 ms", toDb(peakBetween(out, 3.12, 10))));

  const auto space = bare({{S::kReverb, 100}, {S::kLength, 8}});
  const double halted = peakBetween(perform(in, space, stops), 6, 10);
  const double running = peakBetween(play(in, space), 6, 10);
  t.expect(toDb(halted) < -60 && toDb(running) > -40,
           "a long reverb is cleared once the song stops for good",
           fmt("%.0f dB three seconds later, %.0f dB if the song plays on", toDb(halted),
               toDb(running)));
}

inline void checkSilenceIsCheap(Bench& t) {
  auto plugin = std::make_unique<S>();
  plugin->reset(kRate, 64);
  auto secondsFor = [&](const Audio& in) {
    const auto start = std::chrono::steady_clock::now();
    perform(*plugin, in, defaults<S>(), [](double, Moment&) {});
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  };
  // The quickest of several tries, so that a busy computer does not spoil the comparison.
  auto quickest = [&](const Audio& in) {
    double best = 1e9;
    for (int i = 0; i < 6; ++i)
      best = std::min(best, secondsFor(in));
    return best;
  };
  const double sound = quickest(noise(2, kRate));
  secondsFor(silence(2, 60, kRate));
  const double quiet = quickest(silence(2, 2, kRate));
  t.expect(quiet < 1.5 * sound, "silence costs no more than sound",
           fmt("%.2f times", quiet / sound));

  Audio tiny = silence(2, 2, kRate);
  for (auto& channel : tiny)
    std::fill(channel.begin(), channel.end(), 1e-310);
  const double traces = quickest(tiny);
  t.expect(traces < 1.5 * sound, "nor do numbers too small to hear",
           fmt("%.2f times", traces / sound));
}

}  // namespace slowedtest

static void pluginTests(Bench& t) {
  using namespace slowedtest;
  checkPitch(t);
  checkPresets(t);
  checkTempo(t);
  checkSlowLoop(t);
  checkCycles(t);
  checkMissingTempo(t);
  checkRoughness(t);
  checkAttacks(t);
  checkStereo(t);
  checkMix(t);
  checkReverb(t);
  checkDarkness(t);
  checkWobble(t);
  checkClicks(t);
  checkNothingBuildsUp(t);
  checkHarshness(t);
  checkCeiling(t);
  checkStopping(t);
  checkSilenceIsCheap(t);
}

static void pluginDemos(Bench&) {}
