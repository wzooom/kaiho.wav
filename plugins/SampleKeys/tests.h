#pragma once
#include <chrono>
#include "tests_bench.h"

// ---- Length: the plugin's main job ----
struct LengthResult {
  double worstError = 0;
  std::string where;
};

static LengthResult lengthErrors(int lengthSetting, double (*wantedRatio)(int shift)) {
  LengthResult result;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    const double original = heardSeconds(playKey(sound, 0, P::kSameLength, 4));
    for (int shift : {-24, -12, -5, 7, 12, 24}) {
      const double wanted = original * wantedRatio(shift);
      const double got = heardSeconds(playKey(sound, shift, lengthSetting, wanted * 1.3 + 0.2));
      const double error = std::abs(got / wanted - 1);
      if (error <= result.worstError)
        continue;
      result.worstError = error;
      result.where = fmt("%s at %+d: %.3f s, not %.3f", kSoundNames[sound], shift, got, wanted);
    }
  }
  return result;
}

static void checkLength(Bench& t) {
  const auto same = lengthErrors(P::kSameLength, [](int) { return 1.0; });
  t.expect(same.worstError < 0.02,
           "Same length: every key lasts equally long, two octaves each way",
           fmt("within %.1f%%, worst is ", same.worstError * 100) + same.where);
  const auto faster = [](int shift) { return std::exp2(-shift / 12.0); };
  const auto classic = lengthErrors(P::kClassic, faster);
  t.expect(classic.worstError < 0.025,
           "Classic: an octave up lasts half as long, an octave down twice",
           fmt("within %.1f%%, worst is ", classic.worstError * 100) + classic.where);
}

// ---- Pitch ----
// Cents away from the pitch of the key. The supersaws are read at a high C, where one cent is
// easier to tell from the next.
static double pitchError(int sound, int shift, int length, bool supersaw) {
  double wanted = originalHz(sound) * std::exp2(shift / 12.0);
  while (supersaw && wanted < 400)
    wanted *= 2;
  const Audio audio = playKey(sound, shift, length, 1);
  const double shrink = length == P::kClassic ? std::min(1.0, std::exp2(-shift / 12.0)) : 1;
  const size_t from = size_t(9000 * shrink);
  const PitchNear pitch = pitchNear(audio[0], wanted, from, 4 * from);
  return std::abs(supersaw ? pitch.average : pitch.strongest);
}

static void checkPitch(Bench& t) {
  for (int length : {P::kSameLength, P::kClassic}) {
    double worst = 0, worstSaw = 0;
    std::string where;
    for (int sound = 0; sound < kNumSounds; ++sound) {
      if (sound == samplekeys::kRiser)
        continue;  // noise has no pitch
      const bool supersaw = sound <= samplekeys::kSupersawNote;
      for (int shift = -24; shift <= 24; shift += 4) {
        if (originalHz(sound) * std::exp2(shift / 12.0) < 30)
          continue;  // too low to hear
        const double cents = pitchError(sound, shift, length, supersaw);
        if (supersaw)
          worstSaw = std::max(worstSaw, cents);
        if (supersaw || cents <= worst)
          continue;
        worst = cents;
        where = fmt("%s at %+d", kSoundNames[sound], shift);
      }
    }
    t.expect(worst < 5, fmt("%s plays the note you press", P::kLengths[length]),
             fmt("at most %.1f cents out, ", worst) + where);
    t.expect(worstSaw < 12, "and the supersaws, out of tune on purpose, are centred on it",
             fmt("%.1f cents out on average", worstSaw));
  }
}

static void checkOctaveAndBend(Bench& t) {
  double worst = 0;
  for (int octave = 0; octave < 5; ++octave) {
    Player player({{P::kSound, samplekeys::kSquare}, {P::kOctave, double(octave)}});
    const Audio audio = player.play(0.6, {{0, Event::On, 60}});
    const double wanted = kMiddleC * std::exp2(octave - 2);
    worst = std::max(worst, std::abs(pitchNear(audio[0], wanted, 6000, 24000).strongest));
  }
  t.expect(worst < 3, "Octave moves the keyboard by whole octaves", fmt("%.1f cents out", worst));

  worst = 0;
  for (double bend : {-1., -0.5, 0.5, 1.}) {
    Player player({{P::kSound, samplekeys::kSquare}});
    const Audio audio = player.play(0.8, {{0, Event::On, 60}, {0.05, Event::Bend, 0, bend}});
    const double wanted = kMiddleC * std::exp2(bend / 6);
    worst = std::max(worst, std::abs(pitchNear(audio[0], wanted, 9000, 30000).strongest));
  }
  t.expect(worst < 3, "the pitch wheel bends two semitones each way", fmt("%.1f cents out", worst));
}

