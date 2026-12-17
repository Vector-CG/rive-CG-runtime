# VECTOR CG's Rive runtime

This fork of [rive-app/rive-runtime](https://github.com/rive-app/rive-runtime)
renders in 16-bit float on OpenGL, so Rive-CG can feed 10-bit broadcast outputs
without banding.

`main` is an untouched copy of upstream. `cg/main` is our version. Edits to
Rive's own files are marked with a `CG:` comment.

## What's different from upstream

| Change | Why |
|---|---|
| OpenGL's colour, gradient, canvas, MSAA and scratch buffers are `GL_RGBA16F` | Upstream draws into 8-bit textures of its own, whatever format the target has |
| Shaders clamp colours to 0–1 when they store or read them | 8-bit textures did this automatically. Without it, anything drawn over an additive paint comes out too bright |
| Gradients are blended in the shader | The GPU's texture filter only has 256 steps between two colours |
| Dithering is off by default | Rive's noise is sized for 8-bit output and is added by every draw, so it builds up |

There is no setting to go back to 8-bit.

## Using it

- **Render into a `GL_RGBA16F` framebuffer.** An 8-bit one still works, but the
  extra precision is lost, and banding looks worse than upstream because Rive no
  longer dithers.
- **Dither once**, when converting the finished frame to 10-bit.
- `FramebufferRenderTargetGL` accepts any format. The texture given to
  `TextureRenderTargetGL` must be `GL_RGBA16F`. Debug builds check this.

## Limits

- Only desktop OpenGL is supported. The D3D, Vulkan and Metal formats are
  unchanged, and WebGL, ANGLE and Android GL are untested and likely broken.
- These are still 8-bit: colours and opacity in `.riv` files, colour animations
  and decoded images. A slow fade moves in at most 256 steps.
- This isn't HDR. Colours stop at 1.0.
- Use the default render mode. The others have problems with float targets:
  - In MSAA mode, hue, saturation, colour and luminosity blends can leave black
    pixels, because the driver does the blending.
  - In atomic, clockwise and MSAA modes, additive paints can go past 1.0.

## Building and testing

On Windows, with Visual Studio 2022 and Git for Windows:

```powershell
.\cg\build.ps1 release                  # Rive's test tools, in tests\out\release
.\cg\build.ps1 debug                    # The same, stopping on any OpenGL error
.\cg\build.ps1 engine release           # The libraries Rive-CG links
.\cg\build.ps1 release '--' precision   # The precision test
.\tests\out\release\precision.exe
```

`precision` draws gradients and stacked layers whose exact colours are known,
and fails if any render mode loses 10-bit precision. Run it after every merge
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
files need code that only Rive has.
