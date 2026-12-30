#pragma once
using H = HalfSpeedDSP;

// Plays audio with a song position chosen by the test, asked for once per block.
struct Song { double sr = 44100; int block = 64; std::function<gs::Transport(size_t pos, std::vector<double>& params)> at; };
static Audio play(H& d, const Audio& in, std::vector<double> p, const Song& s) {
  Audio out = in;
  for (size_t pos = 0; pos < in[0].size();) {
    const int n = int(std::min(size_t(s.block), in[0].size() - pos)); const auto t = s.at(pos, p);
    const double* ip[2] = {in[0].data() + pos, in[1].data() + pos}; double* op[2] = {out[0].data() + pos, out[1].data() + pos};
    gs::Block b{ip, op, 2, n, p.data(), t, nullptr, 0}; gNoAlloc = true; d.process(b); gNoAlloc = false; pos += size_t(n);
  }
  return out;
}
static Audio play(const Audio& in, const std::vector<double>& p, const Song& s) { auto d = std::make_unique<H>(); d->reset(s.sr, s.block); return play(*d, in, p, s); }
// Click meter: the loudest thing above 3 kHz. The test tones sit below 250 Hz, so whatever is left up there is a click.
static double clicks(const Audio& a, double sr, size_t from = 0) {
  double m = 0;
  for (auto& c : a) { gs::SVF f[2]; for (auto& q : f) { q.set(3000, 0.7071, sr); q.s2 = c[0]; } f[1].s2 = 0;
    for (size_t i = 0; i < c.size(); ++i) { const double v = f[1].tick(f[0].tick(c[i]).high).high; if (i >= from) m = std::max(m, std::abs(v)); } }
  return m;
}
static double peakFrom(const Audio& a, size_t from, size_t to = SIZE_MAX) { double m = 0; for (auto& c : a) for (size_t i = from; i < std::min(to, c.size()); ++i) m = std::max(m, std::abs(c[i])); return m; }
static double diff(Audio a, const Audio& b) { mix(a, b, -1); return peak(a); }

