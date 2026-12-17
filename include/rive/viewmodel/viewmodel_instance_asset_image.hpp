#ifndef _RIVE_VIEW_MODEL_INSTANCE_ASSET_IMAGE_HPP_
#define _RIVE_VIEW_MODEL_INSTANCE_ASSET_IMAGE_HPP_
#include "rive/generated/viewmodel/viewmodel_instance_asset_image_base.hpp"
#include "rive/renderer.hpp"
#include "rive/refcnt.hpp"
#include "rive/data_bind/data_values/data_value_integer.hpp"
#include "rive/assets/image_asset.hpp"
#include <stdio.h>
namespace rive
{
class ViewModelInstanceAssetImage : public ViewModelInstanceAssetImageBase
{
protected:
  void propertyValueChanged() override;

public:
  ViewModelInstanceAssetImage();
  void value(RenderImage* image);
  rcp<ImageAsset> asset() { return m_imageAsset; }
  Core* clone() const override;
  void applyValue(DataValueInteger*);

private:
  rcp<ImageAsset> m_imageAsset = nullptr;
  // CG: The image's size when it was last set.
  int m_imageWidth = 0;
  int m_imageHeight = 0;
};
} // namespace rive

#endif