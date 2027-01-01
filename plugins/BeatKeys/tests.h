#pragma once
#include <initializer_list>

using P = beatkeys::BeatKeysDSP;
using Event = gs::NoteEvent;
using namespace beatkeys;

// ---- Playing the plugin ----

// One thing a player does. A key with velocity 0 is let go.
struct Act {
  double seconds;
  int key;
  double value = 0.8;
  Event::Type type = Event::On;
};
using Acts = std::vector<Act>;

static Act letGo(double seconds, int key) {
  return {seconds, key, 0};
}
static Act pedal(double seconds, bool down) {
  return {seconds, 64, down ? 1.0 : 0.0, Event::Control};
}

constexpr double kRate = 44100;

// Plays exact events at any buffer size, with a song that can be stopped, frozen, moved or looped.
struct Player {
  P plugin;
  std::vector<double> knobs = defaults<P>();
  bool playing = false, frozen = false;
  double beat = 0, bpm = 120;
  double loopEnd = 0, loopStart = 0;  // loops when loopEnd is above loopStart
  int buffer = 256;

  explicit Player(int style = kHyperpop) {
    knobs[P::kKit] = knobs[P::kBeatStyle] = style;
    plugin.reset(kRate, 4096);
  }

  Audio play(double seconds, const Acts& acts = {}) {
    Audio out = silence(2, seconds, kRate);
    const int length = int(out[0].size());
    std::vector<Event> events;
    events.reserve(4096);
    for (int start = 0; start < length; start += buffer) {
      const int frames = std::min(buffer, length - start);
      collect(acts, start, frames, events);
      double* channels[2] = {out[0].data() + start, out[1].data() + start};
      const gs::Transport transport = {bpm, beat, playing};
      gNoAlloc = true;
      plugin.process({nullptr, channels, 2, frames, knobs.data(), transport, events.data(),
                      int(events.size())});
      gNoAlloc = false;
      if (playing && !frozen)
        move(frames);
    }
    return out;
  }

private:
  static void collect(const Acts& acts, int start, int frames, std::vector<Event>& events) {
    events.clear();
    for (const Act& act : acts) {
      const int offset = int(std::floor(act.seconds * kRate + 0.5)) - start;
      if (offset < 0 || offset >= frames)
        continue;
      const bool off = act.type == Event::On && act.value <= 0;
      events.push_back({offset, off ? Event::Off : act.type, act.key, act.value});
    }
    const auto earlier = [](const Event& a, const Event& b) { return a.offset < b.offset; };
    std::stable_sort(events.begin(), events.end(), earlier);
  }
  void move(int frames) {
    beat += frames * bpm / 60 / kRate;
    if (loopEnd > loopStart && beat >= loopEnd)
      beat -= loopEnd - loopStart;
  }
};

static std::unique_ptr<Player> player(int style = kHyperpop) {
  return std::make_unique<Player>(style);
}

static Acts everyKeyUp() {
  Acts acts;
  for (int key = 0; key < 128; ++key)
    acts.push_back(letGo(0, key));
  acts.push_back(pedal(0, false));
  return acts;
}

// A setup in which each kick has a clear start and nothing else is heard.
static void isolateKicks(Player& p) {
  p.knobs[P::kKit] = kDrumAndBass;
  p.knobs[P::kEnergy] = 0;
  p.knobs[P::kPunch] = 100;
  p.knobs[P::kCrunch] = 0;
  p.knobs[P::kKickLevel] = 0;
  p.knobs[P::kOutput] = -12;
}

// ---- Listening ----

static double loudest(const Audio& a) {  // over a fifth of a second
  double most = 0;
  for (size_t i = 0; i + 8820 <= a[0].size(); i += 2205)
    most = std::max(most, rms(a, i, i + 8820));
  return most;
}
static double tailOf(const Audio& a) {
  return rms(a, a[0].size() - 4410);
}

static double levelAt(const Audio& a, double from, double seconds) {
  return rms(a, size_t(from * kRate), size_t((from + seconds) * kRate));
}
static double peakBetween(const Audio& a, double from, double to) {
  double most = 0;
  const size_t end = std::min(a[0].size(), size_t(to * kRate));
  for (const auto& channel : a) {
    for (size_t i = size_t(from * kRate); i < end; ++i)
      most = std::max(most, std::abs(channel[i]));
  }
  return most;
}

static Audio filtered(Audio a, double hz, bool keepHigh) {
  for (auto& channel : a) {
    gs::SVF filters[3];
    for (auto& filter : filters)
      filter.set(hz, 0.7, kRate);
    for (double& v : channel) {
      for (auto& filter : filters) {
        const auto split = filter.tick(v);
        v = keepHigh ? split.high : split.low;
      }
    }
  }
  return a;
}
static Audio above(const Audio& a, double hz) {
  return filtered(a, hz, true);
}
static Audio below(const Audio& a, double hz) {
  return filtered(a, hz, false);
}

static double difference(Audio a, const Audio& b) {
  mix(a, b, -1);
  return peak(a);
}
static Audio joined(Audio a, const Audio& b) {
  for (size_t c = 0; c < a.size(); ++c)
    a[c].insert(a[c].end(), b[c].begin(), b[c].end());
  return a;
}

struct Ear {
  double hz = 3000;  // listens above this
  double quietest = 0.0008;
  double rest = 0.025;  // seconds before it can hear another hit
};

// When each hit starts, in seconds: found by listening for sudden treble, not by asking the plugin.
static std::vector<double> hitsIn(const Audio& a, Ear ear = {}) {
  constexpr int kWindow = 11, kLookBack = 24;  // a quarter of a millisecond, and six
  const Audio high = above(a, ear.hz);
  std::vector<double> levels;
  for (size_t i = 0; i + kWindow <= high[0].size(); i += kWindow) {
    double most = 0;
    for (const auto& channel : high) {
      for (int k = 0; k < kWindow; ++k)
        most = std::max(most, std::abs(channel[i + k]));
    }
    levels.push_back(most);
  }
  std::vector<double> found;
  for (size_t i = 0; i < levels.size(); ++i) {
    double before = 0;
    for (size_t k = 1; k <= kLookBack && k <= i; ++k)
      before = std::max(before, levels[i - k]);
    const double time = i * kWindow / kRate;
    const bool rested = found.empty() || time - found.back() > ear.rest;
    if (levels[i] > ear.quietest && levels[i] > 4 * before && rested)
      found.push_back(time);
  }
  return found;
}