// ---- How natural it stays ----
static void checkRoughness(Bench& t) {
  double worst = 0;
  std::string where, table;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    double added[2];
    for (int up = 0; up < 2; ++up) {
      const int shift = up ? 12 : -12;
      const double seconds = 0.75 * soundSeconds(sound);
      const double same = wobble(playKey(sound, shift, P::kSameLength, seconds), seconds);
      const double classicSeconds = up ? seconds / 2 : seconds;
      const double classic = wobble(playKey(sound, shift, P::kClassic, seconds), classicSeconds);
      added[up] = same - classic;
      if (added[up] <= worst)
        continue;
      worst = added[up];
      where = fmt("%s at %+d", kSoundNames[sound], shift);
    }
    table += fmt("%s %+.1f/%+.1f  ", kSoundNames[sound], added[0], added[1]);
  }
  t.expect(worst < 0.8, "an octave down or up, Same length wobbles hardly more than Classic",
           fmt("%.1f dB more at most, ", worst) + where);
  printf("       wobble added, in dB, an octave down/up: %s\n", table.c_str());
}

// Reading out of step with the waveform would smear the space between the overtones.
static void checkCleanJoins(Bench& t) {
  double worst = -200;
  for (int shift : {-19, -12, -7, -3, 3, 7, 12, 19, 24, 30}) {
    const double hz = kMiddleC * std::exp2(shift / 12.0);
    const Audio audio = playKey(samplekeys::kSquare, shift, P::kSameLength, 1.5);
    worst = std::max(worst, betweenOvertones(audio[0], hz));
  }
  t.expect(worst < -45, "joins line up with the waveform, so a steady note stays clean",
           fmt("stray sound %.0f dB below the note at most", worst));
}

// Two stretches of noise have nothing in common, so a plain crossfade would sag in the middle.
static void checkLevelJoins(Bench& t) {
  const double seconds = soundSeconds(samplekeys::kRiser);
  const auto averageAt = [&](int length, double lasts) {
    const Audio audio = playKey(samplekeys::kRiser, 24, length, seconds);
    return rms(audio, size_t(0.5 * lasts * 44100), size_t(0.9 * lasts * 44100));
  };
  const double same = averageAt(P::kSameLength, seconds);
  const double classic = averageAt(P::kClassic, seconds / 4);
  t.expect(std::abs(toDb(same / classic)) < 0.7, "joins in noise do not sag",
           fmt("%+.1f dB against Classic", toDb(same / classic)));
}

static void checkFalseTones(Bench& t) {
  double worst = 0;
  for (int length : {P::kSameLength, P::kClassic}) {
    for (int shift : {18, 24, 30}) {
      const Audio audio = playKey(samplekeys::kSquare, shift, length, 0.45);
      const Audio under = filtered(audio, 180, false);
      worst = std::max(worst, rms(under, 6000, 18000) / rms(audio, 6000, 18000));
    }
  }
  t.expect(worst < 0.002, "high keys have no false tones under them", fmt("%.0f dB", toDb(worst)));
}

// ---- Play, Start and End ----
static void checkPlayModes(Bench& t) {
  const auto tapped = [](int mode) {
    Player player({{P::kSound, samplekeys::kSquare}, {P::kPlay, double(mode)}, {P::kRelease, 50}});
    return heardSeconds(player.play(4, {{0, Event::On, 60}, {0.3, Event::Off, 60}}));
  };
  const double whole = tapped(P::kWholeSound);
  const double held = tapped(P::kWhileHeld);
  const double loop = tapped(P::kLoop);
  t.expect(whole > 1.9 && held > 0.3 && held < 0.36 && loop > 0.3 && loop < 0.36,
           "Whole sound plays on after a tap, the others stop",
           fmt("%.2f, %.2f and %.2f s", whole, held, loop));

  Player player({{P::kSound, samplekeys::kSquare}});
  const double once = heardSeconds(player.play(8, {{0, Event::On, 60}}));
  t.expect(once > 1.9 && once < 2.05, "While held ends with the sound, even if you hold on",
           fmt("%.2f s", once));
}

