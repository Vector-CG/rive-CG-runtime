// Checks that Rive's OpenGL renderer keeps enough colour precision for 10-bit
// output, and that it works in Rec.2020 with the sRGB curve. Draws graphics
// whose exact
// colours are known into a 16-bit float target, reads them back as float, and
// exits non-zero if colours are lost or wrong.
//
//   .\cg\build.ps1 release '--' precision
//   .\tests\out\release\precision.exe

#include "rive/animation/keyframe_color.hpp"
#include "rive/math/raw_path.hpp"
#include "rive/renderer/gl/external_image_gl.hpp"
#include "rive/renderer/gl/render_context_gl_impl.hpp"
#include "rive/renderer/gl/render_target_gl.hpp"
#include "rive/renderer/gl/srgb_to_rec2020_converter_gl.hpp"
#include "rive/renderer/render_context.hpp"
#include "rive/renderer/rive_render_image.hpp"
#include "rive/renderer/rive_renderer.hpp"
#include "rive/shapes/paint/solid_color.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <thread>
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
  bool needsAdditiveLimit = false;
};

using Pixel = std::array<float, 4>;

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
  std::vector<float> pixels;
  for (int x = 0; x < Width; ++x)
  {
    const float level = (x * 1024 / Width) / 1023.f * alpha;
    pixels.insert(pixels.end(), {level, level, level, alpha});
  }
  const GLuint texture = makeTexture(format, Width, 1, pixels);
  auto* impl = context->static_impl_cast<RenderContextGLImpl>();
  impl->invalidateGLState();

  // The graphic sees a taller image than the texture, which is one pixel high.
  auto image = make_rcp<ExternalImageGL>(Width, Height * 2);
  image->setTexture(texture, Width, 1, [texture] {
    glDeleteTextures(1, &texture);
  });
  RawPath path;
  path.addRect({0, 0, Width, Height});
  renderer->clipPath(context->makeRenderPath(path, FillRule::clockwise).get());
  renderer->translate(0, -Height / 2);
  renderer->drawImage(
      image.get(),
      ImageSampler::LinearClamp(),
      BlendMode::srcOver,
      1);
}

// Draws one frame and returns its middle row.
std::vector<Pixel> renderPixels(
    RenderContext* context,
    const Mode& mode,
    const std::function<void(RenderContext*, Renderer*)>& draw,
    ColorInt clearColor = 0xff000000,
    bool defaultDither = false)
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
  frame.clearColor = clearColor;
  if (!defaultDither)
  {
    frame.ditherMode = DitherMode::none; // Noise would hide missing levels.
  }
  mode.configure(frame);
  context->beginFrame(frame);
  {
    RiveRenderer renderer(context);
    draw(context, &renderer);
  }
  context->flush({.renderTarget = target.get()});
  impl->unbindGLInternalResources();

  std::vector<Pixel> pixels(Width);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
  glReadPixels(0, Height / 2, Width, 1, GL_RGBA, GL_FLOAT, pixels.data());
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &framebuffer);
  glDeleteTextures(1, &texture);
  return pixels;
}

// Draws one frame and returns the green channel of its middle row.
std::vector<float> render(
    RenderContext* context,
    const Mode& mode,
    const Scene& scene)
{
  std::vector<float> green;
  for (const Pixel& pixel : renderPixels(context, mode, scene.draw))
  {
    green.push_back(pixel[1]);
  }
  return green;
}

// The sRGB curve, mirrored below 0 and carried on above 1, as an engine uses it
// for HDR.
double linearToSRGB(double x)
{
  const double a = std::fabs(x);
  return std::copysign(
      a <= .0031308 ? a * 12.92 : 1.055 * std::pow(a, 1 / 2.4) - .055,
      x);
}

double srgbToLinear(double x)
{
  const double a = std::fabs(x);
  return std::copysign(
      a <= .04045 ? a / 12.92 : std::pow((a + .055) / 1.055, 2.4),
      x);
}

