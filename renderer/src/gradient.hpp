/*
 * Copyright 2022 Rive
 */

#pragma once

#include "rive/renderer/gpu.hpp"
#include "rive/renderer.hpp"
#include <array>

namespace rive::gpu
{

// Copies an array of colors or stops for a gradient.
// Stores the data locally if there are 4 values or fewer.
// Spills onto the heap if there are >4 values.
template <typename T> class GradDataArray
{
public:
  static_assert(std::is_trivial_v<T> && std::is_standard_layout<T>());

  GradDataArray(const T data[], size_t count)
  {
    m_data = count <= m_localData.size() ? m_localData.data() : new T[count];
    memcpy(m_data, data, count * sizeof(T));
  }

  // CG: Copies from another type, converting each element.
  template <typename U> GradDataArray(const U data[], size_t count)
      : GradDataArray(count)
  {
    for (size_t i = 0; i < count; ++i)
    {
      m_data[i] = T(data[i]);
    }
  }

  // Allocate without initializing (caller must fill in data).
  explicit GradDataArray(size_t count)
  {
    m_data = count <= m_localData.size() ? m_localData.data() : new T[count];
  }

  GradDataArray(GradDataArray&& other)
  {
    if (other.m_data == other.m_localData.data())
    {
      m_localData = other.m_localData;
      m_data = m_localData.data();
    }
    else
    {
      m_data = other.m_data;
      other.m_data = other.m_localData.data(); // Don't delete[] other.m_data.
    }
  }

  ~GradDataArray()
  {
    if (m_data != m_localData.data())
    {
      delete[] m_data;
    }
  }

  const T* get() const { return m_data; }
  const T operator[](size_t i) const { return m_data[i]; }
  T& operator[](size_t i) { return m_data[i]; }

private:
  std::array<T, 4> m_localData;
  T* m_data;
};

// RenderShader implementation for Rive's pixel local storage renderer.
class Gradient : public LITE_RTTI_OVERRIDE(RenderShader, Gradient)
{
public:
  // CG: Colors are stored in float. ColorT is ColorInt or ColorF.
  template <typename ColorT> static rcp<Gradient> MakeLinear(
      float sx,
      float sy,
      float ex,
      float ey,
      const ColorT colors[], // [count]
      const float stops[],   // [count]
      size_t count);

  template <typename ColorT> static rcp<Gradient> MakeRadial(
      float cx,
      float cy,
      float radius,
      const ColorT colors[], // [count]
      const float stops[],   // [count]
      size_t count);

  template <typename ColorT> static rcp<Gradient> MakeAngular(
      const ColorT colors[], // [count]
      const float stops[],   // [count]
      size_t count);

  PaintType paintType() const { return m_paintType; }
  const float* coeffs() const { return m_coeffs.data(); }
  const ColorF* colors() const { return m_colors.get(); }
  const float* stops() const { return m_stops.get(); }
  size_t count() const { return m_count; }
  bool isOpaque() const;

  // Get or create a modulated variant of this gradient.
  // Caches the last-used modulated gradient for efficient reuse when the same
  // modulation is requested multiple times (e.g., multiple draws in one
  // frame).
  rcp<Gradient> getModulated(float opacity, const ColorF& color) const;
  rcp<Gradient> getModulated(float opacity, ColorInt color = 0xFFFFFFFF) const
  {
    return getModulated(opacity, ColorF(color));
  }

private:
  Gradient(
      PaintType paintType,
      GradDataArray<ColorF>&& colors, // [count]
      GradDataArray<float>&& stops,   // [count]
      size_t count,
      float coeffX,
      float coeffY,
      float coeffZ)
      : m_paintType(paintType)
      , m_colors(std::move(colors))
      , m_stops(std::move(stops))
      , m_count(count)
      , m_coeffs{coeffX, coeffY, coeffZ}
  {
    assert(
        paintType == gpu::PaintType::linearGradient ||
        paintType == gpu::PaintType::radialGradient ||
        paintType == gpu::PaintType::angularGradient);
  }

  PaintType m_paintType; // Specifically, linearGradient or radialGradient.
  GradDataArray<ColorF> m_colors;
  GradDataArray<float> m_stops;
  size_t m_count;
  std::array<float, 3> m_coeffs;
  mutable gpu::TriState m_isOpaque = gpu::TriState::unknown;

  // Single-entry cache for last-used modulated gradient
  mutable rcp<Gradient> m_lastModulatedGradient;
  mutable float
      m_lastModulatedOpacity = -1.0f; // -1 as sentinel (valid range is 0..1)
  mutable ColorF m_lastModulatedColor = ColorF(0xFFFFFFFF);
};

} // namespace rive::gpu