// Is there a new hit at this moment? Above 1 if the sound gets louder just after it.
static double riseAt(const Audio& a, double seconds) {
  const size_t at = size_t(seconds * kRate);
  return rms(a, at, at + 400) / std::max(1e-9, rms(a, at - 600, at - 100));
}

// The furthest any hit is from its place, in milliseconds. Huge if one is missing or extra.
static double millisecondsOff(const std::vector<double>& heard, const std::vector<double>& wanted) {
  if (heard.size() != wanted.size())
    return 1e6;
  double most = 0;
  for (size_t i = 0; i < heard.size(); ++i)
    most = std::max(most, std::abs(heard[i] - wanted[i]));
  return most * 1000;
}

// The times of some steps, repeated for four bars at 120 BPM.
static std::vector<double> fourBarsOf(std::initializer_list<int> steps) {
  std::vector<double> times;
  for (int bar = 0; bar < 4; ++bar) {
    for (int step : steps)
      times.push_back((bar * 16 + step) / 8.0);
  }
  return times;
}
static std::vector<double> everyBeat(double from, double bpm, double until) {
  std::vector<double> times;
  for (double t = from; t < until - 1e-9; t += 60 / bpm)
    times.push_back(t);
  return times;
}

// Remembers the worst result of many, and where it happened.
struct Worst {
  double value = 0;
  std::string where;
  void add(double v, const std::string& name) {
    if (v <= value)
      return;
    value = v;
    where = name;
  }
};

// ---- The beats ----

static void checkBeatTables(Bench& t) {
  bool wellFormed = true, startsWithKick = true, onlyAdds = true;
  int fewest = 1000, most = 0;
  for (const Beat& beat : kBeatTable) {
    int counts[3] = {};
    bool kickFirst = false;
    for (const Row& row : beat.rows) {
      if (!row.steps)
        break;
      wellFormed &= std::strlen(row.steps) == size_t(kSteps);
      kickFirst |= row.drum == kKick && row.steps[0] == 'A';
      for (const char* letter = row.steps; *letter; ++letter) {
        wellFormed &= std::strchr(".AagBbhCcirRtT", *letter) != nullptr;
        int before = 0;
        for (int energy = 0; energy <= 100; ++energy) {
          const Hit hit = hitFor(*letter, energy);
          const int now = hit.level > 0 ? hit.times : 0;
          onlyAdds &= now >= before;
          before = now;
          if (energy % 50 == 0)
            counts[energy / 50] += now;
        }
      }
    }
    startsWithKick &= kickFirst;
    onlyAdds &= counts[0] < counts[1] && counts[1] < counts[2];
    fewest = std::min(fewest, counts[0]);
    most = std::max(most, counts[2]);
  }
  t.expect(wellFormed && startsWithKick, "every beat is two bars long and starts with a kick",
           fmt("%d beats", kNumBeats));
  t.expect(onlyAdds, "more Energy only ever adds hits, in every beat",
           fmt("from %d hits in the barest to %d in the busiest", fewest, most));
}

static void checkBeatKeysDiffer(Bench& t) {
  bool allDiffer = true;
  for (int style = 0; style < kNumStyles; ++style) {
    unsigned seen = 0;
    for (int key = P::kFirstBeatKey; key <= P::kLastBeatKey; ++key) {
      const int beat = beatFor(key, style);
      allDiffer &= beat >= 0 && beat < kNumBeats && !(seen >> beat & 1);
      seen |= 1u << beat;
    }
  }
  t.expect(allDiffer, "C3 to B3 are twelve different beats, in every style");
}

// The plugin's main job. These steps are written out by hand, not read from the table.
static void checkTimingByHand(Bench& t) {
  double off = 0;
  int heard = 0;
  const auto listen = [&](int move, const std::vector<double>& wanted, bool inSong) {
    auto p = player(kHouse);
    isolateKicks(*p);
    p->knobs[P::kKit] = kHouse;
    p->knobs[P::kHatsLevel] = 0;
    p->playing = inSong;
    Ear ear;
    ear.quietest = move == P::kKickOnly ? 0.003 : 0.012;
    ear.rest = 0.05;
    const auto got = hitsIn(p->play(8, {{0, 60}, {0, move}}), ear);
    off = std::max(off, millisecondsOff(got, wanted));
    heard += int(got.size());
  };
  for (bool inSong : {false, true}) {
    listen(P::kKickOnly, fourBarsOf({0, 4, 8, 12}), inSong);
    listen(P::kNoKick, fourBarsOf({2, 4, 6, 10, 12, 14}), inSong);
  }
  t.expect(off < 1,
           "one key held for four bars at 120 BPM: every kick, clap and hat is on its step",
           fmt("%d hits heard, %.2f ms off at worst", heard, off));
}

static void checkTimingOfEveryBeat(Bench& t) {
  double off = 0;
  int heard = 0;
  for (double swing : {0., 60.}) {
    for (int i = 0; i < 12 * kNumStyles; ++i) {
      const int style = i / 12, key = P::kFirstBeatKey + i % 12;
      auto p = player(style);
      isolateKicks(*p);
      p->knobs[P::kSwing] = swing;
      p->knobs[P::kEnergy] = 100;
      const char* kicks = kBeatTable[beatFor(key, style)].rows[0].steps;
      std::vector<double> wanted;
      for (int step = 0; step < kSteps; ++step) {
        const double late = step % 2 ? swing / 180 : 0;
        if (hitFor(kicks[step], 100).level > 0)
          wanted.push_back((step + late) / 8);
      }
      Ear ear;
      ear.quietest = 0.003;
      const auto got = hitsIn(p->play(4, {{0, key, 1}, {0, P::kKickOnly}}), ear);
      off = std::max(off, millisecondsOff(got, wanted));
      heard += int(got.size());
    }
  }
  t.expect(off < 1,
           "and so are the kicks of all twelve beats in all five styles, straight and swung",
           fmt("%d kicks heard, %.2f ms off at worst", heard, off));
}

