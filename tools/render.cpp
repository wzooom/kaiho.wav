// Plays a clip through a plugin. Audio is raw 32-bit float stereo at 44.1 kHz; tools/demos.py does
// the file formats.
//
//   render-<Name> <preset number> <bpm> <out.f32> <in.f32>             effects
//   render-<Name> <preset number> <bpm> <out.f32> <in.f32> demo        effects, as in a demo
//   render-<Name> <preset number> <bpm> <out.f32> <in.f32> demo <knob> and with a knob turned up
//   render-<Name> <preset number> <bpm> <out.f32> riff:<name> <beats>  instruments
//   render-<Name> <preset number> <bpm> <out.f32> notes:<beat,length,note,velocity;...> <beats>
//                                                                      instruments, any tune
//   render-<Name> info                                                 knobs and presets, as JSON
#include <cstdlib>
#include "check.h"
#include "dsp.h"

bool gNoAlloc = false;
long gAllocs = 0;

using Plugin = PluginDSP;

// ---- Riffs ----

static constexpr int kStepsPerBeat = 4;
static constexpr int kStepsPerBar = 16;

static const int kChords[4][4] = {
    {45, 57, 60, 64}, {41, 57, 60, 65}, {48, 55, 60, 64}, {43, 55, 59, 62}};

using Notes = std::vector<Note>;

// Each of these adds the notes that start on one sixteenth note. `step` counts from the start of
// the riff.
static void addChords(Notes& notes, double beat, int step, const int* chord) {
  if (step % kStepsPerBar == 0) {
    for (int i = 0; i < 4; ++i) {
      notes.push_back({beat, 3.8, chord[i], 0.75});
    }
  }
}

static void addBass(Notes& notes, double beat, int step, const int* chord) {
  static const bool kPlays[kStepsPerBar] = {1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0};
  const int stepInBar = step % kStepsPerBar;
  if (kPlays[stepInBar]) {
    notes.push_back({beat, 0.3, chord[0] - 12, stepInBar == 0 ? 1.0 : 0.75});
  }
}

static void addArp(Notes& notes, double beat, int step, const int* chord) {
  const int octavesUp = 1 + (step / 3) % 2;
  const double accent = step % kStepsPerBeat == 0 ? 0.35 : 0;
  notes.push_back({beat, 0.2, chord[1 + step % 3] + 12 * octavesUp, 0.55 + accent});
}

static void addLead(Notes& notes, double beat, int step, const int*) {
  static const int kMelody[kStepsPerBar] = {76, 0, 0, 74, 0, 0, 72, 0, 74, 0, 76, 0, 79, 0, 0, 0};
  const int note = kMelody[step % kStepsPerBar];
  if (note) {
    notes.push_back({beat, 0.55, note, 0.85});
  }
}

static void addOneFinger(Notes& notes, double beat, int step, const int*) {
  static const int kKeys[4] = {60, 69, 65, 67};
  if (step % kStepsPerBar == 0) {
    notes.push_back({beat, 3.8, kKeys[step / kStepsPerBar % 4], 0.8});
  }
}

static void addScale(Notes& notes, double beat, int step, const int*) {
  static const int kKeys[16] = {60, 62, 64, 65, 67, 69, 71, 72, 72, 71, 69, 67, 65, 64, 62, 60};
  if (step % kStepsPerBeat == 0) {
    notes.push_back({beat, 0.95, kKeys[step / kStepsPerBeat % 16], 0.8});
  }
}

static Notes riff(const std::string& name, double beats) {
  struct Riff {
    const char* name;
    void (*addStep)(Notes&, double beat, int step, const int* chord);
  };
  static const Riff kRiffs[] = {
      {"chords", addChords}, {"bass", addBass},           {"arp", addArp},
      {"lead", addLead},     {"onefinger", addOneFinger}, {"scale", addScale}};
  Notes notes;
  for (const Riff& riff : kRiffs) {
    if (name != riff.name) {
      continue;
    }
    for (int step = 0; step / double(kStepsPerBeat) < beats; ++step) {
      const int bar = step / kStepsPerBar;
      riff.addStep(notes, step / double(kStepsPerBeat), step, kChords[bar % 4]);
    }
  }
  return notes;
}

// Reads "beat,length,note,velocity;..." and stops at the first thing that isn't a note.
static Notes parseNotes(const char* text) {
  Notes notes;
  Note note;
  int length = 0;
  while (sscanf(text, "%lf,%lf,%d,%lf%n", &note.beat, &note.length, &note.note, &note.velocity,
                &length) == 4) {
    notes.push_back(note);
    text += length;
    if (*text == ';') {
      ++text;
    }
  }
  return notes;
}

static bool startsWith(const std::string& text, const std::string& prefix) {
  return text.rfind(prefix, 0) == 0;
}

// ---- Knobs and presets, as JSON ----

static std::string quoted(const char* text) {
  std::string out = "\"";
  for (const char* c = text; *c; ++c) {
    if (*c == '"' || *c == '\\') {
      out += '\\';
    }
    out += *c;
  }
  return out + '"';
}

static void printComma(bool needed) {
  if (needed) {
    printf(",");
  }
}

