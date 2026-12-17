#ifndef _RIVE_DATA_VALUE_COLOR_HPP_
#define _RIVE_DATA_VALUE_COLOR_HPP_
#include "rive/data_bind/data_values/data_value.hpp"
#include "rive/shapes/paint/color.hpp"

#include <stdio.h>
namespace rive
{
class DataValueColor : public DataValue
{
private:
  // CG: Not rounded to 8 bits, so eased colors stay smooth.
  ColorF m_value = ColorF(0);
  static float channel(int value) { return (value & 0xFF) / 255.f; }

public:
  DataValueColor(int value) : m_value(value) {};
  DataValueColor(const ColorF& value) : m_value(value) {};
  DataValueColor() {};
  static const DataType typeKey = DataType::color;
  bool isTypeOf(DataType typeKey) const override
  {
    return typeKey == DataType::color;
  }
  int value() { return static_cast<int>(m_value.toInt()); };
  void value(int value) { m_value = ColorF(value); };
  const ColorF& valueF() const { return m_value; }
  void valueF(const ColorF& value) { m_value = value; }
  int alpha() { return (value() >> 24) & 0xFF; }
  int red() { return (value() >> 16) & 0xFF; }
  int green() { return (value() >> 8) & 0xFF; }
  int blue() { return value() & 0xFF; }
  // Channels keep their low 8 bits, like Color's, so they never spill.
  void alpha(int value) { m_value.a = channel(value); }
  void red(int value) { m_value.r = channel(value); }
  void green(int value) { m_value.g = channel(value); }
  void blue(int value) { m_value.b = channel(value); }
  bool compare(DataValue* comparand) override
  {
    if (comparand->is<DataValueColor>())
    {
      return comparand->as<DataValueColor>()->valueF() == m_value;
    }
    return false;
  }
  void interpolate(DataValue* to, DataValue* data, float f) override
  {
    if (to->is<DataValueColor>() && data->is<DataValueColor>())
    {
      data->as<DataValueColor>()->valueF(
          colorLerp(m_value, to->as<DataValueColor>()->valueF(), f));
    }
  }
  void copyValue(DataValue* destination) override
  {
    if (destination->is<DataValueColor>())
    {
      destination->as<DataValueColor>()->valueF(m_value);
    }
  }
  static const int defaultValue = 0;
};
} // namespace rive

#endif