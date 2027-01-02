// The display of a plugin that catches notes: they are drawn as they are heard, and can be dragged
// out, or saved, as a MIDI file.
#pragma once
#if IPLUG_EDITOR && PLUG_CATCHES_NOTES
#include "Look.h"
#include <filesystem>
using namespace iplug;
using namespace igraphics;

class CaughtNotes final : public IControl {
public:
  CaughtNotes(const IRECT& bounds, PLUG_CLASS_NAME& plugin) : IControl(bounds), mPlugin(plugin) {
    SetTooltip("Drag the notes from here onto a software instrument track.");
    const IRECT area = bounds.GetPadded(-12);
    mTopLine = area.GetFromTop(kLineHeight);
    mBottomLine = area.GetFromBottom(kLineHeight);
    mNotesArea = area.GetReducedFromTop(kLineHeight).GetReducedFromBottom(kLineHeight);
    mSaveButton = mBottomLine.GetFromRight(130);
    mClearButton = mTopLine.GetReducedFromRight(255).GetFromRight(60);
  }

  bool IsDirty() override {
    const PLUG_CLASS_NAME::NotesLock lock(mPlugin.notesMutex());
    const catcher::Listener& listener = mPlugin.listener();
    std::string message = mSaveFailed ? kSaveFailed : listener.message();
    std::string status = listener.status();
    const int version = listener.version();
    const bool changed = version != mVersion || message != mMessage || status != mStatus;
    mVersion = version;
    mMessage = std::move(message);
    mStatus = std::move(status);
    return changed || IControl::IsDirty();
  }

  void Draw(IGraphics& g) override {
    const PLUG_CLASS_NAME::NotesLock lock(mPlugin.notesMutex());
    const catcher::Caught& caught = mPlugin.listener().caught();
    const IText leftText(14, look::paper, DEFAULT_FONT, EAlign::Near);
    const IText actionText(14, look::bright[1], DEFAULT_FONT, EAlign::Far);
    g.FillRoundRect(look::ink, mRECT, look::kDisplayRadius);
    g.DrawText(leftText, mStatus.c_str(), mTopLine);
    if (caught.notes.empty()) {
      g.DrawText(IText(17, look::paper), mMessage.c_str(), mNotesArea);
      return;
    }
    drawNotes(g, caught);
    g.DrawText(leftText, mMessage.c_str(), mBottomLine);
    g.DrawText(actionText, "Drag onto a software instrument track", mTopLine);
    g.DrawText(actionText, "Save as a file", mSaveButton);
    g.DrawText(actionText, "Clear", mClearButton);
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
    if (hasNotes())
      dragOut(x, y);
  }

  void OnMouseUp(float x, float y, const IMouseMod&) override {
    if (mHasDragged || !hasNotes())
      return;
    if (mSaveButton.Contains(x, y))
      saveAsFile();
    else if (mClearButton.Contains(x, y))
      mPlugin.clearNotes();
  }

private:
  static constexpr float kLineHeight = 20;
  static constexpr const char* kSaveFailed = "The notes could not be saved. Is the disk full?";

  bool hasNotes() const {
    const PLUG_CLASS_NAME::NotesLock lock(mPlugin.notesMutex());
    return !mPlugin.listener().caught().notes.empty();
  }

  void dragOut(float x, float y) {
    std::error_code error;
    const std::filesystem::path folder = std::filesystem::temp_directory_path(error);
    const std::string path = (folder / kFileName).string();
    mSaveFailed = error || !mPlugin.writeMidiFile(path);
    if (!mSaveFailed)
      GetUI()->InitiateExternalFileDragDrop(path.c_str(), IRECT::MakeXYWH(x - 32, y - 32, 64, 64));
  }

  void saveAsFile() {
    WDL_String file(kFileName);
    WDL_String folder;
    GetUI()->PromptForFile(file, folder, EFileAction::Save, "mid");
    const bool wasCancelled = file.GetLength() == 0;
    mSaveFailed = !wasCancelled && !mPlugin.writeMidiFile(file.Get());
  }

  void drawNotes(IGraphics& g, const catcher::Caught& caught) const {
    constexpr int kFewestPitches = 12;  // so that two notes do not fill the display
    int lowest = 127;
    int highest = 0;
    for (const catcher::Note& note : caught.notes) {
      lowest = std::min(lowest, note.pitch);
      highest = std::max(highest, note.pitch);
    }
    const int pitches = std::max(kFewestPitches, highest - lowest + 1);
    const int bottom = lowest - (pitches - (highest - lowest + 1)) / 2;
    const float height = mNotesArea.H() / pitches;
    const double beats = std::max(1.0, caught.endBeat - caught.startBeat);

    for (const catcher::Note& note : caught.notes) {
      const float left =
          mNotesArea.L + mNotesArea.W() * float((note.start - caught.startBeat) / beats);
      const float width = std::max(2.f, mNotesArea.W() * float(note.length / beats) - 1);
      const float top = mNotesArea.B - height * (note.pitch - bottom + 1);
      const IRECT bar = IRECT::MakeXYWH(left, top, width, std::max(2.f, height - 1));
      g.FillRect(note.isHarmony ? look::bright[2] : look::bright[1], bar.Intersect(mNotesArea));
    }
  }

  static constexpr const char* kFileName = PLUG_NAME ".mid";

  PLUG_CLASS_NAME& mPlugin;
  IRECT mTopLine, mBottomLine, mNotesArea, mSaveButton, mClearButton;
  std::string mMessage, mStatus;
  int mVersion = -1;
  bool mSaveFailed = false, mHasDragged = false;
  float mPressedX = 0, mPressedY = 0;
};
#endif
