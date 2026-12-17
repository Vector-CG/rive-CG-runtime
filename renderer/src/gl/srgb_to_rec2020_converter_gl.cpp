// CG: See srgb_to_rec2020_converter_gl.hpp.

#include "rive/renderer/gl/srgb_to_rec2020_converter_gl.hpp"

#ifdef RIVE_DESKTOP_GL

#include "rive/renderer/gl/gl_utils.hpp"

#include <algorithm>
#include <cassert>

namespace rive::gpu
{
namespace
{
constexpr GLuint GroupSize = 8;
constexpr GLuint SourceUnit = 0;
constexpr GLuint DestinationUnit = 0;

// Keep in step with SRGBToRec2020() in gpu.cpp.
constexpr const char* ShaderSource = R"GLSL(#version 430 core
layout(local_size_x = 8, local_size_y = 8) in;
uniform sampler2D source;
uniform int level;
uniform bool premultiplied;
layout(binding = 0, rgba16f) uniform writeonly highp image2D destination;
void main()
{
  ivec2 coord = ivec2(gl_GlobalInvocationID.xy);
  if (any(greaterThanEqual(coord, imageSize(destination))))
    return;
  vec4 color = texelFetch(source, coord, level);
  vec3 x = premultiplied ? (color.a > 0. ? color.rgb / color.a : vec3(0.))
                         : color.rgb;
  // Greys don't change, so they're left exact.
  if (x.r != x.g || x.g != x.b)
  {
    x = clamp(x, vec3(0.), vec3(1.));
    x = mix(x / 12.92, pow((x + .055) / 1.055, vec3(2.4)),
            step(vec3(.04045), x));
    x = vec3(dot(x, vec3(.6274039, .3292830, .0433131)),
             dot(x, vec3(.0690973, .9195404, .0113623)),
             dot(x, vec3(.0163914, .0880133, .8955953)));
    x = mix(x * 12.92, 1.055 * pow(x, vec3(1. / 2.4)) - .055,
            step(vec3(.0031308), x));
  }
  imageStore(destination, coord, vec4(x * color.a, color.a));
}
)GLSL";

// The state convert() changes, so that it can put it back.
struct SavedState
{
  GLint program;
  GLint activeTexture;
  GLint texture;
  GLint sampler;
  GLint imageName, imageLevel, imageLayered, imageLayer, imageAccess,
      imageFormat;

  SavedState()
  {
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
    glActiveTexture(GL_TEXTURE0 + SourceUnit);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
    glGetIntegeri_v(GL_IMAGE_BINDING_NAME, DestinationUnit, &imageName);
    glGetIntegeri_v(GL_IMAGE_BINDING_LEVEL, DestinationUnit, &imageLevel);
    glGetIntegeri_v(GL_IMAGE_BINDING_LAYERED, DestinationUnit, &imageLayered);
    glGetIntegeri_v(GL_IMAGE_BINDING_LAYER, DestinationUnit, &imageLayer);
    glGetIntegeri_v(GL_IMAGE_BINDING_ACCESS, DestinationUnit, &imageAccess);
    glGetIntegeri_v(GL_IMAGE_BINDING_FORMAT, DestinationUnit, &imageFormat);
  }

  ~SavedState()
  {
    glBindImageTexture(DestinationUnit,
                       imageName,
                       imageLevel,
                       static_cast<GLboolean>(imageLayered),
                       imageLayer,
                       imageAccess,
                       imageFormat);
    glBindSampler(SourceUnit, sampler);
    glBindTexture(GL_TEXTURE_2D, texture);
    glActiveTexture(activeTexture);
    glUseProgram(program);
  }
};
} // namespace

SRGBToRec2020ConverterGL::SRGBToRec2020ConverterGL()
{
  m_program = glCreateProgram();
  GLuint shader = glutils::CompileRawGLSL(GL_COMPUTE_SHADER, ShaderSource);
  glAttachShader(m_program, shader);
  glLinkProgram(m_program);
  glDeleteShader(shader);
  m_levelLocation = glGetUniformLocation(m_program, "level");
  m_premultipliedLocation = glGetUniformLocation(m_program, "premultiplied");
  glProgramUniform1i(m_program,
                     glGetUniformLocation(m_program, "source"),
                     SourceUnit);
}

SRGBToRec2020ConverterGL::~SRGBToRec2020ConverterGL()
{
  glDeleteProgram(m_program);
}

void SRGBToRec2020ConverterGL::convert(GLuint source,
                                       GLuint destination,
                                       uint32_t width,
                                       uint32_t height,
                                       uint32_t levelCount,
                                       bool premultiplied)
{
  assert(source != destination);
  SavedState saved;
  glUseProgram(m_program);
  glProgramUniform1i(m_program, m_premultipliedLocation, premultiplied);
  // SavedState left SourceUnit active.
  glBindTexture(GL_TEXTURE_2D, source);
  // A sampler object could make the texture incomplete.
  glBindSampler(SourceUnit, 0);
  for (uint32_t level = 0; level < levelCount; ++level)
  {
    glProgramUniform1i(m_program, m_levelLocation, static_cast<GLint>(level));
    glBindImageTexture(DestinationUnit,
                       destination,
                       static_cast<GLint>(level),
                       GL_FALSE,
                       0,
                       GL_WRITE_ONLY,
                       GL_RGBA16F);
    const uint32_t levelWidth = std::max(1u, width >> level);
    const uint32_t levelHeight = std::max(1u, height >> level);
    glDispatchCompute((levelWidth + GroupSize - 1) / GroupSize,
                      (levelHeight + GroupSize - 1) / GroupSize,
                      1);
  }
  glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT |
                  GL_FRAMEBUFFER_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
}
} // namespace rive::gpu

#endif
