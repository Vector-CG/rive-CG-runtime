#ifndef _RIVE_COLOR_PROPERTY_HPP_
#define _RIVE_COLOR_PROPERTY_HPP_
#include "rive/shapes/paint/color.hpp"

namespace rive
{
class Core;

// CG: Color properties are stored and serialized as 8-bit ints. Objects whose
// color can be animated or data bound keep one of these beside it, holding the
// color before it was rounded.
class UnroundedColor
{
public:
  // The unrounded color, if [rounded] (the property's int) still comes from it.
  // Loading and cloning write the int alone, which leaves this one out of date.
  ColorF get(int rounded) const
  {
    return m_color.toInt() == static_cast<ColorInt>(rounded) ? m_color
                                                             : ColorF(rounded);
  }

  // Stores [color] and reports the change once: through [setInt] when the int
  // changes too, since the property's own setter notifies, else [changed].
  template <typename SetInt, typename Changed>
  void set(const ColorF& color, int current, SetInt setInt, Changed changed)
  {
    if (color == get(current))
    {
      return;
    }
    m_color = color;
    const int rounded = static_cast<int>(color.toInt());
    if (rounded != current)
    {
      setInt(rounded);
    }
    else
    {
      changed();
    }
  }

private:
  ColorF m_color = ColorF(0, 0, 0, 0);
};

// CG: CoreRegistry::getColor() and setColor() without rounding to 8 bits, for
// the properties that support it.
ColorF getColorF(Core* object, int propertyKey);
void setColorF(Core* object, int propertyKey, const ColorF& value);
} // namespace rive

#endif
