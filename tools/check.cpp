// Runs the shared checks on one plugin, then the plugin's own. Usage: check-<Name> [demo folder]
#include "check.h"
#include "dsp.h"
#include "guard.h"
#include "tests.h"
#include <chrono>
#include <cstdlib>
#include <new>

bool gNoAlloc = false; long gAllocs = 0;
void* operator new(std::size_t n) { if (gNoAlloc) ++gAllocs; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { if (gNoAlloc) ++gAllocs; std::free(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

using D = PluginDSP;
static std::vector<Note> tune(double beats) {
  std::vector<Note> n; static const int k[] = {45, 57, 60, 64, 48, 55, 60, 67, 36, 72};
  for (int i = 0; i * 0.5 < beats; ++i) { n.push_back({i * 0.5, 0.75, k[i % 10], 0.4 + 0.06 * (i % 10)}); n.push_back({i * 0.5, 1.5, k[(i * 3 + 1) % 10], 0.7}); }
  return n;
}
static Audio material(double sr) { Audio a = chordLoop(8, 128, sr); mix(a, kickLoop(8, 128, sr), 0.6); return a; }

int main(int argc, char** argv) {
  Bench t; if (argc > 1) t.demoDir = argv[1];
  constexpr int nP = int(std::size(D::kParams)); constexpr int nPre = int(std::size(D::kPresets));
  puts("Shared checks");

  bool tableOk = nPre >= 1; std::string bad;
  for (auto& p : D::kParams) if (!(p.min < p.max && p.def >= p.min && p.def <= p.max && *p.name && *p.help)) { tableOk = false; bad = p.name; }
  for (auto& q : D::kPresets) for (int i = 0; i < nP; ++i) if (q.values[i] < D::kParams[i].min || q.values[i] > D::kParams[i].max) { tableOk = false; bad = std::string(q.name) + " / " + D::kParams[i].name; }
  t.expect(tableOk, "every knob and preset is in range and has help text", bad);

  std::mt19937 rng(7); std::uniform_real_distribution<double> u(0, 1);
  auto randomise = [&](std::vector<double>& p) { for (int i = 0; i < nP; ++i) { auto& q = D::kParams[i]; const double x = u(rng); double v = q.min + (q.max - q.min) * (x < 0.15 ? 0 : x > 0.85 ? 1 : u(rng)); p[i] = q.kind == gs::Param::Knob ? v : std::round(v); } };

  double worst = 0; bool fin = true; int runs = 0;
  for (double sr : {44100., 48000., 96000.}) for (int bl : {1, 17, 64, 512, 4096}) {
    if (bl == 1 && sr > 45000) continue;
    Run r; r.sr = sr; r.block = bl; r.notes = tune(8);
    const Audio in = D::kInstrument ? silence(2, 3.75, sr) : material(sr);
    for (int k = 0; k < (bl == 1 ? 1 : 4); ++k) { auto p = defaults<D>(); if (k) randomise(p); auto o = run<D>(in, p, r); fin &= finite(o); worst = std::max(worst, peak(o)); ++runs; }
  }
  t.expect(fin, fmt("no broken samples across %d runs of rates, buffer sizes and settings", runs));
  t.expect(worst < 2.0, "never far above full scale, before the safety limiter", fmt("loudest peak %.1f dB", toDb(worst)));

  { Run r; r.notes = tune(8); double next = 0; r.block = 64; r.automate = [&](double b, std::vector<double>& p) { if (b >= next) { randomise(p); next += 0.11; } };
    auto o = run<D>(D::kInstrument ? silence(2, 3.75, 44100) : material(44100), defaults<D>(), r);
    t.expect(finite(o) && peak(o) < 2, "survives every knob being thrown around", fmt("peak %.1f dB", toDb(peak(o)))); }

  { const auto p = defaults<D>(); Run r; r.notes = tune(4); auto d = std::make_unique<D>(); d->reset(44100, 256);
    Audio in = D::kInstrument ? silence(2, 2, 44100) : noise(2, 44100);
    stream(*d, in, p, r); Run q = r; q.notes.clear(); q.startBeat = 4096; Audio tail = stream(*d, silence(2, 20, 44100), p, q);
    const size_t n = tail[0].size(); const double lvl = rms(tail, n - 44100);
    t.expect(lvl < 1e-4, "goes quiet after the sound stops", fmt("%.0f dB", toDb(lvl)));
    d->reset(44100, 256); Audio a = stream(*d, in, p, r); auto e = std::make_unique<D>(); e->reset(44100, 256); Audio b = stream(*e, in, p, r); mix(a, b, -1);
    t.expect(peak(a) < 1e-9, "reset gives the same sound every time"); }

  { Audio x = D::kInstrument ? silence(2, 3.75, 44100) : material(44100); double diff = 0; int at = -1;
    for (int i = 0; i < nPre; ++i) { Run a, b; a.notes = b.notes = tune(7); a.block = 32; b.block = 1024; Audio o = run<D>(x, preset<D>(i), a); mix(o, run<D>(x, preset<D>(i), b), -1); if (peak(o) > diff) { diff = peak(o); at = i; } }
    t.expect(diff < 0.02, "sounds the same at any buffer size", at < 0 ? "identical" : fmt("largest difference %.0f dB, in %s", toDb(diff), D::kPresets[at].name)); }

  { Run r; r.sr = 48000; r.block = 128; double slow = 0; const char* who = ""; Audio x = D::kInstrument ? silence(2, 10, 48000) : noise(10, 48000); r.notes = tune(20);
    for (auto& q : D::kPresets) { auto t0 = std::chrono::steady_clock::now(); run<D>(x, std::vector<double>(std::begin(q.values), std::end(q.values)), r); const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 10; if (s > slow) { slow = s; who = q.name; } }
    t.expect(slow < 0.10, "light on the processor", fmt("%.2f%% of one core at worst (%s)", slow * 100, who)); }

  { Run r; r.notes = tune(4); auto d = std::make_unique<D>(); d->reset(44100, 256); Audio a = stream(*d, D::kInstrument ? silence(1, 2, 44100) : sine(200, 2, 44100, 0.5, 1), defaults<D>(), r); t.expect(finite(a), "works on a mono track"); }

  bool pic = true; for (auto& q : D::kPresets) for (int i = 0; i <= 200; ++i) { const double y = D::picture(q.values, i / 200.0); pic &= y >= -0.001 && y <= 1.001; }
  t.expect(pic, "display curve stays inside the display");
  t.expect(gAllocs == 0, "never allocates memory while playing", fmt("%ld times", gAllocs));

  puts("Ear safety");
  { // Nothing coming in and no notes: nothing may come out, whatever moves.
    Run r; r.block = 64; double next = 0; int n = 0; r.automate = [&](double b, std::vector<double>& p) { if (b >= next) { if (n++ % 2) p = preset<D>(n % nPre); else randomise(p); next += 0.13; } };
    auto o = run<D>(silence(2, 8, 44100), defaults<D>(), r); t.expect(peak(o) < 0.003, "silent in, silent out, with every knob and preset moving", fmt("%.0f dB", toDb(peak(o)))); }
  { // Loudness against what went in, for every preset and many random settings.
    double most = 0; std::string who; const Audio x = D::kInstrument ? silence(2, 3.75, 44100) : material(44100); Run r; r.notes = tune(8);
    const double ref = D::kInstrument ? gs::dbToGain(-14) : rms(x);
    auto loudest = [&](const Audio& o) { double m = 0; for (size_t i = 0; i + 8820 <= o[0].size(); i += 4410) m = std::max(m, rms(o, i, i + 8820)); return m; };
    const double refMax = D::kInstrument ? ref : loudest(x);
    for (int i = 0; i < nPre; ++i) { const double g = loudest(run<D>(x, preset<D>(i), r)) / refMax; if (g > most) { most = g; who = D::kPresets[i].name; } }
    t.expect(most < gs::dbToGain(D::kInstrument ? 6 : 4), "no preset is much louder than the sound going in", fmt("%+.1f dB at most (%s)", toDb(most), who.c_str()));
    double wild = 0; for (int i = 0; i < 24; ++i) { auto p = defaults<D>(); randomise(p); wild = std::max(wild, loudest(run<D>(x, p, r)) / refMax); }
    t.expect(wild < gs::dbToGain(12), "no setting is dangerously louder", fmt("%+.1f dB at most", toDb(wild))); }
  { // Switching presets mid-song must not spike above what either preset does on its own.
    const Audio x = D::kInstrument ? silence(2, 7.5, 44100) : [&] { Audio a = material(44100), b = a; for (int c = 0; c < 2; ++c) a[c].insert(a[c].end(), b[c].begin(), b[c].end()); return a; }();
    Run r; r.block = 128; r.notes = tune(16); double each = 0; for (int i = 0; i < nPre; ++i) each = std::max(each, peak(run<D>(x, preset<D>(i), r)));
    int n = -1; r.automate = [&](double b, std::vector<double>& p) { const int k = int(b / 0.37); if (k != n) { n = k; p = preset<D>((k * 3 + k / nPre) % nPre); } };
    const double sw = peak(run<D>(x, preset<D>(0), r)); t.expect(sw < each * 1.41 + 0.01, "switching presets never spikes", fmt("%+.1f dB over the loudest preset", toDb(sw / each))); }
  { // Song position jumping, stopping and starting.
    auto d = std::make_unique<D>(); d->reset(44100, 256); double m = 0; const Audio x = D::kInstrument ? silence(2, 0.2, 44100) : noise(0.2, 44100, 0.5);
    for (int i = 0; i < 60; ++i) { Run r; r.startBeat = (i * 37 % 64) * 0.73; r.playing = i % 5 != 0; r.bpm = i % 7 ? 128 : 240; r.notes = {{r.startBeat, 0.2, 40 + i % 40}}; m = std::max(m, peak(stream(*d, x, preset<D>(i % nPre), r))); }
    t.expect(m < 1.5, "jumping around the song never spikes", fmt("peak %.1f dB", toDb(m))); }
  if constexpr (!D::kInstrument) { // Broken or absurd input must not poison the plugin once it has been reset by the guard.
    auto d = std::make_unique<D>(); d->reset(44100, 256); gs::EarGuard g; g.reset(44100); Audio x = noise(1, 44100); x[0][5000] = NAN; x[1][9000] = 1e30; double m = 0;
    for (int pos = 0; pos + 256 <= 44100; pos += 256) { const double* ip[2] = {x[0].data() + pos, x[1].data() + pos}; double o[2][256]; double* op[2] = {o[0], o[1]}; auto p = defaults<D>(); gs::Block b{ip, op, 2, 256, p.data(), {128, pos / 20000.0, true}, nullptr, 0}; d->process(b); if (!g.process(ip, op, 2, 256)) d->reset(44100, 256); for (auto& c : o) for (double v : c) m = std::isfinite(v) ? std::max(m, std::abs(v)) : 1e9; }
    t.expect(m < 1.0, "a broken sound going in is muted, then it recovers", fmt("peak %.1f dB", toDb(m))); }
  { gs::EarGuard g; g.reset(44100); double m = 0, late = 0; std::vector<double> l(64), r(64); for (int k = 0; k < 2000; ++k) { for (int i = 0; i < 64; ++i) l[i] = r[i] = (k < 1000 ? 50.0 : 0.3) * std::sin((k * 64 + i) * 0.05); double* o[2] = {l.data(), r.data()}; g.process(nullptr, o, 2, 64); for (double v : l) { m = std::max(m, std::abs(v)); if (k > 1900) late = std::max(late, std::abs(v)); } }
    t.expect(m <= gs::EarGuard::kCeiling + 1e-9 && late > 0.28, "the safety limiter holds a 34 dB blast at full scale, then lets go"); }

  puts("Its own checks"); pluginTests(t);
  t.expect(gAllocs == 0, "still never allocated memory while playing");
  if (!t.demoDir.empty()) { puts("Demos"); pluginDemos(t); }
  printf("%d passed, %d failed\n", t.passed, t.failed);
  return t.failed ? 1 : 0;
}
