/*
 * Copyright 2022 Rive
 */

#include "rive/factory.hpp"
#include "rive/math/aabb.hpp"
#include "rive/math/raw_path.hpp"
#include "rive/text/raw_text.hpp"
#ifdef WITH_RIVE_TEXT
#include "rive/text/font_hb.hpp"
#endif

using namespace rive;

// CG: Float gradient factories. A Factory that doesn't override them gets
// 8-bit colors.
static std::vector<ColorInt> round_colors(const ColorF colors[], size_t count)
{
  std::vector<ColorInt> rounded(count);
  for (size_t i = 0; i < count; ++i)
  {
    rounded[i] = colors[i].toInt();
  }
  return rounded;
}

rcp<RenderShader> Factory::makeLinearGradientF(
    float sx,
    float sy,
    float ex,
    float ey,
    const ColorF colors[],
    const float stops[],
    size_t count)
{
  return makeLinearGradient(
      sx,
      sy,
      ex,
      ey,
      round_colors(colors, count).data(),
      stops,
      count);
}

rcp<RenderShader> Factory::makeRadialGradientF(
    float cx,
    float cy,
    float radius,
    const ColorF colors[],
    const float stops[],
    size_t count)
{
  return makeRadialGradient(
      cx,
      cy,
      radius,
      round_colors(colors, count).data(),
      stops,
      count);
}

rcp<RenderShader> Factory::makeAngularGradientF(
    const ColorF colors[],
    const float stops[],
    size_t count)
{
  return makeAngularGradient(round_colors(colors, count).data(), stops, count);
}

rcp<RenderPath> Factory::makeRenderPath(const AABB& r)
{
  RawPath rawPath;
  rawPath.addRect(r);
  return makeRenderPath(rawPath, FillRule::nonZero);
}

rcp<Font> Factory::decodeFont(Span<const uint8_t> span)
{
#ifdef WITH_RIVE_TEXT
  return HBFont::Decode(span);
#else
  return nullptr;
#endif
}

rcp<Font> Factory::decodeFont(std::vector<uint8_t>&& bytes)
{
#ifdef WITH_RIVE_TEXT
  return HBFont::Decode(std::move(bytes));
#else
  return nullptr;
#endif
}

rcp<AudioSource> Factory::decodeAudio(Span<const uint8_t> span)
{
#ifdef WITH_RIVE_AUDIO
  return AudioSource::MakeAudioSource(
      SimpleArray<uint8_t>(span.data(), span.size()));
#else
  return nullptr;
#endif
}
