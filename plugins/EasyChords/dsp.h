#pragma once
#include "gs.h"

class EasyChordsDSP {
public:
  enum { kKey, kScale, kSound, kSize, kVoicing, kStrum, kBass, kBright, kAttack, kRelease, kWidth, kOutput, kNumParams };
  enum { kSupersaw, kPad, kPluck, kGlass };
  enum { kClose, kWide, kSmooth };

  static constexpr const char* kKeys[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  static constexpr const char* kScales[] = {"Major", "Minor"};
  static constexpr const char* kSounds[] = {"Supersaw", "Soft pad", "Pluck", "Glass keys"};
  static constexpr const char* kSizes[] = {"3 notes", "4 notes", "5 notes"};
  static constexpr const char* kVoicings[] = {"Close", "Wide", "Smooth"};

  static constexpr gs::Param kParams[kNumParams] = {
    gs::Param::choice("Key", 0, kKeys, "The key of your song. Every note you hear stays in it.").keep(),
    gs::Param::choice("Scale", 0, kScales, "Major sounds bright and happy. Minor sounds darker and sadder.").keep(),
    gs::Param::choice("Sound", 0, kSounds, "The sound that plays your chords. It changes from the next key you press."),
    gs::Param::choice("Chord size", 0, kSizes, "How many notes are in each chord. More notes sound richer, and black keys always add one."),
    gs::Param::choice("Voicing", 2, kVoicings, "Close stacks the notes tightly, Wide spreads them out, and Smooth moves as little as possible between chords."),
    gs::Param::knob("Strum", 0, 0, 80, "ms", "The gap between one note of the chord and the next, like strumming a guitar.", 1.5),
    gs::Param::toggle("Bass note", true, "Adds a low note under each chord."),
    gs::Param::knob("Brightness", 60, 0, 100, "%", "Low is dark and mellow, high is bright and buzzy."),
    gs::Param::knob("Attack", 5, 1, 1000, "ms", "How long the chord takes to fade in.", 3.0),
    gs::Param::knob("Release", 250, 20, 3000, "ms", "How long the chord takes to fade out after you let go.", 2.5),
    gs::Param::knob("Width", 60, 0, 100, "%", "How far the sound spreads between left and right."),
    gs::Param::knob("Output", -9, -24, 0, "dB", "The overall volume."),
  };

  // C major and A minor share the same seven notes, so trying presets never clashes with a song in either.
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                    key sc snd size voic strum bass bri att  rel  wid out
    {"Sugar Rush Supers", {0,  0, 0,  1,   2,   0,   1,  72,  3,   260, 85, -9}},
    {"Bedroom Pad",       {0,  0, 1,  2,   2,   0,   1,  48, 260, 1500, 80, -9}},
    {"Glass Pop",         {0,  0, 3,  1,   2,   0,   1,  68,  2,   700, 70, -9}},
    {"Sad Robot Keys",    {9,  1, 3,  2,   1,  12,   1,  32,  4,   900, 45, -9}},
    {"Festival Stabs",    {9,  1, 0,  0,   0,   0,   1,  84,  1,   110, 70, -9}},
    {"Slow Strum",        {0,  0, 2,  1,   1,  65,   1,  58,  2,  1200, 65, -9}},
    {"Mono Trance Saws",  {9,  1, 0,  0,   0,   0,   1,  75,  3,   200,  0, -9}},
    {"Rising Trance Chords", {9, 1, 0, 1,  2,   0,   1,  20,  5,   250, 70, -9}},
    {"Tiny Pluck",        {0,  0, 2,  0,   0,   0,   0,  50,  1,   180, 55, -9}},
  };
  static constexpr bool kInstrument = true;
  static constexpr int kVoices = 32;

  // ---- Which notes a key plays ----
  static constexpr int kMaxNotes = 7;
  struct Chord {
    int n = 0; bool bass = false;     // with a bass note, note[0] is it
    int note[kMaxNotes] = {};         // low to high
    int upper() const { return bass ? 1 : 0; }
  };