static void checkLoop(Bench& t) {
  double dip = 0;
  bool ends = true;
  for (int length : {P::kSameLength, P::kClassic}) {
    for (int key : {48, 60, 67, 72}) {
      Player player({{P::kSound, samplekeys::kSquare},
                     {P::kPlay, P::kLoop},
                     {P::kStart, 25},
                     {P::kEnd, 60},
                     {P::kLength, double(length)}});
      const Audio audio = player.play(6, {{0, Event::On, key}});
      double low = 1e9, high = 0;
      for (size_t i = 8820; i + 2205 < audio[0].size(); i += 1102) {
        const double level = rms(audio, i, i + 2205);
        low = std::min(low, level);
        high = std::max(high, level);
      }
      dip = std::max(dip, toDb(high / low));
      player.play(1, {{0, Event::Off, key}});
      ends &= player.dsp.soundingNotes() == 0;
    }
  }
  t.expect(dip < 1.5, "Loop goes round without a gap or a bump",
           fmt("level stays within %.1f dB for six seconds", dip));
  t.expect(ends, "and stops when you let go");
}

static void checkStartAndEnd(Bench& t) {
  double worst = 0;
  for (int shift : {-12, 0, 12}) {
    Player player({{P::kSound, samplekeys::kSquare}, {P::kStart, 25}, {P::kEnd, 75}});
    const double seconds = heardSeconds(player.play(3, {{0, Event::On, 60 + shift}}));
    worst = std::max(worst, std::abs(seconds - 1) / 1);
  }
  t.expect(worst < 0.02, "Start and End play just that part, on any key",
           fmt("half of a 2 s sound is within %.1f%% of 1 s", worst * 100));

  Player late({{P::kSound, samplekeys::kRiser}, {P::kStart, 60}});
  Player early({{P::kSound, samplekeys::kRiser}});
  const double later = rms(late.play(0.2, {{0, Event::On, 60}}));
  const double sooner = rms(early.play(0.2, {{0, Event::On, 60}}));
  t.expect(later > 2 * sooner, "Start skips ahead",
           fmt("%.0f dB louder riser", toDb(later / sooner)));

  bool safe = true;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    for (double start : {0., 50., 100.}) {
      for (double end : {0., 50., 100.}) {
        Player player({{P::kSound, double(sound)},
                       {P::kStart, start},
                       {P::kEnd, end},
                       {P::kPlay, P::kLoop},
                       {P::kOutput, 0}});
        const Audio audio = player.play(0.5, {{0, Event::On, 72, 1}});
        safe &= finite(audio) && peak(audio) <= 0.9 + 1e-9;
      }
    }
  }
  t.expect(safe, "Start past End, or on top of it, is harmless");
}

// ---- Glide ----
static void checkGlide(Bench& t) {
  Player player({{P::kSound, samplekeys::kSquare}, {P::kGlide, 200}});
  const Audio audio = player.play(1.2, {{0, Event::On, 60}, {0.4, Event::On, 72}});
  const auto pitchAt = [&](double seconds) {
    const size_t from = size_t(seconds * 44100);
    return centsBetween(pitchOf(audio[0], from, from + 1764), kMiddleC);
  };
  const double before = pitchAt(0.3), during = pitchAt(0.42), after = pitchAt(0.75);
  t.expect(std::abs(before) < 10 && during > 200 && during < 1000 && std::abs(after - 1200) < 10,
           "Glide slides from one key to the next",
           fmt("%.0f, %.0f, then %.0f cents", before, during, after));
  const int notes = player.dsp.soundingNotes();
  const Audio back = player.play(0.6, {{0, Event::Off, 72}});
  const double cents = centsBetween(pitchOf(back[0], 17640, 19404), kMiddleC);
  player.play(1, {{0, Event::Off, 60}});
  t.expect(notes == 1 && std::abs(cents) < 10 && player.dsp.soundingNotes() == 0,
           "one note at a time, and letting go slides back to the key still held",
           fmt("%d note, back to %.0f cents", notes, cents));

  Player chord({{P::kSound, samplekeys::kSquare}});
  chord.play(0.2, {{0, Event::On, 60}, {0, Event::On, 64}, {0.01, Event::On, 67}});
  Player apart({{P::kSound, samplekeys::kSquare}, {P::kGlide, 300}});
  const Audio two =
      apart.play(1, {{0, Event::On, 60}, {0.3, Event::Off, 60}, {0.6, Event::On, 72}});
  const double fresh = centsBetween(pitchOf(two[0], 27562, 29326), kMiddleC);
  t.expect(chord.dsp.soundingNotes() == 3 && std::abs(fresh - 1200) < 10,
           "with Glide off chords play, and with it on separate notes start on pitch");
}

