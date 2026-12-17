#ifndef _RIVE_GRADIENT_STOP_HPP_
#define _RIVE_GRADIENT_STOP_HPP_
#include "rive/color_property.hpp"
#include "rive/generated/shapes/paint/gradient_stop_base.hpp"
namespace rive
{
class GradientStop : public GradientStopBase
{
public:
  StatusCode onAddedDirty(CoreContext* context) override;

  // CG: The color without rounding to 8 bits.
  using GradientStopBase::colorValue;
  void colorValue(int value) override { colorValueF(ColorF(value)); }
  ColorF colorValueF() const { return m_unrounded.get(colorValue()); }
  void colorValueF(const ColorF& value)
  {
    m_unrounded.set(
        value,
        colorValue(),
        [this](int rounded) { GradientStopBase::colorValue(rounded); },
        [this] {
          colorValueChanged();
          notifyPropertyChanged(colorValuePropertyKey);
        });
  }
#ifdef WITH_RIVE_EDITOR
  void editorParentChanged(ContainerComponent* from, ContainerComponent* to)
      override;
#endif

protected:
  void colorValueChanged() override;
  void positionChanged() override;

private:
  UnroundedColor m_unrounded;
};
} // namespace rive

#endif