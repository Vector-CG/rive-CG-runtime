// Checks that Rive's OpenGL renderer keeps enough colour precision for 10-bit
// output. Draws graphics whose exact colours are known into a 16-bit float
// target, reads them back as float, and exits non-zero if colours are lost.
//
//   .\cg\build.ps1 release '--' precision
//   .\tests\out\release\precision.exe

#include "rive/math/raw_path.hpp"
#include "rive/renderer/gl/render_context_gl_impl.hpp"
#include "rive/renderer/gl/render_target_gl.hpp"
#include "rive/renderer/render_context.hpp"
#include "rive/renderer/rive_renderer.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <vector>

using namespace rive;
using namespace rive::gpu;

namespace
{
constexpr int Width = 1920;
constexpr int Height = 64;
constexpr int LayerCount = 20;
constexpr int LayerAlpha = 0x10;

using FrameDescriptor = RenderContext::FrameDescriptor;

struct Mode
{
  const char* name;
  InterlockMode expected;
  std::function<void(FrameDescriptor&)> configure;
};

struct Scene
{
  const char* name;
  std::function<void(RenderContext*, Renderer*)> draw;
  std::function<double(int x)> ideal;
  double maxErrorIn10BitCodes;
  bool rasterOrderingOnly = false;
};

int to10Bit(double value) { return static_cast<int>(std::lround(value * 1023)); }

void fillWithGradient(
    RenderContext* context,
    Renderer* renderer,
    const std::vector<ColorInt>& colors,
    const std::vector<float>& stops,
    bool radial = false)
{
  RawPath path;
  path.addRect({0, 0, Width, Height});
  auto renderPath = context->makeRenderPath(path, FillRule::clockwise);
  auto paint = context->makeRenderPaint();
  paint->shader(
      radial ? context->makeRadialGradient(
                   0,
                   Height / 2 + .5f,
                   Width,
                   colors.data(),
                   stops.data(),
                   colors.size())
             : context->makeLinearGradient(
                   0,
                   0,
                   Width,
                   0,
                   colors.data(),
                   stops.data(),
                   colors.size()));
  renderer->drawPath(renderPath.get(), paint.get());
}

void fillWithColor(
    RenderContext* context,
    Renderer* renderer,
    ColorInt color,
    float additiveness)
{
  RawPath path;
  path.addRect({0, 0, Width, Height});
  auto renderPath = context->makeRenderPath(path, FillRule::clockwise);
  auto paint = context->makeRenderPaint();
  paint->color(color);
  paint->additiveness(additiveness);
  renderer->drawPath(renderPath.get(), paint.get());
}

// Draws one frame and returns the green channel of its middle row.
std::vector<float> render(
    RenderContext* context,
    const Mode& mode,
    const Scene& scene)
{
  auto* impl = context->static_impl_cast<RenderContextGLImpl>();

  GLuint texture, framebuffer;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, Width, Height);
  glGenFramebuffers(1, &framebuffer);
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  glFramebufferTexture2D(
      GL_FRAMEBUFFER,
      GL_COLOR_ATTACHMENT0,
      GL_TEXTURE_2D,
      texture,
      0);
  impl->invalidateGLState();

  auto target = make_rcp<FramebufferRenderTargetGL>(
      Width,
      Height,
      framebuffer,
      0);
  FrameDescriptor frame;
  frame.renderTargetWidth = Width;
  frame.renderTargetHeight = Height;
  frame.clearColor = 0xff000000;
  frame.ditherMode = DitherMode::none; // Noise would hide missing levels.
  mode.configure(frame);
  context->beginFrame(frame);
  {
    RiveRenderer renderer(context);
    scene.draw(context, &renderer);
  }
  context->flush({.renderTarget = target.get()});
  impl->unbindGLInternalResources();

  std::vector<float> pixels(Width * 4);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
  glReadPixels(0, Height / 2, Width, 1, GL_RGBA, GL_FLOAT, pixels.data());
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &framebuffer);
  glDeleteTextures(1, &texture);

  std::vector<float> green(Width);
  for (int x = 0; x < Width; ++x)
  {
    green[x] = pixels[x * 4 + 1];
  }
  return green;
}

bool check(const Scene& scene, const std::vector<float>& actual)
{
  std::set<int> codes, idealCodes;
  double maxError = 0;
  for (int x = 0; x < Width; ++x)
  {
    const double ideal = scene.ideal(x);
    codes.insert(to10Bit(actual[x]));
    idealCodes.insert(to10Bit(ideal));
    maxError = std::max(maxError, std::fabs(actual[x] - ideal) * 1023);
  }
  // Rounding can move a colour across a code boundary, so allow 1% to differ.
  const bool passed = codes.size() >= idealCodes.size() * .99 &&
                      maxError <= scene.maxErrorIn10BitCodes;
  printf(
      "  %-4s %-28s %4zu of %4zu 10-bit codes, max error %.2f codes\n",
      passed ? "ok" : "FAIL",
      scene.name,
      codes.size(),
      idealCodes.size(),
      maxError);
  return passed;
}
} // namespace