// ---- Volume shape, Tone and Crush ----
static void checkAttackAndRelease(Bench& t) {
  Player slow({{P::kSound, samplekeys::kSquare}, {P::kAttack, 400}});
  const Audio rising = slow.play(0.6, {{0, Event::On, 60}});
  const double early = rms(rising, 2205, 4410), late = rms(rising, 19845, 22050);
  Player player({{P::kSound, samplekeys::kSquare}, {P::kRelease, 1000}});
  const Audio falling = player.play(2, {{0, Event::On, 60}, {0.2, Event::Off, 60}});
  const double seconds = heardSeconds(falling) - 0.2;
  t.expect(early < 0.2 * late && seconds > 0.7 && seconds < 1.02,
           "Attack fades notes in and Release fades them out",
           fmt("a 1 s release is heard for %.2f s", seconds));

  const auto levelAt = [](double velocity) {
    return rms(Player().play(0.4, {{0, Event::On, 60, velocity}}));
  };
  const double softer = toDb(levelAt(0.2) / levelAt(1));
  t.expect(softer < -4 && softer > -10, "a soft touch is quieter", fmt("%.1f dB", softer));
}

static void checkToneAndCrush(Bench& t) {
  const auto play = [](int sound, int knob, double value) {
    Player player({{P::kSound, double(sound)}, {knob, value}});
    return player.play(1, {{0, Event::On, 60}});
  };
  const double open = rms(filtered(play(samplekeys::kSupersawNote, P::kTone, 20000), 3000, true));
  const double shut = rms(filtered(play(samplekeys::kSupersawNote, P::kTone, 500), 3000, true));
  t.expect(shut < 0.05 * open, "Tone takes off the brightness", fmt("%.0f dB", toDb(shut / open)));

  double furthest = 0;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    const double clean = rms(play(sound, P::kCrush, 0));
    for (double amount : {10., 50., 100.})
      furthest = std::max(furthest, std::abs(toDb(rms(play(sound, P::kCrush, amount)) / clean)));
  }
  const double clean = betweenOvertones(play(samplekeys::kSquare, P::kCrush, 0)[0], kMiddleC);
  const double half = betweenOvertones(play(samplekeys::kSquare, P::kCrush, 50)[0], kMiddleC);
  const double full = betweenOvertones(play(samplekeys::kSquare, P::kCrush, 100)[0], kMiddleC);
  t.expect(half > clean + 20 && full > half + 3, "Crush adds grit",
           fmt("stray sound at %.0f, %.0f and %.0f dB", clean, half, full));
  t.expect(furthest < 1.5, "without changing the loudness", fmt("%.1f dB at most", furthest));
}

// ---- Loudness and ear safety ----
static void checkLoudness(Bench& t) {
  std::vector<double> levels;
  Run tune;
  tune.bpm = 120;
  static const int kNotes[] = {60, 64, 67, 72};
  for (int i = 0; i < 8; ++i)
    tune.notes.push_back({double(i), 0.9, kNotes[i % 4]});
  Run held;  // a riser needs time to rise
  held.bpm = 120;
  held.notes = {{0, 7, 60}};
  for (auto& q : P::kPresets) {
    const std::vector<double> knobs(std::begin(q.values), std::end(q.values));
    const bool rises = knobs[P::kSound] == samplekeys::kRiser;
    levels.push_back(toDb(loudest(run<P>(silence(2, 4, 44100), knobs, rises ? held : tune))));
  }
  const auto ends = std::minmax_element(levels.begin(), levels.end());
  t.expect(*ends.second - *ends.first < 6, "presets are close to each other in loudness",
           fmt("loudest moments from %.1f to %.1f dBFS, the first preset %.1f", *ends.first,
               *ends.second, levels[0]));
}

static void checkEveryKey(Bench& t) {
  gs::SVF ear = newEar();
  const Audio plain = playKey(samplekeys::kSupersawNote, 0, P::kSameLength, 0.5);
  const double normal = loudestToEar(plain[0], ear);
  double most = 0, top = 0;
  std::string where;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    for (int length : {P::kSameLength, P::kClassic}) {
      for (int key = 0; key < 128; key += 3) {
        Player player({{P::kSound, double(sound)}, {P::kLength, double(length)}});
        const Audio audio =
            player.play(0.5 + (sound == samplekeys::kRiser ? 2.5 : 0), {{0, Event::On, key, 0.8}});
        const double seems = loudestToEar(audio[0], ear) / normal;
        top = std::max(top, peak(audio));
        if (seems <= most)
          continue;
        most = seems;
        where = fmt("%s on key %d", kSoundNames[sound], key);
      }
    }
  }
  t.expect(most < gs::dbToGain(4), "no sound shrieks on any key",
           fmt("the worst seems %+.1f dB against a plain middle C, ", toDb(most)) + where);
  t.expect(top < 0.5, "and none has a hidden spike", fmt("peak %.1f dB", toDb(top)));
}

