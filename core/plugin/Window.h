// The window every plugin shares, drawn from its tables. Same look as the website:
// white paper, black ink, one loud colour.
#pragma once
#if IPLUG_EDITOR
#include "names.h"
using namespace iplug;
using namespace igraphics;

namespace look {
const IColor paper(255, 255, 255, 255);
const IColor ink(255, 10, 10, 11);
const IColor dot(255, 214, 214, 219);
const IColor soft(255, 110, 110, 118);
const IColor loud(255, PLUG_ACCENT_R, PLUG_ACCENT_G, PLUG_ACCENT_B);

// Sizes in pixels. tools/generate.py works out the window's height from the same ones.
constexpr float kEdge = 24;
constexpr float kHeaderTop = 14;
constexpr float kHeaderHeight = 64;
constexpr float kDisplayTop = kHeaderHeight + 8;
constexpr float kDisplayHeight = 150;
constexpr float kControlsTop = kDisplayTop + kDisplayHeight + 14;
constexpr float kControlHeight = 104;
constexpr float kRowHeight = kControlHeight + 6;
constexpr float kFooterHeight = 26;
constexpr int kControlsPerRow = 6;

constexpr float kLineHeight = 18;
constexpr float kLabelHeight = 2 * kLineHeight;  // a control's name, and its value below that
constexpr float kPillHeight = 34;
constexpr float kPillRadius = kPillHeight / 2;
}  // namespace look

inline bool isSwitch(int param) {
  return PluginDSP::kParams[param].kind == gs::Param::Switch;
}

// The background: white with a grid of dots.
class Paper final : public IControl {
public:
  Paper(const IRECT& bounds) : IControl(bounds) { mIgnoreMouse = true; }

  void Draw(IGraphics& g) override {
    constexpr float kFirstDot = 10;
    constexpr float kDotSpacing = 12;
    g.FillRect(look::paper, mRECT);
    for (float y = kFirstDot; y < mRECT.B; y += kDotSpacing) {
      for (float x = kFirstDot; x < mRECT.R; x += kDotSpacing) {
        g.FillRect(look::dot, IRECT(x, y, x + 1, y + 1));
      }
    }
  }
};

// The display: PluginDSP::picture for the current knobs, with the playhead moving along it.
class Curve final : public IControl {
public:
  Curve(const IRECT& bounds, PLUG_CLASS_NAME& plugin) : IControl(bounds), mPlugin(plugin) {
    mIgnoreMouse = true;
  }

  bool IsDirty() override {
    const float playhead = mPlugin.playhead();
    bool changed = playhead != mPlayhead;
    mPlayhead = playhead;
    if (updateParams())
      changed = true;
    return changed || IControl::IsDirty();
  }

  void Draw(IGraphics& g) override {
    updateParams();
    g.FillRect(look::ink, mRECT);
    const IRECT area = mRECT.GetPadded(-12);
    drawCurve(g, area);
    if (mPlayhead >= 0)
      drawPlayhead(g, area);
  }

private:
  // Returns true if a knob has moved since the last call.
  bool updateParams() {
    bool changed = false;
    for (int i = 0; i < kNumParams; ++i) {
      const double value = mPlugin.GetParam(i)->Value();
      if (value != mParams[i])
        changed = true;
      mParams[i] = value;
    }
    return changed;
  }

  void drawCurve(IGraphics& g, const IRECT& area) const {
    constexpr int kSegments = 240;
    g.PathMoveTo(area.L, area.B);
    for (int i = 0; i <= kSegments; ++i) {
      g.PathLineTo(area.L + area.W() * i / kSegments, heightAt(double(i) / kSegments, area));
    }
    g.PathLineTo(area.R, area.B);
    g.PathClose();
    g.PathFill(IPattern(look::loud));
  }

  void drawPlayhead(IGraphics& g, const IRECT& area) const {
    const float x = area.L + area.W() * std::min(1.f, mPlayhead);
    g.DrawLine(look::paper, x, area.T, x, area.B, nullptr, 1.5f);
    g.FillCircle(look::paper, x, heightAt(mPlayhead, area), 5);
  }

  // The curve's y coordinate on screen, where x goes from 0 to 1 across the display.
  float heightAt(double x, const IRECT& area) const {
    return area.B - float(gs::clamp01(PluginDSP::picture(mParams, x))) * area.H();
  }

  PLUG_CLASS_NAME& mPlugin;
  float mPlayhead = -1;
  double mParams[kNumParams] = {};
};

class Knob final : public IKnobControlBase {
public:
  Knob(const IRECT& bounds, int param) : IKnobControlBase(bounds, param) {}

