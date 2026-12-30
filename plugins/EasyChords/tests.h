#pragma once
using P = EasyChordsDSP;
using Ev = gs::NoteEvent;

// Plays exact events, which the shared runner cannot: note-offs that never come, live playing, pedals.
struct Hand {
  P d; std::vector<double> p = defaults<P>(); bool playing = true; double beat = 0; int most = 0;
  explicit Hand(int sound = P::kSupersaw) { p[P::kSound] = sound; d.reset(44100, 256); }
  struct At { double seconds; Ev::Type type; int note; double value = 0.8; };
  Audio play(double seconds, const std::vector<At>& events = {}) {
    Audio o = silence(2, seconds, 44100); const int n = int(o[0].size()); std::vector<Ev> ev; ev.reserve(1024);
    for (int pos = 0; pos < n; pos += 256) {
      const int f = std::min(256, n - pos); ev.clear();
      for (auto& e : events) { const int s = int(e.seconds * 44100) - pos; if (s >= 0 && s < f) ev.push_back({s, e.type, e.note, e.value}); }
      std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.offset < b.offset; });
      double* op[2] = {o[0].data() + pos, o[1].data() + pos};
      gNoAlloc = true; d.process({nullptr, op, 2, f, p.data(), {120, beat, playing}, ev.data(), int(ev.size())}); gNoAlloc = false;
      if (playing) beat += f * 2.0 / 44100;
      most = std::max(most, d.busyVoices());
    }
    return o;
  }
};
static double hzOf(int note) { return 440 * std::pow(2.0, (note - 69) / 12.0); }
// Level of a note and the detuned copies around it, which beat against each other.
static double noteLevel(const std::vector<double>& x, int note, int spread) { double s = 0; for (int d = -spread; d <= spread; ++d) s += std::pow(toneLevel(x, hzOf(note) + d, 44100), 2); return std::sqrt(s); }
static double loudest(const Audio& o) { double m = 0; for (size_t i = 0; i + 8820 <= o[0].size(); i += 2205) m = std::max(m, rms(o, i, i + 8820)); return m; }
static double tailOf(const Audio& o) { return rms(o, o[0].size() - 4410); }
static std::vector<Hand::At> keys(double t, Ev::Type type, int from, int to, int step = 1) { std::vector<Hand::At> v; for (int k = from; k <= to; k += step) v.push_back({t, type, k}); return v; }
static void add(std::vector<Hand::At>& a, const std::vector<Hand::At>& b) { a.insert(a.end(), b.begin(), b.end()); }
// What is left above a frequency, after a steep filter: where clicks and screams would show.
static Audio above(Audio a, double hz) { for (auto& c : a) { gs::SVF f[3]; for (auto& g : f) g.set(hz, 0.7, 44100); for (double& v : c) for (auto& g : f) v = g.tick(v).high; } return a; }
static Audio below(Audio a, double hz) { for (auto& c : a) { gs::SVF f[3]; for (auto& g : f) g.set(hz, 0.7, 44100); for (double& v : c) for (auto& g : f) v = g.tick(v).low; } return a; }

