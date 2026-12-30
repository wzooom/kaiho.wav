// The display of a plugin that catches notes: they are drawn as they are heard, and can be dragged
// out as a MIDI file.
#pragma once
#if IPLUG_EDITOR && PLUG_CATCHES_NOTES
#include "Plugin.h"
using namespace iplug;
using namespace igraphics;

class CaughtNotes final : public IControl {
public:
  CaughtNotes(const IRECT& bounds, PLUG_CLASS_NAME& plugin) : IControl(bounds), mPlugin(plugin) {
    SetTooltip("Drag the notes from here onto a software instrument track.");
  }

  bool IsDirty() override {
    const bool isRecording = mPlugin.isRecording();
    std::string message = mSaveFailed ? kSaveFailed : mPlugin.listener().message();
    const int version = mPlugin.listener().version();
    const bool changed = version != mVersion || isRecording != mIsRecording || message != mMessage;
    mVersion = version;
    mIsRecording = isRecording;
    mMessage = std::move(message);
    return changed || IControl::IsDirty();
  }

  void Draw(IGraphics& g) override {
    const catcher::Caught& caught = mPlugin.listener().caught();
    const IRECT area = mRECT.GetPadded(-12);
    const IRECT messageLine = area.GetFromBottom(kLineHeight);
    g.FillRect(look::ink, mRECT);
    if (caught.notes.empty()) {
      g.DrawText(IText(17, look::paper), mMessage.c_str(), area);
    } else {
      drawNotes(g, caught, area.GetReducedFromTop(kLineHeight).GetReducedFromBottom(kLineHeight));
      g.DrawText(IText(14, look::paper, "Roboto-Regular", EAlign::Near), mMessage.c_str(),
                 messageLine);
      g.DrawText(IText(14, look::loud, "Roboto-Regular", EAlign::Far), "Drag the notes out of here",
                 area.GetFromTop(kLineHeight));
    }
    if (mIsRecording) {
      const IRECT dot = area.GetFromTLHC(kLineHeight, kLineHeight).GetCentredInside(10);
      g.FillEllipse(look::loud, dot);
      g.DrawText(IText(14, look::paper, "Roboto-Regular", EAlign::Near), "Listening",
                 area.GetFromTop(kLineHeight).GetReducedFromLeft(kLineHeight));
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override {
    mPressedX = x;
    mPressedY = y;
    mHasDragged = false;
  }

  void OnMouseDrag(float x, float y, float, float, const IMouseMod&) override {
    constexpr float kFarEnough = 4;  // pixels, so that a plain click drags nothing
    if (mHasDragged || std::hypot(x - mPressedX, y - mPressedY) < kFarEnough)
      return;
    mHasDragged = true;
    if (mPlugin.listener().caught().notes.empty())
      return;
    const std::string path = mPlugin.writeMidiFile();
    mSaveFailed = path.empty();
    if (!mSaveFailed)
      GetUI()->InitiateExternalFileDragDrop(path.c_str(), IRECT::MakeXYWH(x - 32, y - 32, 64, 64));
  }

private:
  static constexpr float kLineHeight = 20;
  static constexpr const char* kSaveFailed = "The notes could not be saved. Is the disk full?";

  static void drawNotes(IGraphics& g, const catcher::Caught& caught, const IRECT& area) {
    constexpr int kFewestPitches = 12;  // so that two notes do not fill the display
    int lowest = 127;
    int highest = 0;
    for (const catcher::Note& note : caught.notes) {
      lowest = std::min(lowest, note.pitch);
      highest = std::max(highest, note.pitch);
    }
    const int pitches = std::max(kFewestPitches, highest - lowest + 1);
    const int bottom = lowest - (pitches - (highest - lowest + 1)) / 2;
    const float height = area.H() / pitches;
    const double beats = std::max(1.0, caught.endBeat - caught.startBeat);

    for (const catcher::Note& note : caught.notes) {
      const float left = area.L + area.W() * float((note.start - caught.startBeat) / beats);
      const float width = std::max(2.f, area.W() * float(note.length / beats) - 1);
      const float top = area.B - height * (note.pitch - bottom + 1);
      const IRECT bar = IRECT::MakeXYWH(left, top, width, std::max(2.f, height - 1));
      g.FillRect(note.isHarmony ? look::soft : look::loud, bar.Intersect(area));
    }
  }

  PLUG_CLASS_NAME& mPlugin;
  std::string mMessage;
  int mVersion = -1;
  bool mIsRecording = false, mSaveFailed = false, mHasDragged = false;
  float mPressedX = 0, mPressedY = 0;
};
#endif