  void Draw(IGraphics& g) override {
    drawDial(g);
    const IRECT label = mRECT.GetFromBottom(look::kLabelHeight);
    g.DrawText(IText(14, look::ink), GetParam()->GetName(), label.GetFromTop(look::kLineHeight));
    g.DrawText(IText(13, look::soft), valueText().Get(), label.GetFromBottom(look::kLineHeight));
  }

  void OnMouseDblClick(float, float, const IMouseMod&) override { SetValueToDefault(); }

private:
  void drawDial(IGraphics& g) const {
    constexpr float kMaxAngle = 135;  // degrees either side of straight up
    constexpr float kRingRadius = 24;
    constexpr float kRingThickness = 5;
    const IRECT dial = mRECT.GetReducedFromBottom(look::kLabelHeight).GetCentredInside(52);
    const float x = dial.MW();
    const float y = dial.MH();
    const float angle = -kMaxAngle + 2 * kMaxAngle * float(GetValue());

    g.DrawArc(look::dot, x, y, kRingRadius, -kMaxAngle, kMaxAngle, nullptr, kRingThickness);
    if (GetValue() > 0.001) {
      g.DrawArc(look::loud, x, y, kRingRadius, -kMaxAngle, angle, nullptr, kRingThickness);
    }
    g.FillCircle(look::ink, x, y, 16.5f);
    g.DrawRadialLine(look::paper, x, y, angle, 5, 14, nullptr, 2.5f);
  }

  // The value and its unit, with a decimal only where it matters: small values that are not whole.
  WDL_String valueText() const {
    const double value = GetParam()->Value();
    const bool isWhole = std::abs(value - std::round(value)) <= 0.05;
    const char* format = std::abs(value) < 10 && !isWhole ? "%.1f %s" : "%.0f %s";
    WDL_String text;
    text.SetFormatted(32, format, value, GetParam()->GetLabel());
    return text;
  }
};

// Click for a menu, or flip if there are only two states.
class Pick final : public IControl {
public:
  Pick(const IRECT& bounds, int param) : IControl(bounds, param) {
    DisablePrompt(false);      // iPlug2 leaves menus off unless asked
    mDblAsSingleClick = true;  // so that quick clicks all count
  }

  void Draw(IGraphics& g) override {
    const IRECT pill = mRECT.GetReducedFromBottom(look::kLabelHeight)
                           .GetCentredInside(mRECT.W() - 8, look::kPillHeight);
    const IRECT label = mRECT.GetFromBottom(look::kLabelHeight);
    const bool lit = isSwitch(GetParamIdx()) && GetValue() > 0.5;
    WDL_String value;
    GetParam()->GetDisplay(value);

    g.FillRoundRect(lit ? look::loud : look::ink, pill, look::kPillRadius);
    g.DrawText(IText(14, lit ? look::ink : look::paper), value.Get(), pill);
    g.DrawText(IText(14, look::ink), GetParam()->GetName(), label.GetFromTop(look::kLineHeight));
  }

  void OnMouseDown(float, float, const IMouseMod&) override {
    if (isSwitch(GetParamIdx())) {
      SetValue(GetValue() > 0.5 ? 0 : 1);
      SetDirty(true);
    } else {
      PromptUserInput(mRECT);
    }
  }
};

// The preset name, with an arrow on each side. Clicking the name opens a menu.
class Presets final : public IControl {
public:
  Presets(const IRECT& bounds, PLUG_CLASS_NAME& plugin) : IControl(bounds), mPlugin(plugin) {
    mDblAsSingleClick = true;  // so that quick clicks on an arrow all count
  }

  bool IsDirty() override {
    const int current = mPlugin.currentPreset();
    const bool changed = current != mShown;
    mShown = current;
    return changed || IControl::IsDirty();
  }

  void Draw(IGraphics& g) override {
    const IText text(15, look::ink);
    const char* name = mShown < 0 ? "Your own settings" : names::kShown[mShown];
    g.FillRoundRect(look::paper, mRECT, look::kPillRadius);
    g.DrawRoundRect(look::ink, mRECT, look::kPillRadius, nullptr, 1.5f);
    g.DrawText(text, "<", mRECT.GetFromLeft(kArrowWidth));
    g.DrawText(text, ">", mRECT.GetFromRight(kArrowWidth));
    g.DrawText(text, name, mRECT.GetHPadded(-kArrowWidth));
  }