static void theChords(Bench& t) {
  static const int kMajor[7] = {0, 2, 4, 5, 7, 9, 11}, kMinor[7] = {0, 2, 3, 5, 7, 8, 10};
  static const int kWhite[12] = {0, 0, 2, 2, 4, 5, 5, 7, 7, 9, 9, 11}, kNumber[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
  long presses = 0, wrong = 0, shape = 0, number = 0, black = 0;
  for (int root = 0; root < 12; ++root) for (int scale = 0; scale < 2; ++scale) {
    const int* steps = scale ? kMinor : kMajor; bool in[12] = {}; for (int i = 0; i < 7; ++i) in[(root + steps[i]) % 12] = true;
    for (int size = 0; size < 3; ++size) for (int voicing = 0; voicing < 3; ++voicing) for (int bass = 0; bass < 2; ++bass) {
      P::Chord last; bool have = false;
      for (int i = 0; i < 128 * 3; ++i) {                    // every key, in a few different orders
        const int key = i < 128 ? i : i < 256 ? 383 - i - 128 : (i * 53) % 128;
        const P::Chord c = P::chordFor(key, root, scale, size, voicing, bass, have ? &last : nullptr); last = c; have = true; ++presses;
        unsigned set = 0; for (int k = 0; k < c.n; ++k) { wrong += !in[((c.note[k] % 12) + 12) % 12]; shape += c.note[k] < 24 || c.note[k] > 96 || (k && c.note[k] <= c.note[k - 1]); if (k >= c.upper()) set |= 1u << (c.note[k] % 12); }
        const int d = kNumber[key % 12]; const bool isBlack = kWhite[key % 12] != key % 12;
        shape += c.n != 3 + size + isBlack + bass;
        unsigned want = 0; for (int k = 0; k < 3; ++k) want |= 1u << ((root + steps[(d + 2 * k) % 7]) % 12);
        number += (set & want) != want || (bass && c.note[0] % 12 != (root + steps[d]) % 12);
        if (isBlack) { const P::Chord w = P::chordFor(key - 1, root, scale, size, voicing, bass, nullptr); unsigned ws = 0; for (int k = w.upper(); k < w.n; ++k) ws |= 1u << (w.note[k] % 12); black += (set & ws) != ws || __builtin_popcount(set) != __builtin_popcount(ws) + 1; }
      }
    }
  }
  t.expect(wrong == 0, "every note is in the key, for all 24 keys and all 128 MIDI notes", fmt("%ld key presses, %ld wrong notes", presses, wrong));
  t.expect(number == 0, "C to B play chords 1 to 7, with the right bass note", fmt("%ld wrong", number));
  t.expect(black == 0, "black keys add exactly one note to the white key on their left", fmt("%ld wrong", black));
  t.expect(shape == 0, "right number of notes, no doubles, none extremely high or low", fmt("%ld wrong", shape));
  auto travel = [](int voicing) { int sum = 0; P::Chord last; bool have = false; for (int key : {60, 69, 65, 67, 60, 64, 65, 62, 67, 60}) { const P::Chord c = P::chordFor(key, 0, 0, 0, voicing, false, have ? &last : nullptr); if (have) for (int i = 0; i < c.n; ++i) sum += std::abs(c.note[i] - last.note[i]); last = c; have = true; } return sum; };
  t.expect(travel(P::kSmooth) * 2 < travel(P::kClose), "Smooth moves less than half as far as Close", fmt("%d semitones against %d", travel(P::kSmooth), travel(P::kClose)));
}

static void theSound(Bench& t) {
  // Listen to what comes out, in all 24 keys and all four sounds, one semitone at a time.
  double quietest = 1e9, stray = 0;
  for (int sound = 0; sound < 4; ++sound) for (int root = 0; root < 12; ++root) for (int scale = 0; scale < 2; ++scale) {
    Hand h(sound); h.p[P::kKey] = root; h.p[P::kScale] = scale; h.p[P::kWidth] = 0; h.p[P::kBright] = 30;
    const int key = 60 + (root * 5 + scale) % 12; const P::Chord c = P::chordFor(key, root, scale, 0, P::kSmooth, true, nullptr);
    const Audio o = h.play(1.1, {{0, Ev::On, key}}); std::vector<double> x(o[0].begin() + 2205, o[0].begin() + 2205 + 44100);
    for (size_t i = 0; i < x.size(); ++i) x[i] *= 1 - std::cos(2 * gs::kPi * i / x.size());      // so neighbouring notes do not smear together
    double weakest = 1e9; for (int k = 1; k < c.n; ++k) weakest = std::min(weakest, noteLevel(x, c.note[k], 4));
    // Up to where overtones begin, nothing else may be sounding.
    for (int n = c.note[1] - 4; n < c.note[1] + 12; ++n) { bool ours = false; for (int k = 0; k < c.n; ++k) ours |= (n - c.note[k]) % 12 == 0 || n - c.note[k] == 19 || n - c.note[k] == 28 || n - c.note[k] == 31; if (!ours) stray = std::max(stray, noteLevel(x, n, 1) / weakest); }
    quietest = std::min(quietest, weakest);
  }
  t.expect(quietest > 0.01 && stray < 0.1, "the sound really has those notes, and no others", fmt("weakest chord note %.0f dB, loudest stray %.0f dB below it", toDb(quietest), -toDb(stray)));

  { Hand h; h.p[P::kWidth] = 0; Audio o = h.play(1, {{0, Ev::On, 60}}); double diff = 0; for (size_t i = 0; i < o[0].size(); ++i) diff = std::max(diff, std::abs(o[0][i] - o[1][i]));
    bool wide = true; for (int s = 0; s < 4; ++s) { Hand w(s); w.p[P::kWidth] = 100; Audio q = w.play(1, {{0, Ev::On, 60}}); double side = 0; for (size_t i = 0; i < q[0].size(); ++i) side += std::pow(q[0][i] - q[1][i], 2); wide &= std::sqrt(side / q[0].size()) > 0.02; }
    t.expect(diff < 1e-12 && wide, "width goes from exactly mono to properly wide, in every sound"); }

  { Hand h(P::kGlass); h.p[P::kStrum] = 80; h.p[P::kVoicing] = P::kClose; h.p[P::kBass] = 0;
    const Audio o = h.play(0.3, {{0, Ev::On, 60}}); const double early = toneLevel(o[0], hzOf(67), 44100, 2205, 6615), late = toneLevel(o[0], hzOf(67), 44100, 8000, 12410);
    t.expect(late > 0.02 && late > early * 4, "strum brings the notes in one after another", fmt("top note %.0f dB, then %.0f dB", toDb(early), toDb(late)));
    Hand q(P::kPad); q.p[P::kStrum] = 80; const Audio s = q.play(2, {{0, Ev::On, 60}, {0.05, Ev::Off, 60}}); t.expect(q.d.busyVoices() == 0 && tailOf(s) < 1e-5, "letting go in the middle of a strum leaves nothing behind"); }

  double lo = 1e9, hi = 0; Run r; r.bpm = 120; for (int i = 0; i < 4; ++i) r.notes.push_back({i * 2.0, 1.9, (const int[]){60, 69, 65, 67}[i]});
  for (int i = 0; i < int(std::size(P::kPresets)); ++i) { const double v = loudest(run<P>(silence(2, 4, 44100), preset<P>(i), r)); lo = std::min(lo, v); hi = std::max(hi, v); }
  t.expect(toDb(hi / lo) < 4, "presets are close to each other in loudness", fmt("loudest moments from %.1f to %.1f dBFS", toDb(lo), toDb(hi)));
}

static void theHazards(Bench& t) {
  { // Many keys at once.
    double over = 0, top = 0, left = 0; int voices = 0, stuck = 0;
    for (int sound = 0; sound < 4; ++sound) for (double level : {-9., 0.}) {       // -9 leaves the peak catcher out of it
      Hand one(sound); one.p[P::kOutput] = level; one.p[P::kSize] = 2; const double single = loudest(one.play(1, {{0, Ev::On, 60, 1.0}}));
      Hand h(sound); h.p[P::kOutput] = level; h.p[P::kSize] = 2; auto ev = keys(0, Ev::On, 0, 127); for (auto& e : ev) e.value = 1; add(ev, keys(1.5, Ev::Off, 0, 127));
      const Audio o = h.play(3, ev); over = std::max(over, loudest(o) / single); top = std::max(top, peak(o)); left = std::max(left, tailOf(o)); voices = std::max(voices, h.most); stuck += h.d.heldVoices();
    }
    t.expect(over < gs::dbToGain(3) && top <= 0.9 + 1e-9 && voices <= P::kVoices, "all 128 keys held at once is hardly louder than one hard chord", fmt("%+.1f dB, peak %.1f dB, %d voices", toDb(over), toDb(top), voices));
    t.expect(left < 1e-5 && stuck == 0, "and all of them stop when let go");
  }
  { // Extreme brightness, at the highest volume.
    double harsh = 0, jump = 0, whistle = 0, top = 0;
    for (int sound = 0; sound < 4; ++sound) for (int key : {36, 60, 84, 119}) {
      Hand a(sound), b(sound); a.p[P::kOutput] = b.p[P::kOutput] = 0; b.p[P::kBright] = 100; b.p[P::kAttack] = 1;
      const Audio x = a.play(1, {{0, Ev::On, key}}), y = b.play(1, {{0, Ev::On, key}});
      jump = std::max(jump, loudest(y) / loudest(x)); harsh = std::max(harsh, rms(above(y, 5000)) / rms(y)); top = std::max(top, peak(y));
      Hand c(sound); c.p[P::kBright] = 100; c.p[P::kBass] = 0; c.p[P::kAttack] = 100; const int lowest = P::chordFor(key, 0, 0, 0, P::kSmooth, false, nullptr).note[0];
      const Audio z = c.play(1, {{0, Ev::On, key}}); if (lowest > 80) whistle = std::max(whistle, rms(below(z, 300)) / rms(z));
    }
    t.expect(jump < gs::dbToGain(3) && top <= 0.9 + 1e-9, "full brightness adds almost no loudness", fmt("%+.1f dB against the default", toDb(jump)));
    t.expect(harsh < 0.4, "full brightness never screams", fmt("everything above 5 kHz is %.1f dB under the whole", -toDb(harsh)));
    t.expect(whistle < 0.01, "the highest chords have no false tones under them", fmt("%.0f dB", toDb(whistle)));
    double ring = 0;       // a ringing filter lifts one overtone well above the natural slope of the sound
    for (int sound = 0; sound < 3; ++sound) for (double v = 0; v <= 100; v += 12.5) {
      Hand h(sound); h.p[P::kBright] = v; h.p[P::kBass] = 0; const Audio o = h.play(0.5, {{0, Ev::On, 48}}); const P::Chord c = P::chordFor(48, 0, 0, 0, P::kSmooth, false, nullptr);
      for (size_t from = 882; from < 17000; from += 4410) { double base = 0; for (int k = 0; k < c.n; ++k) base = std::max(base, toneLevel(o[0], hzOf(c.note[k]), 44100, from, from + 4410)); for (int x = 2; x < 80; x += 1 + x / 8) ring = std::max(ring, x * toneLevel(o[0], hzOf(c.note[0]) * x, 44100, from, from + 4410) / base); }
    }
    t.expect(ring < 5, "no filter ever rings, at any brightness", fmt("no overtone more than %.1f dB over a plain saw's, beating included", toDb(ring)));
    double spike = 0; for (int sound = 0; sound < 4; ++sound) { auto p = defaults<P>(); p[P::kSound] = sound; Run r; r.block = 64; r.bpm = 120; r.notes = {{0, 4, 60}}; double most = 0; for (double v : {0., 25., 50., 75., 100.}) { p[P::kBright] = v; most = std::max(most, peak(run<P>(silence(2, 2, 44100), p, r))); } int n = 0; r.automate = [&](double, std::vector<double>& q) { q[P::kBright] = (n++ / 8) % 2 ? 100 : 0; }; spike = std::max(spike, peak(run<P>(silence(2, 2, 44100), p, r)) / most); }
    t.expect(spike < 1.26, "slamming Brightness up and down does not spike", fmt("%+.1f dB against holding it still", toDb(spike)));
  }
  { // Playback stopping, without the note-off ever coming.
    double left = 0; int stuck = 0; for (int sound = 0; sound < 4; ++sound) { Hand h(sound); h.p[P::kStrum] = 80; h.play(0.2, {{0, Ev::On, 60}, {0.01, Ev::On, 64}, {0.05, Ev::Control, 64, 1}}); h.playing = false; left = std::max(left, tailOf(h.play(1))); stuck += h.d.busyVoices(); }
    t.expect(left < 1e-5 && stuck == 0, "stopping the song ends every note it was holding", fmt("%.0f dB, %d voices left", toDb(left), stuck));
    Hand j(P::kPad); j.play(0.5, {{0, Ev::On, 60}}); j.beat = 64; const Audio o = j.play(1, {{0, Ev::On, 65}});
    t.expect(j.d.heldVoices() == 4 && rms(o) > 0.02, "jumping to another part ends the old notes and keeps the new one");
    Hand live(P::kPad); live.playing = false; const double before = rms(live.play(1, {{0, Ev::On, 60}}), 22050); const double still = rms(live.play(1)); live.playing = true; const double through = rms(live.play(1)); const double after = tailOf(live.play(1, {{0, Ev::Off, 60}}));
    t.expect(before > 0.05 && still > 0.05 && through > 0.05 && after < 1e-5, "live playing works with the song stopped, and carries on when it starts");
    Hand over(P::kPad); over.playing = false; over.play(0.5, {{0, Ev::On, 60}}); over.playing = true; over.play(0.5, {{0, Ev::On, 65}}); over.playing = false; const double mine = tailOf(over.play(2));
    t.expect(mine > 0.03 && over.d.heldVoices() == 4, "stopping ends the song's notes but not a chord you began yourself while it was stopped");
  }
  { // Every choice changed under a held chord.
    double moved = 0; int stuck = 0; double left = 0;
    for (int which : {P::kKey, P::kScale, P::kSound, P::kSize, P::kVoicing, P::kStrum, P::kBass}) for (double v : {P::kParams[which].min, P::kParams[which].max}) {
      Hand a, b; a.play(0.5, {{0, Ev::On, 64}}); b.play(0.5, {{0, Ev::On, 64}}); b.p[which] = v; Audio x = a.play(1), y = b.play(1); mix(x, y, -1); moved = std::max(moved, peak(x));
      left = std::max(left, tailOf(b.play(1, {{0, Ev::Off, 64}}))); stuck += b.d.busyVoices();
    }
    t.expect(moved < 1e-9, "changing key, scale or sound under a held chord does not disturb it");
    t.expect(stuck == 0 && left < 1e-5, "and that chord still stops when you let go", fmt("%d voices left", stuck));
  }
  { // The same key hammered, with a long release so that a pile-up would show.
    double over = 0, left = 0; int voices = 0;
    for (int sound = 0; sound < 4; ++sound) {
      Hand one(sound), h(sound); one.p[P::kRelease] = h.p[P::kRelease] = 3000; const double single = loudest(one.play(1, {{0, Ev::On, 60}}));
      std::vector<Hand::At> ev; for (int i = 0; i < 100; ++i) { ev.push_back({i * 0.02, Ev::On, 60}); if (i % 3) ev.push_back({i * 0.02 + 0.01, Ev::Off, 60}); } ev.push_back({2.0, Ev::Off, 60});
      over = std::max(over, loudest(h.play(2.1, ev)) / single); voices = std::max(voices, h.most); left = std::max(left, tailOf(h.play(6)));
    }
    // A pluck fades within the 200 ms measured, so a stream of fresh ones is fairly a little louder than one.
    t.expect(over < gs::dbToGain(3) && voices <= 8 && left < 1e-5, "hammering one key 50 times a second never piles up", fmt("%+.1f dB, %d voices at most", toDb(over), voices));
  }
  { // More notes than voices: the newest chord must still sound, and nothing may click or hang.
    Hand h(P::kGlass); h.p[P::kSize] = 2; h.p[P::kVoicing] = P::kClose; h.p[P::kBass] = 0; std::vector<Hand::At> ev; for (int i = 0; i < 14; ++i) ev.push_back({i * 0.1, Ev::On, (const int[]){48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 72}[i]});
    const Audio o = h.play(2.4, ev); const P::Chord c = P::chordFor(72, 0, 0, 2, P::kClose, false, nullptr); double weakest = 1e9; for (int k = 0; k < c.n; ++k) weakest = std::min(weakest, toneLevel(o[0], hzOf(c.note[k]), 44100, 61740, 83790));
    const int full = h.most; const Audio e = h.play(2, keys(0, Ev::Off, 0, 127));
    t.expect(full == P::kVoices && weakest > 0.005 && h.d.busyVoices() == 0 && tailOf(e) < 1e-5, "with more notes than voices, the newest chord is heard and nothing hangs", fmt("%d voices, its weakest note %.0f dB", full, toDb(weakest)));
  }
  { // Clicks. On a dark sound a click is the only thing up high, so compare with a chord starting gently.
    double worst = 0; const char* where = "";
    for (int sound = 0; sound < 4; ++sound) {
      auto dark = [&] { auto h = std::make_unique<Hand>(sound); h->p[P::kBright] = 0; h->p[P::kAttack] = 60; h->p[P::kRelease] = 200; return h; };
      auto ref = dark(); std::vector<Hand::At> chords; for (int i = 0; i < 4; ++i) chords.push_back({0, Ev::On, 60 + i * 2 + (i == 3)}); const double base = peak(above(ref->play(1, chords), 6000));
      auto check = [&](const Audio& o, const char* name, double plain = 0) { const double c = peak(above(o, 6000)) / std::max(plain > 0 ? plain : base, 3e-4); if (c > worst) { worst = c; where = name; } };
      { auto h = dark(); std::vector<Hand::At> ev; for (int i = 0; i < 12; ++i) ev.push_back({i * 0.083, Ev::On, 60}); check(h->play(1.5, ev), "retriggering"); }
      { auto h = dark(); h->p[P::kSize] = 2; std::vector<Hand::At> ev; for (int i = 0; i < 24; ++i) ev.push_back({i * 0.053, Ev::On, 48 + i});
        double plain = 0; for (int i = 0; i < 24; ++i) { auto one = dark(); one->p[P::kSize] = 2; plain = std::max(plain, peak(above(one->play(0.4, {{0, Ev::On, 48 + i}}), 6000))); }
        check(h->play(1.5, ev), "stealing voices", plain); }
      { auto h = dark(); Audio o = h->play(0.5, chords); h->playing = false; const Audio q = h->play(0.5); for (int c = 0; c < 2; ++c) o[c].insert(o[c].end(), q[c].begin(), q[c].end()); check(o, "stopping"); }
      { auto h = dark(); std::vector<Hand::At> ev = chords; ev.push_back({0.5, Ev::Control, 120, 0}); check(h->play(1, ev), "all sound off"); }
      { auto h = dark(); h->p[P::kRelease] = 20; std::vector<Hand::At> ev = chords; for (auto c : chords) ev.push_back({0.5, Ev::Off, c.note}); check(h->play(1, ev), "the shortest release"); }
    }
    t.expect(worst < 2, "no clicks from retriggering, stealing, stopping or letting go", fmt("at worst %.1f times a plain chord, %s", worst, where));
  }
  { Hand h(P::kPad); h.play(0.6, {{0, Ev::Control, 64, 1}, {0.1, Ev::On, 60}, {0.3, Ev::Off, 60}}); const double held = rms(h.play(1)); const double up = tailOf(h.play(1, {{0, Ev::Control, 64, 0}}));
    h.play(0.5, {{0, Ev::On, 60}, {0.1, Ev::On, 64}}); const double off = tailOf(h.play(1, {{0, Ev::Control, 123, 0}}));
    t.expect(held > 0.05 && up < 1e-5 && off < 1e-5, "the pedal holds a chord and lets it go, and All notes off works"); }
  { // Everything at once: random keys, missing note-offs, knobs, presets, stops and jumps. Then one stop.
    std::mt19937 rng(11); auto pick = [&](int n) { return int(rng() % unsigned(n)); }; double top = 0, left = 0; int stuck = 0; bool ok = true;
    for (int round = 0; round < 12; ++round) {
      Hand h(round % 4); h.p[P::kOutput] = 0;
      for (int i = 0; i < 40; ++i) {
        if (pick(4) == 0) h.p = preset<P>(pick(int(std::size(P::kPresets)))); else { const int k = pick(P::kNumParams); auto& q = P::kParams[k]; const double x = pick(5) / 4.0; h.p[k] = q.kind == gs::Param::Knob ? q.min + x * (q.max - q.min) : std::round(q.min + x * (q.max - q.min)); }
        if (pick(8) == 0) h.playing = !h.playing;
        if (pick(8) == 0) h.beat = pick(64);
        std::vector<Hand::At> ev; for (int k = pick(12); k > 0; --k) { const int e = pick(10); ev.push_back({pick(100) * 0.001, e < 6 ? Ev::On : e < 8 ? Ev::Off : e < 9 ? Ev::Bend : Ev::Control, e == 9 ? 64 : 30 + pick(70), e == 8 ? pick(3) - 1.0 : pick(101) / 100.0}); }
        const Audio o = h.play(0.1, ev); top = std::max(top, peak(o)); ok &= finite(o);
      }
      // Let go of live keys, and stop the song for the rest.
      h.p[P::kRelease] = 3000; auto ev = keys(0, Ev::Off, 0, 127); ev.push_back({0, Ev::Control, 64, 0}); h.playing = false; left = std::max(left, tailOf(h.play(7, ev))); stuck += h.d.busyVoices();
    }
    t.expect(ok && top <= 0.9 + 1e-9 && left < 1e-6 && stuck == 0, "random playing, knobs, stops and jumps never spike or leave a note behind", fmt("peak %.1f dB, %d voices left", toDb(top), stuck));
  }
}

static void pluginTests(Bench& t) { theChords(t); theSound(t); theHazards(t); }
static void pluginDemos(Bench&) {}