static void pluginTests(Bench& t) {
  const double sr = 44100, bpm = 120, spb = sr * 60 / bpm;           // 22050 samples per beat, 88200 per bar
  const auto p = defaults<H>(); Run r; r.bpm = bpm;
  auto moving = [&](double from = 0) { return [=](size_t pos, std::vector<double>&) { return gs::Transport{bpm, from + pos / spb, true}; }; };

  // ---- The job ----
  for (int q = 0; q < 2; ++q) {
    const Audio in = sine(440, 4, sr); auto s = p; s[H::kSpeed] = q; const Audio o = run<H>(in, s, r); const double want = q ? 110 : 220; double lo = 1, leak = 0;
    for (int bar = 0; bar < 2; ++bar) { const size_t a = size_t(bar * 88200 + 8820), b = a + 66150; lo = std::min(lo, toneLevel(o[0], want, sr, a, b)); leak = std::max({leak, toneLevel(o[0], 440, sr, a, b), toneLevel(o[0], q ? 220 : 110, sr, a, b)}); }
    t.expect(lo > 0.498 && lo < 0.502 && leak < 0.0005, q ? "quarter speed turns 440 Hz into 110 Hz" : "half speed turns 440 Hz into 220 Hz", fmt("level %+.2f dB, anything else %.0f dB", toDb(lo / 0.5), toDb(leak / 0.5)));
  }
  {
    // A tick on every eighth note. In each bar the ticks from the first half must land twice as far apart, and none from the second half.
    Audio in = silence(2, 6, sr); for (int i = 1; i < 24; ++i) for (int k = 0; k < 40; ++k) for (auto& c : in) c[size_t(i * spb / 2) + k] = 0.5 * std::sin(gs::kPi * k / 40) * (i % 8 < 4 ? 1 : 0.5);
    const Audio o = run<H>(in, p, r); double off = 0; bool good = true;
    for (int bar = 0; bar < 3; ++bar) for (int j = 1; j < 4; ++j) { const size_t due = size_t(bar * 4 * spb + j * spb); size_t at = 0; double m = 0; for (size_t i = due - 5000; i < due + 5000; ++i) if (std::abs(o[0][i]) > m) { m = std::abs(o[0][i]); at = i; } good &= m > 0.45; off = std::max(off, std::abs(double(at) - 40 - double(due)) / sr * 1000); }
    t.expect(good && off < 1, "each cycle starts on the bar and stretches its first half", fmt("worst timing error %.2f ms", off));
  }
  {
    const Audio x = noise(4, sr, 0.9); auto dry = p; dry[H::kMix] = 0; auto offp = p; offp[H::kOn] = 0; offp[H::kOutput] = -12; offp[H::kTone] = 500; Run s = r; s.playing = false; auto any = p; any[H::kOutput] = -12; any[H::kHighs] = 50;
    t.expect(diff(run<H>(x, dry, r), x) == 0, "mix 0% is exactly the sound going in");
    t.expect(diff(run<H>(x, offp, r), x) == 0, "switched off is exactly the sound going in");
    t.expect(diff(run<H>(x, any, s), x) == 0, "a stopped song is exactly the sound going in");
  }
  {
    auto s = p; s[H::kHighs] = 100; const Audio hi = run<H>(sine(9000, 4, sr), s, r), lo = run<H>(sine(300, 4, sr), s, r);
    const double h = toneLevel(hi[0], 9000, sr, 100000, 160000) / 0.5, l = toneLevel(lo[0], 150, sr, 100000, 160000) / 0.5, slow = toneLevel(hi[0], 4500, sr, 100000, 160000) / 0.5;
    t.expect(h > 0.85 && l > 0.98 && slow < h, "keep highs leaves the treble at full speed and still slows the rest", fmt("9 kHz %+.1f dB, 300 Hz slowed %+.1f dB", toDb(h), toDb(l)));
    s = p; s[H::kTone] = 500; const double dark = toneLevel(run<H>(sine(4000, 4, sr), s, r)[0], 2000, sr, 100000, 160000) / 0.5; double most = 0;
    for (double f : {200., 400., 600., 800., 1000., 1400.}) most = std::max(most, toneLevel(run<H>(sine(f, 4, sr), s, r)[0], f / 2, sr, 100000, 160000) / 0.5);
    t.expect(dark < 0.08 && most < 1.001, "tone darkens and never boosts", fmt("2 kHz %.0f dB, loudest %+.2f dB", toDb(dark), toDb(most)));
  }

  // ---- Song position ----
  {
    const Audio x = chordLoop(16, bpm, sr); const Song normal{sr, 256, moving()};
    Song stuck = normal; stuck.at = [&](size_t, std::vector<double>&) { return gs::Transport{bpm, 0, true}; };
    Song lost = normal; lost.at = [&](size_t, std::vector<double>&) { return gs::Transport{0, NAN, true}; };
    Song coarse = normal; coarse.at = [&](size_t pos, std::vector<double>&) { return gs::Transport{bpm, double(pos / 2048 * 2048) / spb, true}; };
    const Audio o = play(x, p, normal);
    t.expect(diff(play(x, p, stuck), o) < 1e-9, "a song position stuck at 0 still gives the same result");
    t.expect(diff(play(x, p, lost), o) < 1e-9, "no tempo or position from the host falls back to Manual tempo");
    t.expect(diff(play(x, p, coarse), o) < 1e-9, "a song position that only updates now and then gives the same result");
    auto m = p; m[H::kSource] = 1; m[H::kTempo] = 60; m[H::kCycle] = 1; t.expect(diff(play(x, m, normal), o) < 1e-9, "manual tempo sets the cycle length");
  }
  {
    // Jumps, a loop and a stop, all in one pass, with every setting on a buffer size of its own.
    const Audio x = chordLoop(16, bpm, sr); double worst = 0;
    for (int i = 0; i < int(std::size(H::kPresets)); ++i) { Audio ref; for (int bl : {1, 32, 2048}) { Song s{sr, bl, [&](size_t pos, std::vector<double>&) { const double b = pos / spb; const size_t part = pos / 65536; return gs::Transport{bpm, part == 1 ? b + 7.3 : part == 3 ? b - 2 : b, part != 2}; }}; Audio o = play(x, preset<H>(i), s); if (ref.empty()) ref = o; else worst = std::max(worst, diff(o, ref)); } }
    t.expect(worst < 1e-6, "same result at any buffer size, with jumps, a loop and a stop", fmt("largest difference %.0f dB", toDb(worst)));
  }

  // ---- Clicks ----
  const Audio low = sine(110, 12, sr); const double clean = clicks(low, sr, 2000);
  Audio cut = low; for (auto& c : cut) for (size_t i = 100000; i < c.size(); ++i) c[i] = low[0][i - 200];   // a hard edit, to prove the meter works
  const double hard = clicks(cut, sr, 2000), limit = 0.5 * gs::dbToGain(-54);
  t.expect(hard > 8 * limit, "the click meter hears a hard cut", fmt("%.0f dB against a limit of %.0f dB (plain tone %.0f dB)", toDb(hard / 0.5), toDb(limit / 0.5), toDb(clean / 0.5)));
  auto report = [&](double m) { return fmt("loudest click %.0f dB below the sound, a hard cut is %.0f dB", -toDb(m / 0.5), -toDb(hard / 0.5)); };
  const double lowFade = H::kParams[H::kFade].min;
  auto everything = [&](const std::function<double(const std::vector<double>&)>& f) { double m = 0; for (double fade : {lowFade, 8., 50.}) for (int c = 0; c < 5; ++c) for (int s = 0; s < 2; ++s) { auto q = p; q[H::kFade] = fade; q[H::kCycle] = c; q[H::kSpeed] = s; m = std::max(m, f(q)); } return m; };
  { const double m = everything([&](auto& q) { double k = 0; for (double tempo : {93.7, 171.3}) { Run s = r; s.bpm = tempo; k = std::max(k, clicks(run<H>(low, q, s), sr, 2000)); } return k; }); t.expect(m < limit, "no clicks at cycle restarts, at any cycle, speed or fade", report(m)); }
  { const double m = everything([&](auto& q) { Song s{sr, 64, [&](size_t pos, std::vector<double>&) { const size_t n = pos / 14080; return gs::Transport{bpm, pos / spb + double(n * 37 % 23) * 0.77, true}; }}; return clicks(play(low, q, s), sr, 2000); }); t.expect(m < limit, "no clicks when the song jumps", report(m)); }
  { const double m = everything([&](auto& q) { Song s{sr, 64, [&](size_t pos, std::vector<double>&) { return gs::Transport{bpm, 3 + std::fmod(pos / spb, 1.37), true}; }}; return clicks(play(low, q, s), sr, 2000); }); t.expect(m < limit, "no clicks when a section loops", report(m)); }
  { const double m = everything([&](auto& q) { Song s{sr, 64, [&](size_t pos, std::vector<double>& v) { v[H::kOn] = pos / 9024 % 2; return gs::Transport{bpm, pos / spb, true}; }}; return clicks(play(low, q, s), sr, 2000); }); t.expect(m < limit, "no clicks when switching on and off mid-cycle", report(m)); }
  { const double m = everything([&](auto& q) { Song s{sr, 64, [&](size_t pos, std::vector<double>&) { return gs::Transport{bpm, pos / spb, pos / 11008 % 3 != 2}; }}; return clicks(play(low, q, s), sr, 2000); }); t.expect(m < limit, "no clicks when the song stops and starts", report(m)); }
  { const double m = everything([&](auto& q) { Song s{sr, 64, [&](size_t pos, std::vector<double>& v) { const int n = int(pos / 9024); v[H::kSpeed] = n % 2; v[H::kCycle] = (n / 2 * 3) % 5; return gs::Transport{bpm, pos / spb, true}; }}; return clicks(play(low, q, s), sr, 2000); }); t.expect(m < limit, "no clicks when changing cycle or speed mid-cycle", report(m)); }
  { const double m = everything([&](auto& q) { double beat = 0; Song s{sr, 64, [&, beat](size_t pos, std::vector<double>& v) mutable { const double tempo = 90 + 80 * (pos / 20032 % 2); v[H::kSource] = pos / 50048 % 2; v[H::kTempo] = 60 + double(pos / 6016 * 53 % 140); const gs::Transport x{tempo, beat, true}; beat += 64 * tempo / 60 / sr; return x; }}; return clicks(play(low, q, s), sr, 2000); }); t.expect(m < limit, "no clicks when the tempo changes", report(m)); }
  { // The nastiest case: something changes on every single buffer.
    const double m = everything([&](auto& q) { Song s{sr, 64, [&](size_t pos, std::vector<double>& v) { const int n = int(pos / 64); v[H::kOn] = n % 3 != 0; v[H::kSpeed] = n % 2; return gs::Transport{bpm, n * 1.9, n % 7 != 0}; }}; return clicks(play(low, q, s), sr, 2000); }); t.expect(m < limit, "no clicks when everything changes on every buffer", report(m)); }

  { double k = 0; Song s{sr, 64, [&](size_t pos, std::vector<double>& v) { const int n = int(pos / 5056); v[H::kMix] = n % 2 * 100; v[H::kHighs] = n / 2 % 2 * 100; v[H::kTone] = n % 3 ? 20000 : 500; v[H::kOutput] = n % 5 ? 0 : -24; v[H::kFade] = n % 4 ? 2 : 50; return gs::Transport{bpm, pos / spb, true}; }}; k = clicks(play(low, p, s), sr, 2000); t.expect(k < limit, "no clicks when the other knobs jump from end to end", report(k)); }

  // ---- Old audio ----
  {
    // Loud sound, then the song stops or jumps and nothing more comes in. Silence must follow, whatever is still on the tape.
    const Audio loud = noise(3.3, sr, 0.9), none = silence(2, 12, sr); double stop = 0, gone = 0, jump = 0, back = 0; const size_t grace = size_t(0.0145 * sr);
    everything([&](auto& q) {
      auto d = std::make_unique<H>();
      d->reset(sr, 64); play(*d, loud, q, {sr, 64, moving()}); Song halted{sr, 64, [&](size_t, std::vector<double>&) { return gs::Transport{bpm, 6.6, false}; }};
      stop = std::max(stop, peakFrom(play(*d, silence(2, 0.5, sr), q, halted), grace));
      back = std::max(back, peak(play(*d, none, q, {sr, 64, moving(6.6)})));                               // carry on from where it stopped
      d->reset(sr, 64); play(*d, loud, q, {sr, 64, moving()}); gone = std::max(gone, peakFrom(play(*d, none, q, {sr, 64, moving(0)}), grace));      // back to the top, plugin never told about the stop
      d->reset(sr, 64); play(*d, loud, q, {sr, 64, moving()}); jump = std::max(jump, peakFrom(play(*d, none, q, {sr, 64, moving(9.1)}), grace));
      return 0.0; });
    t.expect(stop == 0, "stopping the song fades the effect out within 15 ms", fmt("then %.0f dB", toDb(stop)));
    t.expect(back == 0, "no old audio plays when the song starts again", fmt("%.0f dB", toDb(back)));
    t.expect(gone == 0 && jump == 0, "no old audio plays after a jump, even if the plugin never saw the stop", fmt("%.0f dB after 15 ms", toDb(std::max(gone, jump))));
    auto d = std::make_unique<H>(); d->reset(sr, 64); play(*d, loud, p, {sr, 64, moving()}); d->reset(sr, 64);
    t.expect(peak(play(*d, none, p, {sr, 64, moving(6.6)})) == 0, "reset wipes the recording");
    auto off = p; off[H::kOn] = 0; off[H::kCycle] = 0; d->reset(sr, 64); play(*d, loud, off, {sr, 64, moving(0.7)});            // ends on beat 7.3; the next cycle starts on 8
    play(*d, silence(2, 0.7, sr), off, {sr, 64, moving(7.3)}); auto on = off; on[H::kOn] = 1;
    t.expect(peak(play(*d, none, on, {sr, 64, moving(8.7)})) == 0, "switching on never plays sound from an earlier cycle");
  }
  {
    // Slower than the recording was built for: 4 bars at 20 BPM would last 48 seconds.
    auto q = p; q[H::kCycle] = 4; Audio in = sine(110, 60, sr); double m = 0, c = 0; bool fine = true;
    for (double tempo : {20., 1., 0.01, 61., 999.}) for (int s = 0; s < 2; ++s) { q[H::kSpeed] = s; Run x = r; x.bpm = tempo; const Audio o = run<H>(in, q, x); fine &= finite(o); m = std::max(m, peakFrom(o, 0)); c = std::max(c, clicks(o, sr, 2000)); }
    t.expect(fine && m < 0.505 && c < limit, "very slow and very fast songs are safe", fmt("peak %+.2f dB, clicks %.0f dB below", toDb(m / 0.5), -toDb(c / 0.5)));
  }

  {
    // The longest recording it has to hold: 4 bars at 60 BPM and 96 kHz. The tone rises over time, so a wrong part of the tape gives a wrong pitch.
    auto q = p; q[H::kCycle] = 4; Run x; x.sr = 96000; x.bpm = 60; Audio in = silence(2, 36, 96000); double ph = 0; for (size_t i = 0; i < in[0].size(); ++i) { ph += (100 + 10 * (i / 96000.0)) / 96000; in[0][i] = in[1][i] = 0.5 * std::sin(2 * gs::kPi * ph); }
    double worst = 0; for (int s = 0; s < 2; ++s) { q[H::kSpeed] = s; const double v = s ? 0.25 : 0.5; const Audio o = run<H>(in, q, x); for (double from : {8., 15., 24., 31.}) { int n = 0; for (size_t i = size_t(from * 96000); i < size_t((from + 0.9) * 96000); ++i) n += o[0][i] < 0 && o[0][i + 1] >= 0; const double c = from >= 16 ? 16 : 0, src = c + (from + 0.45 - c) * v; worst = std::max(worst, std::abs(n / 0.9 - (100 + 10 * src) * v)); } }
    t.expect(worst < 1.6, "the longest cycle at 96 kHz reads the right part of the recording", fmt("pitch within %.1f Hz", worst));
  }

  // ---- Adding up ----
  {
    double most = 0, burst = 0; std::mt19937 rng(3); std::uniform_real_distribution<double> u(0, 1); Audio music = chordLoop(16, bpm, sr); mix(music, kickLoop(16, bpm, sr), 0.6); const double in = peak(music);
    auto loudest = [&](const Audio& o) { double m = 0; for (size_t i = 0; i + 2205 <= o[0].size(); i += 1100) m = std::max(m, rms(o, i, i + 2205)); return m; }; const double ref = loudest(music);
    for (int i = 0; i < 60; ++i) { auto q = p; q[H::kMix] = i < 11 ? i * 10 : 100 * u(rng); q[H::kHighs] = i % 3 ? 100 * u(rng) : 0; q[H::kTone] = i % 2 ? 20000 : 500 + 19500 * u(rng); q[H::kCycle] = i % 5; q[H::kSpeed] = i / 5 % 2; q[H::kFade] = i % 4 ? 8 : 50; const Audio o = run<H>(music, q, r); most = std::max(most, peak(o) / in); burst = std::max(burst, loudest(o) / ref); }
    t.expect(most < gs::dbToGain(1) && burst < gs::dbToGain(1), "slowed and normal sound never add up to more than went in", fmt("peak %+.1f dB, loudest moment %+.1f dB", toDb(most), toDb(burst)));
    // (A slowed kick holds its peak for longer, so a short moment can measure a little louder with no adding up at all.)
    double steady = 0; for (double f : {55., 440., 3000., 4000., 5000., 8000., 15000.}) for (double k : {0., 50., 100.}) for (double m : {50., 100.}) { auto q = p; q[H::kHighs] = k; q[H::kMix] = m; steady = std::max(steady, peak(run<H>(sine(f, 5, sr), q, r)) / 0.5); }
    t.expect(steady < gs::dbToGain(1), "steady tones never get louder, even in the crossfade and at the treble split", fmt("%+.2f dB at most", toDb(steady)));
    Audio hot = music; for (auto& c : hot) for (auto& v : c) v *= 4 / in; double h = 0; for (int i = 0; i < int(std::size(H::kPresets)); ++i) h = std::max(h, peak(run<H>(hot, preset<H>(i), r)) / 4);
    t.expect(h < gs::dbToGain(1), "a sound 12 dB too hot comes out no hotter", fmt("%+.1f dB", toDb(h)));
  }
  {
    Audio x = sine(110, 6, sr); x[0][30000] = NAN; x[1][40000] = INFINITY; x[0][50000] = -1e30; const Audio o = run<H>(x, p, r); double m = peakFrom(o, 0);
    t.expect(finite(o) && m < 0.75, "broken samples become silence, now and when the recording is read back", fmt("peak %.1f dB", toDb(m)));
  }
}

static void pluginDemos(Bench&) {}
