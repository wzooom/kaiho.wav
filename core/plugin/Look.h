// Colours and sizes shared by everything in the window. The colours are the website's Pearl scheme,
// from website/js/palettes.js.
#pragma once
#include "IGraphicsStructs.h"

namespace look {
using iplug::igraphics::IColor;

const IColor ink(255, 13, 28, 66);
const IColor soft(255, 84, 92, 124);
const IColor paper(255, 255, 255, 255);
const IColor loud(255, 176, 72, 170);  // a little darker than the website's, for white text
const IColor ring(255, 205, 206, 228);

constexpr int kRampColors = 4;
const IColor pale[kRampColors] = {
    {255, 255, 244, 243}, {255, 254, 230, 251}, {255, 229, 237, 254}, {255, 222, 249, 254}};
const IColor bright[kRampColors] = {
    {255, 254, 195, 194}, {255, 247, 162, 239}, {255, 154, 186, 254}, {255, 91, 227, 249}};

// Sizes in pixels. tools/generate.py works out the window's height from the same ones.
constexpr float kEdge = 24;
constexpr float kHeaderHeight = 108;
constexpr float kDisplayHeight = 150;
constexpr float kDisplayRadius = 16;
constexpr float kControlsTop = kHeaderHeight + kDisplayHeight + 14;
constexpr float kControlHeight = 104;
constexpr float kRowHeight = kControlHeight + 6;
constexpr float kFooterHeight = 26;
constexpr int kControlsPerRow = 6;

constexpr float kLineHeight = 18;
constexpr float kLabelHeight = 2 * kLineHeight;  // a control's name, and its value below that
constexpr float kPillHeight = 34;
constexpr float kPillRadius = kPillHeight / 2;
}  // namespace look
