#pragma once
using P = DottoDSP;

// Level of a steady tone in a short window around a song position, 0..1.
static double levelAt(const Audio& a, double beat, double bpm, double sr, double ref) {
  const size_t c = size_t(beat * 60 / bpm * sr); return rms(a, c > 200 ? c - 200 : 0, c + 200) / ref;
}

static void pluginTests(Bench& t) {
  const double sr = 44100, bpm = 120; Run r; r.bpm = bpm;
  const Audio tone = sine(441, 4, sr); const double ref = rms(tone);
  auto p = defaults<P>();
  {
    Audio o = run<P>(tone, p, r); double lo = 0, hi = 1;
    for (int b = 1; b < 7; ++b) { lo = std::max(lo, levelAt(o, b + 0.05, bpm, sr, ref)); hi = std::min(hi, levelAt(o, b + 0.93, bpm, sr, ref)); }
    t.expect(lo < 0.02 && hi > 0.97, "ducks on every beat and comes all the way back", fmt("%.0f dB on the beat, %.1f dB before the next", toDb(lo), toDb(hi)));
  }
  { auto q = p; q[P::kDepth] = 0; Audio o = run<P>(tone, q, r); mix(o, tone, -1); t.expect(peak(o) < 1e-9, "depth 0 leaves the sound untouched"); }
  { Run s = r; s.playing = false; Audio o = run<P>(tone, p, s); mix(o, tone, -1); t.expect(peak(o) < 1e-9, "leaves the sound alone while the song is stopped"); }
  {
    Audio low = sine(110, 4, sr), o; double step = 0, clean = biggestStep(low);
    for (auto& q : P::kPresets) step = std::max(step, biggestStep(run<P>(low, std::vector<double>(std::begin(q.values), std::end(q.values)), r)));
    t.expect(step < clean * 2.2, "no clicks in any preset", fmt("largest jump %.4f, plain tone %.4f", step, clean));
  }
  {
    auto q = p; q[P::kLowsOnly] = 1; q[P::kSplit] = 200;
    const double hi = levelAt(run<P>(sine(6000, 4, sr), q, r), 3.05, bpm, sr, ref), lo = levelAt(run<P>(sine(50, 4, sr), q, r), 3.05, bpm, sr, ref);
    t.expect(hi > 0.95 && lo < 0.35, "lows only ducks the bass and keeps the highs", fmt("50 Hz %.0f dB, 6 kHz %.1f dB", toDb(lo), toDb(hi)));
  }
  {
    // A song looping, first with the kick rendered ahead of the bass, then behind it.
    auto src = p, dst = p; src[P::kMode] = P::kImTheKick; dst[P::kMode] = P::kFollowKick;
    const Audio kick = kickLoop(8, bpm, sr, 1.5);          // hits at 0, 1.5, 3, 4.5 ... so timing alone can't fake it
    auto check = [&](const Audio& o) { double lo = 0, hi = 1; for (double b = 1.5; b < 7.5; b += 1.5) { lo = std::max(lo, levelAt(o, b + 0.05, bpm, sr, ref)); hi = std::min(hi, levelAt(o, b + 1.2, bpm, sr, ref)); } return lo < 0.05 && hi > 0.97; };
    auto& bus = dotto::KickBus::get();
    bus.clear(); Audio k = run<P>(kick, src, r); Audio a = run<P>(tone, dst, r);
    mix(k, kick, -1); t.expect(peak(k) == 0, "I'm the kick passes the kick through untouched");
    t.expect(check(a), "follows an off-grid kick on another track");
    { const double b = bus.latest(0, 2.0, 1.0); t.expect(std::abs(b - 1.5) * 60 / bpm < 0.004, "hears the hit in the right place", fmt("off by %.1f ms", (b - 1.5) * 60000 / bpm)); }

    bus.clear(); auto s = std::make_unique<P>(), d = std::make_unique<P>(); s->reset(sr, 512); d->reset(sr, 512);
    stream(*d, tone, dst, r); stream(*s, kick, src, r);
    t.expect(check(stream(*d, tone, dst, r)), "follows from the second pass when the kick track is played late");

    stream(*s, kickLoop(8, bpm, sr, 4), src, r);
    t.expect(bus.latest(0, 2.0, 1.0) == dotto::KickBus::kNone && bus.latest(0, 4.1, 0.5) != dotto::KickBus::kNone, "forgets hits you deleted");
    auto other = dst; other[P::kChannel] = 1; Audio o = run<P>(tone, other, r); mix(o, tone, -1);
    t.expect(peak(o) < 1e-9, "links do not leak into each other");
    int n = 0; double seen = -1; bus.clear(); Audio loop = kickLoop(8, bpm, sr); run<P>(loop, src, r);
    for (double b = 0; b < 8; b += 0.01) { const double h = bus.latest(0, b, 0.5); if (h != dotto::KickBus::kNone && h != seen) { ++n; seen = h; } }
    t.expect(n >= 7 && n <= 8, "counts each kick once", fmt("%d of 8, the first may be missed at song start", n));
    bus.clear(); Audio hats = hatLoop(8, bpm, sr); run<P>(hats, src, r); int extra = 0; for (double b = 0; b < 8; b += 0.05) extra += bus.latest(0, b, 0.05) != dotto::KickBus::kNone;
    t.expect(extra == 0, "ignores hi-hats"); bus.clear();
  }
}

static void pluginDemos(Bench& t) {
  const double sr = 44100, bpm = 128; Run r; r.bpm = bpm; const double beats = 16;
  const Audio music = chordLoop(beats, bpm, sr, 0.075); Audio drums = kickLoop(beats, bpm, sr, 1, 0.7); mix(drums, hatLoop(beats, bpm, sr));
  Audio dry = music; mix(dry, drums); t.demo("Dotto - 0 without", dry, sr);
  for (int i : {0, 1, 2, 4}) { Audio o = run<P>(music, preset<P>(i), r); mix(o, drums); t.demo(fmt("Dotto - %s", P::kPresets[i].name), o, sr); }
}
