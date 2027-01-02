// The plugin's liquid chrome piece from the website. It turns slowly and swells on the beat.
// tools/chrome_icons.cjs films the pieces.
#pragma once
#include "Pulse.h"
using namespace iplug;
using namespace igraphics;

class ChromeIcon final : public IControl {
public:
  static constexpr float kSize = 116;

  ChromeIcon(const IRECT& bounds, const IBitmap& film, const SongPosition& song)
      : IControl(bounds), mFilm(film), mPulse(song) {
    mIgnoreMouse = true;
  }

  bool IsDirty() override {
    const bool isDue = !mIsStill && secondsNow() >= mNextFrame;
    return isDue || IControl::IsDirty();
  }

  void Draw(IGraphics& g) override {
    const double now = secondsNow();
    mNextFrame = now + kSecondsPerFrame;
    const float swell = 0.84f + 0.16f * float(mPulse.now().strength);
    const double turn = mIsStill ? 0 : (now - mStarted) * 2 * PI / kSecondsPerTurn;
    const double place = (0.5 + 0.5 * std::sin(turn)) * (kFrames - 1);
    const int frame = std::min(int(place), kFrames - 2);

    g.PathTransformSave();
    g.PathTransformTranslate(mRECT.MW(), mRECT.MH());
    g.PathTransformScale(swell);
    drawFrame(g, frame, 1);
    drawFrame(g, frame + 1, float(place - frame));  // fading between frames looks smooth
    g.PathTransformRestore();
  }

private:
  // These match tools/chrome_icons.cjs.
  static constexpr int kFrames = 30;
  static constexpr int kFramesPerRow = 6;
  static constexpr double kSecondsPerTurn = 9;
  static constexpr double kSecondsPerFrame = 1.0 / 30;

  void drawFrame(IGraphics& g, int frame, float weight) const {
    const IRECT place(-kSize / 2, -kSize / 2, kSize / 2, kSize / 2);
    const int left = frame % kFramesPerRow * int(kSize);
    const int top = frame / kFramesPerRow * int(kSize);
    const IBlend blend(EBlend::Default, weight);
    g.DrawBitmap(mFilm, place, left, top, &blend);
  }

  const IBitmap mFilm;
  Pulse mPulse;
  const bool mIsStill = wantsLessMotion();
  const double mStarted = secondsNow();
  double mNextFrame = 0;
};
