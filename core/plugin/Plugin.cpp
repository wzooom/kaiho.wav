#include "Plugin.h"
#include "IPlug_include_in_plug_src.h"
#include "Window.h"
#if PLUG_CATCHES_NOTES
#include <fstream>
#endif

using namespace iplug;
static_assert(std::is_same<iplug::sample, gs::sample>::value, "build with double samples");

PLUG_CLASS_NAME::PLUG_CLASS_NAME(const InstanceInfo& info)
    : iplug::Plugin(info, MakeConfig(kNumParams, 1)) {
  for (int i = 0; i < kNumParams; ++i)
    addParam(i);
  MakeDefaultPreset("Default");
#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    const float scale = GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT);
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, scale);
  };
  mLayoutFunc = [&](igraphics::IGraphics* graphics) { layoutWindow(*this, graphics); };
#endif
}

void PLUG_CLASS_NAME::addParam(int index) {
  const gs::Param& p = PluginDSP::kParams[index];
  IParam* param = GetParam(index);
  switch (p.kind) {
    case gs::Param::Switch:
      param->InitBool(p.name, p.def >= 0.5, "", 0, "", "Off", "On");
      break;
    case gs::Param::Choice:
      param->InitEnum(p.name, int(p.def), p.nChoices);
      for (int i = 0; i < p.nChoices; ++i)
        param->SetDisplayText(i, p.choices[i]);
      break;
    case gs::Param::Knob: {
      const double range = p.max - p.min;
      double step = 0.01;
      if (range > 50)
        step = 0.1;
      if (range > 500)
        step = 1;
      param->InitDouble(p.name, p.def, p.min, p.max, step, p.unit, 0, "",
                        IParam::ShapePowCurve(p.skew));
      break;
    }
  }
}

void PLUG_CLASS_NAME::OnReset() {
  mSampleRate = GetSampleRate();
  mMaxBlock = std::max(1, GetBlockSize());
  mDSP.reset(mSampleRate, mMaxBlock);
  mGuard.reset(mSampleRate);
  mNumEvents = 0;
  mPlayhead = -1.f;
}

void PLUG_CLASS_NAME::ProcessMidiMsg(const IMidiMsg& msg) {
  gs::NoteEvent event;
  event.offset = msg.mOffset;
  switch (msg.StatusMsg()) {
    case IMidiMsg::kNoteOn:
      event.type = msg.Velocity() > 0 ? gs::NoteEvent::On : gs::NoteEvent::Off;
      event.note = msg.NoteNumber();
      event.value = msg.Velocity() / 127.0;
      break;
    case IMidiMsg::kNoteOff:
      event.type = gs::NoteEvent::Off;
      event.note = msg.NoteNumber();
      break;
    case IMidiMsg::kPitchWheel:
      event.type = gs::NoteEvent::Bend;
      event.value = msg.PitchWheel();
      break;
    case IMidiMsg::kControlChange:
      event.type = gs::NoteEvent::Control;
      event.note = msg.mData1;
      event.value = msg.mData2 / 127.0;
      break;
    default:
      return;
  }
  addEvent(event);
}

// Hosts may send events out of order, and the sound code needs them sorted by time.
void PLUG_CLASS_NAME::addEvent(const gs::NoteEvent& event) {
  if (mNumEvents >= kMaxEvents)
    return;
  int place = mNumEvents;
  while (place > 0 && mEvents[place - 1].offset > event.offset) {
    mEvents[place] = mEvents[place - 1];
    --place;
  }
  mEvents[place] = event;
  ++mNumEvents;
}

void PLUG_CLASS_NAME::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) {
  const int channels = std::min(2, NOutChansConnected());
  if (nFrames < 1 || channels < 1)
    return;
  if (mSampleRate <= 0) {
    for (int c = 0; c < channels; ++c)
      std::fill_n(outputs[c], nFrames, 0.0);
    return;
  }

  double params[kNumParams];
  readParams(params);
  for (int i = 0; i < mNumEvents; ++i) {
    mEvents[i].offset = std::clamp(mEvents[i].offset, 0, nFrames - 1);
  }

  gs::Block block{};
  block.out = outputs;
  block.channels = channels;
  block.frames = nFrames;
  block.params = params;
  block.transport = {GetTempo(), GetPPQPos(), GetTransportIsRunning()};
  block.events = mEvents;
  block.nEvents = mNumEvents;

  const gs::sample* in[2] = {};
  if (!PluginDSP::kInstrument) {
    // A mono track feeds both channels of a stereo output.
    const bool stereoInput = NInChansConnected() > 1;
    in[0] = inputs[0];
    in[1] = stereoInput ? inputs[1] : inputs[0];
    block.in = in;
    mGuard.hear(in, channels, nFrames);
  }

  mDSP.process(block);
  mNumEvents = 0;
  if (!mGuard.process(nullptr, outputs, channels, nFrames))
    mDSP.reset(mSampleRate, mMaxBlock);
  mPlayhead.store(float(mDSP.playhead()), std::memory_order_relaxed);
}