  // The notes one key press makes. `last` is the chord before it, used by Smooth, or null.
  static Chord chordFor(int key, int root, int scale, int size, int voicing, bool bass, const Chord* last) {
    static constexpr int kSteps[2][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};
    static constexpr int kDegree[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    static constexpr bool kBlack[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    key = std::clamp(key, 0, 127);
    const int pc = key % 12, degree = kDegree[pc];
    const int octave = std::clamp(key / 12, 4, 7) * 12 + (root > 5 ? root - 12 : root);   // very low or high keys fold in
    const int* steps = kSteps[scale ? 1 : 0];
    auto pitch = [&](int up) { const int d = degree + up; return octave + steps[d % 7] + 12 * (d / 7); };

    // 1, 3, 5, 7, then extra notes, skipping any that sit a harsh semitone above a chord note.
    const int count = std::clamp(size, 0, 2) + 3 + (kBlack[pc] ? 1 : 0), stacked = std::min(count, 4);
    int tone[6]; for (int i = 0; i < 4; ++i) tone[i] = pitch(2 * i);
    int have = 4;
    for (int harsh = 0; harsh < 2; ++harsh) for (int up : {8, 10, 12}) {
      if (have >= 6) break;
      const int t = pitch(up); bool clash = false, dup = false;
      for (int i = 0; i < have; ++i) { dup |= t == tone[i]; clash |= i < 4 && (t - tone[i] + 120) % 12 == 1; }
      if (!dup && clash == (harsh == 1)) tone[have++] = t;
    }

    int best[6]; double bestCost = 1e18;
    const int inversions = voicing == kSmooth ? stacked : 1;
    for (int inv = 0; inv < inversions; ++inv) {
      int c[6]; for (int i = 0; i < stacked; ++i) c[i] = tone[(i + inv) % stacked] + (i + inv >= stacked ? 12 : 0);
      if (voicing == kSmooth) { int down = 0; while (c[0] - down >= octave + 7) down += 12; for (int i = 0; i < stacked; ++i) c[i] -= down; }
      if (voicing == kWide) { c[1] += 12; std::sort(c, c + stacked); }
      // Extra notes go on top, where they sound like colour and not like mud.
      for (int i = stacked; i < count; ++i) { c[i] = tone[i] % 12 + 12 * (c[i - 1] / 12); while (c[i] <= c[i - 1]) c[i] += 12; }
      for (int i = 0; i < count; ++i) { while (c[i] > 96) c[i] -= 12; while (c[i] < 43) c[i] += 12; }
      std::sort(c, c + count);
      double cost = 0;
      if (voicing == kSmooth) {
        const int* o = last ? last->note + last->upper() : nullptr; const int on = last ? last->n - last->upper() : 0;
        if (on > 0) {
          auto nearest = [](int v, const int* a, int n) { int m = 999; for (int i = 0; i < n; ++i) m = std::min(m, std::abs(v - a[i])); return m; };
          for (int i = 0; i < count; ++i) cost += nearest(c[i], o, on);
          for (int i = 0; i < on; ++i) cost += nearest(o[i], c, count);
        }
        cost += 0.001 * inv;                             // on a tie, and for the first chord, keep the root lowest
      }
      if (cost < bestCost) { bestCost = cost; std::copy(c, c + count, best); }
    }

    Chord out; out.bass = bass;
    if (bass) { int b = 36 + tone[0] % 12; if (b >= best[0]) b -= 12; out.note[out.n++] = b; }
    for (int i = 0; i < count; ++i) out.note[out.n++] = best[i];
    return out;
  }

  // ---- Sound ----
  void reset(double sr, int) {
    mSR = sr;
    for (auto& v : mVoice) v = Voice{};
    mLast = Chord{}; mHaveLast = false; mPlaying = false; mPedal = false; mExpect = 0;
    mRand = 0x2545F491u; mSeq = 0; mTick = 0; mBend = 0; mBendTo = 0; mPrimed = false;
    mNorm = 1; mLimit = 1;
    mWidth.setTime(0.02, sr); mOut.setTime(0.02, sr); mBright.setTime(0.02 / kSeg, sr);
    mNormDown = coef(0.004); mNormUp = coef(0.08); mLimitUp = coef(0.12);
    mStealStep = 1 / (0.006 * sr); mChokeStep = 1 / (0.012 * sr);
    mShownX = -1; mShownTime = 0; mShownPress = 0;
  }

  void process(const gs::Block& b) {
    const double* p = b.params;
    if (!mPrimed) { mWidth.snap(p[kWidth] / 100); mOut.snap(gs::dbToGain(p[kOutput])); mBright.snap(p[kBright] / 100); mPrimed = true; }
    mAttack = coef(std::max(1.0, p[kAttack]) * 0.001 / 1.609);          // reaches full level in the time shown
    mRelease = 1 - coef(std::max(20.0, p[kRelease]) * 0.001 / 5.0);     // 43 dB down in the time shown
    const double out = gs::dbToGain(p[kOutput]), width = p[kWidth] / 100;
    followSong(b);

    int e = 0;
    for (int i = 0; i < b.frames;) {
      while (e < b.nEvents && b.events[e].offset <= i) handle(b.events[e++], p);
      if (mTick == 0) control(p[kBright] / 100);
      int n = std::min(kSeg - mTick, b.frames - i);
      if (e < b.nEvents) n = std::min(n, b.events[e].offset - i);

      double l[kSeg] = {}, r[kSeg] = {}, load[kSeg] = {};
      for (auto& v : mVoice) for (int k = 0; k < n && v.on;) k = render(v, l, r, load, k, n);
      for (int k = 0; k < n; ++k) {
        // Hold the total steady however many notes ring, then catch any peak that is left.
        const double want = load[k] > kFullLoad ? std::sqrt(kFullLoad / load[k]) : 1.0;
        mNorm += (want < mNorm ? mNormDown : mNormUp) * (want - mNorm);
        const double g = mNorm * mOut.next(out), w = mWidth.next(width);
        const double mid = 0.5 * (l[k] + r[k]) * g, side = 0.5 * (l[k] - r[k]) * g * w;
        const double peak = std::abs(mid) + std::abs(side);
        mLimit += mLimitUp * (1 - mLimit);
        if (peak * mLimit > kCeiling) mLimit = kCeiling / peak;
        if (b.channels > 1) { b.out[0][i + k] = (mid + side) * mLimit; b.out[1][i + k] = (mid - side) * mLimit; }
        else b.out[0][i + k] = mid * mLimit;
      }
      i += n; mTick = (mTick + n) % kSeg;
    }
    while (e < b.nEvents) handle(b.events[e++], p);
    showPlayhead(b.frames);
  }

  // The loudness of one chord over time: strum, attack, a held key, then release.
  static double picture(const double* p, double x) {
    const double t = kShown * x * x, a = p[kAttack] * 0.001, rel = p[kRelease] * 0.001 / 5;
    const int sound = int(p[kSound] + 0.5), n = 3 + int(p[kSize] + 0.5) + (p[kBass] >= 0.5 ? 1 : 0);
    double sum = 0;
    for (int i = 0; i < n; ++i) {
      const double s = std::min(t, kKeyUp) - i * p[kStrum] * 0.001;
      if (s <= 0) continue;
      double v = std::min(1.0, 1.25 * (1 - std::exp(-1.609 * s / a)));
      if (s > a) v *= std::exp(-(s - a) / fadeTime(sound, false));
      if (t > kKeyUp) v *= std::exp(-(t - kKeyUp) / rel);
      sum += v;
    }
    return 0.92 * sum / n;
  }
  double playhead() const { return mShownX; }
  const Chord& lastChord() const { return mLast; }      // the website lights up these notes

  // For tests: notes sounding with a key or the pedal holding them, and voices in use.
  int heldVoices() const { int n = 0; for (auto& v : mVoice) n += (v.on && v.held) || v.next.wanted; return n; }
  int busyVoices() const { int n = 0; for (auto& v : mVoice) n += v.on; return n; }

private:
  static constexpr int kSeg = 16;                       // knobs reach the filters every 16 samples
  static constexpr double kFullLoad = 1.3, kCeiling = 0.9, kShown = 4.0, kKeyUp = 1.5;

  struct Start { bool wanted = false, song = false, bass = false; int key = 0, sound = 0, wait = 0; long press = 0; double hz = 0, level = 0, touch = 0; };
  struct Voice {
    bool on = false, held = false, pedal = false, song = false, bass = false, full = false, killing = false;
    int key = 0, sound = 0, wait = 0;
    long press = 0;
    double inc = 0, level = 0, touch = 1, env = 0, fade = 1, fadeMul = 1, pluck = 1, pluckMul = 1, chime = 1, chimeMul = 1, kill = 1, killStep = 0;
    double ph[7] = {}, mul[7] = {}, index = 0, sparkle = 0, lfo = 0, bright = 0;
    gs::SVF lp[2];
    Start next;                                         // the note that takes over once this one has faded
  };

  double coef(double seconds) const { return 1 - std::exp(-1 / (seconds * mSR)); }
  double random() { mRand ^= mRand << 13; mRand ^= mRand >> 17; mRand ^= mRand << 5; return (mRand & 0xFFFFFFu) / double(0x1000000); }
  static double fadeTime(int sound, bool bass) { return sound == kPluck ? (bass ? 0.6 : 0.42) : sound == kGlass ? (bass ? 1.4 : 1.1) : 1e9; }

  static double sine(double x) {                        // x in turns, above -8
    x -= 0.25; x = 0.25 - std::abs(x - (int(x + 8.5) - 8));
    const double a = 2 * gs::kPi * x, s = a * a;
    return a * (1 + s * (-1.0 / 6 + s * (1.0 / 120 + s * (-1.0 / 5040 + s / 362880))));
  }
  static double saw(double& ph, double inc) {           // polyBLEP, so high notes do not whistle
    ph += inc; if (ph >= 1) ph -= 1;
    double s = 2 * ph - 1;
    if (ph < inc) { const double t = ph / inc; s -= t + t - t * t - 1; }
    else if (ph > 1 - inc) { const double t = (ph - 1) / inc; s -= t * t + t + t + 1; }
    return s;
  }

  // ---- Keys and song position ----
  void letGo(Voice& v) { v.held = v.pedal = false; if (v.wait > 0) v = Voice{}; }

  void followSong(const gs::Block& b) {
    const double step = b.transport.beat - mExpect;
    const bool playing = b.transport.playing, stopped = mPlaying && !playing;
    const bool jumped = mPlaying && playing && (step < -0.05 || step > 0.25);
    if (stopped || jumped) {
      // The song has moved away from its note-offs, so end everything it was holding.
      for (auto& v : mVoice) {
        if (v.next.wanted && v.next.song) v.next = Start{};
        if (v.on && (v.song || v.pedal)) letGo(v);
      }
      mPedal = false; mBendTo = 0;
    }
    if (jumped || (playing && !mPlaying)) mHaveLast = false;   // a section sounds the same each time it is played
    mPlaying = playing;
    mExpect = b.transport.beat + b.frames * b.transport.bpm / 60 / mSR;
  }

  void handle(const gs::NoteEvent& e, const double* p) {
    if (e.type == gs::NoteEvent::On && e.value > 0) press(e.note, e.value, p);
    else if (e.type == gs::NoteEvent::On || e.type == gs::NoteEvent::Off) {
      for (auto& v : mVoice) {
        if (v.next.wanted && v.next.key == e.note) v.next = Start{};
        if (v.on && v.held && !v.pedal && v.key == e.note) { if (mPedal && v.wait == 0) v.pedal = true; else letGo(v); }
      }
    }
    else if (e.type == gs::NoteEvent::Bend) mBendTo = std::clamp(e.value, -1.0, 1.0);
    else if (e.type == gs::NoteEvent::Control) {
      if (e.note == 64) { mPedal = e.value >= 0.5; if (!mPedal) for (auto& v : mVoice) if (v.on && v.pedal) letGo(v); }
      else if (e.note == 120 || e.note == 123) { mPedal = false; for (auto& v : mVoice) { v.next = Start{}; if (v.on) { letGo(v); if (e.note == 120) cut(v, mChokeStep); } } }
    }
  }

  void cut(Voice& v, double step) {
    if (!v.on) return;
    if (v.wait > 0) { v = Voice{}; return; }
    v.held = v.pedal = false; v.killStep = std::max(v.killStep, step); v.killing = true;
  }

  void press(int key, double velocity, const double* p) {
    auto choice = [&](int i) { return int(p[i] + 0.5); };
    const Chord c = chordFor(key, choice(kKey), choice(kScale), choice(kSize), choice(kVoicing), p[kBass] >= 0.5, mHaveLast ? &mLast : nullptr);
    mLast = c; mHaveLast = true;
    // The same key again: the old chord hands over to the new one, so they never pile up.
    for (auto& v : mVoice) { if (v.next.wanted && v.next.key == key) v.next = Start{}; if (v.on && v.key == key) cut(v, mChokeStep); }
    ++mSeq;
    const int sound = std::clamp(choice(kSound), 0, 3);
    static constexpr double kTrim[4] = {0.75, 0.90, 1.26, 0.77};      // the four sounds match in loudness
    for (int i = 0; i < c.n; ++i) {
      Start s; s.wanted = true; s.song = mPlaying; s.bass = c.bass && i == 0; s.key = key; s.sound = sound; s.press = mSeq;
      s.wait = int(i * p[kStrum] * 0.001 * mSR);
      s.hz = 440 * std::pow(2.0, (c.note[i] - 69) / 12.0);
      s.level = s.bass ? 0.5 : 1 / std::sqrt(double(c.n - c.upper()));
      s.touch = kTrim[sound] * (0.35 + 0.65 * std::min(1.0, velocity));
      Voice* free = nullptr;
      for (auto& v : mVoice) if (!v.on) { free = &v; break; }
      if (free) { begin(*free, s); continue; }
      Voice* v = pickToSteal(); if (!v) continue;
      cut(*v, mStealStep); if (v->on) v->next = s; else begin(*v, s);
    }
  }

  // Quietest note already let go, else the oldest one held. Never part of the chord being built.
  Voice* pickToSteal() {
    Voice* best = nullptr; double cost = 1e18;
    for (auto& v : mVoice) {
      if (v.press == mSeq || (v.next.wanted && v.next.press == mSeq)) continue;
      const double c = v.next.wanted ? 1e12 + v.next.press : v.held ? 10 + double(v.press) : v.env * v.fade * v.kill * v.level;
      if (c < cost) { cost = c; best = &v; }
    }
    return best;
  }

  void begin(Voice& v, const Start& s) {
    v = Voice{};
    v.on = v.held = true; v.song = s.song; v.bass = s.bass; v.key = s.key; v.sound = s.sound; v.wait = s.wait; v.press = s.press;
    v.inc = s.hz / mSR; v.level = s.level; v.touch = s.touch;
    static constexpr double kCents[4][7] = {{0, -15.5, -10, -5, 5.5, 10.5, 16}, {0, -8, -3, 3.4, 7.6, 0, 0}, {0, -6, 6.4, 0, 0, 0, 0}, {-2.5, 2.5, 0, 0, 0, 0, 0}};
    for (int k = 0; k < 7; ++k) { v.mul[k] = s.bass ? 1 : std::pow(2.0, kCents[s.sound][k] / 1200); v.ph[k] = random(); }
    if (s.sound == kGlass) v.ph[1] = v.ph[0];            // both ears start together
    const double high = std::pow(262 / s.hz, 0.3);      // high strings ring for less time
    v.fadeMul = 1 - coef(fadeTime(s.sound, s.bass) * high);
    v.pluckMul = 1 - coef(s.sound == kSupersaw ? 0.18 : 0.13 * high); v.chimeMul = 1 - coef(0.3 * high);
    v.lfo = random();
    shade(v);
  }

  // ---- Filters, every 16 samples ----
  void control(double bright) {
    mBright.next(bright); mBend += 0.05 * (mBendTo - mBend);
    mBendMul = std::pow(2.0, 2 * mBend / 12);
    for (auto& v : mVoice) if (v.on) shade(v);
  }

  void shade(Voice& v) {
    const double b = mBright.y, hz = v.inc * mSR * mBendMul, track = std::sqrt(hz / 262);
    const double top = std::min(14000.0, 0.4 * mSR);
    v.bright = b;
    if (v.bass) { v.lp[0].set(std::max(hz * 1.5, 220 * std::exp2(3 * b)), 0.6, mSR); return; }
    double fc = 1000, q = 0.7;
    switch (v.sound) {
      case kSupersaw: fc = 520 * std::exp2(4.6 * b + 0.8 * v.pluck) * track; break;
      case kPad: v.lfo += 0.21 * kSeg / mSR; if (v.lfo >= 1) v.lfo -= 1;
        fc = 260 * std::exp2(4.4 * b + 0.3 * sine(v.lfo)) * track; q = 0.55; break;
      case kPluck: fc = 260 * std::exp2(2.2 * b + (1.0 + 2.6 * b) * v.pluck) * track; q = 0.95; break;
      default: v.index = (0.10 + 1.3 * b) * (0.3 + 0.7 * v.chime) / (2 * gs::kPi) / std::max(1.0, track);
        v.sparkle = hz * 4 < 0.4 * mSR ? 0.32 * b * v.chime * v.chime : 0; return;
    }
    fc = std::min(top, std::max(fc, 1.3 * hz));
    v.lp[0].set(fc, q, mSR); v.lp[1] = withState(v.lp[0], v.lp[1]);
  }
  static gs::SVF withState(gs::SVF f, const gs::SVF& old) { f.s1 = old.s1; f.s2 = old.s2; return f; }

  // Adds one voice from sample k, and returns where it got to: early if the voice ended.
  int render(Voice& v, double* l, double* r, double* load, int k, int n) {
    if (v.wait > 0) { const int w = std::min(v.wait, n - k); v.wait -= w; k += w; if (k == n) return n; }
    const double inc = v.inc * mBendMul;
    for (; k < n; ++k) {
      if (v.held) { if (!v.full) { v.env += mAttack * (1.25 - v.env); if (v.env >= 1) { v.env = 1; v.full = true; } } }
      else v.env *= mRelease;
      if (v.full || !v.held) { v.fade *= v.fadeMul; v.pluck *= v.pluckMul; v.chime *= v.chimeMul; }
      if (v.killing) v.kill -= v.killStep;
      const double e = v.env * v.fade;
      if (v.kill <= 0 || (e < 1e-4 && (v.full || !v.held))) { finish(v); return k; }
      const double a = e * (v.kill < 1 ? gs::smoothstep(v.kill) : 1.0) * v.level;
      load[k] += a * a;
      double x, y;
      if (v.bass) {
        v.ph[0] += inc; if (v.ph[0] >= 1) v.ph[0] -= 1;
        x = y = 0.62 * sine(v.ph[0]) + v.lp[0].tick(0.35 * saw(v.ph[1], inc)).low;
      } else if (v.sound == kSupersaw) {
        static constexpr double kL[7] = {0.62, 0.62, 0.14, 0.42, 0.24, 0.55, 0.05}, kR[7] = {0.62, 0.05, 0.55, 0.24, 0.42, 0.14, 0.62};
        x = y = 0;
        for (int o = 0; o < 7; ++o) { const double s = saw(v.ph[o], inc * v.mul[o]); x += kL[o] * s; y += kR[o] * s; }
        x = v.lp[0].tick(x).low; y = v.lp[1].tick(y).low;
      } else if (v.sound == kPad) {
        v.ph[0] += inc; if (v.ph[0] >= 1) v.ph[0] -= 1;
        const double s = 0.5 * sine(v.ph[0]);
        const double s1 = saw(v.ph[1], inc * v.mul[1]), s2 = saw(v.ph[2], inc * v.mul[2]), s3 = saw(v.ph[3], inc * v.mul[3]), s4 = saw(v.ph[4], inc * v.mul[4]);
        x = v.lp[0].tick(s + 0.6 * s1 + 0.2 * s2 + 0.5 * s3 + 0.1 * s4).low; y = v.lp[1].tick(s + 0.1 * s1 + 0.5 * s2 + 0.2 * s3 + 0.6 * s4).low;
      } else if (v.sound == kPluck) {
        const double s0 = 0.75 * saw(v.ph[0], inc) + 0.25 * saw(v.ph[3], 2 * inc), s1 = saw(v.ph[1], inc * v.mul[1]), s2 = saw(v.ph[2], inc * v.mul[2]);
        x = v.lp[0].tick(s0 + 0.6 * s1 + 0.15 * s2).low; y = v.lp[1].tick(s0 + 0.15 * s1 + 0.6 * s2).low;
      } else {
        v.ph[0] += inc * v.mul[0]; if (v.ph[0] >= 1) v.ph[0] -= 1;
        v.ph[1] += inc * v.mul[1]; if (v.ph[1] >= 1) v.ph[1] -= 1;
        x = sine(v.ph[0] + v.index * sine(2 * v.ph[0])) + v.sparkle * sine(4 * v.ph[0]);
        y = sine(v.ph[1] + v.index * sine(2 * v.ph[1])) + v.sparkle * sine(4 * v.ph[1]);
      }
      const double g = a * v.touch;
      l[k] += x * g; r[k] += y * g;
    }
    return n;
  }
  void finish(Voice& v) { const Start s = v.next; if (s.wanted) begin(v, s); else v = Voice{}; }

  void showPlayhead(int frames) {                       // follows the newest chord along the display
    const Voice* v = nullptr;
    for (auto& w : mVoice) if (w.on && (!v || w.press > v->press)) v = &w;
    if (!v) { mShownX = -1; mShownPress = 0; return; }
    if (v->press != mShownPress) { mShownPress = v->press; mShownTime = 0; }
    const double step = frames / mSR;
    mShownTime = v->held ? std::min(kKeyUp, mShownTime + step) : std::max(kKeyUp, mShownTime) + step;
    mShownX = mShownTime > kShown ? -1 : std::sqrt(mShownTime / kShown);
  }

  double mSR = 44100, mAttack = 1, mRelease = 0, mExpect = 0;
  Voice mVoice[kVoices];
  Chord mLast; bool mHaveLast = false, mPlaying = false, mPedal = false, mPrimed = false;
  std::uint32_t mRand = 1; long mSeq = 0, mShownPress = 0; int mTick = 0;
  double mBend = 0, mBendTo = 0, mBendMul = 1, mNorm = 1, mLimit = 1, mNormDown = 1, mNormUp = 1, mLimitUp = 1, mStealStep = 1, mChokeStep = 1, mShownX = -1, mShownTime = 0;
  gs::Smoother mWidth, mOut, mBright;
};
using PluginDSP = EasyChordsDSP;