// From four-on-the-floor to a two-step, pressed at beat 2.4, in the middle of bar one.
static void checkSwitching(Bench& t) {
  const auto play = [](bool change) {
    auto p = player(kHouse);
    isolateKicks(*p);
    Acts acts = {{0, P::kKickOnly}, {0, 60}, {6.4, 60}};
    if (change)
      acts.push_back({1.2, 69});
    if (change)
      acts.push_back(letGo(1.3, 60));
    return p->play(8, acts);
  };
  const Audio same = play(false), changed = play(true);
  size_t firstChange = 0;
  while (firstChange < same[0].size() && same[0][firstChange] == changed[0][firstChange]) {
    ++firstChange;
  }
  std::vector<double> wanted;
  for (int step : {0, 4, 8, 16, 26, 32, 42, 48, 52, 56, 60})
    wanted.push_back(step / 8.0);
  const double off = millisecondsOff(hitsIn(changed), wanted);
  t.expect(off < 1 && firstChange >= size_t(1.5 * kRate) - 1,
           "a new beat waits for the next beat of the bar, then plays from there",
           fmt("first change at beat %.3f, hits %.2f ms off", firstChange / 22050.0, off));
}

// ---- Following the song ----

static std::vector<double> kicksHeard(Player& p, double pressedAt, double seconds) {
  isolateKicks(p);
  return hitsIn(p.play(seconds, {{pressedAt, 60}, {pressedAt, P::kKickOnly}}));
}

static void checkWithoutSongPosition(Bench& t) {
  Worst off;
  const auto check = [&](Player& p, double bpm, const char* name) {
    off.add(millisecondsOff(kicksHeard(p, 0.3, 4), everyBeat(0.3, bpm, 4)), name);
  };
  auto stopped = player(kHouse);
  stopped->bpm = 90;
  check(*stopped, 90, "song stopped");

  auto manual = player(kHouse);
  manual->knobs[P::kTempoSource] = 1;
  manual->knobs[P::kManualTempo] = 150;
  manual->playing = true;
  manual->beat = 3.3;
  check(*manual, 150, "Manual tempo");

  auto noTempo = player(kHouse);
  noTempo->bpm = 0;
  noTempo->knobs[P::kManualTempo] = 100;
  check(*noTempo, 100, "no tempo from the host");

  auto broken = player(kHouse);
  broken->bpm = broken->beat = NAN;
  broken->playing = true;
  broken->knobs[P::kManualTempo] = 100;
  check(*broken, 100, "a broken tempo from the host");

  for (double beat : {0., 0.4, 7.}) {
    for (int buffer : {64, 1024}) {
      auto frozen = player(kHouse);
      frozen->playing = frozen->frozen = true;
      frozen->beat = beat;
      frozen->buffer = buffer;
      check(*frozen, 120, "a song position that never moves");
    }
  }
  t.expect(off.value < 1,
           "with no song position, the beat starts on the key press at the right speed",
           fmt("%.2f ms off at worst, %s", off.value, off.where.c_str()));
}

static void checkLockingToSong(Bench& t) {
  Worst off;
  auto joining = player(kHouse);
  joining->playing = true;
  joining->beat = 5.25;
  off.add(millisecondsOff(kicksHeard(*joining, 0.3, 4), everyBeat(0.375, 120, 4)),
          "joining a song");

  auto countIn = player(kHouse);
  countIn->playing = true;
  countIn->beat = -2.75;
  off.add(millisecondsOff(kicksHeard(*countIn, 0.3, 4), everyBeat(0.375, 120, 4)), "a count-in");

  auto held = player(kHouse);
  isolateKicks(*held);
  held->play(1.1, {{0, 60}, {0, P::kKickOnly}});
  held->playing = true;
  held->beat = 8.5;
  auto heard = hitsIn(held->play(3));
  if (!heard.empty() && heard[0] < 0.01)
    heard.erase(heard.begin());  // the last kick still ringing
  off.add(millisecondsOff(heard, everyBeat(0.25, 120, 3)), "the song starting under a held key");
  t.expect(off.value < 1, "with a moving song position, the beat locks to the song",
           fmt("%.2f ms off at worst, %s", off.value, off.where.c_str()));
}

static void checkBufferSizes(Bench& t) {
  const Acts acts = {{0.0101, 60},
                     {0.71, 63},
                     letGo(0.8, 60),
                     {1.3, P::kSnareRoll},
                     letGo(1.9, P::kSnareRoll),
                     letGo(2.2, 63),
                     {2.23, 67},
                     {2.6, 40},
                     letGo(2.61, 40),
                     {3.1, P::kStop},
                     letGo(3.4, P::kStop)};
  double most = 0;
  int runs = 0;
  for (int style = 0; style < kNumStyles; ++style) {
    for (int song = 0; song < 3; ++song) {  // stopped, from the top, from the middle
      const auto render = [&](int buffer) {
        auto p = player(style);
        p->playing = song > 0;
        p->beat = song == 2 ? 13.37 : 0;
        p->bpm = 157.3;
        p->buffer = buffer;
        p->knobs[P::kSwing] = 25;
        p->knobs[P::kEnergy] = 90;
        return p->play(4, acts);
      };
      const Audio reference = render(512);
      for (int buffer : {1, 77, 4096}) {
        if (buffer == 1 && song > 0)
          continue;  // slow, and once is enough
        most = std::max(most, difference(reference, render(buffer)));
        ++runs;
      }
    }
  }
  t.expect(most < 1e-6, "the same sound at any buffer size, with keys pressed anywhere",
           fmt("%d runs, largest difference %.0f dB", runs, toDb(most)));
}

// ---- Never leaving a beat running ----

static bool silentSoon(Player& p) {
  const Audio after = p.play(1);
  return rms(after, 2205) < 1e-6 && !p.plugin.running();
}

