// CG: See srgb_to_rec2020_converter_gl.hpp.

#include "rive/renderer/gl/srgb_to_rec2020_converter_gl.hpp"

#ifdef RIVE_DESKTOP_GL

#include "rive/renderer/gl/gl_utils.hpp"
#include "generated/shaders/common.glsl.hpp"
#include "generated/shaders/constants.glsl.hpp"

#include <algorithm>
#include <cassert>
#include <iterator>

namespace rive::gpu
{
namespace
{
constexpr GLuint GroupSize = 8;
constexpr GLuint SourceUnit = 0;
constexpr GLuint DestinationUnit = 0;

// Uses srgbToRec2020() from common.glsl, the same function gradients use. Names
// start with '_' so they can't collide with the minifier's short names.
constexpr const char* MainSource = R"GLSL(
layout(local_size_x = 8, local_size_y = 8) in;
uniform sampler2D _source;
uniform int _level;
uniform bool _premultiplied;
layout(binding = 0, rgba16f) uniform writeonly highp image2D _destination;
void main()
{
  ivec2 _coord = ivec2(gl_GlobalInvocationID.xy);
  if (any(greaterThanEqual(_coord, imageSize(_destination))))
    return;
  vec4 _color = texelFetch(_source, _coord, _level);
  vec3 _rgb = _premultiplied
                  ? (_color.a > 0. ? _color.rgb / _color.a : vec3(0.))
                  : _color.rgb;
  _rgb = )GLSL" GLSL_srgbToRec2020 R"GLSL((_rgb);
  imageStore(_destination, _coord, vec4(_rgb * _color.a, _color.a));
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
  // Compiled the way Rive compiles its own shaders, for OpenGL 4.3.
  GLCapabilities capabilities;
  capabilities.contextVersionMajor = 4;
  capabilities.contextVersionMinor = 3;
  const char* sources[] = {glsl::constants, glsl::common, MainSource};
  m_program = glCreateProgram();
  GLuint shader = glutils::CompileShader(GL_COMPUTE_SHADER,
                                         nullptr,
                                         0,
                                         sources,
                                         std::size(sources),
                                         capabilities);
  glAttachShader(m_program, shader);
  glLinkProgram(m_program);
  glDeleteShader(shader);
  m_levelLocation = glGetUniformLocation(m_program, "_level");
  m_premultipliedLocation = glGetUniformLocation(m_program, "_premultiplied");
  glProgramUniform1i(m_program,
                     glGetUniformLocation(m_program, "_source"),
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