int main()
{
  if (!glfwInit())
  {
    fprintf(stderr, "Could not initialize GLFW.\n");
    return 1;
  }
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
  GLFWwindow* window = glfwCreateWindow(64, 64, "precision", nullptr, nullptr);
  if (window == nullptr)
  {
    fprintf(stderr, "Could not create an OpenGL 4.6 context.\n");
    return 1;
  }
  glfwMakeContextCurrent(window);
  if (!gladLoadCustomLoader(reinterpret_cast<GLADloadfunc>(glfwGetProcAddress)))
  {
    fprintf(stderr, "Could not load OpenGL.\n");
    return 1;
  }
  printf("GPU: %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));

  const Mode modes[] = {
      {"raster ordering",
       InterlockMode::rasterOrdering,
       [](FrameDescriptor&) {}},
      {"atomics",
       InterlockMode::atomics,
       [](FrameDescriptor& frame) { frame.disableRasterOrdering = true; }},
      {"clockwise",
       InterlockMode::clockwise,
       [](FrameDescriptor& frame) { frame.clockwiseFillOverride = true; }},
      {"MSAA",
       InterlockMode::depthStencil,
       [](FrameDescriptor& frame) { frame.msaaSampleCount = 4; }},
  };

  auto unit = [](int x) { return (x + .5) / Width; };
  const Scene scenes[] = {
      {"dark gradient",
       [](RenderContext* context, Renderer* renderer) {
         fillWithGradient(context, renderer, {0xff101010, 0xff202020}, {0, 1});
       },
       [=](int x) { return (16 + 16 * unit(x)) / 255; },
       1},
      {"black to white",
       [](RenderContext* context, Renderer* renderer) {
         fillWithGradient(context, renderer, {0xff000000, 0xffffffff}, {0, 1});
       },
       unit,
       1},
      // The middle stop is grey 0x80, at the position that keeps it straight.
      {"three stops",
       [](RenderContext* context, Renderer* renderer) {
         fillWithGradient(
             context,
             renderer,
             {0xff000000, 0xff808080, 0xffffffff},
             {0, 128 / 255.f, 1});
       },
       unit,
       1.5},
      {"radial",
       [](RenderContext* context, Renderer* renderer) {
         fillWithGradient(
             context,
             renderer,
             {0xff000000, 0xffffffff},
             {0, 1},
             true);
       },
       unit,
       1},
      {"20 stacked soft layers",
       [](RenderContext* context, Renderer* renderer) {
         for (int i = 0; i < LayerCount; ++i)
         {
           fillWithGradient(
               context,
               renderer,
               {0x00ffffff, (LayerAlpha << 24) | 0xffffff},
               {0, 1});
         }
       },
       [=](int x) {
         return 1 - std::pow(1 - unit(x) * LayerAlpha / 255, LayerCount);
       },
       4},
      // White added to white has to stay white, so a translucent black layer on
      // top darkens it as usual. The other modes blend straight into the float
      // target, which lets colours go past 1.
      {"additive, then a dark layer",
       [](RenderContext* context, Renderer* renderer) {
         fillWithColor(context, renderer, 0xffffffff, 0);
         fillWithColor(context, renderer, 0xffffffff, 1);
         fillWithColor(context, renderer, 0x80000000, 0);
       },
       [](int) { return 1 - 128 / 255.; },
       1,
       true},
  };

  int failures = 0;
  {
    std::unique_ptr<RenderContext> context = RenderContextGLImpl::MakeContext();
    if (context == nullptr)
    {
      fprintf(stderr, "Could not create Rive's OpenGL context.\n");
      return 1;
    }
    for (const Mode& mode : modes)
    {
      printf("%s\n", mode.name);
      for (const Scene& scene : scenes)
      {
        if (scene.rasterOrderingOnly &&
            mode.expected != InterlockMode::rasterOrdering)
        {
          continue;
        }
        const std::vector<float> actual = render(context.get(), mode, scene);
        if (context->frameInterlockMode() != mode.expected)
        {
          printf("  skipped: this GPU doesn't support the mode\n");
          break;
        }
        failures += check(scene, actual) ? 0 : 1;
      }
    }
    if (GLenum error = glGetError())
    {
      printf("FAIL OpenGL error 0x%x\n", error);
      ++failures;
    }
  }
  glfwTerminate();
  printf(failures == 0 ? "PASSED\n" : "FAILED: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
