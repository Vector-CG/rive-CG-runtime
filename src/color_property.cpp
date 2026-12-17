#include "rive/color_property.hpp"
#include "rive/custom_property_color.hpp"
#include "rive/data_bind/bindable_property_color.hpp"
#include "rive/generated/core_registry.hpp"
#include "rive/shapes/paint/gradient_stop.hpp"
#include "rive/shapes/paint/solid_color.hpp"
#include "rive/viewmodel/viewmodel_instance_color.hpp"

namespace rive
{
ColorF getColorF(Core* object, int propertyKey)
{
  switch (propertyKey)
  {
    case SolidColorBase::colorValuePropertyKey:
      return object->as<SolidColor>()->colorValueF();
    case GradientStopBase::colorValuePropertyKey:
      return object->as<GradientStop>()->colorValueF();
    case CustomPropertyColorBase::propertyValuePropertyKey:
      return object->as<CustomPropertyColor>()->propertyValueF();
    case BindablePropertyColorBase::propertyValuePropertyKey:
      return object->as<BindablePropertyColor>()->propertyValueF();
    case ViewModelInstanceColorBase::propertyValuePropertyKey:
      return object->as<ViewModelInstanceColor>()->propertyValueF();
  }
  return ColorF(CoreRegistry::getColor(object, propertyKey));
}

void setColorF(Core* object, int propertyKey, const ColorF& value)
{
  switch (propertyKey)
  {
    case SolidColorBase::colorValuePropertyKey:
      object->as<SolidColor>()->colorValueF(value);
      return;
    case GradientStopBase::colorValuePropertyKey:
      object->as<GradientStop>()->colorValueF(value);
      return;
    case CustomPropertyColorBase::propertyValuePropertyKey:
      object->as<CustomPropertyColor>()->propertyValueF(value);
      return;
    case BindablePropertyColorBase::propertyValuePropertyKey:
      object->as<BindablePropertyColor>()->propertyValueF(value);
      return;
    case ViewModelInstanceColorBase::propertyValuePropertyKey:
      object->as<ViewModelInstanceColor>()->propertyValueF(value);
      return;
  }
  CoreRegistry::setColor(object, propertyKey, value.toInt());
}
} // namespace rive
