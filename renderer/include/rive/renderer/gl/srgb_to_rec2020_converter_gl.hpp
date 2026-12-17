// CG: Converts sRGB textures to Rive's working space (Rec.2020 with the sRGB
// curve, premultiplied) on the GPU. Rive converts the images it decodes with
// this, so an app that uses it for its own textures gets exactly the same
// result. See SRGBToRec2020() in rive/renderer/gpu.hpp for the maths.
//
// Desktop OpenGL 4.3 or later only.

#pragma once

#include "rive/renderer/gl/gles3.hpp"

#include <cstdint>

#ifdef RIVE_DESKTOP_GL

namespace rive::gpu
{
class SRGBToRec2020ConverterGL
{
public:
  // Compiles the shader on the OpenGL context that is current. Only use the
  // converter, and destroy it, with that context current, or another context
  // that shares objects with it.
  SRGBToRec2020ConverterGL();
  ~SRGBToRec2020ConverterGL();

  SRGBToRec2020ConverterGL(const SRGBToRec2020ConverterGL&) = delete;
  SRGBToRec2020ConverterGL& operator=(const SRGBToRec2020ConverterGL&) =
      delete;

  // Converts mipmap levels 0 to levelCount - 1 of 'source' into the same levels
  // of 'destination'.
  //
  //   - source: a complete GL_TEXTURE_2D holding sRGB colours from 0 to 1, in
  //     any format whose texelFetch() gives them (GL_RGBA8, GL_RGB10_A2,
  //     GL_RGBA16, GL_RGBA16F...). 'premultiplied' says whether its colours
  //     are already multiplied by alpha.
  //   - destination: a GL_TEXTURE_2D made with glTexStorage2D(GL_RGBA16F) and
  //     at least 'levelCount' levels of width x height. It must not be
  //     'source'. It comes out premultiplied, ready for ExternalImageGL.
  //
  // Greys are copied exactly. The work is queued on the GPU, and puts back the
  // GL state it changes. To use 'destination' on another context, put a
  // glFenceSync() after this call and wait on it in that context.
  void convert(GLuint source,
               GLuint destination,
               uint32_t width,
               uint32_t height,
               uint32_t levelCount = 1,
               bool premultiplied = true);

private:
  GLuint m_program = 0;
  GLint m_levelLocation = -1;
  GLint m_premultipliedLocation = -1;
};
} // namespace rive::gpu

#endif