static void checkLostNoteOffs(Bench& t) {
  Worst stuck;
  for (double bpm :
       {5., 10., 19., 120., 500., 900., 3000., 0.}) {  // the last two are not real tempos
    auto stopped = player(kHouse);
    stopped->bpm = bpm;
    stopped->playing = true;
    stopped->beat = 16;
    stopped->play(1, {{0, 60}});
    stopped->playing = false;
    if (!silentSoon(*stopped))
      stuck.add(1, fmt("stopping at %.0f BPM", bpm));

    auto jumped = player(kHouse);
    jumped->bpm = bpm;
    jumped->playing = true;
    jumped->beat = 16;
    jumped->play(1, {{0, 60}});
    jumped->beat = 2.3;
    if (!silentSoon(*jumped))
      stuck.add(1, fmt("jumping back at %.0f BPM", bpm));
  }
  t.expect(stuck.value == 0, "a lost note-off never leaves a beat playing, at any tempo",
           stuck.where);
}

static void checkLostPedalUp(Bench& t) {
  auto p = player(kHouse);
  p->play(0.5, {{0, 60}});
  p->playing = true;
  p->play(0.5, {pedal(0.1, true), letGo(0.3, 60)});
  const bool heldByPedal = p->plugin.running();
  p->playing = false;
  t.expect(heldByPedal && silentSoon(*p), "nor does a lost pedal-up, even for a key pressed live");
}

static void checkLiveKeys(Bench& t) {
  auto p = player(kHouse);
  p->play(1, {{0, 60}});
  p->playing = true;
  p->play(1);
  p->playing = false;
  const bool carriesOn = rms(p->play(1)) > 0.02;
  p->play(0.2, {letGo(0, 60)});
  t.expect(carriesOn && p->plugin.busyVoices() == 0,
           "a key held since before the song started plays on when it stops, until you let go");
}

// The song loops from beat 8 to beat 4, partway through a buffer. The host sends the restarted
// note in that same buffer, before the plugin can know that the song has moved.
static void checkLoopInsideBuffer(Bench& t) {
  bool beatLives = true, drumLives = true, lostNoteEnds = true;
  constexpr double kWrap = 1.0;  // seconds from the start, which is beat 6
  for (int buffer : {441 + 7, 512, 1024, 4096}) {
    const auto looping = [&](int style) {
      auto p = player(style);
      p->playing = true;
      p->beat = 6;
      p->loopStart = 4;
      p->loopEnd = 8;
      p->buffer = buffer;
      return p;
    };
    auto beat = looping(kHouse);
    const Audio restarted = beat->play(2.5, {{0, 60}, letGo(kWrap, 60), {kWrap, 60}});
    beatLives &= beat->plugin.running() && levelAt(restarted, 2.1, 0.3) > 0.02;

    auto drum = looping(kTrap);
    const Audio ringing = drum->play(1.5, {{kWrap, 36}});
    auto alone = player(kTrap);
    const Audio free = alone->play(1.5, {{kWrap, 36}});
    drumLives &= levelAt(ringing, 1.2, 0.2) > 0.9 * levelAt(free, 1.2, 0.2);

    // One key restarts at the loop. The other was held into it, and its note-off never comes.
    auto lost = looping(kHouse);
    lost->play(1.4, {{0, 62}, {kWrap, 60}, letGo(1.3, 60)});
    lostNoteEnds &= silentSoon(*lost);
  }
  t.expect(
      beatLives && drumLives,
      "when the song loops partway through a buffer, a note that restarts there keeps playing");
  t.expect(lostNoteEnds, "and one that was held into the loop still ends");
}

static void checkPedalAndAllOff(Bench& t) {
  auto p = player(kHouse);
  p->play(1, {pedal(0, true), {0.1, 60}, letGo(0.3, 60)});
  const bool held = p->plugin.running();
  p->play(0.2, {pedal(0, false)});
  const bool letUp = !p->plugin.running();
  p->play(0.5, {{0, 60}, {0, 36}});
  p->play(0.2, {{0, 120, 0, Event::Control}});
  t.expect(held && letUp && p->plugin.busyVoices() == 0,
           "the pedal holds a beat, and All sound off ends everything");
}

// ---- The keys above the beats ----

static Audio houseWith(int move, double seconds = 4) {
  auto p = player(kHouse);
  Acts acts = {{0, 60}};
  if (move)
    acts.push_back({0, move});
  return p->play(seconds, acts);
}

struct Balance {
  double lows, mids, highs;
};
static Balance balanceOf(const Audio& a) {
  return {rms(below(a, 90)), rms(above(below(a, 2500), 700)), rms(above(a, 5000))};
}

static void checkDroppingParts(Bench& t) {
  const Balance all = balanceOf(houseWith(0));
  const auto change = [&](int move) {  // in dB
    const Balance b = balanceOf(houseWith(move));
    return Balance{toDb(b.lows / all.lows), toDb(b.mids / all.mids), toDb(b.highs / all.highs)};
  };
  const Balance kickOnly = change(P::kKickOnly), noKick = change(P::kNoKick);
  const Balance noSnare = change(P::kNoSnare), hatsOnly = change(P::kHatsOnly);
  t.expect(kickOnly.lows > -2 && kickOnly.highs < -15, "Kick only leaves just the kick",
           fmt("lows %+.0f dB, highs %+.0f", kickOnly.lows, kickOnly.highs));
  t.expect(noKick.lows < -20 && noKick.highs > -3, "No kick takes just the kick away",
           fmt("lows %+.0f dB, highs %+.0f", noKick.lows, noKick.highs));
  t.expect(noSnare.lows > -2 && noSnare.mids < -3, "No snare takes the snare and clap away",
           fmt("lows %+.0f dB, mids %+.0f", noSnare.lows, noSnare.mids));
  t.expect(
      hatsOnly.lows < -30 && hatsOnly.mids < -15 && hatsOnly.highs > -7,
      "Hats only leaves just the hats",
      fmt("lows %+.0f dB, mids %+.0f, highs %+.0f", hatsOnly.lows, hatsOnly.mids, hatsOnly.highs));
}