static void printParam(const gs::Param& param) {
  static const char* const kKinds[] = {"knob", "choice", "switch"};
  printf("{\"name\":%s,\"kind\":\"%s\"", quoted(param.name).c_str(), kKinds[param.kind]);
  printf(",\"default\":%g,\"min\":%g,\"max\":%g", param.def, param.min, param.max);
  printf(",\"skew\":%g,\"mine\":%s", param.skew, param.mine ? "true" : "false");
  printf(",\"unit\":%s,\"help\":%s", quoted(param.unit).c_str(), quoted(param.help).c_str());
  printf(",\"choices\":[");
  for (int i = 0; i < param.nChoices; ++i) {
    printComma(i > 0);
    printf("%s", quoted(param.choices[i]).c_str());
  }
  printf("]}");
}

static void printPreset(const char* name, const double* values) {
  constexpr int kCurvePoints = 64;
  printf("{\"name\":%s,\"values\":[", quoted(name).c_str());
  for (size_t i = 0; i < std::size(Plugin::kParams); ++i) {
    printComma(i > 0);
    printf("%g", values[i]);
  }
  printf("],\"curve\":[");
  for (int i = 0; i <= kCurvePoints; ++i) {
    printComma(i > 0);
    printf("%.3f", Plugin::picture(values, i / double(kCurvePoints)));
  }
  printf("]}");
}

static void printInfo() {
  printf("{\"instrument\":%s,\"params\":[", Plugin::kInstrument ? "true" : "false");
  for (size_t i = 0; i < std::size(Plugin::kParams); ++i) {
    printComma(i > 0);
    printParam(Plugin::kParams[i]);
  }
  printf("],\"presets\":[");
  for (size_t i = 0; i < std::size(Plugin::kPresets); ++i) {
    printComma(i > 0);
    printPreset(Plugin::kPresets[i].name, Plugin::kPresets[i].values);
  }
  puts("]}");
}

// ---- Audio files ----

static bool readAudio(const char* path, Audio& audio) {
  FILE* file = fopen(path, "rb");
  if (!file) {
    perror(path);
    return false;
  }
  audio.resize(2);
  float frame[2];
  while (fread(frame, sizeof(float), 2, file) == 2) {
    audio[0].push_back(frame[0]);
    audio[1].push_back(frame[1]);
  }
  fclose(file);
  return true;
}

static bool writeAudio(const char* path, const Audio& audio) {
  FILE* file = fopen(path, "wb");
  if (!file) {
    perror(path);
    return false;
  }
  for (size_t i = 0; i < audio[0].size(); ++i) {
    const float frame[2] = {float(audio[0][i]), float(audio[1][i])};
    fwrite(frame, sizeof(float), 2, file);
  }
  return fclose(file) == 0;
}

// ---- Playing a clip ----

// The last argument only makes the compiler try the version below first.
template <class D>
Audio playDemo(D& plugin, const Audio& in, const std::vector<double>& params, const Run& song,
               long) {
  return stream(plugin, in, params, song);
}

// Note Catcher leaves the sound alone, so it hears the clip once, and then holds the notes and
// plays along with them.
template <class D>
auto playDemo(D& plugin, const Audio& in, std::vector<double> params, const Run& song,
              int) -> decltype(plugin.finish(params.data()), Audio()) {
  stream(plugin, in, params, song);
  plugin.finish(params.data());
  params[D::kHold] = 1;
  params[D::kPreview] = 1;
  params[D::kPreviewLevel] = D::kParams[D::kPreviewLevel].max;
  return stream(plugin, in, params, song);
}

static bool turnUpFully(std::vector<double>& params, const std::string& knob) {
  for (size_t i = 0; i < std::size(Plugin::kParams); ++i) {
    if (knob == Plugin::kParams[i].name) {
      params[i] = Plugin::kParams[i].max;
      return true;
    }
  }
  return false;
}

int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "info") {
    printInfo();
    return 0;
  }
  if (argc < 5) {
    fprintf(stderr, "see the top of tools/render.cpp\n");
    return 2;
  }
  const int presetIndex = atoi(argv[1]);
  const char* outPath = argv[3];
  const std::string source = argv[4];
  Run song;
  song.bpm = atof(argv[2]);
  if (presetIndex < 0 || presetIndex >= int(std::size(Plugin::kPresets)) || song.bpm < 20) {
    fprintf(stderr, "no such preset or tempo\n");
    return 2;
  }

  const std::string riffPrefix = "riff:";
  const std::string notesPrefix = "notes:";
  const bool playsRiff = startsWith(source, riffPrefix);
  Audio in;
  if (playsRiff || startsWith(source, notesPrefix)) {
    const double beats = argc > 5 ? atof(argv[5]) : 16;
    song.notes = playsRiff ? riff(source.substr(riffPrefix.size()), beats)
                           : parseNotes(source.c_str() + notesPrefix.size());
    in = silence(2, beats * 60 / song.bpm, song.sr);
  } else if (!readAudio(source.c_str(), in)) {
    return 2;
  }
  auto plugin = std::make_unique<Plugin>();
  plugin->reset(song.sr, song.block);
  std::vector<double> params = preset<Plugin>(presetIndex);
  if (argc > 6 && !turnUpFully(params, argv[6])) {
    fprintf(stderr, "no such knob\n");
    return 2;
  }
  const bool isDemo = argc > 5 && std::string(argv[5]) == "demo";
  const Audio out =
      isDemo ? playDemo(*plugin, in, params, song, 0) : stream(*plugin, in, params, song);
  return writeAudio(outPath, out) ? 0 : 1;
}
