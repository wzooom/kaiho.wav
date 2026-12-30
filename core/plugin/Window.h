// The window every plugin shares, drawn from its tables. Same look as the website:
// white paper, black ink, one loud colour.
#pragma once
#if IPLUG_EDITOR
#include "names.h"
using namespace iplug; using namespace igraphics;

namespace look {
const IColor paper(255, 255, 255, 255), ink(255, 10, 10, 11), dot(255, 214, 214, 219), soft(255, 110, 110, 118);
const IColor loud(255, PLUG_ACCENT_R, PLUG_ACCENT_G, PLUG_ACCENT_B);
constexpr float kEdge = 24, kHead = 64, kDisplay = 150, kCellH = 104, kFooter = 26;
constexpr int kPerRow = 6;
}

class Paper final : public IControl {
public:
  Paper(const IRECT& r) : IControl(r) { mIgnoreMouse = true; }
  void Draw(IGraphics& g) override {
    g.FillRect(look::paper, mRECT);
    for (float y = 10; y < mRECT.B; y += 12) for (float x = 10; x < mRECT.R; x += 12) g.FillRect(look::dot, IRECT(x, y, x + 1, y + 1));
  }
};

class Curve final : public IControl {
public:
  Curve(const IRECT& r, PLUG_CLASS_NAME& p) : IControl(r), mPlug(p) { mIgnoreMouse = true; }
  bool IsDirty() override {
    bool moved = false; const float h = mPlug.playhead(); if (h != mHead) { mHead = h; moved = true; }
    for (int i = 0; i < kNumParams; ++i) { const double v = mPlug.GetParam(i)->Value(); if (v != mSeen[i]) { mSeen[i] = v; moved = true; } }
    return moved || IControl::IsDirty();
  }
  void Draw(IGraphics& g) override {
    double p[kNumParams]; for (int i = 0; i < kNumParams; ++i) p[i] = mPlug.GetParam(i)->Value();
    g.FillRect(look::ink, mRECT);
    const IRECT r = mRECT.GetPadded(-12); const int n = 240;
    auto y = [&](double x) { return r.B - float(gs::clamp01(PluginDSP::picture(p, x))) * r.H(); };
    g.PathMoveTo(r.L, r.B); for (int i = 0; i <= n; ++i) g.PathLineTo(r.L + r.W() * i / n, y(double(i) / n)); g.PathLineTo(r.R, r.B); g.PathClose();
    g.PathFill(IPattern(look::loud));
    if (mHead >= 0) { const float x = r.L + r.W() * std::min(1.f, mHead); g.DrawLine(look::paper, x, r.T, x, r.B, nullptr, 1.5f); g.FillCircle(look::paper, x, y(mHead), 5); }
  }
private:
  PLUG_CLASS_NAME& mPlug; float mHead = -1; double mSeen[kNumParams] = {};
};

class Knob final : public IKnobControlBase {
public:
  Knob(const IRECT& r, int param) : IKnobControlBase(r, param) {}
  void Draw(IGraphics& g) override {
    const IRECT dial = mRECT.GetFromTop(mRECT.H() - 36).GetCentredInside(52); const float cx = dial.MW(), cy = dial.MH(), rad = 24;
    const float a = -135.f + 270.f * float(GetValue());
    g.DrawArc(look::dot, cx, cy, rad, -135, 135, nullptr, 5);
    if (GetValue() > 0.001) g.DrawArc(look::loud, cx, cy, rad, -135, a, nullptr, 5);
    g.FillCircle(look::ink, cx, cy, 16.5f); g.DrawRadialLine(look::paper, cx, cy, a, 5, 14, nullptr, 2.5f);
    WDL_String v; GetParam()->GetDisplayWithLabel(v);
    if (GetParam()->Type() == IParam::kTypeDouble) { const double x = GetParam()->Value(), m = std::abs(x); v.SetFormatted(32, m < 10 && std::abs(x - std::round(x)) > 0.05 ? "%.1f %s" : "%.0f %s", x, GetParam()->GetLabel()); }
    const IRECT words = mRECT.GetFromBottom(36);
    g.DrawText(IText(14, look::ink), GetParam()->GetName(), words.GetFromTop(18));
    g.DrawText(IText(13, look::soft), v.Get(), words.GetFromBottom(18));
  }
  void OnMouseDblClick(float, float, const IMouseMod&) override { SetValueToDefault(); }
};