static void checkStopKey(Bench& t) {
  auto p = player(kHouse);
  p->play(2, {{0, 60}});
  const double held = rms(p->play(1, {{0, P::kStop}}), 4410);
  const double after = rms(p->play(2, {letGo(0, P::kStop)}));
  t.expect(held < 1e-6 && after > 0.7 * rms(houseWith(0)),
           "Stop silences the beat while held, and the beat carries on when it is let go");
}

static void checkMoveKeyAlone(Bench& t) {
  auto p = player(kHouse);
  isolateKicks(*p);
  const double off =
      millisecondsOff(hitsIn(p->play(8, {{0, P::kKickOnly}})), fourBarsOf({0, 4, 8, 12}));
  t.expect(off < 1, "a key from C4 to B4 on its own plays the last beat, for one-finger playing");
}

static void checkHatRoll(Bench& t) {
  double weakest = 1e9, without = 0;
  for (int move : {0, int(P::kHatRoll)}) {
    auto p = player(kHouse);
    p->knobs[P::kEnergy] = 0;
    p->knobs[P::kHatsLevel] = 0;
    p->knobs[P::kKickLevel] = -24;
    const Audio high = above(p->play(2, {{0, 64}, {0, move ? move : 64}}), 7000);
    // The second half of each step, away from the claps on steps 4 and 12.
    for (int step : {1, 2, 3, 8, 9, 10, 11}) {
      const double rise = riseAt(high, (step + 0.5) / 8);
      if (move)
        weakest = std::min(weakest, rise);
      if (!move)
        without = std::max(without, rise);
    }
  }
  t.expect(weakest > 1.5 && without < 1.1, "the hat roll plays two hats on every step",
           fmt("each extra hat is %.1f times louder than the moment before", weakest));
}

static void checkClapAlong(Bench& t) {
  const auto claps = [](int move) {
    auto p = player(kHouse);
    p->knobs[P::kEnergy] = 0;
    p->knobs[P::kKickLevel] = p->knobs[P::kHatsLevel] = -24;
    return above(below(p->play(2, {{0, 60}, {0, move}}), 2500), 700);
  };
  const Audio plain = claps(60), along = claps(P::kClapAlong);
  double least = 1e9, onTwoAndFour = 0;
  for (double beat : {0., 1., 2., 3.}) {
    const double before = levelAt(plain, beat / 2 + 0.02, 0.06);
    const double after = levelAt(along, beat / 2 + 0.02, 0.06);
    const bool alreadyClaps = beat == 1 || beat == 3;
    if (alreadyClaps)
      onTwoAndFour = std::max(onTwoAndFour, after / before);
    if (!alreadyClaps)
      least = std::min(least, after / before);
  }
  t.expect(least > 3 && onTwoAndFour < 2, "Clap along claps on every beat, not just two and four",
           fmt("%+.0f dB on beats one and three", toDb(least)));
}

// The two-step has its kicks and snares on steps 0, 4, 10, 12, 16, 20, 26 and 28.
static void checkHalfAndDoubleTime(Bench& t) {
  const auto offBy = [](int move, double stretch, std::initializer_list<int> steps) {
    auto p = player(kHouse);
    p->knobs[P::kEnergy] = 0;
    p->knobs[P::kPunch] = 100;
    p->knobs[P::kHatsLevel] = -24;
    p->knobs[P::kKickLevel] = 0;
    Ear ear;
    ear.hz = 700;
    ear.quietest = 0.02;
    ear.rest = 0.05;
    std::vector<double> wanted;
    for (int step : steps)
      wanted.push_back(step * stretch / 8);
    return millisecondsOff(hitsIn(p->play(4, {{0, 69}, {0, move}}), ear), wanted);
  };
  const double half = offBy(P::kHalfTime, 2, {0, 4, 10, 12});
  t.expect(half < 1, "Half-time plays the kick and snare at half the speed",
           fmt("%.2f ms off", half));
  const double twice =
      offBy(P::kDoubleTime, 0.5, {0, 4, 10, 12, 16, 20, 26, 28, 32, 36, 42, 44, 48, 52, 58, 60});
  t.expect(twice < 1, "Double-time plays them twice as fast", fmt("%.2f ms off", twice));
}

static void checkSnareRoll(Bench& t) {
  auto p = player(kHouse);
  p->knobs[P::kHatsLevel] = -24;
  p->knobs[P::kPunch] = 100;
  const Audio high = above(p->play(4, {{0, P::kSnareRoll}}), 1500);
  double onSteps = 1e9, betweenInBarOne = 0, betweenInBarTwo = 1e9;
  for (int step = 1; step < 32; ++step)
    onSteps = std::min(onSteps, riseAt(high, step / 8.0));
  for (int step = 0; step < 32; ++step) {
    const double rise = riseAt(high, (step + 0.5) / 8);
    if (step < 16)
      betweenInBarOne = std::max(betweenInBarOne, rise);
    if (step >= 16)
      betweenInBarTwo = std::min(betweenInBarTwo, rise);
  }
  t.expect(onSteps > 1.4 && betweenInBarOne < 1.1 && betweenInBarTwo > 1.4,
           "the snare roll plays sixteenths for a bar, then doubles",
           fmt("between steps, %.1f times louder in bar one and %.1f in bar two", betweenInBarOne,
               betweenInBarTwo));
}

static void checkFills(Bench& t) {
  auto plain = player(kHouse), filled = player(kHouse);
  const Audio a = plain->play(6, {{0, 60}});
  const Audio b = filled->play(6, {{0, 60}, {3, P::kFill}, letGo(3.95, P::kFill)});
  const size_t start = size_t(3 * kRate);
  bool untouchedBefore = true;
  for (size_t i = 0; i < start; ++i)
    untouchedBefore &= a[0][i] == b[0][i];
  const bool fillsAtOnce = levelAt(b, 3, 0.4) != levelAt(a, 3, 0.4);
  const double crash = levelAt(above(b, 3000), 4.4, 0.09) / levelAt(above(a, 3000), 4.4, 0.09);
  t.expect(untouchedBefore && fillsAtOnce && crash > 2,
           "a fill starts at once, and the next beat lands with a crash",
           fmt("%+.0f dB of ringing afterwards", toDb(crash)));
}

