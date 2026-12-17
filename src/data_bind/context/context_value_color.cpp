#include "rive/data_bind/context/context_value_color.hpp"
#include "rive/data_bind/data_values/data_value_color.hpp"
#include "rive/color_property.hpp"

using namespace rive;

DataBindContextValueColor::DataBindContextValueColor(DataBind* dataBind)
    : DataBindContextValue(dataBind)
{}

void DataBindContextValueColor::apply(
    Core* target,
    uint32_t propertyKey,
    bool isMainDirection,
    DataBind* dataBind)
{
  syncSourceValue(dataBind);
  auto value = calculateDataValue<DataValueColor>(
      m_dataValue,
      isMainDirection,
      dataBind);
  // CG: Applied in float.
  setColorF(
      target,
      propertyKey,
      value != nullptr ? value->as<DataValueColor>()->valueF()
                       : ColorF(DataValueColor::defaultValue));
}