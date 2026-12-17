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
  using BindablePropertyColorBase::propertyValue;
  void propertyValue(int value) { propertyValueF(ColorF(value)); }
  ColorF propertyValueF() const { return m_unrounded.get(propertyValue()); }
  void propertyValueF(const ColorF& value)
  {
    m_unrounded.set(
        value,
        propertyValue(),
        [this](int rounded) { BindablePropertyColorBase::propertyValue(rounded); },
        [this] {
          propertyValueChanged();
          notifyPropertyChanged(propertyValuePropertyKey);
        });
  }

private:
  UnroundedColor m_unrounded;
};
} // namespace rive

#endif