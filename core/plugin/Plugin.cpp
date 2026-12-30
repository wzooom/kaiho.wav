#include "Plugin.h"
#include "IPlug_include_in_plug_src.h"
#include "Window.h"

using namespace iplug;
static_assert(std::is_same<iplug::sample, gs::sample>::value, "build with double samples");

PLUG_CLASS_NAME::PLUG_CLASS_NAME(const InstanceInfo& info) : iplug::Plugin(info, MakeConfig(kNumParams, 1)) {
  for (int i = 0; i < kNumParams; ++i) {
    const gs::Param& p = PluginDSP::kParams[i];
    if (p.kind == gs::Param::Switch) GetParam(i)->InitBool(p.name, p.def >= 0.5, "", 0, "", "Off", "On");
    else if (p.kind == gs::Param::Choice) {
      GetParam(i)->InitEnum(p.name, int(p.def), p.nChoices);
      for (int c = 0; c < p.nChoices; ++c) GetParam(i)->SetDisplayText(c, p.choices[c]);
    } else {
      const double range = p.max - p.min, step = range > 500 ? 1 : range > 50 ? 0.1 : 0.01;
      GetParam(i)->InitDouble(p.name, p.def, p.min, p.max, step, p.unit, 0, "", IParam::ShapePowCurve(p.skew));
    }
  }
  MakeDefaultPreset("Default");
#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() { return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT)); };
  mLayoutFunc = [&](igraphics::IGraphics* g) { layoutWindow(*this, g); };
#endif
}

void PLUG_CLASS_NAME::OnReset() {
  mRate = GetSampleRate(); mBlock = std::max(1, GetBlockSize());
  mDSP.reset(mRate, mBlock); mGuard.reset(mRate); mNumEvents = 0; mHead = -1.f;
}

void PLUG_CLASS_NAME::ProcessMidiMsg(const IMidiMsg& msg) {
  if (mNumEvents >= kMaxEvents) return;
  gs::NoteEvent e; e.offset = msg.mOffset; e.note = msg.NoteNumber();
  switch (msg.StatusMsg()) {
    case IMidiMsg::kNoteOn: e.type = msg.Velocity() > 0 ? gs::NoteEvent::On : gs::NoteEvent::Off; e.value = msg.Velocity() / 127.0; break;
    case IMidiMsg::kNoteOff: e.type = gs::NoteEvent::Off; break;
    case IMidiMsg::kPitchWheel: e.type = gs::NoteEvent::Bend; e.note = 0; e.value = msg.PitchWheel(); break;
    case IMidiMsg::kControlChange: e.type = gs::NoteEvent::Control; e.note = msg.mData1; e.value = msg.mData2 / 127.0; break;
    default: return;
  }
  int i = mNumEvents++;                       // keep them in time order
  for (; i > 0 && mEvents[i - 1].offset > e.offset; --i) mEvents[i] = mEvents[i - 1];
  mEvents[i] = e;
}

void PLUG_CLASS_NAME::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) {
  const int nOut = std::min(2, NOutChansConnected()), nIn = std::min(2, NInChansConnected());
  if (nFrames < 1 || nOut < 1) return;
  if (mRate <= 0) { for (int c = 0; c < nOut; ++c) std::fill_n(outputs[c], nFrames, 0.0); return; }

  // Instruments have no inputs at all.
  const gs::sample* left = PluginDSP::kInstrument ? nullptr : inputs[0];
  const gs::sample* in[2] = {left, nIn > 1 ? inputs[1] : left};
  double params[kNumParams];
  for (int i = 0; i < kNumParams; ++i) params[i] = GetParam(i)->Value();
  for (int i = 0; i < mNumEvents; ++i) mEvents[i].offset = std::clamp(mEvents[i].offset, 0, nFrames - 1);

  const gs::Block b{PluginDSP::kInstrument ? nullptr : in, outputs, nOut, nFrames, params, {GetTempo(), GetPPQPos(), GetTransportIsRunning()}, mEvents, mNumEvents};
  if (!PluginDSP::kInstrument) mGuard.hear(in, nOut, nFrames);
  mDSP.process(b);
  mNumEvents = 0;
  if (!mGuard.process(nullptr, outputs, nOut, nFrames)) mDSP.reset(mRate, mBlock);
  mHead.store(float(mDSP.playhead()), std::memory_order_relaxed);
}

int PLUG_CLASS_NAME::currentPreset() const {
  for (int i = 0; i < int(std::size(PluginDSP::kPresets)); ++i) {
    bool same = true;
    for (int k = 0; k < kNumParams && same; ++k) {
      const gs::Param& p = PluginDSP::kParams[k];
      same = p.mine || std::abs(GetParam(k)->Value() - PluginDSP::kPresets[i].values[k]) < 1e-3 * (p.max - p.min) + 0.051 * (p.kind == gs::Param::Knob && p.max - p.min > 50);
    }
    if (same) return i;
  }
  return -1;
}

void PLUG_CLASS_NAME::choosePreset(int i) {
  for (int k = 0; k < kNumParams; ++k) {
    if (PluginDSP::kParams[k].mine) continue;
    const double v = GetParam(k)->ToNormalized(PluginDSP::kPresets[i].values[k]);
    BeginInformHostOfParamChangeFromUI(k);
    SendParameterValueFromUI(k, v);
    EndInformHostOfParamChangeFromUI(k);
    SendParameterValueFromDelegate(k, v, true);
  }
}