static void checkManyKeys(Bench& t) {
  double most = 0;
  std::string where;
  for (int sound = 0; sound < kNumSounds; ++sound) {
    Events every;
    for (int key = 24; key < 128; ++key)
      every.push_back({0, Event::On, key, 1});
    Player one({{P::kSound, double(sound)}}), all({{P::kSound, double(sound)}});
    const double alone = loudest(one.play(3, {{0, Event::On, 60, 1}}));
    const double ratio = loudest(all.play(3, every)) / alone;
    if (ratio <= most)
      continue;
    most = ratio;
    where = kSoundNames[sound];
  }
  t.expect(most < gs::dbToGain(5), "a hundred keys at once is not much louder than one",
           fmt("%+.1f dB, ", toDb(most)) + where);
}

static void checkFullVolume(Bench& t) {
  Dice dice(3);
  double level = 0, top = 0, high = 0;
  for (int i = 0; i < 200; ++i) {
    Player player;
    for (int k = 0; k < P::kNumParams; ++k)
      player.knobs[k] = dice.knob(k);
    player.knobs[P::kOutput] = 0;
    Events events;
    for (int k = 0; k < 8; ++k)
      events.push_back({k * 0.25, Event::On, dice.below(128), 1});
    const Audio audio = player.play(2, events);
    level = std::max(level, loudest(audio));
    top = std::max(top, peak(audio));
    high = std::max(high, loudest(filtered(audio, 2500, true)));
  }
  t.expect(level < gs::dbToGain(-5) && top <= 0.9 + 1e-9,
           "at full volume, the wildest settings stay under control",
           fmt("loudest %.1f dBFS, peak %.1f dB, above 2.5 kHz %.1f dBFS", toDb(level), toDb(top),
               toDb(high)));
}

// ---- Clicks ----
// The bass has almost nothing up high, so any click stands out there. Each risky moment is
// compared with the same note left alone.
static Settings bass(int play = P::kWhileHeld) {
  return {{P::kSound, samplekeys::k808}, {P::kPlay, double(play)}, {P::kRelease, 5}};
}

static void checkClicks(Bench& t) {
  double worst = 0;
  std::string where;
  const auto listen = [&](const Audio& audio, double from, const char* name) {
    Audio high = filtered(audio, 7000, true);
    for (auto& c : high)
      c.erase(c.begin(), c.begin() + size_t(from * 44100));
    if (peak(high) <= worst)
      return;
    worst = peak(high);
    where = name;
  };
  for (int length : {P::kSameLength, P::kClassic}) {
    for (int key : {43, 48, 55, 60}) {
      for (double when : {0.21, 0.217, 0.224, 0.4}) {
        Player release(bass());
        release.set({{P::kLength, double(length)}});
        const Events events = {{0, Event::On, key, 1}, {when, Event::Off, key}};
        listen(release.play(0.6, events), 0.15, "release");
      }
      Player stop(bass(P::kLoop));
      stop.set({{P::kLength, double(length)}});
      Audio audio = stop.play(0.3, {{0, Event::On, key, 1}});
      stop.playing = false;
      append(audio, stop.play(0.4));
      listen(audio, 0.15, "stopping the song");
    }
  }
  t.expect(worst < gs::dbToGain(-60), "letting go and stopping never click",
           fmt("%.0f dBFS above 7 kHz at most, ", toDb(worst)) + where);
}

// The start of the bass is much louder than its end, so going round is a big change in level.
static void checkLoopClicks(Bench& t) {
  struct Part {
    double start, end;
  };
  double worst = 0;
  std::string where;
  for (const Part& part : {Part{30, 43}, Part{0, 50}, Part{3, 25}}) {
    for (int length : {P::kSameLength, P::kClassic}) {
      for (int key : {43, 48, 55, 60}) {
        for (int notes : {1, 5}) {
          Player loop(bass(P::kLoop));
          loop.set({{P::kLength, double(length)}, {P::kStart, part.start}, {P::kEnd, part.end}});
          Events events;
          for (int i = 0; i < notes; ++i)
            events.push_back({0, Event::On, key + 3 * i, 1});
          const double click = peak(filtered(loop.play(3, events), 7000, true));
          if (click <= worst)
            continue;
          worst = click;
          where = fmt("%g to %g%%, key %d, %d notes, %s", part.start, part.end, key, notes,
                      P::kLengths[length]);
        }
      }
    }
  }
  t.expect(worst < gs::dbToGain(-60), "loops never click, for one note or a chord",
           fmt("%.0f dBFS above 7 kHz at most, ", toDb(worst)) + where);
}

