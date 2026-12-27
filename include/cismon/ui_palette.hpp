#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cismon {
using UiPalette = std::array<std::uint16_t, 16>;
constexpr std::uint16_t uiRgb(unsigned r, unsigned g, unsigned b) {
  return ((r & 248) << 8) | ((g & 252) << 3) | (b >> 3);
}
inline const UiPalette& factoryPalette(unsigned theme) {
  static constexpr UiPalette palettes[] = {
    {0,uiRgb(255,224,192),uiRgb(160,128,96),uiRgb(255,192,64),uiRgb(255,96,0),uiRgb(224,64,0),uiRgb(64,32,0),uiRgb(32,0,0),uiRgb(192,160,96),uiRgb(48,24,0),uiRgb(184,120,64),uiRgb(96,56,32),uiRgb(240,184,112),uiRgb(72,120,144),uiRgb(32,64,80),uiRgb(144,200,208)},
    {0,uiRgb(255,240,192),uiRgb(160,144,96),uiRgb(255,224,64),uiRgb(224,160,0),uiRgb(255,96,32),uiRgb(64,48,0),uiRgb(32,16,0),uiRgb(208,192,128),uiRgb(48,40,0),uiRgb(160,120,64),uiRgb(88,56,24),uiRgb(240,200,136),uiRgb(128,80,136),uiRgb(64,32,72),uiRgb(200,152,208)},
    {0,uiRgb(208,240,224),uiRgb(96,144,112),uiRgb(128,224,128),uiRgb(224,192,64),uiRgb(255,96,64),uiRgb(16,48,32),uiRgb(32,8,0),uiRgb(128,176,144),uiRgb(8,40,24),uiRgb(168,160,128),uiRgb(88,80,64),uiRgb(232,224,192),uiRgb(184,88,48),uiRgb(96,40,24),uiRgb(248,160,96)},
    {0,uiRgb(224,240,255),uiRgb(96,144,176),uiRgb(128,208,255),uiRgb(192,160,255),uiRgb(255,96,128),uiRgb(16,32,64),uiRgb(32,0,16),uiRgb(144,176,208),uiRgb(8,24,48),uiRgb(184,208,224),uiRgb(88,128,152),uiRgb(240,248,255),uiRgb(136,104,192),uiRgb(64,40,104),uiRgb(208,176,248)}
  };
  return palettes[theme % 4];
}
inline std::uint16_t uiHsv(int hue, float saturation, float value) {
  hue = (hue % 360 + 360) % 360;
  const float c = value * saturation, x = c * (1 - std::abs(std::fmod(hue / 60.f, 2.f) - 1)), m = value - c;
  float r = 0, g = 0, b = 0;
  if (hue < 60) { r = c; g = x; }
  else if (hue < 120) { r = x; g = c; }
  else if (hue < 180) { g = c; b = x; }
  else if (hue < 240) { g = x; b = c; }
  else if (hue < 300) { r = x; b = c; }
  else { r = c; b = x; }
  return uiRgb((r + m) * 255, (g + m) * 255, (b + m) * 255);
}
inline UiPalette generatePalette(int hue) {
  return {0,uiHsv(hue,.12f,.96f),uiHsv(hue,.28f,.58f),uiHsv(hue,.68f,.98f),
    uiHsv(hue + 35,.8f,.95f),uiRgb(248,72,64),uiHsv(hue,.65f,.23f),uiRgb(32,0,0),
    uiHsv(hue + 70,.38f,.74f),uiHsv(hue,.72f,.13f),uiHsv(hue + 12,.42f,.76f),
    uiHsv(hue + 12,.55f,.38f),uiHsv(hue + 12,.22f,.95f),uiHsv(hue + 155,.58f,.7f),
    uiHsv(hue + 155,.65f,.35f),uiHsv(hue + 155,.3f,.95f)};
}
}