// ---- The drums ----

static void checkSingleDrums(Bench& t) {
  static const char* const kNames[kNumDrums] = {"kick",   "rim",      "snare",      "clap",
                                                "snap",   "low tom",  "closed hat", "mid tom",
                                                "shaker", "high tom", "open hat",   "crash"};
  double quietest = 1e9;
  std::string which;
  bool sameInEveryOctave = true, ends = true;
  for (int kit = 0; kit < kNumStyles; ++kit) {
    for (int drum = 0; drum < kNumDrums; ++drum) {
      auto low = player(kit), high = player(kit);
      const Audio a = low->play(2.5, {{0, 36 + drum}, letGo(0.02, 36 + drum)});
      const Audio b = high->play(2.5, {{0, 84 + drum}});
      sameInEveryOctave &= difference(a, b) == 0;
      ends &= tailOf(a) < 1e-3;
      if (peak(a) >= quietest)
        continue;
      quietest = peak(a);
      which = kNames[drum];
    }
  }
  t.expect(sameInEveryOctave && ends && quietest > 0.02,
           "every single-drum key sounds in every kit, and rings to its end when tapped",
           fmt("the quietest is the %s, at %.0f dB", which.c_str(), toDb(quietest)));
}

static void checkClosedHatShutsOpenHat(Bench& t) {
  double most = 0;
  for (int kit = 0; kit < kNumStyles; ++kit) {
    auto open = player(kit), closed = player(kit), both = player(kit);
    const double ringing = levelAt(open->play(0.5, {{0, 46}}), 0.13, 0.1);
    const double closedAlone = levelAt(closed->play(0.5, {{0.02, 42}}), 0.13, 0.1);
    const double shut = levelAt(both->play(0.5, {{0, 46}, {0.02, 42}}), 0.13, 0.1);
    most = std::max(most, (shut - closedAlone) / ringing);
  }
  t.expect(most < 0.1, "a closed hat shuts an open one, in every kit",
           fmt("%.0f%% of the open hat is left", 100 * most));
}

// A kick cut short by another must not click. The new kick's own attack is taken away first, so
// that only the cut is left.
static void checkRetriggerFade(Bench& t) {
  double click = 0;
  for (int i = 0; i < 16; ++i) {
    const double again = 0.1 + i * 0.0043;
    const auto play = [&](double firstVelocity) {
      auto p = player(kTrap);
      p->knobs[P::kPunch] = p->knobs[P::kCrunch] = 0;
      p->knobs[P::kOutput] = p->knobs[P::kKickLevel] = -20;  // low, to stay clear of every limit
      return p->play(0.4, {{0, 36, firstVelocity}, {again, 36, 0.01}});
    };
    const Audio high = above(play(1), 2000);
    click = std::max(click, peakBetween(high, again, again + 0.02) / peakBetween(high, 0, 0.05));
  }
  t.expect(click < 0.1, "a drum hit again hands over without a click",
           fmt("treble at the cut is %.0f dB under the drum's own", -toDb(click)));
}

// ---- The knobs ----

static void checkKnobsGlide(Bench& t) {
  struct Turn {
    int knob;
    double from, to;
    int key;
  };
  const Turn turns[] = {{P::kKickLevel, 0, -24, 36},
                        {P::kHatsLevel, 0, -24, 47},
                        {P::kOutput, -6, -24, 36},
                        {P::kCrunch, 0, 100, 36}};
  double early = 0, late = 1e9;
  for (const Turn& turn : turns) {
    const auto play = [&](bool turned) {
      auto p = player(kTrap);
      p->buffer = 64;
      p->knobs[turn.knob] = turn.from;
      const Audio before = p->play(0.1016, {{0, turn.key}});
      if (turned)
        p->knobs[turn.knob] = turn.to;
      return p->play(0.2);
    };
    Audio change = play(true);
    const Audio still = play(false);
    mix(change, still, -1);
    const double whole = peakBetween(change, 0, 0.2);
    early = std::max(early, peakBetween(change, 0, 0.0005) / whole);
    late = std::min(late, whole / peak(still));
  }
  t.expect(early < 0.1 && late > 0.1, "Kick level, Hats level, Output and Crunch glide, never jump",
           fmt("%.0f%% of the change in the first half millisecond", 100 * early));
}

static void checkCrunch(Bench& t) {
  double most = 0, least = 9;
  for (int kit = 0; kit < kNumStyles; ++kit) {
    double clean = 0;
    for (double crunch : {0., 10., 25., 50., 75., 100.}) {
      auto p = player(kit);
      p->bpm = 140;
      p->knobs[P::kCrunch] = crunch;
      const double level = rms(p->play(6.8, {{0, 60}}));
      if (crunch == 0)
        clean = level;
      most = std::max(most, level / clean);
      least = std::min(least, level / clean);
    }
  }
  t.expect(toDb(most) < 2 && toDb(least) > -2, "Crunch changes the tone, not the volume",
           fmt("%+.1f to %+.1f dB from 0 to 100%%", toDb(least), toDb(most)));

  const auto overtones = [](double crunch) {
    auto p = player(kTrap);
    p->knobs[P::kCrunch] = crunch;
    const Audio kick = p->play(1, {{0, 36}});
    return rms(above(kick, 300), 4410) / rms(kick, 4410);
  };
  const double added = overtones(100) / overtones(0);
  t.expect(added > 4, "and it really does add grit",
           fmt("%+.0f dB of overtones on the kick", toDb(added)));
}

static void checkPunch(Bench& t) {
  const auto sharpness = [](double punch) {
    auto p = player(kHouse);
    p->knobs[P::kPunch] = punch;
    p->knobs[P::kCrunch] = 0;
    p->knobs[P::kOutput] = -20;
    const Audio snare = p->play(1, {{0, 38}});
    return peak(snare) / rms(snare);
  };
  const double sharper = sharpness(100) / sharpness(0);
  t.expect(sharper > 1.2, "Punch sharpens the hits",
           fmt("%+.1f dB of peak over average", toDb(sharper)));
}

