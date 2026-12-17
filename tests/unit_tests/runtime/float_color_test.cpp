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
#include "rive/animation/animation_reset.hpp"
#include "rive/animation/animation_reset_factory.hpp"
#include "rive/animation/keyed_object.hpp"
#include "rive/animation/keyed_property.hpp"
#include "rive/animation/linear_animation.hpp"
#include "rive/file.hpp"
#include "rive_file_reader.hpp"
#include <catch.hpp>
#include <filesystem>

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

// A reset written from an object's current color puts that color back as it
// was, not rounded to 8 bits, through apply() and through a seeded
// accumulator.
TEST_CASE("an animation reset restores colors without rounding",
          "[color][animation]")
{
  int checked = 0;
  for (const auto& entry :
       std::filesystem::recursive_directory_iterator("assets"))
  {
    if (checked != 0)
    {
      break;
    }
    if (!entry.is_regular_file() || entry.path().extension() != ".riv")
    {
      continue;
    }
    auto bytes = ReadFile(entry.path().generic_string().c_str());
    ImportResult result;
    auto file = File::import(bytes, &gNoOpFactory, &result);
    if (file == nullptr || file->artboard() == nullptr)
    {
      continue;
    }
    auto artboard = file->artboardDefault();
    for (size_t a = 0; a < artboard->animationCount() && checked == 0; a++)
    {
      const LinearAnimation* animation = artboard->animation(a);
      for (size_t o = 0; o < animation->numKeyedObjects(); o++)
      {
        auto keyedObject = animation->getObject(o);
        auto object = artboard->resolve(keyedObject->objectId());
        bool keysColor = false;
        for (size_t k = 0; k < keyedObject->numKeyedProperties(); k++)
        {
          keysColor |= keyedObject->getProperty(k)->propertyKey() == kKey;
        }
        if (object == nullptr || !object->is<SolidColor>() || !keysColor)
        {
          continue;
        }
        auto color = object->as<SolidColor>();
        const ColorF between(.2f + .3f / 255, .4f, .6f + .1f / 255, 1);
        color->colorValueF(between);

        std::vector<const LinearAnimation*> animations{animation};
        auto reset = AnimationResetFactory::fromAnimations(
            animations,
            artboard.get(),
            false);
        color->colorValueF(ColorF(0xff000000));
        reset->apply(artboard.get());
        CHECK(color->colorValueF() == between);

        color->colorValueF(ColorF(0xff000000));
        BlendAccumulator accumulator;
        reset->seed(artboard.get(), accumulator);
        accumulator.flush();
        CHECK(color->colorValueF() == between);

        AnimationResetFactory::release(std::move(reset));
        checked++;
        break;
      }
    }
  }
  REQUIRE(checked == 1);
}
