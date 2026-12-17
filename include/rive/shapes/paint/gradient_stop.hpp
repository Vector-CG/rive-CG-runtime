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
#ifdef WITH_RIVE_EDITOR
  void editorParentChanged(ContainerComponent* from, ContainerComponent* to)
      override;
#endif

protected:
  void colorValueChanged() override;
  void positionChanged() override;

  // CG: The color without rounding to 8 bits.
  RIVE_UNROUNDED_COLOR_PROPERTY(GradientStopBase, colorValue, override)
};
} // namespace rive

#endif