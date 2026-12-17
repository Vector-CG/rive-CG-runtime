// Checks that Rive's OpenGL renderer keeps enough colour precision for 10-bit
// output. Draws graphics whose exact colours are known into a 16-bit float
// target, reads them back as float, and exits non-zero if colours are lost.
//
//   .\cg\build.ps1 release '--' precision
//   .\tests\out\release\precision.exe

#include "rive/animation/keyframe_color.hpp"
#include "rive/math/raw_path.hpp"
#include "rive/renderer/gl/external_image_gl.hpp"
#include "rive/renderer/gl/render_context_gl_impl.hpp"
#include "rive/renderer/gl/render_target_gl.hpp"
#include "rive/renderer/render_context.hpp"
#include "rive/renderer/rive_render_image.hpp"
#include "rive/renderer/rive_renderer.hpp"
#include "rive/shapes/paint/solid_color.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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
constexpr GLenum GL_RGBA16 = 0x805B; // Not in Rive's GLES headers.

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

// Draws a one pixel wide strip for every x, each a different step of a slow
// change. The steps are far finer than 8 bits, as they are in a long fade.
void forEachStrip(
    Renderer* renderer,
    const std::function<void(int x, float t)>& drawStrip)
{
  for (int x = 0; x < Width; ++x)
  {
    drawStrip(x, (x + .5f) / Width);
  }
}

rcp<RenderPath> makeStrip(RenderContext* context, int x)
{
  RawPath path;
  path.addRect({float(x), 0, float(x + 1), Height});
  return context->makeRenderPath(path, FillRule::clockwise);
}

rcp<RenderBuffer> makeBuffer(
    RenderContext* context,
    RenderBufferType type,
    const void* data,
    size_t size)
{
  auto buffer = context->makeRenderBuffer(
      type,
      RenderBufferFlags::mappedOnceAtInitialization,
      size);
  memcpy(buffer->map(), data, size);
  buffer->unmap();
  return buffer;
}

// A white image, so only its opacity decides the colour.
rcp<RenderImage> makeWhiteImage(RenderContext* context)
{
  const std::vector<uint8_t> pixels(4 * 4 * 4, 0xff);
  return make_rcp<RiveRenderImage>(context->impl()->makeImageTexture(
      4,
      4,
      1,
      GPUTextureFormat::rgba32,
      pixels.data()));
}

// Makes a texture from premultiplied float RGBA pixels.
GLuint makeTexture(
    GLenum format,
    int width,
    int height,
    const std::vector<float>& pixels)
{
  GLuint texture;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexStorage2D(GL_TEXTURE_2D, 1, format, width, height);
  glTexSubImage2D(
      GL_TEXTURE_2D,
      0,
      0,
      0,
      width,
      height,
      GL_RGBA,
      GL_FLOAT,
      pixels.data());
  glBindTexture(GL_TEXTURE_2D, 0);
  return texture;
}

