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

// CG: Adds a float version of the color property 'name' to a class whose base
// is 'Base': name##F() gets and sets it without rounding to 8 bits, and the
// int setter goes through it. Pass 'override' after the name if Base's int
// setter is virtual. Put it last in the class: it ends with a private member.
#define RIVE_UNROUNDED_COLOR_PROPERTY(Base, name, ...)                         \
public:                                                                        \
  using Base::name;                                                            \
  void name(int value) __VA_ARGS__ { name##F(ColorF(value)); }                 \
  ColorF name##F() const { return m_unrounded.get(name()); }                   \
  void name##F(const ColorF& value)                                            \
  {                                                                            \
    m_unrounded.set(                                                           \
        value,                                                                 \
        name(),                                                                \
        [this](int rounded) { Base::name(rounded); },                          \
        [this] {                                                               \
          name##Changed();                                                     \
          notifyPropertyChanged(name##PropertyKey);                            \
        });                                                                    \
  }                                                                            \
                                                                               \
private:                                                                       \
  UnroundedColor m_unrounded;

// CG: CoreRegistry::getColor() and setColor() without rounding to 8 bits, for
// the properties that support it.
ColorF getColorF(Core* object, int propertyKey);
void setColorF(Core* object, int propertyKey, const ColorF& value);
} // namespace rive

#endif
