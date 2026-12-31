#pragma once
#include "listener.h"

// Hears the tune on a track and hands it back as notes. The sound passes through untouched.
//
// Three parts work together:
//   the tape      copies the sound whenever the song plays, with its place in the song (tape.h)
//   the listener  turns the copy into notes, a little at a time, on the main thread (listener.h)
//   the preview   plays the notes quietly along with the track, if asked to (preview.h)
class NoteCatcherDSP {
public:
  enum {
    kHold,
    kKey,
    kScale,
    kSnapToKey,
    kGrid,
    kShortest,
    kSensitivity,
    kOctave,
    kHarmony,
    kPreview,
    kPreviewLevel,
    kNumParams
  };

  static constexpr const char* kKeys[] = {"Auto", "C", "C#", "D", "D#", "E", "F",
                                          "F#",   "G", "G#", "A", "A#", "B"};
  static constexpr const char* kScales[] = {"Auto", "Major", "Minor"};
  static constexpr const char* kGrids[] = {"Off", "1/4", "1/8", "1/16"};
  static constexpr const char* kOctaves[] = {"-3", "-2", "-1", "0", "+1", "+2", "+3"};
  static constexpr const char* kHarmonies[] = {"Off",         "Octave above", "Octave below",
                                               "Third above", "Third below",  "Fifth above"};

  static constexpr gs::Param kParams[kNumParams] = {
      gs::Param::toggle("Hold notes", false,
                        "Keeps the notes as they are. "
                        "When it's off, playing the song refreshes them.")
          .keep(),
      gs::Param::choice("Key", 0, kKeys, "The key of your song. Auto works it out from the notes.")
          .keep(),
      gs::Param::choice("Scale", 0, kScales,
                        "Major sounds bright and happy. Minor sounds darker and sadder.")
          .keep(),
      gs::Param::toggle("Snap to key", true,
                        "Moves any note that is outside the key to the nearest one inside it."),
      gs::Param::choice("Snap to grid", 0, kGrids,
                        "Lines the notes up with the beat. Off keeps the timing as it was played."),
      gs::Param::knob("Shortest note", 80, 30, 500, "ms",
                      "Anything shorter is left out. Turn it up if you see lots of tiny notes.", 2),
      gs::Param::knob("Sensitivity", 50, 0, 100, "%",
                      "Higher catches quieter and rougher notes. Lower ignores noise."),
      gs::Param::choice("Octave", 3, kOctaves, "Moves all of the notes lower or higher."),
      gs::Param::choice("Add harmony", 0, kHarmonies,
                        "Adds a second line. "
                        "Thirds and fifths follow the key, so they stay in tune."),
      gs::Param::toggle("Preview", false,
                        "Plays the notes quietly with the track, so you can check them.")
          .keep(),
      gs::Param::knob("Preview level", -24, -40, -12, "dB", "How loud the preview is.").keep(),
  };

  // Hold, key, scale and preview stay as they are when a preset is chosen.
  // clang-format off
  static constexpr gs::Preset<kNumParams> kPresets[] = {
    //                  hold key sca snap grid short sens oct harm pre level
    {"Vocal Melody",     {0,  0,  0,  1,   0,  100,  50,  3,  0,   0,  -24}},
    {"Hummed Idea",      {0,  0,  0,  1,   2,  130,  70,  3,  0,   0,  -24}},
    {"Bassline",         {0,  0,  0,  1,   0,  70,   45,  3,  0,   0,  -24}},
    {"Lead Line",        {0,  0,  0,  0,   0,  40,   40,  3,  0,   0,  -24}},
    {"Instant Harmony",  {0,  0,  0,  1,   0,  100,  50,  3,  3,   0,  -24}},
    {"Tight to the Grid", {0, 0,  0,  1,   3,  60,   50,  3,  0,   0,  -24}},
  };
  // clang-format on
  static constexpr bool kInstrument = false;

  // What has been heard is kept, because hosts call this whenever they like, even as playback
  // stops.
  void reset(double sampleRate, int) {
    mTape.setRate(sampleRate);
    mPreview.reset(sampleRate);
  }

  void process(const gs::Block& block) {
    mTape.record(block, block.params[kHold] >= 0.5);
    for (int c = 0; c < block.channels; ++c) {
      if (block.out[c] != block.in[c])
        std::copy_n(block.in[c], block.frames, block.out[c]);
    }
    mPreview.process(block, block.params[kPreview] >= 0.5, block.params[kPreviewLevel]);
  }

  // An example tune, moved and lined up as the real one would be.
  static double picture(const double* params, double x) {
    static constexpr double kTune[8] = {0, 2, 4, 7, 4, 9, 7, 5};
    static constexpr double kPlayed[8] = {0, 0.14, 0.24, 0.40, 0.49, 0.64, 0.74, 0.89};
    int now = 0;
    for (int i = 0; i < 8; ++i) {
      const double start = params[kGrid] >= 1 ? i / 8.0 : kPlayed[i];
      if (x >= start)
        now = i;
    }
    const double octave = std::round(params[kOctave]) - 3;
    return gs::clamp01(0.42 + 0.025 * kTune[now] + 0.1 * octave);
  }

  // The window shows the notes instead of picture(), so there is nothing for it to move along.
  double playhead() const { return -1; }

  // ---- For the window. Never two at once, like everything in the listener ----

  static catcher::Settings settingsFrom(const double* params, double beatsPerBar = 4) {
    static constexpr double kGridBeats[4] = {0, 1, 0.5, 0.25};
    catcher::Settings settings;
    settings.key = choice(params, kKey) - 1;
    settings.scale = choice(params, kScale) - 1;
    settings.snapsToKey = params[kSnapToKey] >= 0.5;
    settings.grid = kGridBeats[choice(params, kGrid)];
    settings.shortest = params[kShortest] / 1000;
    settings.sensitivity = params[kSensitivity] / 100;
    settings.octave = choice(params, kOctave) - 3;
    settings.harmony = catcher::Harmony(choice(params, kHarmony));
    settings.beatsPerBar = beatsPerBar;
    return settings;
  }

  // Call many times a second. Returns true while there is more to do.
  bool work(const double* params, double beatsPerBar = 4) {
    return mListener.work(settingsFrom(params, beatsPerBar), params[kHold] >= 0.5);
  }

  // Does all of the work that is waiting, which can take a quarter of a second. Call it before
  // save() and midiFile(), so that they hold everything heard so far.
  void finish(const double* params, double beatsPerBar = 4) {
    const catcher::Settings settings = settingsFrom(params, beatsPerBar);
    while (mListener.work(settings, params[kHold] >= 0.5, true)) {
    }
  }

  catcher::Listener& listener() { return mListener; }
  const catcher::Listener& listener() const { return mListener; }
  bool isRecording() const { return mTape.isRecording(); }

private:
  static int choice(const double* params, int i) {
    return std::clamp(int(params[i] + 0.5), 0, int(kParams[i].max));
  }

  catcher::Tape mTape;
  catcher::Preview mPreview;
  catcher::Listener mListener{mTape, mPreview.score()};
};
using PluginDSP = NoteCatcherDSP;
