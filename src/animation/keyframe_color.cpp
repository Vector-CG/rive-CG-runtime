#include "rive/animation/keyframe_color.hpp"
#include "rive/animation/blend_accumulator.hpp"
#include "rive/color_property.hpp"
#include "rive/shapes/paint/color.hpp"
#include "rive/animation/linear_animation_instance.hpp"
#include "rive/data_bind/bindable_property_color.hpp"

using namespace rive;

// CG: Colors are mixed and applied without rounding to 8 bits.
static void applyColor(
    Core* object,
    int propertyKey,
    float mix,
    const ColorF& value)
{
  if (mix == 1.0f)
  {
    setColorF(object, propertyKey, value);
  }
  else
  {
    setColorF(
        object,
        propertyKey,
        colorLerp(getColorF(object, propertyKey), value, mix));
  }
}

ColorF KeyFrameColor::effectiveValue(
    const LinearAnimationInstance* context) const
{
  if (context != nullptr)
  {
    if (auto* holder = context->keyFrameValueHolder(this))
    {
      return holder->as<BindablePropertyColor>()->propertyValueF();
    }
  }
  return ColorF(value());
}

void KeyFrameColor::apply(
    Core* object,
    int propertyKey,
    float mix,
    const LinearAnimationInstance* context)
{
  if (context != nullptr && context->blendAccumulator() != nullptr &&
      context->blendAccumulator()
          ->applyColor(object, propertyKey, mix, effectiveValue(context)))
  {
    return;
  }
  applyColor(object, propertyKey, mix, effectiveValue(context));
}

void KeyFrameColor::applyInterpolation(
    Core* object,
    int propertyKey,
    float currentTime,
    const KeyFrame* nextFrame,
    float mix,
    const LinearAnimationInstance* context)
{
  auto kfc = nextFrame->as<KeyFrameColor>();
  const KeyFrameColor& nextColor = *kfc;
  ColorF fromValue = effectiveValue(context);
  ColorF toValue = nextColor.effectiveValue(context);
  float f = (currentTime - seconds()) / (nextColor.seconds() - seconds());

  if (KeyFrameInterpolator* keyframeInterpolator = effectiveInterpolator(
          context))
  {
    f = keyframeInterpolator->transform(f);
  }

  if (context != nullptr && context->blendAccumulator() != nullptr &&
      context->blendAccumulator()->applyColor(
          object,
          propertyKey,
          mix,
          colorLerp(fromValue, toValue, f)))
  {
    return;
  }
  applyColor(object, propertyKey, mix, colorLerp(fromValue, toValue, f));
}