// Runs far faster than fingers or a MIDI cable can play, over a full chord. Any closer together and
// forty bass notes starting at once are themselves a sharp sound.
static void checkFastRunClicks(Bench& t) {
  double worst = 0, worstGap = 0;
  for (double milliseconds : {0.25, 0.3, 0.5, 0.7, 1.0}) {
    Events events;
    for (int i = 0; i < 12; ++i)
      events.push_back({0, Event::On, 36 + i, 1});
    for (int i = 0; i < 40; ++i)
      events.push_back({0.3 + i * milliseconds * 0.001, Event::On, 48 + i % 24, 1});
    Player player(bass());
    const double click = peak(filtered(player.play(0.6, events), 7000, true));
    if (click <= worst)
      continue;
    worst = click;
    worstGap = milliseconds;
  }
  t.expect(worst < gs::dbToGain(-60), "nor does an impossibly fast run over a full chord",
           fmt("%.0f dBFS above 7 kHz at most, %g ms apart", toDb(worst), worstGap));
}

static void checkRetriggerClicks(Bench& t) {
  const auto high = [](double glide, const Events& events) {
    Player player(bass());
    player.set({{P::kGlide, glide}});
    return peak(filtered(player.play(1.5, events), 7000, true));
  };
  Events same, roll;
  for (int i = 0; i < 20; ++i)
    same.push_back({i * 0.053, Event::On, 48, 1});
  for (int i = 0; i < 60; ++i)
    roll.push_back({i * 0.021, Event::On, 45 + (i * 5) % 12, 1});
  Events apart = roll;  // each key let go before the next, so all restart
  for (auto& e : roll)
    apart.push_back({e.seconds + 0.015, Event::Off, e.note});
  const double again = toDb(high(0, same));
  const double many = toDb(high(0, roll));
  const double choke = toDb(high(1, apart));
  t.expect(std::max({again, many, choke}) < -60,
           "playing a key again, too many notes and one-at-a-time cuts never click",
           fmt("%.0f, %.0f and %.0f dBFS above 7 kHz", again, many, choke));
}

struct KnobStep {
  int knob;
  double from, to;
  double limit;  // how much may change in the first 5 ms
};

// How much of a knob's effect has arrived 5 ms after it is slammed, against its effect later.
static void checkSmoothKnobs(Bench& t) {
  static const KnobStep kSteps[] = {
      {P::kTone, 20000, 300, 0.75}, {P::kCrush, 0, 100, 0.45}, {P::kOutput, -24, 0, 0.35}};
  for (auto& step : kSteps) {
    double most = 0;
    for (double when : {0.4, 0.45, 0.5}) {
      const auto play = [&](bool change) {
        Player player({{P::kSound, samplekeys::kSquare}});
        player.block = 64;
        player.beforeBlock = [&](double seconds) {
          player.knobs[step.knob] = change && seconds >= when ? step.to : step.from;
        };
        return player.play(0.8, {{0, Event::On, 60, 1}});
      };
      Audio difference = play(false);
      mix(difference, play(true), -1);
      const size_t at = size_t(when * 44100);
      const double sudden = rms(difference, at, at + 220) / rms(difference, at + 4410, at + 8820);
      most = std::max(most, sudden);
    }
    t.expect(most < step.limit, fmt("slamming %s eases in", P::kParams[step.knob].name),
             fmt("%.0f%% of the change in 5 ms", most * 100));
  }
}

// ---- Notes that must end, and notes that must not ----
static void checkStopping(Bench& t) {
  bool ended = true;
  for (int play = 0; play < 3; ++play) {
    for (double glide : {0., 100.}) {
      Player player({{P::kPlay, double(play)}, {P::kGlide, glide}, {P::kRelease, 3000}});
      player.play(0.4, {{0, Event::On, 60}, {0.1, Event::On, 64}});
      player.playing = false;
      player.play(0.3);
      ended &= player.dsp.soundingNotes() == 0;

      player.playing = true;
      player.play(0.4, {{0, Event::On, 60}});
      player.beat = 64;
      player.play(0.3);
      ended &= player.dsp.soundingNotes() == 0;

      player.play(0.2, {{0, Event::On, 60}, {0.1, Event::Control, 123, 0}});
      player.play(0.3);
      ended &= player.dsp.soundingNotes() == 0;
    }
  }
  t.expect(ended, "stopping or jumping the song ends every note, and so does All notes off");

  Player tapped({{P::kPlay, P::kWholeSound}});
  tapped.playing = false;
  tapped.play(0.3, {{0, Event::On, 60}, {0.1, Event::Off, 60}});
  tapped.set({{P::kPlay, P::kLoop}});
  tapped.play(1);
  t.expect(tapped.dsp.soundingNotes() == 0,
           "changing Play cannot turn a finished tap into an endless loop");
}