// Click for a menu, or flip if there are only two states.
class Pick final : public IControl {
public:
  Pick(const IRECT& r, int param) : IControl(r, param) {}
  void Draw(IGraphics& g) override {
    const IRECT box = mRECT.GetFromTop(mRECT.H() - 36).GetCentredInside(mRECT.W() - 8, 34); const bool on = PluginDSP::kParams[GetParamIdx()].kind == gs::Param::Switch && GetValue() > 0.5;
    g.FillRoundRect(on ? look::loud : look::ink, box, 17);
    WDL_String v; GetParam()->GetDisplay(v); g.DrawText(IText(14, on ? look::ink : look::paper), v.Get(), box);
    g.DrawText(IText(14, look::ink), GetParam()->GetName(), mRECT.GetFromBottom(36).GetFromTop(18));
  }
  void OnMouseDown(float, float, const IMouseMod&) override {
    if (PluginDSP::kParams[GetParamIdx()].kind == gs::Param::Switch) { SetValue(GetValue() > 0.5 ? 0 : 1); SetDirty(true); }
    else PromptUserInput(mRECT);
  }
};

class Presets final : public IControl {
public:
  Presets(const IRECT& r, PLUG_CLASS_NAME& p) : IControl(r), mPlug(p) {}
  bool IsDirty() override { const int c = mPlug.currentPreset(); if (c != mNow) { mNow = c; return true; } return IControl::IsDirty(); }
  void Draw(IGraphics& g) override {
    g.FillRoundRect(look::paper, mRECT, 17); g.DrawRoundRect(look::ink, mRECT, 17, nullptr, 1.5f);
    g.DrawText(IText(15, look::ink), "<", mRECT.GetFromLeft(34)); g.DrawText(IText(15, look::ink), ">", mRECT.GetFromRight(34));
    g.DrawText(IText(15, look::ink), mNow < 0 ? "Your own settings" : names::kShown[mNow], mRECT.GetHPadded(-34));
  }
  void OnMouseDown(float x, float, const IMouseMod&) override {
    const int n = int(std::size(PluginDSP::kPresets)); const int now = mPlug.currentPreset();
    if (x < mRECT.L + 34) return mPlug.choosePreset(now <= 0 ? n - 1 : now - 1);
    if (x > mRECT.R - 34) return mPlug.choosePreset((now + 1) % n);
    mMenu.Clear();
    for (int i = 0; i < n; ++i) { WDL_String s(names::kShown[i]); if (*names::kAbout[i]) s.AppendFormatted(96, "  (%s)", names::kAbout[i]); mMenu.AddItem(s.Get(), -1, i == now ? IPopupMenu::Item::kChecked : IPopupMenu::Item::kNoFlags); }
    GetUI()->CreatePopupMenu(*this, mMenu, mRECT);
  }
  void OnPopupMenuSelection(IPopupMenu* m, int) override { if (m && m->GetChosenItemIdx() >= 0) mPlug.choosePreset(m->GetChosenItemIdx()); }
private:
  PLUG_CLASS_NAME& mPlug; IPopupMenu mMenu; int mNow = -2;
};

inline void layoutWindow(PLUG_CLASS_NAME& plug, IGraphics* g) {
  using namespace look;
  g->AttachCornerResizer(EUIResizerMode::Scale, false);
  g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf"); g->LoadFont("Title", "Jacquard24-Regular.ttf");
  const IRECT all = g->GetBounds(); g->AttachControl(new Paper(all));
  const IRECT head = all.GetPadded(-kEdge, -14, -kEdge, 0).GetFromTop(kHead - 14);
  g->AttachControl(new ITextControl(head.GetFromLeft(300), PLUG_NAME, IText(46, ink, "Title", EAlign::Near, EVAlign::Middle)));
  g->AttachControl(new Presets(head.GetFromRight(300).GetMidVPadded(17), plug));
  const IRECT show = all.GetReducedFromTop(kHead + 8).GetFromTop(kDisplay).GetHPadded(-kEdge);
  g->AttachControl(new Curve(show, plug));
  const IRECT grid = all.GetReducedFromTop(kHead + 8 + kDisplay + 14).GetHPadded(-kEdge);
  const float w = grid.W() / kPerRow;
  for (int i = 0; i < kNumParams; ++i) {
    const IRECT cell = IRECT::MakeXYWH(grid.L + (i % kPerRow) * w, grid.T + (i / kPerRow) * (kCellH + 6), w, kCellH);
    IControl* c = PluginDSP::kParams[i].kind == gs::Param::Knob ? static_cast<IControl*>(new Knob(cell, i)) : new Pick(cell, i);
    c->SetTooltip(PluginDSP::kParams[i].help); g->AttachControl(c);
  }
  g->EnableTooltips(true);
  const IRECT foot = all.GetFromBottom(kFooter).GetHPadded(-kEdge);
  g->AttachControl(new ITextControl(foot, PLUG_MFR "  " PLUG_VERSION_STR, IText(12, soft, "Roboto-Regular", EAlign::Far)));
  if (names::kHasArtists) g->AttachControl(new ITextControl(foot, names::kArtistNote, IText(11, soft, "Roboto-Regular", EAlign::Near)));
}
#endif