bool check(const Scene& scene, const std::vector<float>& actual)
{
  std::set<int> codes, idealCodes;
  double maxError = 0;
  for (int x = 0; x < Width; ++x)
  {
    const double ideal = scene.ideal(x);
    const double level = actual[x];
    codes.insert(to10Bit(level));
    idealCodes.insert(to10Bit(ideal));
    maxError = std::max(maxError, std::fabs(level - ideal) * 1023);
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
  // antialiased edges.
  auto shows = [](const std::vector<float>& row, int width, float grey) {
    return std::fabs(row[1] - grey) < .001f &&
           std::fabs(row[width - 2] - grey) < .001f && row[width + 1] == 0;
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

// HLG (ITU-R BT.2100) for a 1000 nit display, with graphics white at 203 nits.
// These mirror what an engine does when it reads and writes HLG video.
constexpr double HLGA = .17883277, HLGB = .28466892, HLGC = .55991073;
constexpr double WhiteNits = 203, PeakNits = 1000, HLGGamma = 1.2;

double luminance(const double rgb[3])
{
  return .2627 * rgb[0] + .6780 * rgb[1] + .0593 * rgb[2];
}

void hlgToLinear(const double signal[3], double linear[3])
{
  double scene[3];
  for (int i = 0; i < 3; ++i)
  {
    scene[i] = signal[i] <= .5
                   ? signal[i] * signal[i] / 3
                   : (std::exp((signal[i] - HLGC) / HLGA) + HLGB) / 12;
  }
  const double y = luminance(scene);
  const double gain = y > 0 ? std::pow(y, HLGGamma - 1) : 0;
  for (int i = 0; i < 3; ++i)
  {
    linear[i] = scene[i] * gain * PeakNits / WhiteNits;
  }
}

void linearToHLG(const double linear[3], double signal[3])
{
  double display[3];
  for (int i = 0; i < 3; ++i)
  {
    display[i] = linear[i] * WhiteNits / PeakNits;
  }
  const double y = luminance(display);
  const double gain = y > 0 ? std::pow(y, (1 - HLGGamma) / HLGGamma) : 0;
  for (int i = 0; i < 3; ++i)
  {
    const double scene = std::max(display[i] * gain, 0.);
    signal[i] = scene <= 1 / 12.
                    ? std::sqrt(3 * scene)
                    : HLGA * std::log(12 * scene - HLGB) + HLGC;
  }
}

// 10-bit video levels: black is 64, and 100% is 940.
int hlgCode(double signal)
{
  return static_cast<int>(std::lround(64 + signal * 876));
}

// Checks that colours reach the target in Rec.2020 with the sRGB curve, by every
// route, and
// that HDR images pass through.
int checkColours(RenderContext* context, const Mode& mode)
{
  int failures = 0;
  constexpr int Middle = Width / 2;
  auto expectPixel = [&](const char* what,
                         const Pixel& actual,
                         const ColorF& expected,
                         float tolerance = .002f) {
    const float want[] = {expected.r, expected.g, expected.b};
    float error = 0;
    for (int i = 0; i < 3; ++i)
    {
      error = std::max(error, std::fabs(actual[i] - want[i]));
    }
    const bool passed = error <= tolerance;
    printf("  %-4s colour: %s\n", passed ? "ok" : "FAIL", what);
    if (!passed)
    {
      printf(
          "       got %.4f %.4f %.4f, expected %.4f %.4f %.4f\n",
          actual[0],
          actual[1],
          actual[2],
          want[0],
          want[1],
          want[2]);
      ++failures;
    }
  };
  auto draw = [&](const std::function<void(RenderContext*, Renderer*)>& scene,
                  ColorInt clearColor = 0xff000000) {
    return renderPixels(context, mode, scene, clearColor)[Middle];
  };
  auto fill = [](RenderContext* context,
                 Renderer* renderer,
                 ColorInt color,
                 BlendMode blendMode = BlendMode::srcOver) {
    RawPath path;
    path.addRect({0, 0, Width, Height});
    auto paint = context->makeRenderPaint();
    paint->color(color);
    paint->blendMode(blendMode);
    renderer->drawPath(
        context->makeRenderPath(path, FillRule::clockwise).get(),
        paint.get());
  };
  auto drawImage = [](Renderer* renderer, RenderImage* image, float opacity) {
    renderer->save();
    // Bigger than the target, as the edges of images are soft in some modes.
    renderer->translate(-Width, -Height);
    renderer->scale(
        3.f * Width / image->width(),
        3.f * Height / image->height());
    renderer->drawImage(
        image,
        ImageSampler::LinearClamp(),
        BlendMode::srcOver,
        opacity);
    renderer->restore();
  };

  // Published Rec.709 to Rec.2020 values in linear light, so that this doesn't
  // just compare the runtime with itself.
  expectPixel(
      "sRGB red",
      draw([&](RenderContext* c, Renderer* r) { fill(c, r, 0xffff0000); }),
      ColorF(
          float(linearToSRGB(.6274)),
          float(linearToSRGB(.0691)),
          float(linearToSRGB(.0164)),
          1));
  expectPixel(
      "white is 1",
      draw([&](RenderContext* c, Renderer* r) { fill(c, r, 0xffffffff); }),
      ColorF(1, 1, 1, 1),
      .0005f);
  expectPixel(
      "50% black over white blends as in the Rive editor",
      draw([&](RenderContext* c, Renderer* r) {
        fill(c, r, 0xffffffff);
        fill(c, r, 0x80000000);
      }),
      ColorF(127 / 255.f, 127 / 255.f, 127 / 255.f, 1));

  constexpr ColorInt Brand = 0xffc8102e;
  const ColorF brand = SRGBToRec2020(ColorF(Brand));
  expectPixel("clear colour", draw([](RenderContext*, Renderer*) {}, Brand), brand);
  expectPixel(
      "gradient",
      draw([&](RenderContext* c, Renderer* r) {
        fillWithGradient(c, r, {Brand, Brand, Brand}, {0, .3f, 1});
      }),
      brand);
  // Premultiplied RGBA, with and without alpha.
  auto makeImage = [&](std::array<uint8_t, 4> rgba) {
    std::vector<uint8_t> pixels;
    for (int i = 0; i < 16; ++i)
    {
      pixels.insert(pixels.end(), rgba.begin(), rgba.end());
    }
    return context->makeImageFromPixels(4, 4, pixels);
  };
  expectPixel(
      "decoded image",
      draw([&](RenderContext*, Renderer* r) {
        drawImage(r, makeImage({0xc8, 0x10, 0x2e, 0xff}).get(), 1);
      }),
      brand);
  expectPixel(
      "translucent decoded image",
      draw([&](RenderContext*, Renderer* r) {
        drawImage(r, makeImage({0x64, 0x08, 0x17, 0x80}).get(), 1);
      }),
      ColorF(brand.r * .502f, brand.g * .502f, brand.b * .502f, 1),
      .004f); // The image itself is rounded to 8 bits.

  // Dithering has to stay off by default. Rive's noise is sized for 8-bit
  // output and every draw adds it, so it builds up; the engine dithers once, at
  // its output. An upstream merge could turn it back on without any error.
  {
    const bool offByDefault = FrameDescriptor{}.ditherMode == DitherMode::none;
    const std::vector<Pixel> row = renderPixels(
        context,
        mode,
        [&](RenderContext* c, Renderer* r) {
          fillWithGradient(c, r, {0xff404040, 0xff404040}, {0, 1});
          fill(c, r, 0x80c08040);
        },
        0xff000000,
        true);
    bool flat = true;
    for (const Pixel& pixel : row)
    {
      for (int c = 0; c < 4; ++c)
      {
        flat = flat && pixel[c] == row[0][c];
      }
    }
    printf(
        "  %-4s colour: no dithering by default\n",
        offByDefault && flat ? "ok" : "FAIL");
    failures += offByDefault && flat ? 0 : 1;
  }

  // sRGB colours have to come back as the same 8-bit values after a trip
  // through Rec.2020: drawn as solid colours, and as a decoded image. Each
  // column is a different colour: the 256 greys, then a spread of others.
  //
  // Greys have to be exact. In saturated colours, the weakest channel can be
  // a level or two out: in Rec.2020 it's the difference of two large values,
  // and half floats keep fewer digits of them with the sRGB curve than in
  // linear light.
  {
    std::vector<std::array<int, 3>> colours;
    std::vector<uint8_t> imagePixels;
    for (int x = 0; x < Width; ++x)
    {
      const int i = x - 256;
      colours.push_back(
          x < 256 ? std::array<int, 3>{x, x, x}
                  : std::array<int, 3>{(i * 37) % 256,
                                       (i * 101 + 60) % 256,
                                       (i * 173 + 130) % 256});
      imagePixels.insert(
          imagePixels.end(),
          {uint8_t(colours[x][0]),
           uint8_t(colours[x][1]),
           uint8_t(colours[x][2]),
           255});
    }
    // The inverse of the BT.2087 matrix that SRGBToRec2020() uses,
    // worked out here in double precision.
    const double m[3][3] = {{.6274039, .3292830, .0433131},
                            {.0690973, .9195404, .0113623},
                            {.0163914, .0880133, .8955953}};
    double inverse[3][3];
    const double det =
        m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
        m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
        m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    for (int r = 0; r < 3; ++r)
    {
      for (int c = 0; c < 3; ++c)
      {
        // Cofactor of m[c][r], divided by the determinant.
        const int r0 = (c + 1) % 3, r1 = (c + 2) % 3;
        const int c0 = (r + 1) % 3, c1 = (r + 2) % 3;
        inverse[r][c] =
            (m[r0][c0] * m[r1][c1] - m[r0][c1] * m[r1][c0]) / det;
      }
    }
    auto checkRoundTrip = [&](const char* what,
                              const std::vector<Pixel>& row,
                              int margin) {
      int wrong = 0, wrongGreys = 0;
      double worst = 0;
      for (int x = margin; x < Width - margin; ++x)
      {
        for (int c = 0; c < 3; ++c)
        {
          const double linear = inverse[c][0] * srgbToLinear(row[x][0]) +
                                inverse[c][1] * srgbToLinear(row[x][1]) +
                                inverse[c][2] * srgbToLinear(row[x][2]);
          const double level = linearToSRGB(linear) * 255;
          worst = std::max(worst, std::fabs(level - colours[x][c]));
          const bool off = std::lround(level) != colours[x][c];
          wrong += off ? 1 : 0;
          wrongGreys += off && x < 256 ? 1 : 0;
        }
      }
      const bool passed = wrongGreys == 0 && worst <= 2.5;
      printf(
          "  %-4s colour: %s come back as the same 8-bit values (%d of %d "
          "off, %d greys, worst %.3f of a level)\n",
          passed ? "ok" : "FAIL",
          what,
          wrong,
          (Width - margin * 2) * 3,
          wrongGreys,
          worst);
      failures += passed ? 0 : 1;
    };
    checkRoundTrip(
        "sRGB colours",
        renderPixels(
            context,
            mode,
            [&](RenderContext* c, Renderer* r) {
              for (int x = 0; x < Width; ++x)
              {
                auto paint = c->makeRenderPaint();
                paint->color(0xff000000 | (colours[x][0] << 16) |
                             (colours[x][1] << 8) | colours[x][2]);
                r->drawPath(makeStrip(c, x).get(), paint.get());
              }
            }),
        0);
    auto strip = context->makeImageFromPixels(Width, 1, imagePixels);
    checkRoundTrip(
        "sRGB image pixels",
        renderPixels(
            context,
            mode,
            [&](RenderContext*, Renderer* r) {
              r->scale(1, Height * 3);
              r->translate(0, -1 / 3.f);
              r->drawImage(
                  strip.get(),
                  ImageSampler::LinearClamp(),
                  BlendMode::srcOver,
                  1);
            }),
        0);
  }

  // Blend modes work on the curve-encoded values, as the editor's do. Greys
  // come out exactly as in the editor; colours have Rec.2020 primaries.
  auto level = [](int value) { return value / 255.f; };
  expectPixel(
      "multiply of greys matches the Rive editor",
      draw([&](RenderContext* c, Renderer* r) {
        fill(c, r, 0xffc0c0c0);
        fill(c, r, 0xff808080, BlendMode::multiply);
      }),
      ColorF(
          level(0xc0) * level(0x80),
          level(0xc0) * level(0x80),
          level(0xc0) * level(0x80),
          1));
  const ColorF multiplyDst = SRGBToRec2020(ColorF(0xffc08040));
  const ColorF multiplySrc = SRGBToRec2020(ColorF(0xff8090a0));
  expectPixel(
      "multiply of colours",
      draw([&](RenderContext* c, Renderer* r) {
        fill(c, r, 0xffc08040);
        fill(c, r, 0xff8090a0, BlendMode::multiply);
      }),
      ColorF(
          multiplyDst.r * multiplySrc.r,
          multiplyDst.g * multiplySrc.g,
          multiplyDst.b * multiplySrc.b,
          1));
  auto overlay = [&](float d, float s) {
    return d <= .5f ? 2 * s * d : 1 - 2 * (1 - s) * (1 - d);
  };
  const ColorF overlayDst = SRGBToRec2020(ColorF(0xffc07040));
  const ColorF overlaySrc = SRGBToRec2020(ColorF(0xff8090a0));
  expectPixel(
      "overlay of colours",
      draw([&](RenderContext* c, Renderer* r) {
        fill(c, r, 0xffc07040);
        fill(c, r, 0xff8090a0, BlendMode::overlay);
      }),
      ColorF(
          overlay(overlayDst.r, overlaySrc.r),
          overlay(overlayDst.g, overlaySrc.g),
          overlay(overlayDst.b, overlaySrc.b),
          1));

  // An HDR image, brighter than graphics white. Values are curve-encoded.
  auto* impl = context->static_impl_cast<RenderContextGLImpl>();
  auto makeHDRImage = [&](int width, const std::vector<float>& pixels) {
    const GLuint texture = makeTexture(GL_RGBA16F, width, 1, pixels);
    impl->invalidateGLState();
    auto image = make_rcp<ExternalImageGL>(width, 1);
    image->setTexture(texture, width, 1, [texture] {
      glDeleteTextures(1, &texture);
    });
    return image;
  };
  const ColorF hdr(4.75f, .5f, 2.25f, 1);
  auto hdrImage = makeHDRImage(1, {hdr.r, hdr.g, hdr.b, 1});
  expectPixel(
      "HDR image",
      draw([&](RenderContext*, Renderer* r) { drawImage(r, hdrImage.get(), 1); }),
      hdr);
  expectPixel(
      "HDR image, clipped and at half opacity",
      draw([&](RenderContext* c, Renderer* r) {
        RawPath oval;
        oval.addOval({100, -2000, Width - 100, 2000});
        r->clipPath(c->makeRenderPath(oval, FillRule::clockwise).get());
        drawImage(r, hdrImage.get(), .5f);
      }),
      ColorF(hdr.r / 2, hdr.g / 2, hdr.b / 2, 1),
      .004f);
  expectPixel(
      "HDR image under a translucent panel",
      draw([&](RenderContext* c, Renderer* r) {
        drawImage(r, hdrImage.get(), 1);
        fill(c, r, 0x80ffffff);
      }),
      ColorF(
          hdr.r * 127 / 255 + 128 / 255.f,
          hdr.g * 127 / 255 + 128 / 255.f,
          hdr.b * 127 / 255 + 128 / 255.f,
          1),
      .004f);
  expectPixel(
      "HDR image under a white multiply",
      draw([&](RenderContext* c, Renderer* r) {
        drawImage(r, hdrImage.get(), 1);
        fill(c, r, 0xffffffff, BlendMode::multiply);
      }),
      hdr,
      .01f);
  if (mode.expected == InterlockMode::rasterOrdering ||
      mode.expected == InterlockMode::atomics)
  {
    expectPixel(
        "additive paint stops at white, and keeps HDR highlights",
        draw([&](RenderContext* c, Renderer* r) {
          drawImage(r, hdrImage.get(), 1);
          fillWithColor(c, r, 0xffffffff, 1);
        }),
        ColorF(hdr.r, 1, hdr.b, 1));
  }

  // Every 10-bit HLG code from 64 to 1019 has to come out as it went in: greys
  // first, then each code beside two unrelated ones.
  constexpr int CodeCount = 1019 - 64 + 1;
  std::vector<std::array<int, 3>> codes;
  std::vector<float> pixels;
  for (int x = 0; x < Width; ++x)
  {
    const int i = x % CodeCount;
    codes.push_back(
        x < CodeCount ? std::array<int, 3>{i, i, i}
                      : std::array<int, 3>{i,
                                           (i * 367 + 91) % CodeCount,
                                           (i * 613 + 450) % CodeCount});
    double signal[3], linear[3];
    for (int c = 0; c < 3; ++c)
    {
      codes[x][c] += 64;
      signal[c] = (codes[x][c] - 64) / 876.;
    }
    hlgToLinear(signal, linear);
    pixels.insert(
        pixels.end(),
        {float(linearToSRGB(linear[0])),
         float(linearToSRGB(linear[1])),
         float(linearToSRGB(linear[2])),
         1});
  }
  auto video = makeHDRImage(Width, pixels);
  const std::vector<Pixel> row = renderPixels(
      context,
      mode,
      [&](RenderContext*, Renderer* r) {
        r->scale(1, Height * 3);
        r->translate(0, -1 / 3.f);
        r->drawImage(
            video.get(),
            ImageSampler::LinearClamp(),
            BlendMode::srcOver,
            1);
      });
  int wrong = 0;
  for (int x = 0; x < Width; ++x)
  {
    const double linear[] = {srgbToLinear(row[x][0]),
                             srgbToLinear(row[x][1]),
                             srgbToLinear(row[x][2])};
    double signal[3];
    linearToHLG(linear, signal);
    for (int c = 0; c < 3; ++c)
    {
      wrong += hlgCode(signal[c]) != codes[x][c] ? 1 : 0;
    }
  }
  printf(
      "  %-4s colour: HLG video keeps its 10-bit codes (%d of %d wrong)\n",
      wrong == 0 ? "ok" : "FAIL",
      wrong,
      Width * 3);
  failures += wrong == 0 ? 0 : 1;

  const double white[] = {1, 1, 1};
  double whiteSignal[3];
  linearToHLG(white, whiteSignal);
  if (hlgCode(whiteSignal[1]) != 721)
  {
    printf("  FAIL colour: graphics white isn't at 75%% HLG\n");
    ++failures;
  }
  return failures;
}
// An app's loader thread converts its own sRGB image with
// SRGBToRec2020ConverterGL, on a context that shares objects with Rive's. It has
// to match the image Rive decodes from the same pixels exactly.
int checkSharedConverter(RenderContext* context,
                         const Mode& mode,
                         GLFWwindow* window)
{
  // Every colour once (as in the round trip), and every other pixel
  // translucent. Premultiplied.
  std::vector<uint8_t> pixels;
  for (int x = 0; x < Width; ++x)
  {
    const int i = x - 256;
    int rgb[] = {x, x, x};
    if (x >= 256)
    {
      rgb[0] = (i * 37) % 256;
      rgb[1] = (i * 101 + 60) % 256;
      rgb[2] = (i * 173 + 130) % 256;
    }
    const int alpha = x % 2 == 0 ? 255 : (x * 7) % 256;
    for (int c = 0; c < 3; ++c)
    {
      pixels.push_back(uint8_t((rgb[c] * alpha + 127) / 255));
    }
    pixels.push_back(uint8_t(alpha));
  }

  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  GLFWwindow* loader = glfwCreateWindow(1, 1, "loader", nullptr, window);
  if (loader == nullptr)
  {
    printf("  FAIL converter: couldn't make a shared context\n");
    return 1;
  }
  GLuint source = 0, converted = 0;
  GLsync fence = nullptr;
  std::thread([&] {
    glfwMakeContextCurrent(loader);
    glGenTextures(1, &source);
    glBindTexture(GL_TEXTURE_2D, source);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, Width, 1);
    glTexSubImage2D(GL_TEXTURE_2D,
                    0,
                    0,
                    0,
                    Width,
                    1,
                    GL_RGBA,
                    GL_UNSIGNED_BYTE,
                    pixels.data());
    glGenTextures(1, &converted);
    glBindTexture(GL_TEXTURE_2D, converted);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, Width, 1);
    {
      SRGBToRec2020ConverterGL converter;
      converter.convert(source, converted, Width, 1);
    }
    fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    glfwMakeContextCurrent(nullptr);
  }).join();
  glWaitSync(fence, 0, GL_TIMEOUT_IGNORED);
  glDeleteSync(fence);

  auto external = make_rcp<ExternalImageGL>(Width, 1);
  external->setTexture(converted, Width, 1, [&] {
    glDeleteTextures(1, &converted);
    glDeleteTextures(1, &source);
  });
  auto decoded = context->makeImageFromPixels(Width, 1, pixels);
  auto drawStrip = [&](RenderImage* image) {
    return renderPixels(context, mode, [&](RenderContext*, Renderer* r) {
      r->scale(1, Height * 3);
      r->translate(0, -1 / 3.f);
      r->drawImage(image, ImageSampler::LinearClamp(), BlendMode::srcOver, 1);
    });
  };
  const std::vector<Pixel> ours = drawStrip(decoded.get());
  const std::vector<Pixel> theirs = drawStrip(external.get());
  int different = 0;
  for (int x = 0; x < Width; ++x)
  {
    different += ours[x] != theirs[x] ? 1 : 0;
  }
  printf("  %-4s converter: an app's image converted on its own thread matches "
         "Rive's (%d of %d pixels differ)\n",
         different == 0 ? "ok" : "FAIL",
         different,
         Width);
  external = nullptr;
  glfwDestroyWindow(loader);
  glfwMakeContextCurrent(window);
  return different == 0 ? 0 : 1;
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
      // top darkens it as usual. Clockwise and MSAA blend straight into the float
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
      // The last paint of a frame is blended by a different shader.
      {"additive last",
       [](RenderContext* context, Renderer* renderer) {
         fillWithColor(context, renderer, 0xffffffff, 0);
         fillWithColor(context, renderer, 0xffffffff, 1);
       },
       [](int) { return 1.; },
       1,
       true},
      // Adds up as usual until it reaches white, and stops there.
      {"additive ramp over grey",
       [](RenderContext* context, Renderer* renderer) {
         fillWithGradient(context, renderer, {0xff000000, 0xffffffff}, {0, 1});
         fillWithColor(context, renderer, 0xff808080, 1);
         fillWithColor(context, renderer, 0x00000000, 0);
       },
       [=](int x) { return std::min(unit(x) + 128 / 255., 1.); },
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
       [=](int x) {
         return unit(x) * (0x80 / 255.) *
                SRGBToRec2020(ColorF(0xff405060)).g;
       },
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
      // An image far wider than it's tall has to be solid right up to its ends.
      {"wide image's edges",
       [](RenderContext* context, Renderer* renderer) {
         auto image = makeWhiteImage(context);
         renderer->scale(Width / 4.f, Height / 4.f);
         renderer->drawImage(
             image.get(),
             ImageSampler::LinearClamp(),
             BlendMode::srcOver,
             1);
       },
       [](int) { return 1.; },
       1},
      // Drawn at 55%, Rive's LOD bias picks the full size level, which is white.
      // Without the bias it's the next one, which is black.
      {"shrunk image's mipmap",
       [](RenderContext* context, Renderer* renderer) {
         constexpr uint32_t ImageWidth = 3584, ImageHeight = 128;
         std::vector<uint8_t> pixels;
         uint32_t levels = 0;
         for (uint32_t w = ImageWidth, h = ImageHeight;;
              w = std::max(w / 2, 1u), h = std::max(h / 2, 1u))
         {
           for (uint32_t i = 0; i < w * h; ++i)
           {
             const uint8_t grey = levels == 0 ? 0xff : 0;
             pixels.insert(pixels.end(), {grey, grey, grey, 0xff});
           }
           ++levels;
           if (w == 1 && h == 1)
           {
             break;
           }
         }
         auto image = make_rcp<RiveRenderImage>(
             context->impl()->makeImageTexture(
                 ImageWidth,
                 ImageHeight,
                 levels,
                 GPUTextureFormat::rgba32,
                 pixels.data()));
         renderer->scale(.55f, .55f);
         renderer->drawImage(
             image.get(),
             ImageSampler::LinearClamp(),
             BlendMode::srcOver,
             1);
       },
       [](int) { return 1.; },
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
        if (scene.needsAdditiveLimit &&
            mode.expected != InterlockMode::rasterOrdering &&
            mode.expected != InterlockMode::atomics)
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
        failures += checkColours(context.get(), mode);
        failures += checkSharedConverter(context.get(), mode, window);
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