// Draws the app's own texture, holding every 10-bit level at the given alpha.
void drawExternalRamp(
    RenderContext* context,
    Renderer* renderer,
    GLenum format,
    float alpha)
{
  // Atomic mode softens the edges of every image, by up to 8 pixels at this
  // size, so draw a wider one and clip it.
  constexpr int Margin = 16;
  constexpr int TextureWidth = Width + Margin * 2;
  std::vector<float> pixels;
  for (int x = 0; x < TextureWidth; ++x)
  {
    const int visible = std::min(std::max(x - Margin, 0), Width - 1);
    const float level = (visible * 1024 / Width) / 1023.f * alpha;
    pixels.insert(pixels.end(), {level, level, level, alpha});
  }
  const GLuint texture = makeTexture(format, TextureWidth, 1, pixels);
  auto* impl = context->static_impl_cast<RenderContextGLImpl>();
  impl->invalidateGLState();

  // The graphic sees a taller image than the texture, which is one pixel high.
  auto image = make_rcp<ExternalImageGL>(TextureWidth, Height * 2);
  image->setTexture(texture, TextureWidth, 1, [texture] {
    glDeleteTextures(1, &texture);
  });
  RawPath path;
  path.addRect({0, 0, Width, Height});
  renderer->clipPath(context->makeRenderPath(path, FillRule::clockwise).get());
  renderer->translate(-Margin, -Height / 2);
  renderer->drawImage(
      image.get(),
      ImageSampler::LinearClamp(),
      BlendMode::srcOver,
      1);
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

// Checks that ExternalImageGL shows the right texture at the right size, and
// gives each texture back once, when Rive has finished with it.
int checkExternalImages(RenderContext* context, const Mode& mode)
{
  struct Loan
  {
    GLuint texture;
    int releases = 0;
    GLsync fence = nullptr;
  };
  int failures = 0;
  auto expect = [&](bool passed, const char* what) {
    printf("  %-4s external image: %s\n", passed ? "ok" : "FAIL", what);
    failures += passed ? 0 : 1;
  };
  // Grey textures of different sizes.
  auto makeLoan = [](int width, int height, float grey) {
    std::vector<float> pixels;
    for (int i = 0; i < width * height; ++i)
    {
      pixels.insert(pixels.end(), {grey, grey, grey, 1});
    }
    return Loan{makeTexture(GL_RGBA16F, width, height, pixels)};
  };
  auto lend = [](ExternalImageGL* image, Loan* loan, int width, int height) {
    image->setTexture(loan->texture, width, height, [loan] {
      loan->releases++;
      loan->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    });
  };
  Loan small = makeLoan(4, 4, .25f);
  Loan large = makeLoan(300, 100, .5f);
  Loan unused = makeLoan(8, 8, .75f);

  auto image = make_rcp<ExternalImageGL>(400, Height);
  auto afterDraw = [] {};
  auto draw = [&](const std::function<void()>& after) {
    const Scene scene = {"", [&](RenderContext*, Renderer* renderer) {
                           renderer->drawImage(
                               image.get(),
                               ImageSampler::LinearClamp(),
                               BlendMode::srcOver,
                               1);
                           after();
                         }};
    return render(context, mode, scene);
  };
  // The image covers x = 0 to 'width', and nothing else. Stay clear of its
  // edges, which are soft in atomic mode.
  auto shows = [](const std::vector<float>& row, int width, float grey) {
    return std::fabs(row[20] - grey) < .001f &&
           std::fabs(row[width - 20] - grey) < .001f && row[width + 3] == 0;
  };

  expect(draw(afterDraw)[200] == 0, "draws nothing without a texture");

  lend(image.get(), &small, 4, 4);
  expect(
      shows(draw(afterDraw), 400, .25f) && small.releases == 0,
      "keeps its size when the texture is smaller");

  lend(image.get(), &large, 300, 100);
  expect(
      small.releases == 1 && small.fence != nullptr && large.releases == 0,
      "gives a texture back when it's replaced");
  expect(
      shows(draw(afterDraw), 400, .5f),
      "shows the new texture, which is another size");

  bool releasedTooSoon = false;
  auto row = draw([&] {
    lend(image.get(), &unused, 8, 8);
    releasedTooSoon = large.releases != 0;
  });
  expect(
      shows(row, 400, .5f) && !releasedTooSoon && large.releases == 1,
      "keeps a replaced texture until the frame that drew it is sent");

  image->resize(1000, Height);
  expect(shows(draw(afterDraw), 1000, .75f), "can change size");

  image->clearTexture();
  expect(
      draw(afterDraw)[200] == 0 && unused.releases == 1,
      "gives its texture back when cleared");

  lend(image.get(), &small, 4, 4);
  image = nullptr;
  expect(small.releases == 2, "gives its texture back when destroyed");

  bool survived = true;
  for (Loan* loan : {&small, &large, &unused})
  {
    survived = survived && glIsTexture(loan->texture);
    glDeleteTextures(1, &loan->texture);
  }
  expect(survived, "never deletes the app's textures");
  return failures;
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
  auto externalRamp = [](int x) { return (x * 1024 / Width) / 1023.; };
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
      // A fade from invisible to solid white, one step per pixel.
      {"fading colour",
       [](RenderContext* context, Renderer* renderer) {
         auto paint = context->makeRenderPaint();
         paint->color(0xffffffff);
         forEachStrip(renderer, [&](int x, float t) {
           renderer->save();
           renderer->modulateOpacity(t);
           renderer->drawPath(makeStrip(context, x).get(), paint.get());
           renderer->restore();
         });
       },
       unit,
       1},
      // A translucent colour on black.
      {"fading translucent colour",
       [](RenderContext* context, Renderer* renderer) {
         auto paint = context->makeRenderPaint();
         paint->color(0x80405060);
         forEachStrip(renderer, [&](int x, float t) {
           renderer->save();
           renderer->modulateOpacity(t);
           renderer->drawPath(makeStrip(context, x).get(), paint.get());
           renderer->restore();
         });
       },
       [=](int x) { return unit(x) * (0x50 / 255.) * (0x80 / 255.); },
       1},
      {"fading gradient",
       [](RenderContext* context, Renderer* renderer) {
         const ColorInt colors[] = {0xffffffff, 0xffffffff};
         const float stops[] = {0, 1};
         auto paint = context->makeRenderPaint();
         paint->shader(
             context->makeLinearGradient(0, 0, Width, 0, colors, stops, 2));
         forEachStrip(renderer, [&](int x, float t) {
           renderer->save();
           renderer->modulateOpacity(t);
           renderer->drawPath(makeStrip(context, x).get(), paint.get());
           renderer->restore();
         });
       },
       unit,
       1},
      {"fading image",
       [](RenderContext* context, Renderer* renderer) {
         auto image = makeWhiteImage(context);
         forEachStrip(renderer, [&](int x, float t) {
           renderer->save();
           // Images get soft edges in some modes, so clip them away.
           renderer->clipPath(makeStrip(context, x).get());
           renderer->translate(x - 2, -Height / 2);
           renderer->scale(5 / 4.f, 2 * Height / 4.f);
           renderer->drawImage(
               image.get(),
               ImageSampler::LinearClamp(),
               BlendMode::srcOver,
               t);
           renderer->restore();
         });
       },
       unit,
       1},
      {"fading image mesh",
       [](RenderContext* context, Renderer* renderer) {
         auto image = makeWhiteImage(context);
         const float points[] = {0, 0, 1, 0, 1, 1, 0, 1};
         const uint16_t indices[] = {0, 1, 2, 0, 2, 3};
         auto vertices = makeBuffer(
             context,
             RenderBufferType::vertex,
             points,
             sizeof(points));
         auto uvs = makeBuffer(
             context,
             RenderBufferType::vertex,
             points,
             sizeof(points));
         auto indexBuffer = makeBuffer(
             context,
             RenderBufferType::index,
             indices,
             sizeof(indices));
         forEachStrip(renderer, [&](int x, float t) {
           renderer->save();
           renderer->translate(x, 0);
           renderer->scale(1, Height);
           renderer->drawImageMesh(
               image.get(),
               ImageSampler::LinearClamp(),
               vertices,
               uvs,
               indexBuffer,
               4,
               6,
               BlendMode::srcOver,
               t);
           renderer->restore();
         });
       },
       unit,
       1},
      {"app's RGB10_A2 texture",
       [](RenderContext* context, Renderer* renderer) {
         drawExternalRamp(context, renderer, GL_RGB10_A2, 1);
       },
       externalRamp,
       .6},
      {"app's RGBA16 texture",
       [](RenderContext* context, Renderer* renderer) {
         drawExternalRamp(context, renderer, GL_RGBA16, 1);
       },
       externalRamp,
       .6},
      {"app's RGBA16F texture",
       [](RenderContext* context, Renderer* renderer) {
         drawExternalRamp(context, renderer, GL_RGBA16F, 1);
       },
       externalRamp,
       .6},
      {"app's translucent texture",
       [](RenderContext* context, Renderer* renderer) {
         drawExternalRamp(context, renderer, GL_RGBA16, .5f);
       },
       [=](int x) { return externalRamp(x) / 2; },
       .6},
      // Keyframes from one dark grey to another, halfway through a blend.
      {"colour animation",
       [](RenderContext* context, Renderer* renderer) {
         KeyFrameColor from, to;
         from.value(static_cast<int>(0xff101010));
         to.value(static_cast<int>(0xff303030));
         to.frame(60);
         from.computeSeconds(60);
         to.computeSeconds(60);
         forEachStrip(renderer, [&](int x, float t) {
           SolidColor color;
           color.colorValue(static_cast<int>(0xff101010));
           from.applyInterpolation(
               &color,
               SolidColor::colorValuePropertyKey,
               t,
               &to,
               .5f,
               nullptr);
           auto paint = context->makeRenderPaint();
           color.applyTo(paint.get(), 1);
           renderer->drawPath(makeStrip(context, x).get(), paint.get());
         });
       },
       [=](int x) { return (16 + 16 * unit(x)) / 255; },
       1},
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
      if (context->frameInterlockMode() == mode.expected)
      {
        failures += checkExternalImages(context.get(), mode);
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