static void checkPitch(Bench& t) {
  const auto kickHz = [](double semitones) {
    auto p = player(kTrap);
    p->knobs[P::kPitch] = semitones;
    p->knobs[P::kCrunch] = 0;
    const Audio kick = p->play(1.2, {{0, 36}});
    double loudestLevel = 0, best = 0;
    for (double hz = 15; hz < 150; hz *= 1.01) {
      const double level = toneLevel(kick[0], hz, kRate, 13230, 44100);
      if (level <= loudestLevel)
        continue;
      loudestLevel = level;
      best = hz;
    }
    return best;
  };
  const double low = kickHz(-12), middle = kickHz(0), high = kickHz(12);
  t.expect(std::abs(middle / low - 2) < 0.1 && std::abs(high / middle - 2) < 0.1,
           "Pitch tunes the drums by an octave each way",
           fmt("kick at %.0f, %.0f and %.0f Hz", low, middle, high));
}

static void checkPresetLoudness(Bench& t) {
  double quietest = 1e9, most = 0;
  const auto listen = [](const std::vector<double>& knobs) {
    auto p = player();
    p->knobs = knobs;
    p->bpm = 140;
    return p->play(6.8, {{0, 60}});
  };
  for (int i = 0; i < int(std::size(P::kPresets)); ++i) {
    const double level = loudest(listen(preset<P>(i)));
    quietest = std::min(quietest, level);
    most = std::max(most, level);
  }
  const Audio untouched = listen(defaults<P>());
  printf("       untouched knobs: %.1f dBFS over the loudest fifth of a second, peak %.1f\n",
         toDb(loudest(untouched)), toDb(peak(untouched)));
  t.expect(toDb(most / quietest) < 4 && toDb(most) < -14,
           "presets are close to each other in loudness",
           fmt("loudest moments from %.1f to %.1f dBFS", toDb(quietest), toDb(most)));
}

// ---- Ear safety ----

static Acts mashOneBeat() {
  Acts acts;
  for (int i = 0; i < 200; ++i) {
    acts.push_back({i * 0.01, 60, 1});
    acts.push_back(letGo(i * 0.01 + 0.005, 60));
  }
  return acts;
}
static Acts mashOneDrum() {
  Acts acts;
  for (int i = 0; i < 400; ++i)
    acts.push_back({i * 0.005, i < 200 ? 36 : 38, 1});
  return acts;
}
static Acts mashEveryKey() {
  Acts acts;
  for (int i = 0; i < 1000; ++i) {
    const int key = i * 53 % 128;
    acts.push_back({i * 0.002, key, 1});
    if (i % 3)
      acts.push_back(letGo(i * 0.002 + 0.1, key));
  }
  return acts;
}
static Acts holdEveryKey() {
  Acts acts;
  for (int key = 0; key < 128; ++key)
    acts.push_back({0, key, 1});
  return acts;
}
static Acts rollOverEveryDrum() {
  Acts acts = {{0, P::kSnareRoll, 1}};
  for (int i = 0; i < 40; ++i) {
    for (int drum = 0; drum < kNumDrums; ++drum)
      acts.push_back({i * 0.05, 36 + drum, 1});
  }
  return acts;
}

// The worst playing we can think of, in every kit, with every level at its highest.
struct Onslaught {
  Worst loud, shrill;
  double peakLevel = 0, leftover = 0;
  int stuck = 0;
  bool intact = true;

  void playAll(double output) {
    // clang-format off
    const std::pair<const char*, Acts> ways[] = {
        {"every key at once", holdEveryKey()},
        {"mashing one beat key", mashOneBeat()},
        {"mashing one drum", mashOneDrum()},
        {"mashing every key", mashEveryKey()},
        {"a snare roll over drum keys", rollOverEveryDrum()}};
    for (int kit = 0; kit < kNumStyles; ++kit) {
      for (double crunch : {0., 100.}) {
        for (double semitones : {0., 12.}) {
          for (const auto& way : ways) play(kit, crunch, semitones, output, way.first, way.second);
        }
      }
    }
  }

  void play(int kit, double crunch, double semitones, double output, const char* name,
            const Acts& acts) {
    auto p = player(kit);
    p->bpm = 200;
    p->knobs[P::kCrunch] = crunch;
    p->knobs[P::kPitch] = semitones;
    p->knobs[P::kOutput] = output;
    p->knobs[P::kKickLevel] = p->knobs[P::kHatsLevel] = 0;
    p->knobs[P::kEnergy] = p->knobs[P::kPunch] = 100;
    const Audio a = p->play(2.2, acts);
    intact &= finite(a);
    loud.add(loudest(a), name);
    shrill.add(loudest(above(a, 6000)), name);
    peakLevel = std::max(peakLevel, peak(a));
    leftover = std::max(leftover, tailOf(p->play(5, everyKeyUp())));
    stuck += p->plugin.busyVoices() + p->plugin.running();
  }
};
// clang-format on

static void checkOnslaught(Bench& t) {
  Onslaught usual, full;
  usual.playAll(-9);
  full.playAll(0);
  t.expect(usual.intact && toDb(usual.loud.value) < -12 && toDb(usual.peakLevel) < -6,
           "mashing, every key at once and Crunch at 100% never get dangerously loud",
           fmt("at worst %.1f dBFS over a fifth of a second (%s), peak %.1f",
               toDb(usual.loud.value), usual.loud.where.c_str(), toDb(usual.peakLevel)));
  t.expect(full.intact && full.peakLevel <= 0.95 + 1e-9,
           "even with every level at its highest, nothing reaches full scale",
           fmt("peak %.1f dBFS, %.1f over a fifth of a second", toDb(full.peakLevel),
               toDb(full.loud.value)));
  t.expect(toDb(usual.shrill.value) < -15,
           "the hats never turn into a hiss that hurts, even at full level and tuned up",
           fmt("above 6 kHz, %.1f dBFS at most", toDb(usual.shrill.value)));
  t.expect(usual.leftover + full.leftover < 1e-6 && usual.stuck + full.stuck == 0,
           "and it all stops when the keys are let go");
}

