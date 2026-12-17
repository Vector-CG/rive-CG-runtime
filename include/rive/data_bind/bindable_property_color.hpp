#ifndef _RIVE_BINDABLE_PROPERTY_COLOR_HPP_
#define _RIVE_BINDABLE_PROPERTY_COLOR_HPP_
#include "rive/color_property.hpp"
#include "rive/generated/data_bind/bindable_property_color_base.hpp"
#include <stdio.h>
namespace rive
{
class BindablePropertyColor : public BindablePropertyColorBase
{
public:
  constexpr static int defaultValue = 0;

  // CG: The color without rounding to 8 bits.
  RIVE_UNROUNDED_COLOR_PROPERTY(BindablePropertyColorBase, propertyValue)
};
} // namespace rive

#endif