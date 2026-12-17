// CG: Shows the app's own OpenGL textures as a Rive image.

#pragma once

#include "rive/renderer/gl/render_context_gl_impl.hpp"
#include "rive/renderer/rive_render_image.hpp"

#include <cassert>
#include <functional>
#include <utility>

namespace rive::gpu
{
// An image whose pixels come from the app, such as video or a live input. Set it
// on a graphic's image property once, then call setTexture() for each new frame.
//
//   auto image = make_rcp<ExternalImageGL>(1920, 1080);
//   property->value(image.get());
//   ...
//   image->setTexture(texture, 1920, 1080, [slot] {
//     slot->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
//   });
//
// It draws nothing until it has a texture. Textures must be:
//
//   - GL_TEXTURE_2D, in GL_RGBA8, GL_RGB10_A2, GL_RGBA16 or GL_RGBA16F.
//   - Rec.2020 primaries with the sRGB curve, premultiplied after encoding. 1 is
//     graphics white (203 nits in HDR). For HDR, the curve carries on above 1
//     (1.055 * x^(1/2.4) - .055) and is mirrored below 0. Rive doesn't convert
//     them. HDR goes above 1, which needs GL_RGBA16F; the other formats hold 0
//     to 1.
//   - Stored with the top row of the picture first.
//   - Complete: made with glTexStorage2D, or with GL_TEXTURE_MAX_LEVEL set to
//     the last mipmap. One level is enough. Mipmaps look better when shrunk.
//
// Once the image can be drawn, only use it on the render thread. Replacing its
// texture partway through a frame is fine: what's already drawn keeps the old one.
//
// Scripts that call Image:view() hold on to the texture from that moment, so
// don't use this class for their images.
class ExternalImageGL : public RiveRenderImage
{
public:
  // The size the graphic sees, in its own units. It doesn't have to match the
  // textures, which are stretched to fit.
  ExternalImageGL(uint32_t width, uint32_t height)
      : RiveRenderImage(static_cast<int>(width), static_cast<int>(height))
  {}

  // Shows 'textureID' from the next draw on. The app still owns the texture, and
  // must not change or delete it until 'onReleased' is called.
  //
  // 'onReleased' is called exactly once for each call to setTexture(), after the
  // last draw that uses the texture has been sent to OpenGL. The GPU may still
  // be drawing then, so put a fence in the callback and wait for it before
  // reusing the texture. Deleting the texture needs no fence.
  //
  // It's called on whichever thread lets go of the texture last: usually from
  // setTexture() or flush(), or where the image itself is destroyed. Don't change
  // OpenGL's state or call Rive in it.
  void setTexture(
      GLuint textureID,
      uint32_t textureWidth,
      uint32_t textureHeight,
      std::function<void()> onReleased = nullptr)
  {
    assert(textureID != 0);
    resetTextureOfAnySize(
        RenderContextGLImpl::BorrowImageTexture(
            textureWidth,
            textureHeight,
            textureID,
            std::move(onReleased)));
  }

  // Draws nothing until the next setTexture().
  void clearTexture() { resetTextureOfAnySize(nullptr); }

  // Changes the size the graphic sees. Afterwards, set the image on its property
  // again (property->value(image)) so that layouts measure it again.
  void resize(uint32_t width, uint32_t height)
  {
    m_Width = static_cast<int>(width);
    m_Height = static_cast<int>(height);
  }
};
} // namespace rive::gpu