static void checkLostNoteOff(Bench& t) {
  Player player({{P::kSound, samplekeys::kSquare}, {P::kPlay, P::kLoop}});
  player.playing = false;
  const Audio audio = player.play(34, {{0, Event::On, 60}});
  const auto levelAt = [&](double seconds) {
    const size_t from = size_t(seconds * 44100);
    return rms(audio, from, from + 4410);
  };
  const double steady = levelAt(29.8);
  const double fading = levelAt(31);
  t.expect(steady > 0.02 && fading < 0.9 * steady && fading > 0.1 * steady &&
               player.dsp.soundingNotes() == 0,
           "a loop whose note-off is lost plays for 30 seconds, then fades gently away",
           fmt("%.1f dB after a second of fading", toDb(fading / steady)));
}

static void checkPedal(Bench& t) {
  constexpr int kPedal = 64;
  bool held = true, ended = true;
  for (int play : {P::kWhileHeld, P::kLoop}) {
    for (double glide : {0., 100.}) {
      const Settings settings = {{P::kPlay, double(play)}, {P::kGlide, glide}, {P::kRelease, 50}};
      const Events tapWithPedal = {
          {0, Event::Control, kPedal, 1}, {0.05, Event::On, 60}, {0.1, Event::Off, 60}};
      Player player(settings);
      player.play(0.5, tapWithPedal);
      held &= player.dsp.soundingNotes() == 1;
      player.play(0.2, {{0, Event::Control, kPedal, 0}});
      ended &= player.dsp.soundingNotes() == 0;

      // A key still down when the pedal comes up plays on.
      player.play(0.3, {{0, Event::Control, kPedal, 1}, {0.05, Event::On, 60}});
      player.play(0.3, {{0, Event::Control, kPedal, 0}});
      held &= player.dsp.soundingNotes() == 1;
      player.play(0.2, {{0, Event::Off, 60}});
      ended &= player.dsp.soundingNotes() == 0;

      // The pedal-up is lost, even for a note tapped before the song began.
      for (bool jumps : {false, true}) {
        Player song(settings);
        song.playing = false;
        song.play(0.3, tapWithPedal);
        song.playing = true;
        song.play(0.2);
        held &= song.dsp.soundingNotes() == 1;
        song.playing = jumps;
        song.beat = jumps ? 64 : song.beat;
        song.play(0.3);
        ended &= song.dsp.soundingNotes() == 0;
        song.play(0.3, {{0, Event::On, 60}, {0.05, Event::Off, 60}});
        ended &= song.dsp.soundingNotes() == 0;
      }
    }
  }
  t.expect(held, "the sustain pedal holds notes after their keys are let go");
  t.expect(ended, "until it comes up, or the song stops or jumps");
}

// Plays one buffer that the host wraps in the middle: the notes of the new pass come before the
// plugin is told that the song has moved.
static void checkLoopWrap(Bench& t) {
  bool kept = true, ended = true;
  for (int block : {64, 1024, 4096}) {
    for (double glide : {0., 100.}) {
      Player player({{P::kPlay, P::kLoop}, {P::kGlide, glide}});
      player.beat = 15;
      player.play(0.4, {{0, Event::On, 48}});
      player.block = block;
      player.beat = 15.999;
      player.play(block / 44100.0, {{0.0005, Event::On, 60}, {0.0005, Event::On, 67}});
      player.beat = block * 120 / 60 / 44100.0 - 0.001;
      const Audio after = player.play(1);
      kept &= rms(after, 22050) > 0.02 && player.dsp.soundingNotes() == (glide > 0 ? 1 : 2);
      player.beat = 0;  // the next wrap, and still no note-off
      player.play(0.5);
      ended &= player.dsp.soundingNotes() == 0;
    }
  }
  t.expect(kept, "notes that start where a loop wraps are not cut off");
  t.expect(ended, "and nothing older hangs on, even if note-offs are lost");
}

