# VECTOR CG's Rive runtime

This fork of [rive-app/rive-runtime](https://github.com/rive-app/rive-runtime)
renders in 16-bit float on OpenGL, so Rive-CG can feed 10-bit broadcast outputs
without banding. It works in Rec.2020 with the sRGB curve, so graphics blend as
they do in the Rive editor, and HDR and wide-colour video pass through unclipped.

To use it in your own engine, start at [Adding it to an engine](#adding-it-to-an-engine).

`main` is an untouched copy of upstream. `cg/main` is our version. The main
edits to Rive's own files have a `CG:` comment, and `git diff main...cg/main`
shows every change.

## What's different from upstream

| Change | Why |
|---|---|
| OpenGL's colour, gradient, canvas, MSAA and scratch buffers are `GL_RGBA16F` | Upstream draws into 8-bit textures of its own, whatever format the target has |
| OpenGL works in Rec.2020 with the sRGB curve, where 1.0 is graphics white | So HDR and wide-colour video can share a graphic without being clipped, while blending still matches the editor (see [Colour](#colour)) |
| Additive paints stop at graphics white, or at the brightness already underneath | They couldn't go past white in 8-bit either. HDR video under them keeps its highlights |
| Gradients are blended in the shader | The GPU's texture filter only has 256 steps between two colours |
| Fades, tints and translucent colours reach the shaders in float | Upstream rounds every colour to 8 bits after applying opacity, so a slow fade moves in at most 256 steps |
| Colour keyframes, state machine blends and data binding mix in float | Upstream rounds every mixed colour to 8 bits |
| Dithering is off by default | Rive's noise is sized for 8-bit output and is added by every draw, so it builds up |
| Animation resets put colours back exactly | Fixes an upstream bug: a translucent colour's blue channel came back wrong |
| `AnimationReset` and `PropertyRecorder` declare each buffer before its writer | Fixes an upstream bug: creating either one crashed in Linux release builds made with Clang |
| Images in atomic mode have sharp edges and use the same mipmap setting as the other modes | Fixes two upstream bugs: images that weren't square faded at the edges, and shrunk images looked soft |

There is no setting to go back to 8-bit.

### Other graphics APIs

Float colours also changed the data that every backend sends to the shaders, so
the Direct3D, Vulkan and WebGPU code was updated to match. They still draw into
the same texture formats as upstream, and only OpenGL is supported here.

| Backend | What changed | Tested |
|---|---|---|
| Direct3D 11 and 12 | Input layouts for gradients and images | Rive's drawing tests, within 5/255 of before the change |
| Vulkan, WebGPU | Input layout for gradients | Never built or run |
| Metal | Only the shared code and shaders | Never built or run |

### Added files

| File | What it's for |
|---|---|
| `cg/build.ps1` | Builds Rive's tools, or the libraries an engine links, from PowerShell |
| `cg/precision/precision.cpp` | Checks that OpenGL keeps 10-bit precision |
| `renderer/include/rive/renderer/gl/external_image_gl.hpp` | Shows the app's own OpenGL textures as an image |
| `renderer/include/rive/renderer/gl/srgb_to_rec2020_converter_gl.hpp`, `renderer/src/gl/srgb_to_rec2020_converter_gl.cpp` | Converts sRGB textures to Rec.2020 on the GPU, for Rive's images and the app's |
| `include/rive/color_property.hpp`, `src/color_property.cpp` | Keep the float value behind Rive's 8-bit colour properties |
| `tests/unit_tests/runtime/float_color_test.cpp` | Unit tests for float colours |
| `.github/README.md` | The front page on GitHub |

### Merging from upstream

Upstream changes many of the files we edit. Expect conflicts mostly in these:

| Files | Our change |
|---|---|
| `renderer/src/gl/` | Float texture formats, image conversion |
| `renderer/src/shaders/` | Float storage, Rec.2020 conversion, gradient blending and blend modes |
| `renderer/include/rive/renderer/gpu.hpp`, `renderer/src/gpu.cpp` | Float colours in the data sent to the shaders |
| `renderer/src/render_context.cpp`, `draw.cpp`, `gradient.cpp` | Float opacity, tints and gradients |
| `renderer/include/rive/renderer/cmd/`, `renderer/src/deferred_cmd.cpp` | Float colours in recorded drawing commands |
| `renderer/premake5_pls_renderer.lua`, `tests/premake5.lua` | Build our added files and the `precision` test |
| `src/artboard.cpp`, `src/text/`, `src/data_bind/`, `src/animation/` | Float colour values and mixing |

A merge can also break things without a conflict. Check for:

- New `GL_RGBA8` textures or `rgba8` shader storage in the OpenGL code.
- New uses of `@gradTexture` that don't go through `SAMPLE_GRADIENT`.
- New places that send a colour to the GPU without `SRGBToRec2020()`, or
  that upload an image without converting it.
- New code that stores a mixed or faded colour as a `ColorInt`.
- Changes to the structs in `gpu.hpp` that the shaders or a backend's input
  layout don't match.
- `animation_reset.hpp` and `property_recorder.hpp` declaring a
  `VectorBinaryWriter` before the buffer it's given. It has only crashed in Linux
  release builds, so the Windows tests won't catch it. Upstream hadn't fixed the
  order by December 2026. Once it has, our reordering can go.

Then run the [precision test](#building-and-testing) and Rive's drawing tests.

## Adding it to an engine

These steps are for a Windows engine built with MSVC that renders with OpenGL 4.3
or newer. The code and CMake settings below were compiled and run in debug and
release. On Linux, only building, linking and loading OpenGL differ: see
[On Linux](#on-linux).

### 1. Build and link the libraries

```powershell
.\cg\build.ps1 engine          # debug and release, in renderer\out\<config>
```

This needs Visual Studio 2022 and Git for Windows. The libraries use the dynamic
C++ runtime (`/MD`, or `/MDd` for debug).

```cmake
set(RIVE_ROOT "path/to/this/repository")
set(RIVE_LIBS "${RIVE_ROOT}/renderer/out/$<IF:$<CONFIG:Debug>,debug,release>")

target_compile_features(my_engine PRIVATE cxx_std_17)
target_include_directories(my_engine SYSTEM PRIVATE
    "${RIVE_ROOT}/include"
    "${RIVE_ROOT}/renderer/include"
    "${RIVE_ROOT}/renderer/glad"
    "${RIVE_ROOT}/renderer/glad/include")
target_compile_definitions(my_engine PRIVATE
    RIVE_DESKTOP_GL RIVE_WINDOWS RIVE_CANVAS RIVE_ORE
    ORE_BACKEND_GL ORE_BACKEND_D3D11 ORE_BACKEND_D3D12
    WITH_RIVE_TEXT WITH_RIVE_LAYOUT YOGA_EXPORT=
    WITH_RIVE_AUDIO EXTERNAL_RIVE_AUDIO_ENGINE
    MA_NO_DEVICE_IO MA_NO_RESOURCE_MANAGER
    WITH_RIVE_SCRIPTING WITH_RIVE_SCRIPTING_LUAU RIVE_DECODERS
    _USE_MATH_DEFINES NOMINMAX $<$<CONFIG:Debug>:DEBUG>)

foreach(lib rive_pls_renderer rive rive_decoders rive_harfbuzz rive_sheenbidi
            rive_yoga libpng zlib libjpeg libwebp miniaudio luau_vm)
    target_link_libraries(my_engine PRIVATE "${RIVE_LIBS}/${lib}.lib")
endforeach()
target_link_libraries(my_engine PRIVATE
    opengl32 d3d11 d3d12 dxgi d3dcompiler dxguid)
```

**Keep the definitions exactly in step with the library build.** They change the
layout of Rive's classes, so a mismatch can compile, link and then crash. It
helps to put all the code that includes Rive headers in one library of its own.

**Rebuild your engine from clean whenever you update Rive.** The layout of Rive's
classes can change between versions too, and mixing old and new object files
crashes in the same way.

Rive's libraries contain their own copy of the glad OpenGL loader. If your
engine also uses glad, expect duplicate symbols when linking. Use Rive's copy for
both, or a different loader for your own code.

### 2. Set up

Do this once on the render thread, with your OpenGL context current:

```cpp
#include <windows.h>
#include <glad_custom.h>
#include "rive/animation/state_machine_instance.hpp"
#include "rive/artboard.hpp"
#include "rive/file.hpp"
#include "rive/renderer/gl/render_context_gl_impl.hpp"
#include "rive/renderer/gl/render_target_gl.hpp"
#include "rive/renderer/render_context.hpp"
#include "rive/renderer/rive_renderer.hpp"
#include "rive/viewmodel/viewmodel_instance.hpp"

using namespace rive;
using namespace rive::gpu;

static GLADapiproc loadGL(const char* name)
{
    // Windows returns null, or a small number, for OpenGL 1.1 functions.
    auto proc = wglGetProcAddress(name);
    auto value = reinterpret_cast<intptr_t>(proc);
    if (value >= -1 && value <= 3)
        proc = GetProcAddress(GetModuleHandleA("opengl32.dll"), name);
    return reinterpret_cast<GLADapiproc>(proc);
}

// Load OpenGL before creating Rive's context. Both calls can fail.
if (!gladLoadCustomLoader(loadGL))
    return false;
std::unique_ptr<RenderContext> context = RenderContextGLImpl::MakeContext();
if (!context)
    return false;

// The texture Rive draws into. It must be GL_RGBA16F, and you own it.
GLuint texture;
glGenTextures(1, &texture);
glBindTexture(GL_TEXTURE_2D, texture);
glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, width, height);

auto target = make_rcp<TextureRenderTargetGL>(width, height);
target->setTargetTexture(texture);
```

If you only have a framebuffer, use
`make_rcp<FramebufferRenderTargetGL>(width, height, framebuffer, 0)` instead,
where 0 is its MSAA sample count. Rive then makes an extra full-frame copy. It
accepts any format, but an 8-bit one loses the extra precision and bands more
than upstream, because Rive no longer dithers.

To change size, make a new texture and a new target.

### 3. Load a graphic

```cpp
// bytes is a std::vector<uint8_t> holding the .riv file.
rcp<File> file = File::import({bytes.data(), bytes.size()}, context.get());
if (!file)
    return false;

std::unique_ptr<ArtboardInstance> artboard = file->artboardDefault();
if (!artboard)
    return false;

// Null if the graphic has no state machine.
auto stateMachine = artboard->defaultStateMachine();
if (!stateMachine && artboard->stateMachineCount() > 0)
    stateMachine = artboard->stateMachineAt(0);

// The graphic's data. Keep this pointer to set its properties later.
auto data = file->createDefaultViewModelInstance(artboard.get());
if (data)
{
    if (stateMachine)
        stateMachine->bindViewModelInstance(data);
    else
        artboard->bindViewModelInstance(data);
}
```

`file->artboardNamed("Name")` picks a specific artboard. Only scripts signed by
Rive run.

### 4. Draw each frame

```cpp
auto* gl = context->static_impl_cast<RenderContextGLImpl>();
gl->invalidateGLState(); // Your engine has used OpenGL since the last frame.

RenderContext::FrameDescriptor frame;
frame.renderTargetWidth = width;
frame.renderTargetHeight = height;
frame.clearColor = 0x00000000; // Transparent, so alpha is the key.
context->beginFrame(frame);

// seconds is the time since the last frame, such as 1 / 50.0f.
if (stateMachine)
    stateMachine->advanceAndApply(seconds);
else
    artboard->advance(seconds);

RiveRenderer renderer(context.get());
renderer.save();
renderer.align(Fit::contain,
               Alignment::center,
               AABB(0, 0, float(width), float(height)),
               artboard->bounds());
artboard->draw(&renderer);
renderer.restore();

RenderContext::FlushResources flush;
flush.renderTarget = target.get();
context->flush(flush); // The drawing reaches OpenGL here.

gl->unbindGLInternalResources(); // Your engine can use OpenGL again.
```

- **Time:** use your output's frame duration rather than a wall clock, so motion
  stays even.
- **Layers:** draw several graphics, back to front, between one `beginFrame()`
  and `flush()`.
- **OpenGL state:** `unbindGLInternalResources()` only unbinds Rive's buffers,
  textures and framebuffer. It doesn't restore your settings, so set your own
  program, viewport, blending, scissor, culling, depth and stencil state
  afterwards.

### 5. Send it to a 10-bit output

The finished texture holds:

- **Premultiplied colour:** red, green and blue are already multiplied by alpha.
  The colour is the fill and alpha is the key. Check whether your keyer expects
  premultiplied fill. If you apply a curve or other colour correction, divide by
  alpha first and multiply again afterwards.
- **Rec.2020 with the sRGB curve:** 1.0 is graphics white, and HDR video can go
  above it. Convert it to your output's colour space and curve before dithering
  (see [Colour](#colour)). Leave `GL_FRAMEBUFFER_SRGB` off.
- **The bottom row first**, as usual in OpenGL. Video normally starts at the top,
  so flip it when you convert or read it back.

Dither once, in the last step that reduces the frame to 10 bits. This example
assumes `color` has already been converted to the output's curve:

```glsl
#version 420
layout(binding = 0) uniform sampler2D scene;
out vec4 fragColor;

void main()
{
    vec4 color = clamp(texelFetch(scene, ivec2(gl_FragCoord.xy), 0), 0.0, 1.0);
    float noise = fract(52.9829189 *
                        fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = floor(color * 1023.0 + noise) / 1023.0;
}
```

This is for full-range RGB. For video-range RGB or YUV, convert first and dither
the final code values. `GL_RGB10_A2` has only 2 bits of alpha, so write the key
to a separate target.

### Video and other live images

`ExternalImageGL` shows your own OpenGL textures in a graphic's image property,
so you can feed it video, a live input or anything else you can draw. It keeps
the full precision of 10 and 16-bit textures.

```cpp
#include "rive/renderer/gl/external_image_gl.hpp"
#include "rive/viewmodel/viewmodel_instance_asset_image.hpp"

// Once. The size is what the graphic sees, whatever size the textures are.
auto image = make_rcp<ExternalImageGL>(1920, 1080);
if (auto* value = data->propertyValue("photo"))
    value->as<ViewModelInstanceAssetImage>()->value(image.get());

// For each new video frame, on the render thread, before beginFrame().
image->setTexture(texture, textureWidth, textureHeight, [slot] {
    // Rive has finished with this texture, but the GPU may not have. Wait for
    // the fence before reusing the texture.
    slot->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
});
```

Textures must be in Rec.2020 with the sRGB curve, with premultiplied alpha and
the top row first. Rive doesn't convert them, so convert video as you upload it
(see [Colour](#colour)). Use `GL_RGBA16F` for HDR, because it holds values above
1.0. The other formats Rive accepts (`GL_RGBA8`, `GL_RGB10_A2`, `GL_RGBA16`) stop
at 1.0. Debug builds stop with a message if a texture can't be used.

**sRGB images of your own** can be converted with `SRGBToRec2020ConverterGL`
(in `rive/renderer/gl/srgb_to_rec2020_converter_gl.hpp`), the same GPU code Rive
uses for the images it decodes, so the results match exactly. It works on any
context that shares objects with Rive's, such as a loader thread's:

```cpp
// On the loader thread, with its context current. 'source' holds sRGB pixels,
// premultiplied; 'converted' was made with glTexStorage2D(GL_RGBA16F).
SRGBToRec2020ConverterGL converter; // Keep it: it compiles a shader.
converter.convert(source, converted, width, height);
GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
glFlush();
// On the render thread: glWaitSync(fence, 0, GL_TIMEOUT_IGNORED), then
// image->setTexture(converted, ...).
```

It puts back the OpenGL state it changes. Pass `premultiplied = false` for
pixels whose colour isn't multiplied by alpha. It only converts sRGB; convert
other video with its own curve and primaries (see [Colour](#colour)).

**The size isn't fixed:**

- **Texture size** can change with every `setTexture()`. The picture is stretched
  to the image's size, so the graphic's layout doesn't move.
- **Image size** changes with `image->resize(width, height)`. Set the image on
  its property again afterwards, so layouts measure it. Do this when the new
  video has a different shape and the graphic should adapt to it.

The comments in
[external_image_gl.hpp](../renderer/include/rive/renderer/gl/external_image_gl.hpp)
have the full rules.

### Threads, audio and shutdown

- **Threads:** import, draw and release graphics on the render thread. With
  `context` as the factory, importing creates OpenGL textures and buffers, and
  releasing a graphic deletes them. Importing on another thread needs a custom
  `Factory` that delays that work.
- **Audio:** this build never opens a sound card. Make an engine with
  `AudioEngine::Make(2, 48000)`, give it to the graphic with
  `artboard->audioEngine(engine)`, then call `engine->readAudioFrames()` for each
  video frame's worth of interleaved float samples. Clear your buffer first,
  because it can return fewer samples than you asked for, or none while nothing
  is playing.
- **Shutdown:** while the OpenGL context is still current, release the state
  machine, artboard, data, file and target, then `context`, then your texture.

### Updating

After pulling a new version, rebuild the libraries **and** every file that
includes a Rive header. If you move from upstream, also:

- Change your scene texture and readback to more than 8 bits.
- Convert your video to Rec.2020 with the sRGB curve, and the finished frame to
  your output.
- Add the dither step.
- Override the float calls in any `Factory`, `Renderer` or `RenderPaint` of your
  own (see [Float colours in the code](#float-colours-in-the-code)).

### On Linux

Install the tools. On Ubuntu:

```bash
sudo apt install git build-essential python3 clang lld llvm uuid-dev
```

Build the libraries. `cg/build.ps1` is only for Windows, so use Rive's own script:

```bash
cd renderer
for config in release debug; do
    ../build/build_rive.sh $config --with_rive_audio=external --with_rive_scripting -- \
        rive_pls_renderer rive rive_decoders rive_harfbuzz rive_sheenbidi \
        rive_yoga libpng zlib libjpeg libwebp miniaudio luau_vm
done
```

They go in `renderer/out/release` and `renderer/out/debug`. In CMake, keep the
paths, C++ version and include folders from
[step 1](#1-build-and-link-the-libraries), and replace the definitions and
libraries with these:

```cmake
target_compile_definitions(my_engine PRIVATE
    RIVE_DESKTOP_GL RIVE_CANVAS RIVE_ORE ORE_BACKEND_GL
    WITH_RIVE_TEXT WITH_RIVE_LAYOUT YOGA_EXPORT=
    WITH_RIVE_AUDIO EXTERNAL_RIVE_AUDIO_ENGINE
    MA_NO_DEVICE_IO MA_NO_RESOURCE_MANAGER
    WITH_RIVE_SCRIPTING WITH_RIVE_SCRIPTING_LUAU RIVE_DECODERS
    $<$<CONFIG:Debug>:DEBUG>)

# The libraries use each other, so the linker has to search them as a group.
target_link_libraries(my_engine PRIVATE -Wl,--start-group)
foreach(lib rive_pls_renderer rive rive_decoders rive_harfbuzz rive_sheenbidi
            rive_yoga libpng zlib libjpeg libwebp miniaudio luau_vm)
    target_link_libraries(my_engine PRIVATE "${RIVE_LIBS}/lib${lib}.a")
endforeach()
target_link_libraries(my_engine PRIVATE -Wl,--end-group EGL pthread dl m)
target_link_options(my_engine PRIVATE -fuse-ld=lld)
```

**Release libraries need the `lld` linker**, because Clang builds them with
link-time optimisation. Your engine can still be compiled with GCC. If you can't
use `lld`, add `--no-lto` to the build command and leave out `-fuse-ld=lld`. Add
`clean` too if you've already built that configuration.

In [step 2](#2-set-up), include `<EGL/egl.h>` instead of `<windows.h>`, and load
OpenGL with:

```cpp
static GLADapiproc loadGL(const char* name)
{
    return reinterpret_cast<GLADapiproc>(eglGetProcAddress(name));
}
```

That's for an EGL context. With GLX, use `glXGetProcAddressARB` and link `GL`
instead of `EGL`.

This was built from a fresh clone and run on Ubuntu 26.04 in WSL, with Clang 21
and GCC 15, using an EGL context. GLX and a native Linux graphics driver haven't
been tested, so run your graphics on the real machine before relying on it.

## Limits

- Only desktop OpenGL is supported. See
  [Other graphics APIs](#other-graphics-apis) for the rest. WebGL, ANGLE and
  Android GL are untested and likely broken.
- Colours start out as 8-bit: in `.riv` files, colours set by the app or by
  scripts, and decoded images. Everything Rive computes from them is float. For
  images with more than 8 bits, use
  [your own textures](#video-and-other-live-images).
- State machine conditions compare colours in 8-bit, as the editor does. A
  colour partway through a tween counts as equal to its target once it rounds
  to it.
- Graphics themselves aren't HDR or wide colour. Colours from `.riv` files are
  sRGB and stop at graphics white. Only the app's textures go beyond it.
- Decoded images take 8 bytes a pixel on the GPU (`GL_RGBA16F`), twice
  upstream's 8-bit textures, plus a third more for mipmaps. A 1080p PNG takes
  about 22 MB. Compressed KTX2 images (BC7, ETC2, ASTC) are decompressed when
  they load, because the conversion to Rec.2020 can't keep the compression:
  a 4K BC7 image grows from about 11 MB to about 90 MB. 8-bit storage would lose
  colours (most come back wrong, by up to 21 levels), because the weakest channel
  of a saturated colour needs more than 8 bits in Rec.2020.
- Scripts that draw with the GPU directly (`ore`) write their colours as they
  are, so they look brighter than in the Rive editor.
- Leave the render mode at its default, which depends on the GPU driver:
  - **Raster ordering**, if the driver has `GL_ARB_fragment_shader_interlock` or
    `GL_INTEL_fragment_shader_ordering`.
  - **Atomic**, if it has neither. Rive switches without saying so, so log whether
    your driver has them, above all on Linux. Colours and precision are the same.
- The other two modes, clockwise and MSAA, have problems with float targets:
  - Additive paints can go past graphics white in both.
  - In MSAA mode, hue, saturation, colour and luminosity blends could leave black
    pixels. This hasn't been checked again since the move to Rec.2020.

## Colour

Rive works in **Rec.2020 with the sRGB curve**: the Rec.2020 (BT.2020)
primaries, with values encoded by the sRGB curve as upstream Rive's are. 1.0 is
graphics white. It is 203 nits in HDR, which is 75% in HLG and 58% in PQ, as
BT.2408 recommends. For HDR, the curve carries on above 1.0 and is mirrored
below 0.

Blending works on the encoded values, as it does in the Rive editor, so
translucent panels, soft edges, shadows and fades look as they were designed.

| Input | What happens |
|---|---|
| Colours and gradients from `.riv` files, the app and scripts | Converted from sRGB on their way to the GPU |
| Images Rive decodes (PNG, JPEG, WebP, KTX2) | Converted from sRGB once, on the GPU, when they load, and kept as `GL_RGBA16F` |
| The app's textures (`ExternalImageGL`, `adoptImageTexture()`) | Used as they are: convert them first |
| The clear colour | Converted from sRGB |

**Compared with the Rive editor:**

- Black, white and greys look exactly the same, translucent or not, and so do
  solid colours and gradients.
- Where translucent colours mix with other colours, the result can be a few
  8-bit levels different, because Rec.2020's primaries are wider than sRGB's.
  Half of all colour pairs mixed 50% are within 9 levels. Saturated opposites,
  such as red over green, differ the most.
- Blend modes such as multiply and overlay work the same way, with the same
  difference for colours. Multiply, screen, darken and lighten also work on HDR
  video; the other blend modes clip it to graphics white where they touch it.
- HDR video under translucent graphics is darkened more than light would be: 50%
  black over a 1000 nit highlight leaves about 200 nits. Graphics keyed over
  video in the vision mixer aren't affected.

Check graphics in the engine before they go on air.

### Converting video and output

The engine does both conversions, for example with OpenColorIO. With graphics
white at 203 nits on a 1000 nit HLG display, a 10-bit HLG/BT.2020 video frame
that goes in and straight back out keeps every code, super-whites included.
`precision` checks this.

The curve, for a linear value `v` where 1.0 is graphics white:

```text
encode(v) = 12.92 * v                         when |v| <= 0.0031308
          = sign(v) * (1.055 * |v|^(1/2.4) - 0.055)   otherwise
```

Decoding is its inverse. In OpenColorIO it's an `ExponentWithLinearTransform`
with gamma 2.4 and offset 0.055, mirrored for negative values.

- **Video in:** decode its own curve to linear light, with 1.0 at graphics
  white; convert its primaries to Rec.2020; encode with the curve above; then
  premultiply. For sRGB textures, `SRGBToRec2020ConverterGL` does this on the
  GPU, and `SRGBToRec2020()` (in `rive/renderer/gpu.hpp`) does it for single
  colours. The matrix, in linear light, is:

  ```text
  0.6274039  0.3292830  0.0433131
  0.0690973  0.9195404  0.0113623
  0.0163914  0.0880133  0.8955953
  ```

  Never change alpha.
- **Output:** un-premultiply, decode the curve, convert to the output's
  primaries and curve, then premultiply again if the keyer wants premultiplied
  fill. Premultiply in the output's signal, not before converting, or keyed edges
  get fringes. For SDR Rec.709, highlights above 1.0 have to be clipped or rolled
  off. Don't use an ACES tone-mapping view for graphics, because it darkens
  graphics white.

**Precision:** greys and HLG/BT.2020 video come back exactly. In saturated sRGB
colours, the weakest channel can come back one or two 8-bit levels out (about 1%
of channels), because half floats keep fewer digits of curve-encoded Rec.2020
values than of linear ones. The difference can't be seen.

## Float colours in the code

`ColorF` (in `rive/shapes/paint/color.hpp`) is the float version of `ColorInt`.
The 8-bit calls all still work. Their float versions end in `F`:
`RenderPaint::colorF()`, `Renderer::modulateColorF()`,
`Factory::makeLinearGradientF()` and so on. A custom `RenderPaint`, `Renderer`
or `Factory` that doesn't override them gets 8-bit colours.

## Building and testing

On Windows, with Visual Studio 2022 and Git for Windows:

```powershell
.\cg\build.ps1 release                  # Rive's test tools, in tests\out\release
.\cg\build.ps1 debug                    # The same, stopping on any OpenGL error
.\cg\build.ps1 engine release           # The libraries Rive-CG links
.\cg\build.ps1 release '--' precision   # The precision test
.\tests\out\release\precision.exe
```

`precision` draws gradients, stacked layers, fades, a colour animation and the
app's own textures, whose exact colours are known, and fails if any render mode
loses 10-bit precision. It also tests `ExternalImageGL`, the conversion of every
kind of colour to Rec.2020, `SRGBToRec2020ConverterGL` on a loader thread,
blend modes, HDR images, and HLG video
passing through unchanged. Run it after every merge
from upstream, because a bad merge could bring 8-bit back without any error. Run
it on each new GPU model too. So far it has only run on an NVIDIA RTX A6000.

To compare images before and after a change, run Rive's own drawing tests:

```powershell
mkdir tests\out\before
.\tests\out\release\gms.exe -b gl --headless -o tests\out\before
```

`-b` also takes `glatomic`, `glcw` and `glmsaa`. In `player.exe`, `-d` means
headless and `-w` means "show a window", so don't pass both.

Rive's unit tests don't build from the public source as it stands: two test
files need code that only Rive has. With those two removed, expect these
failures on Windows:

- "ore d3d11" and "ore d3d12 renders and reads integer textures exactly", which
  also fail upstream.
- Recordings made with 8-bit colours: `time_based_interpolation`,
  `echo_show_demo`, `virtualize_blendmode`, `advance_blend_mode-inputs` and
  `advance_blend_mode-vms`. Ours differ by one or two 8-bit steps, and draw
  shapes that 8-bit opacity would have rounded to invisible.
- Recordings that caught upstream's animation reset changing colours:
  `rewards_demo` and `inventory_demo_test_v2`. Upstream stores a colour as one
  float, which can't hold 32 bits, so the blue channel of a translucent colour
  comes back wrong (`0x80ff2040` becomes `0x80ff2000`). Ours comes back exactly.
