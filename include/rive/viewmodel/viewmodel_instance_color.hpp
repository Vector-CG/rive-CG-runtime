#ifndef _RIVE_VIEW_MODEL_INSTANCE_COLOR_HPP_
#define _RIVE_VIEW_MODEL_INSTANCE_COLOR_HPP_
#include "rive/color_property.hpp"
#include "rive/generated/viewmodel/viewmodel_instance_color_base.hpp"
#include "rive/data_bind/data_values/data_value_color.hpp"
#include <stdio.h>
namespace rive
{
#ifdef WITH_RIVE_TOOLS
class ViewModelInstanceColor;
typedef void (*ViewModelColorChanged)(ViewModelInstanceColor* vmi, int value);
#endif
class ViewModelInstanceColor : public ViewModelInstanceColorBase
{
public:
  void propertyValueChanged() override;
#ifdef WITH_RIVE_TOOLS
  void onChanged(ViewModelColorChanged callback)
  {
    m_changedCallback = callback;
  }
  ViewModelColorChanged m_changedCallback = nullptr;
#endif
  void applyValue(DataValueColor*);

  // CG: The color without rounding to 8 bits.
  using ViewModelInstanceColorBase::propertyValue;
  void propertyValue(int value) { propertyValueF(ColorF(value)); }
  ColorF propertyValueF() const { return m_unrounded.get(propertyValue()); }
  void propertyValueF(const ColorF& value)
  {
    m_unrounded.set(
        value,
        propertyValue(),
        [this](int rounded) { ViewModelInstanceColorBase::propertyValue(rounded); },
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