void PLUG_CLASS_NAME::readParams(double* values) const {
  for (int i = 0; i < kNumParams; ++i)
    values[i] = GetParam(i)->Value();
}

int PLUG_CLASS_NAME::currentPreset() const {
  for (int preset = 0; preset < kNumPresets; ++preset) {
    if (matchesPreset(preset))
      return preset;
  }
  return -1;
}

bool PLUG_CLASS_NAME::matchesPreset(int preset) const {
  for (int i = 0; i < kNumParams; ++i) {
    const gs::Param& p = PluginDSP::kParams[i];
    if (p.mine)
      continue;
    // Close is close enough: hosts may round what they store, and wide knobs move in coarse steps.
    const double range = p.max - p.min;
    double tolerance = 1e-3 * range;
    if (p.kind == gs::Param::Knob && range > 50)
      tolerance += 0.051;
    const double difference = GetParam(i)->Value() - PluginDSP::kPresets[preset].values[i];
    if (std::abs(difference) >= tolerance)
      return false;
  }
  return true;
}

void PLUG_CLASS_NAME::choosePreset(int preset) {
  for (int i = 0; i < kNumParams; ++i) {
    if (PluginDSP::kParams[i].mine)
      continue;
    const double value = GetParam(i)->ToNormalized(PluginDSP::kPresets[preset].values[i]);
    BeginInformHostOfParamChangeFromUI(i);
    SendParameterValueFromUI(i, value);
    EndInformHostOfParamChangeFromUI(i);
    SendParameterValueFromDelegate(i, value, true);
  }
}

#if PLUG_CATCHES_NOTES
double PLUG_CLASS_NAME::beatsPerBar() const {
  int beats = 4;
  int beatLength = 4;  // 4 is a quarter note, 8 an eighth
  GetTimeSig(beats, beatLength);
  return beats > 0 && beatLength > 0 ? beats * 4.0 / beatLength : 4;
}

void PLUG_CLASS_NAME::OnIdle() {
  double params[kNumParams];
  readParams(params);
  const NotesLock lock(mNotesMutex);
  mDSP.work(params, beatsPerBar());
}

void PLUG_CLASS_NAME::finishListening() const {
  double params[kNumParams];
  readParams(params);
  mDSP.finish(params, beatsPerBar());
}

bool PLUG_CLASS_NAME::SerializeState(IByteChunk& chunk) const {
  if (!SerializeParams(chunk))
    return false;
  const NotesLock lock(mNotesMutex);
  finishListening();
  const std::vector<std::uint8_t> notes = mDSP.listener().save();
  const std::int32_t size = std::int32_t(notes.size());
  chunk.Put(&size);
  chunk.PutBytes(notes.data(), size);
  return true;
}

int PLUG_CLASS_NAME::UnserializeState(const IByteChunk& chunk, int startPos) {
  constexpr int kNoNotesSize = 4;  // what the listener saves when it has heard nothing
  const int notesPos = UnserializeParams(chunk, startPos);
  std::int32_t size = 0;
  const int bytesPos = notesPos < 0 ? -1 : chunk.Get(&size, notesPos);
  // The knobs are worth restoring even if the notes are missing or damaged.
  if (bytesPos < 0 || size < 0 || size > chunk.Size() - bytesPos)
    return notesPos;
  std::vector<std::uint8_t> notes(size);
  const int endPos = chunk.GetBytes(notes.data(), size, bytesPos);
  // The host's own "Default" preset holds no notes, and choosing it must not throw any away.
  if (size <= kNoNotesSize)
    return endPos;
  const NotesLock lock(mNotesMutex);
  if (!mDSP.listener().load(notes.data(), notes.size()))
    return notesPos;
  finishListening();
  return endPos;
}

bool PLUG_CLASS_NAME::writeMidiFile(const std::string& path) {
  std::vector<std::uint8_t> bytes;
  {
    const NotesLock lock(mNotesMutex);
    finishListening();
    bytes = mDSP.listener().midiFile();
  }
  if (bytes.empty())
    return false;
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  file.close();
  return bool(file);
}
#endif