static void checkTempos(Bench& t) {
  std::string cut;
  for (double bpm : {5., 12., 60., 174., 300., 999., 0., 1e9}) {
    for (int block : {32, 256, 4096}) {
      Player player({{P::kPlay, P::kLoop}});
      player.bpm = bpm;
      player.block = block;
      player.play(1.5, {{0, Event::On, 60}});
      if (player.dsp.soundingNotes() != 1)
        cut += fmt("%g BPM at %d. ", bpm, block);
    }
  }
  t.expect(cut.empty(), "a held note plays on at any tempo from 5 to 999, or with none", cut);
}

static void checkLiveKeys(Bench& t) {
  Player live({{P::kPlay, P::kLoop}});
  live.playing = false;
  live.play(0.3, {{0, Event::On, 60}});
  live.playing = true;
  live.play(0.5);
  const int through = live.dsp.soundingNotes();
  live.play(1, {{0, Event::Off, 60}});
  t.expect(through == 1 && live.dsp.soundingNotes() == 0,
           "a key held since before the song started carries on until you let go");
}

static Events randomEvents(Dice& dice) {
  Events events;
  for (int k = dice.below(12); k > 0; --k) {
    if (dice.below(20) == 0)
      events.push_back({dice.below(100) * 0.001, Event::Control, 64, double(dice.below(2))});
    const int kind = dice.below(10);
    const Event::Type type = kind < 6 ? Event::On : kind < 9 ? Event::Off : Event::Bend;
    const double value = type == Event::Bend ? dice.below(3) - 1.0 : dice.below(101) / 100.0;
    events.push_back({dice.below(100) * 0.001, type, dice.below(128), value});
  }
  return events;
}

static void checkChaos(Bench& t) {
  static const double kTempos[] = {0, 5, 60, 128, 240, 999, 1e9};
  Dice dice(11);
  double top = 0;
  bool ok = true;
  for (int round = 0; round < 12; ++round) {
    Player player({}, round % 3 ? 44100 : 96000);
    for (int i = 0; i < 40; ++i) {
      const int knob = dice.below(P::kNumParams);
      if (dice.below(4) == 0)
        player.knobs = preset<P>(dice.below(int(std::size(P::kPresets))));
      else
        player.knobs[knob] = dice.knob(knob);
      if (dice.below(8) == 0)
        player.playing = !player.playing;
      if (dice.below(8) == 0)
        player.beat = dice.below(64);
      if (dice.below(8) == 0)
        player.bpm = kTempos[dice.below(int(std::size(kTempos)))];
      const Audio audio = player.play(0.1, randomEvents(dice));
      top = std::max(top, peak(audio));
      ok &= finite(audio);
    }
    Events letGo = {{0, Event::Control, 64, 0}};
    for (int key = 0; key < 128; ++key)
      letGo.push_back({0, Event::Off, key});
    player.knobs[P::kPlay] = P::kLoop;  // the setting most likely to hang on
    player.play(3.3, letGo);
    ok &= player.dsp.soundingNotes() == 0;
  }
  t.expect(ok && top <= 0.9 + 1e-9,
           "random playing, knobs, tempos, stops and jumps never spike or leave a note behind",
           fmt("peak %.1f dB", toDb(top)));
}

static void checkReset(Bench& t) {
  P dsp;
  dsp.reset(44100, 512);
  const auto began = std::chrono::steady_clock::now();
  for (int i = 0; i < 100; ++i)
    dsp.reset(i % 2 ? 48000 : 96000, 512);
  const std::chrono::duration<double, std::milli> taken = std::chrono::steady_clock::now() - began;
  t.expect(taken.count() / 100 < 1, "the sounds are made once, so later resets are instant",
           fmt("%.3f ms each", taken.count() / 100));
}

static void pluginTests(Bench& t) {
  checkLength(t);
  checkPitch(t);
  checkOctaveAndBend(t);
  checkRoughness(t);
  checkCleanJoins(t);
  checkLevelJoins(t);
  checkFalseTones(t);
  checkPlayModes(t);
  checkLoop(t);
  checkStartAndEnd(t);
  checkGlide(t);
  checkAttackAndRelease(t);
  checkToneAndCrush(t);
  checkLoudness(t);
  checkEveryKey(t);
  checkManyKeys(t);
  checkFullVolume(t);
  checkClicks(t);
  checkLoopClicks(t);
  checkRetriggerClicks(t);
  checkFastRunClicks(t);
  checkSmoothKnobs(t);
  checkStopping(t);
  checkLostNoteOff(t);
  checkPedal(t);
  checkLoopWrap(t);
  checkTempos(t);
  checkLiveKeys(t);
  checkChaos(t);
  checkReset(t);
}
static void pluginDemos(Bench&) {}
