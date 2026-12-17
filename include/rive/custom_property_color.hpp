#ifndef _RIVE_CUSTOM_PROPERTY_COLOR_HPP_
#define _RIVE_CUSTOM_PROPERTY_COLOR_HPP_
#include "rive/color_property.hpp"
#include "rive/generated/custom_property_color_base.hpp"
#include <stdio.h>
namespace rive
{
class CustomPropertyColor : public CustomPropertyColorBase
{
public:

  // CG: The color without rounding to 8 bits.
  RIVE_UNROUNDED_COLOR_PROPERTY(CustomPropertyColorBase, propertyValue)
};
} // namespace rive

#endif