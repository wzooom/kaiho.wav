// The moving pearl background, in chunky dithered pixels. It follows the website's, from
// website/js/star/shaders/background.js and dither.js.
#pragma once
#include "Look.h"
#include "Pulse.h"
#include "nanovg.h"
#include <array>
#include <cstdint>
#include <vector>
using namespace iplug;
using namespace igraphics;

class Pearl final : public IControl {
public:
  // Rings spread out from the given point on every beat.
  Pearl(const IRECT& bounds, float centerX, float centerY, const SongPosition& song)
      : IControl(bounds),
        mCenterX(centerX),
        mCenterY(centerY),
        mColumns(int(std::ceil(bounds.W() / kPixel))),
        mRows(int(std::ceil(bounds.H() / kPixel))),
        mPixels(mColumns * mRows * kChannels),
        mPulse(song) {
    mIgnoreMouse = true;
    for (int step = 0; step <= kColorSteps; ++step)
      mColors[step] = colorAt(float(step) / kColorSteps);
  }

  bool IsDirty() override {
    const bool isDue = !mIsStill && secondsNow() >= mNextPaint;
    return isDue || IControl::IsDirty();
  }

  void Draw(IGraphics& g) override {
    const double now = secondsNow();
    if (now >= mNextPaint) {
      paint(mIsStill ? 0.f : float(now - mStarted));
      mNextPaint = mIsStill ? kNever : now + kSecondsPerPaint;
      mIsUploaded = false;
    }
    NVGcontext* canvas = static_cast<NVGcontext*>(g.GetDrawContext());
    upload(canvas);
    const float width = mColumns * kPixel;
    const float height = mRows * kPixel;
    nvgBeginPath(canvas);
    nvgRect(canvas, mRECT.L, mRECT.T, mRECT.W(), mRECT.H());
    nvgFillPaint(canvas, nvgImagePattern(canvas, mRECT.L, mRECT.T, width, height, 0, mPicture, 1));
    nvgFill(canvas);
    nvgBeginPath(canvas);
  }

private:
  static constexpr float kPixel = 3;
  static constexpr int kChannels = 4;
  static constexpr int kColorSteps = 9;
  static constexpr double kSecondsPerPaint = 1.0 / 15;
  static constexpr double kNever = 1e300;
  static constexpr float kRadius = 150;       // the distance that the waves are measured in
  static constexpr float kBrightness = 0.3f;  // how far from the pale colours to the bright ones
  using Color = std::array<std::uint8_t, 3>;

  static Color colorAt(float position) {
    const float stop = position * (look::kRampColors - 1);
    const int index = std::min(int(stop), look::kRampColors - 2);
    const IColor pale =
        IColor::LinearInterpolateBetween(look::pale[index], look::pale[index + 1], stop - index);
    const IColor bright = IColor::LinearInterpolateBetween(look::bright[index],
                                                           look::bright[index + 1], stop - index);
    const IColor color = IColor::LinearInterpolateBetween(pale, bright, kBrightness);
    return {std::uint8_t(color.R), std::uint8_t(color.G), std::uint8_t(color.B)};
  }

  // The order in which the pixels of a 4 by 4 block light up (a Bayer matrix), 0 to 1.
  static float ditherAt(int column, int row) {
    static constexpr int kOrder[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    return (kOrder[row % 4][column % 4] + 0.5f) / 16;
  }

  // Large, slow waves of colour, 0 to 1. Distances are in radii.
  static float liquid(float x, float y, float seconds) {
    const float time = seconds * 0.1f;
    x *= 0.55f;
    y *= 0.8f;
    const float x1 = x + 0.38f * std::sin(y * 2.1f + time * 1.7f);
    const float y1 = y + 0.38f * std::cos(x * 1.8f - time * 1.3f);
    const float x2 = x1 + 0.2f * std::sin(y1 * 4.3f - time * 2.0f);
    const float y2 = y1 + 0.2f * std::cos(x1 * 3.7f + time * 2.3f);
    return 0.5f + 0.5f * std::sin(x2 * 1.25f + y2 * 1.5f + time);
  }

  // The ring that spreads out on every beat, 0 to 1.
  static float beatRing(float x, float y, const Pulse::Now& pulse) {
    constexpr float kFurthest = 4;
    const float fromRing = (std::hypot(x, y) - float(pulse.age) * kFurthest) * 3;
    return std::exp(-fromRing * fromRing) * float(1 - pulse.age);
  }

  void paint(float seconds) {
    const Pulse::Now pulse = mPulse.now();
    std::uint8_t* pixel = mPixels.data();
    for (int row = 0; row < mRows; ++row) {
      const float y = (mCenterY - row * kPixel) / kRadius;
      for (int column = 0; column < mColumns; ++column) {
        const float x = (column * kPixel - mCenterX) / kRadius;
        float shade = liquid(x, y, seconds);
        if (pulse.strength > 0)
          shade += 0.3f * beatRing(x, y, pulse);
        const int step =
            std::clamp(int(shade * kColorSteps + ditherAt(column, row)), 0, kColorSteps);
        std::copy(mColors[step].begin(), mColors[step].end(), pixel);
        pixel[3] = 255;
        pixel += kChannels;
      }
    }
  }

  // The picture lives as long as the window's drawing context, which deletes it.
  void upload(NVGcontext* canvas) {
    if (mPicture == 0)
      mPicture = nvgCreateImageRGBA(canvas, mColumns, mRows, NVG_IMAGE_NEAREST, mPixels.data());
    else if (!mIsUploaded)
      nvgUpdateImage(canvas, mPicture, mPixels.data());
    mIsUploaded = true;
  }

  const float mCenterX, mCenterY;
  const int mColumns, mRows;
  std::vector<std::uint8_t> mPixels;
  std::array<Color, kColorSteps + 1> mColors;
  Pulse mPulse;
  const bool mIsStill = wantsLessMotion();
  const double mStarted = secondsNow();
  double mNextPaint = 0;
  int mPicture = 0;
  bool mIsUploaded = false;
};
