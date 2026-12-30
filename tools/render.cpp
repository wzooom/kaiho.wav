// Plays a clip through a plugin. Audio is raw 32-bit float stereo at 44.1 kHz; tools/demos.py does the file formats.
// render-<Name> <preset number> <bpm> <out.f32> <in.f32>          effects
// render-<Name> <preset number> <bpm> <out.f32> riff:<name> <beats>  instruments
// render-<Name> <preset number> <bpm> <out.f32> notes:<beat,length,note,velocity;...> <beats>  instruments, any tune
// render-<Name> info                                               knobs and presets, as JSON
#include "check.h"
#include "dsp.h"
bool gNoAlloc = false; long gAllocs = 0;
using D = PluginDSP;

static std::vector<Note> riff(const std::string& name, double beats) {
  std::vector<Note> out; static const int prog[4][4] = {{45, 57, 60, 64}, {41, 57, 60, 65}, {48, 55, 60, 64}, {43, 55, 59, 62}};
  for (double b = 0; b < beats; b += 0.25) {
    const int s = int(b * 4 + 0.5), bar = int(b / 4); const int* c = prog[bar % 4];
    if (name == "chords") { if (s % 16 == 0) for (int i = 0; i < 4; ++i) out.push_back({b, 3.8, c[i], 0.75}); }
    else if (name == "bass") { static const int on[16] = {1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0}; if (on[s % 16]) out.push_back({b, 0.3, c[0] - 12, s % 16 == 0 ? 1.0 : 0.75}); }
    else if (name == "arp") out.push_back({b, 0.2, c[1 + s % 3] + 12 * (1 + (s / 3) % 2), 0.55 + 0.35 * (s % 4 == 0)});
    else if (name == "lead") { static const int m[16] = {76, 0, 0, 74, 0, 0, 72, 0, 74, 0, 76, 0, 79, 0, 0, 0}; if (m[s % 16]) out.push_back({b, 0.55, m[s % 16], 0.85}); }
    else if (name == "onefinger") { static const int m[4] = {60, 69, 65, 67}; if (s % 16 == 0) out.push_back({b, 3.8, m[bar % 4], 0.8}); }
    else if (name == "scale") { static const int m[16] = {60, 62, 64, 65, 67, 69, 71, 72, 72, 71, 69, 67, 65, 64, 62, 60}; if (s % 4 == 0) out.push_back({b, 0.95, m[(s / 4) % 16], 0.8}); }
  }
  return out;
}
static std::vector<Note> tune(const char* s) {
  std::vector<Note> out; double b, l, v; int n, used;
  while (sscanf(s, "%lf,%lf,%d,%lf%n", &b, &l, &n, &v, &used) == 4) { out.push_back({b, l, n, v}); s += used; if (*s == ';') ++s; }
  return out;
}
static std::string esc(const char* s) { std::string o; for (; *s; ++s) { if (*s == '"' || *s == '\\') o += '\\'; o += *s; } return o; }

int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "info") {
    static const char* kinds[] = {"knob", "choice", "switch"};
    printf("{\"instrument\":%s,\"params\":[", D::kInstrument ? "true" : "false"); bool first = true;
    for (auto& p : D::kParams) {
      printf("%s{\"name\":\"%s\",\"kind\":\"%s\",\"default\":%g,\"min\":%g,\"max\":%g,\"skew\":%g,\"mine\":%s,\"unit\":\"%s\",\"help\":\"%s\",\"choices\":[", first ? "" : ",", esc(p.name).c_str(), kinds[p.kind], p.def, p.min, p.max, p.skew, p.mine ? "true" : "false", esc(p.unit).c_str(), esc(p.help).c_str());
      for (int i = 0; i < p.nChoices; ++i) printf("%s\"%s\"", i ? "," : "", esc(p.choices[i]).c_str());
      printf("]}"); first = false;
    }
    printf("],\"presets\":["); first = true;
    for (auto& q : D::kPresets) {
      printf("%s{\"name\":\"%s\",\"values\":[", first ? "" : ",", esc(q.name).c_str()); first = false;
      for (size_t i = 0; i < std::size(D::kParams); ++i) printf("%s%g", i ? "," : "", q.values[i]);
      printf("],\"curve\":["); for (int i = 0; i <= 64; ++i) printf("%s%.3f", i ? "," : "", D::picture(q.values, i / 64.0)); printf("]}");
    }
    puts("]}"); return 0;
  }
  if (argc < 5) { fprintf(stderr, "see the top of tools/render.cpp\n"); return 2; }
  const int pre = atoi(argv[1]); Run r; r.bpm = atof(argv[2]);
  if (pre < 0 || pre >= int(std::size(D::kPresets)) || r.bpm < 20) { fprintf(stderr, "no such preset or tempo\n"); return 2; }
  Audio in; const std::string src = argv[4];
  if (src.rfind("notes:", 0) == 0) { r.notes = tune(src.c_str() + 6); in = silence(2, (argc > 5 ? atof(argv[5]) : 16) * 60 / r.bpm, r.sr); }
  else if (src.rfind("riff:", 0) == 0) { const double beats = argc > 5 ? atof(argv[5]) : 16; r.notes = riff(src.substr(5), beats); in = silence(2, beats * 60 / r.bpm, r.sr); }
  else {
    FILE* f = fopen(argv[4], "rb"); if (!f) { perror(argv[4]); return 2; }
    in.resize(2); float v[2]; while (fread(v, 4, 2, f) == 2) { in[0].push_back(v[0]); in[1].push_back(v[1]); } fclose(f);
  }
  const Audio o = run<D>(in, preset<D>(pre), r);
  FILE* f = fopen(argv[3], "wb"); if (!f) { perror(argv[3]); return 2; }
  for (size_t i = 0; i < o[0].size(); ++i) { const float v[2] = {float(o[0][i]), float(o[1][i])}; fwrite(v, 4, 2, f); }
  return fclose(f) ? 1 : 0;
}
