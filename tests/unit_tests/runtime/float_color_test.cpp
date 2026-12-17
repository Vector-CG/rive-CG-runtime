// CG: Colors stay unrounded while they animate, and 8-bit reads and writes keep
// working as before.

#include "rive/animation/blend_accumulator.hpp"
#include "rive/animation/keyframe_color.hpp"
#include "rive/color_property.hpp"
#include "rive/data_bind/data_values/data_value_color.hpp"
#include "rive/generated/core_registry.hpp"
#include "rive/shapes/paint/gradient_stop.hpp"
#include "rive/shapes/paint/solid_color.hpp"
#include "rive/viewmodel/viewmodel_instance_color.hpp"
#include <catch.hpp>

using namespace rive;

namespace
{
constexpr int kKey = SolidColorBase::colorValuePropertyKey;

// Counts how often it hears about a change.
class CountingColor : public SolidColor
{
public:
  int changes = 0;

protected:
  void colorValueChanged() override { changes++; }
};
} // namespace

TEST_CASE("every 8-bit channel value survives the trip to float", "[color]")
{
  for (uint32_t i = 0; i < 256; ++i)
  {
    const ColorInt color = (i << 24) | ((255 - i) << 16) | (i << 8) | (i ^ 85);
    CHECK(ColorF(color).toInt() == color);
  }
  CHECK(ColorF(0xffffffff).a == 1.0f);
}

TEST_CASE("float color operations clamp and keep opaque colors opaque", "[color]")
{
  CHECK(colorModulateOpacity(ColorF(0xffffffff), 2.0f).a == 1.0f);
  CHECK(colorModulateOpacity(ColorF(0xffffffff), -1.0f).a == 0.0f);
  for (float mix : {0.1f, 0.3f, 0.7f, 0.9f})
  {
    CHECK(colorLerp(ColorF(0xff102030), ColorF(0xff405060), mix).a == 1.0f);
  }
  // Interpolators can overshoot.
  CHECK(colorLerp(ColorF(0xff000000), ColorF(0xffffffff), 1.5f).r == 1.0f);
  CHECK(colorLerp(ColorF(0xff000000), ColorF(0xffffffff), 1.0f).r == 1.0f);
}

TEST_CASE("a color keeps changes smaller than one 8-bit step", "[color]")
{
  CountingColor color;
  const ColorF a(0.5f, 0.5f, 0.5f, 1.0f);
  const ColorF b(0.5001f, 0.5f, 0.5f, 1.0f);
  REQUIRE(a.toInt() == b.toInt());

  setColorF(&color, kKey, a);
  CHECK(color.changes == 1);
  setColorF(&color, kKey, b);
  CHECK(color.changes == 2);
  CHECK(getColorF(&color, kKey) == b);
  // Setting the same value again isn't a change.
  setColorF(&color, kKey, b);
  CHECK(color.changes == 2);
  // Readers of the 8-bit value see it rounded.
  CHECK((ColorInt)CoreRegistry::getColor(&color, kKey) == b.toInt());
}

TEST_CASE("setting an 8-bit color replaces the unrounded one", "[color]")
{
  SolidColor color;
  const ColorF animated(0.5001f, 0.5f, 0.5f, 1.0f);
  color.colorValueF(animated);
  // The same 8-bit color still has to land exactly.
  CoreRegistry::setColor(&color, kKey, (int)animated.toInt());
  CHECK(color.colorValueF() == ColorF(animated.toInt()));

  ViewModelInstanceColor value;
  value.propertyValueF(animated);
  CHECK(value.propertyValueF() == animated);
  value.propertyValue((int)animated.toInt());
  CHECK(value.propertyValueF() == ColorF(animated.toInt()));
}

TEST_CASE("color keyframes mix without rounding", "[color][animation]")
{
  KeyFrameColor from, to;
  from.value((int)0xff101010);
  to.value((int)0xff111111);
  to.frame(60);
  from.computeSeconds(60);
  to.computeSeconds(60);

  GradientStop stop;
  from.applyInterpolation(
      &stop,
      GradientStopBase::colorValuePropertyKey,
      0.25f,
      &to,
      1.0f,
      nullptr);
  CHECK(stop.colorValueF().r == Approx(16.25f / 255));
}

TEST_CASE("blended colors accumulate without rounding", "[color][animation]")
{
  SolidColor color;
  color.colorValue((int)0xff101010);
  BlendAccumulator accumulator;
  // Each step is too small to move an 8-bit color, and all of them have to add
  // up.
  for (int i = 0; i < 10; ++i)
  {
    accumulator.applyColor(&color, kKey, 0.01f, ColorF(0xff202020));
  }
  accumulator.flush();
  const float expected = 32 - 16 * std::pow(0.99f, 10.0f);
  CHECK(color.colorValueF().g == Approx(expected / 255));
}

TEST_CASE("bound colors ease without rounding", "[color][data binding]")
{
  DataValueColor from((int)0xff101010), to((int)0xff111111), out;
  from.interpolate(&to, &out, 0.25f);
  CHECK(out.valueF().b == Approx(16.25f / 255));
  CHECK(out.value() == (int)0xff101010);
  CHECK_FALSE(out.compare(&from));

  out.red(300); // Keeps its low 8 bits.
  CHECK(out.red() == (300 & 0xff));
  CHECK(out.blue() == 0x10);
}