  void OnMouseDown(float x, float, const IMouseMod&) override {
    const int current = mPlugin.currentPreset();  // -1 for your own settings
    if (x < mRECT.L + kArrowWidth) {
      mPlugin.choosePreset(current <= 0 ? kNumPresets - 1 : current - 1);
    } else if (x > mRECT.R - kArrowWidth) {
      mPlugin.choosePreset((current + 1) % kNumPresets);
    } else {
      openMenu(current);
    }
  }

  void OnPopupMenuSelection(IPopupMenu* menu, int) override {
    if (menu && menu->GetChosenItemIdx() >= 0)
      mPlugin.choosePreset(menu->GetChosenItemIdx());
  }

private:
  static constexpr float kArrowWidth = 34;
  static constexpr int kNotDrawnYet = -2;

  void openMenu(int current) {
    mMenu.Clear();
    for (int i = 0; i < kNumPresets; ++i) {
      WDL_String text(names::kShown[i]);
      const bool hasNote = names::kAbout[i][0] != '\0';
      if (hasNote)
        text.AppendFormatted(96, "  (%s)", names::kAbout[i]);
      const auto flags = i == current ? IPopupMenu::Item::kChecked : IPopupMenu::Item::kNoFlags;
      mMenu.AddItem(text.Get(), -1, flags);
    }
    GetUI()->CreatePopupMenu(*this, mMenu, mRECT);
  }

  PLUG_CLASS_NAME& mPlugin;
  IPopupMenu mMenu;
  int mShown = kNotDrawnYet;
};

#if PLUG_CATCHES_NOTES
#include "CaughtNotes.h"
using PluginDisplay = CaughtNotes;
#else
using PluginDisplay = Curve;
#endif

inline void addHeader(PLUG_CLASS_NAME& plugin, IGraphics* graphics, const IRECT& window) {
  const IRECT header = window.GetPadded(-look::kEdge, -look::kHeaderTop, -look::kEdge, 0)
                           .GetFromTop(look::kHeaderHeight - look::kHeaderTop);
  const IText titleText(46, look::ink, "Title", EAlign::Near, EVAlign::Middle);
  const IRECT presets = header.GetFromRight(300).GetMidVPadded(look::kPillHeight / 2);
  graphics->AttachControl(new ITextControl(header.GetFromLeft(300), PLUG_NAME, titleText));
  graphics->AttachControl(new Presets(presets, plugin));
}

inline void addDisplay(PLUG_CLASS_NAME& plugin, IGraphics* graphics, const IRECT& window) {
  const IRECT display = window.GetReducedFromTop(look::kDisplayTop)
                            .GetFromTop(look::kDisplayHeight)
                            .GetHPadded(-look::kEdge);
  graphics->AttachControl(new PluginDisplay(display, plugin));
}

inline void addControls(IGraphics* graphics, const IRECT& window) {
  const IRECT grid = window.GetReducedFromTop(look::kControlsTop).GetHPadded(-look::kEdge);
  const float width = grid.W() / look::kControlsPerRow;
  for (int i = 0; i < kNumParams; ++i) {
    const int column = i % look::kControlsPerRow;
    const int row = i / look::kControlsPerRow;
    const IRECT cell = IRECT::MakeXYWH(grid.L + column * width, grid.T + row * look::kRowHeight,
                                       width, look::kControlHeight);
    const gs::Param& param = PluginDSP::kParams[i];
    IControl* control = nullptr;
    if (param.kind == gs::Param::Knob) {
      control = new Knob(cell, i);
    } else {
      control = new Pick(cell, i);
    }
    control->SetTooltip(param.help);
    graphics->AttachControl(control);
  }
  graphics->EnableTooltips(true);
}

inline void addFooter(IGraphics* graphics, const IRECT& window) {
  const IRECT footer = window.GetFromBottom(look::kFooterHeight).GetHPadded(-look::kEdge);
  const IText versionText(12, look::soft, "Roboto-Regular", EAlign::Far);
  graphics->AttachControl(new ITextControl(footer, PLUG_MFR "  " PLUG_VERSION_STR, versionText));
  if (names::kHasArtists) {
    const IText artistText(11, look::soft, "Roboto-Regular", EAlign::Near);
    graphics->AttachControl(new ITextControl(footer, names::kArtistNote, artistText));
  }
}

inline void layoutWindow(PLUG_CLASS_NAME& plugin, IGraphics* graphics) {
  graphics->AttachCornerResizer(EUIResizerMode::Scale, false);
  graphics->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
  graphics->LoadFont("Title", "Jacquard24-Regular.ttf");
  const IRECT window = graphics->GetBounds();
  graphics->AttachControl(new Paper(window));
  addHeader(plugin, graphics, window);
  addDisplay(plugin, graphics, window);
  addControls(graphics, window);
  addFooter(graphics, window);
}
#endif