static void checkNoPileUp(Bench& t) {
  int most = 0;
  for (int key : {36, 38, 42}) {
    auto p = player(kHouse);
    for (int i = 0; i < 100; ++i) {
      Acts acts;
      for (int k = 0; k < 10; ++k)
        acts.push_back({k * 0.001, key, 1});
      p->play(0.01, acts);
      most = std::max(most, p->plugin.busyVoices());
    }
  }
  t.expect(most <= 2, "a drum hit a thousand times a second never piles up",
           fmt("%d sounds at most", most));
}

static void checkStoppingIsPromptAndClean(Bench& t) {
  double late = 0, click = 0;
  int stuck = 0;
  enum { kLetGo, kStopSong, kStopKey, kWays };
  for (int kit = 0; kit < kNumStyles; ++kit) {
    for (int i = 0; i < 12 * kWays; ++i) {
      const int way = i % kWays;
      const double when = 0.03 + i / kWays * 0.037;  // at many different points of the kick
      auto p = player(kit);
      p->knobs[P::kPunch] = 0;
      p->playing = way == kStopSong;
      const Audio before = p->play(when, {{0, 60}, {0, P::kKickOnly}});
      Acts acts;
      if (way == kLetGo)
        acts = everyKeyUp();
      if (way == kStopKey)
        acts = {{0, P::kStop}};
      if (way == kStopSong)
        p->playing = false;
      const Audio after = p->play(0.5, acts);
      late = std::max(late, rms(after, 2205));
      stuck += p->plugin.busyVoices();
      const Audio high = above(joined(before, after), 2000);
      const double from = when + (when < 0.06 ? 0.011 : 0);  // skip the end of the kick's own click
      click = std::max(click, peakBetween(high, from, 1) / peak(high));
    }
  }
  t.expect(late < 1e-6 && stuck == 0,
           "letting go, stopping the song and the Stop key all bring silence within 50 ms",
           fmt("%.0f dB", toDb(late)));
  t.expect(click < 0.12, "with no click",
           fmt("treble at the cut is %.0f dB under the drum's own", -toDb(click)));
}

// Random keys, missing note-offs, knobs, presets, tempos, stops, loops and jumps.
class Chaos {
public:
  double peakLevel = 0, leftover = 0;
  int stuck = 0;
  bool intact = true;

  void playRound(int kit) {
    auto p = player(kit);
    for (int i = 0; i < 60; ++i) {
      disturbKnobs(*p);
      disturbSong(*p);
      const Audio a = p->play(0.1, randomActs());
      peakLevel = std::max(peakLevel, peak(a));
      intact &= finite(a);
    }
    p->playing = false;
    leftover = std::max(leftover, tailOf(p->play(6, everyKeyUp())));
    stuck += p->plugin.busyVoices() + p->plugin.running();
  }

private:
  int pick(int choices) { return int(mRandom() % unsigned(choices)); }
  bool oneIn(int choices) { return pick(choices) == 0; }

  void disturbKnobs(Player& p) {
    if (oneIn(4)) {
      p.knobs = preset<P>(pick(int(std::size(P::kPresets))));
      return;
    }
    const int knob = pick(P::kNumParams);
    const gs::Param& param = P::kParams[knob];
    const double value = param.min + pick(5) / 4.0 * (param.max - param.min);
    p.knobs[knob] = param.kind == gs::Param::Knob ? value : std::round(value);
  }

  void disturbSong(Player& p) {
    if (oneIn(6))
      p.playing = !p.playing;
    if (oneIn(8))
      p.frozen = !p.frozen;
    if (oneIn(6) || !std::isfinite(p.beat) || std::abs(p.beat) > 1e6)
      p.beat = pick(64) - 8;
    if (oneIn(6)) {
      p.loopStart = pick(8);
      p.loopEnd = p.loopStart + pick(3);
    }
    if (oneIn(8)) {
      const double tempos[] = {0, 5, 20, 60, 174, 400, 999, 1e6, NAN};
      p.bpm = tempos[pick(9)];
    }
    p.buffer = 1 + pick(700);
  }

  Acts randomActs() {
    Acts acts;
    for (int i = pick(12); i > 0; --i) {
      const double when = pick(100) * 0.001;
      const double value = oneIn(3) ? 0 : pick(101) / 100.0;
      if (oneIn(12))
        acts.push_back(pedal(when, value > 0.5));
      acts.push_back({when, 30 + pick(66), value});
    }
    return acts;
  }

  std::mt19937 mRandom{11};
};

static void checkChaos(Bench& t) {
  Chaos chaos;
  for (int round = 0; round < 16; ++round)
    chaos.playRound(round % kNumStyles);
  t.expect(
      chaos.intact && chaos.peakLevel <= 0.95 + 1e-9 && chaos.leftover < 1e-9 && chaos.stuck == 0,
      "random playing, knobs, tempos and jumps never spike or leave a beat running",
      fmt("peak %.1f dB, %d left", toDb(chaos.peakLevel), chaos.stuck));
}

static void pluginTests(Bench& t) {
  checkBeatTables(t);
  checkBeatKeysDiffer(t);
  checkTimingByHand(t);
  checkTimingOfEveryBeat(t);
  checkSwitching(t);

  checkWithoutSongPosition(t);
  checkLockingToSong(t);
  checkBufferSizes(t);

  checkLostNoteOffs(t);
  checkLostPedalUp(t);
  checkLiveKeys(t);
  checkLoopInsideBuffer(t);
  checkPedalAndAllOff(t);

  checkDroppingParts(t);
  checkStopKey(t);
  checkMoveKeyAlone(t);
  checkHatRoll(t);
  checkClapAlong(t);
  checkHalfAndDoubleTime(t);
  checkSnareRoll(t);
  checkFills(t);

  checkSingleDrums(t);
  checkClosedHatShutsOpenHat(t);
  checkRetriggerFade(t);

  checkKnobsGlide(t);
  checkCrunch(t);
  checkPunch(t);
  checkPitch(t);
  checkPresetLoudness(t);

  checkOnslaught(t);
  checkNoPileUp(t);
  checkStoppingIsPromptAndClean(t);
  checkChaos(t);
}

static void pluginDemos(Bench&) {}
