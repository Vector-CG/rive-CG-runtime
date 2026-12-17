#ifndef _RIVE_PAINT_COLOR_HPP_
#define _RIVE_PAINT_COLOR_HPP_
#include <cmath>
#include <cstdint>

namespace rive
{
using ColorInt = uint32_t;

// CG: An unmultiplied color held in float, so fades and color animations don't
// round to 8 bits on the way to the renderer. Channels are 0..1. Kept trivial so
// it can be copied as plain data.
struct ColorF
{
  ColorF() = default;
  constexpr ColorF(float r_, float g_, float b_, float a_)
      : r(r_), g(g_), b(b_), a(a_)
  {}
  explicit constexpr ColorF(ColorInt color)
      : r(((color >> 16) & 0xff) / 255.f)
      , g(((color >> 8) & 0xff) / 255.f)
      , b((color & 0xff) / 255.f)
      , a(((color >> 24) & 0xff) / 255.f)
  {}

  // Rounds to the nearest 8-bit color.
  ColorInt toInt() const;

  bool operator==(const ColorF& o) const
  {
    return r == o.r && g == o.g && b == o.b && a == o.a;
  }
  bool operator!=(const ColorF& o) const { return !(*this == o); }

  float r, g, b, a;
};

uint8_t opacityToAlpha(float opacity);

ColorInt colorARGB(int a, int r, int g, int b);

unsigned int colorRed(ColorInt value);

unsigned int colorGreen(ColorInt value);

unsigned int colorBlue(ColorInt value);

unsigned int colorAlpha(ColorInt value);

void UnpackColorToRGBA8(ColorInt color, uint8_t out[4]);

void UnpackColorToRGBA32F(ColorInt color, float out[4]);

void UnpackColorToRGBA32FPremul(ColorInt color, float out[4]);

float colorOpacity(unsigned int value);

ColorInt colorWithAlpha(ColorInt value, unsigned int a);

ColorInt colorWithOpacity(ColorInt value, float opacity);

ColorInt colorModulateOpacity(ColorInt value, float opacity);

// Multiplies value by color per channel, and its alpha by opacity too.
ColorInt colorModulate(ColorInt value, ColorInt color, float opacity = 1.0f);

ColorInt colorLerp(ColorInt from, ColorInt to, float mix);

// CG: The same operations without rounding to 8 bits.
ColorF colorModulateOpacity(const ColorF& value, float opacity);
ColorF colorModulate(
    const ColorF& value,
    const ColorF& color,
    float opacity = 1.0f);
ColorF colorLerp(const ColorF& from, const ColorF& to, float mix);
} // namespace rive
#endif
