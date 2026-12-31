// One iPlug2 plugin that hosts any class written to core/gs.h.
#pragma once
#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"
#include "dsp.h"
#include "event_queue.h"
#include "guard.h"
#include <atomic>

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

private:
  void addParam(int index);
  bool matchesPreset(int preset) const;

  PluginDSP mDSP;
  gs::EarGuard mGuard;
  gs::EventQueue mEvents;  // for the next block
  double mSampleRate = 0;  // 0 until OnReset
  int mMaxBlock = 0;
  std::atomic<float> mPlayhead{-1.f};  // written by the audio thread, read by the window
};
