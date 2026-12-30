// One iPlug2 plugin that hosts any class written to core/gs.h.
#pragma once
#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"
#include "dsp.h"
#include "guard.h"
#include <atomic>

constexpr int kNumParams = int(std::size(PluginDSP::kParams));

class PLUG_CLASS_NAME final : public iplug::Plugin {
public:
  PLUG_CLASS_NAME(const iplug::InstanceInfo& info);
  void OnReset() override;
  void ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) override;
  void ProcessMidiMsg(const iplug::IMidiMsg& msg) override;

  float playhead() const { return mHead.load(std::memory_order_relaxed); }
  int currentPreset() const;          // -1 once a knob has been moved
  void choosePreset(int i);

private:
  static constexpr int kMaxEvents = 1024;
  PluginDSP mDSP;
  gs::EarGuard mGuard;
  gs::NoteEvent mEvents[kMaxEvents];
  int mNumEvents = 0;
  double mRate = 0;
  int mBlock = 0;
  std::atomic<float> mHead{-1.f};
};
