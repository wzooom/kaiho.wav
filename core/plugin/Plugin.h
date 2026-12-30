// One iPlug2 plugin that hosts any class written to core/gs.h.
#pragma once
#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"
#include "dsp.h"
#include "guard.h"
#include <atomic>
#include <mutex>
#include <string>

constexpr int kNumParams = int(std::size(PluginDSP::kParams));
constexpr int kNumPresets = int(std::size(PluginDSP::kPresets));

class PLUG_CLASS_NAME final : public iplug::Plugin {
public:
  PLUG_CLASS_NAME(const iplug::InstanceInfo& info);
  void OnReset() override;
  void ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) override;
  void ProcessMidiMsg(const iplug::IMidiMsg& msg) override;

  float playhead() const { return mPlayhead.load(std::memory_order_relaxed); }
  int currentPreset() const;  // -1 once a knob has been moved
  void choosePreset(int preset);

#if PLUG_CATCHES_NOTES
  // The notes are saved inside the song, after the knobs. Hosts may save from any thread, so
  // everything outside the audio thread takes this lock before it touches the listener.
  using NotesLock = std::lock_guard<std::recursive_mutex>;
  std::recursive_mutex& notesMutex() const { return mNotesMutex; }

  void OnIdle() override;
  bool SerializeState(iplug::IByteChunk& chunk) const override;
  int UnserializeState(const iplug::IByteChunk& chunk, int startPos) override;

  const catcher::Listener& listener() const { return mDSP.listener(); }
  bool isRecording() const { return mDSP.isRecording(); }
  bool writeMidiFile(const std::string& path);
#endif

private:
  static constexpr int kMaxEvents = 1024;

  void addParam(int index);
  void addEvent(const gs::NoteEvent& event);
  bool matchesPreset(int preset) const;
  void readParams(double* values) const;

#if PLUG_CATCHES_NOTES
  void finishListening() const;
  double beatsPerBar() const;
  mutable PluginDSP mDSP;  // mutable because saving first finishes the listening
  mutable std::recursive_mutex mNotesMutex;
#else
  PluginDSP mDSP;
#endif
  gs::EarGuard mGuard;
  gs::NoteEvent mEvents[kMaxEvents];  // for the next block, in time order
  int mNumEvents = 0;
  double mSampleRate = 0;  // 0 until OnReset
  int mMaxBlock = 0;
  std::atomic<float> mPlayhead{-1.f};  // written by the audio thread, read by the window
};
