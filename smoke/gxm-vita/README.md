# Vita GXM probe

`make test-gxm-native` builds and runs the direct SceGxm probe (title ID
`TRRA00004`). It tests indexed sprite batches, alpha blending, a render target,
switching between the clear and sprite shader pairs, changing the viewport
between passes, and display swaps. It also covers viewport, scissor and
depth-stencil state, depth renderbuffers and backbuffer info queries through
the FNA3D entry points. The test checks twelve
pixels in a Vita3K screenshot as well as the guest log after eight frames.
The guest links neither SDL3 nor vitaGL. The build extracts two compiled
shader pairs from the SDK's SDL3 archive and includes their license notice.

`make smoke-gxm-native` builds just the VPK. `make test-gxm-native` starts its
own virtual display and uses a temporary Vita3K profile and cache. The build
and test scripts remove intermediates on exit and keep only the latest VPK
and verified capture under `work/gxm-native`. Use `make clean-gxm` to remove
those outputs and the original SDL probe build after testing.

The native device lives in `launcher/gxm/`. The pipeline code registers pairs
of native GXP programs, binds vertex attributes by name, and uploads constants
to the vertex and fragment stages. The probe exercises vertex transform and
fragment clear-color constants. The native probe also exercises the FNA3D
entry points for device creation, 2D texture upload, render target binding,
clear and swap. Its original sprite fixture still uses a native helper to
cover render targets and alpha blending independently of the managed draw path.

`make test-gxm-managed` uses the same isolated display and launches the Mono
probe. It resolves `FNA3D` through the runtime's native library table, verifies
eight frames with indexed draws and checks the host capture. It uses packed
`VertexPositionColorTexture` vertices and 16-bit indices. A frame draws with a
buffer and updates it twice: first an overlapping update must preserve the
submitted draw, then a disjoint write can reuse the current storage. The last
frame also disposes both buffers before presenting their queued draws. The probe
also exercises non-indexed draws, viewport, scissor, depth-stencil and sampler
states (point versus linear filtering) and backbuffer queries; sixteen pixels
are checked. Arbitrary vertex declarations are still pending; sampler states
are covered for the single fragment slot the device exposes.
The GXM Mono build forces the probe entry point. A successful probe does not
launch the game or require the PC game's assets. It keeps `vita3k-mono.png`
and cleans the temporary runtime and assemblies.

The device currently supports RGBA8
textures, one offscreen color target per scene, and opaque, straight-alpha or premultiplied-alpha
sprite batches. It synchronizes the GPU before reusing its bounded vertex
arena, so the probe is not a performance benchmark. The game runtime still
uses its existing FNA3D backend. Full integration requires the FNA3D device
interface, resource and graphics states, and XNA effect handling for native
GXP programs. The sprite shader pair only covers the workload in this probe.

## SDL3 reference probe

`make smoke-gxm` builds `smoke/gxm-vita/build/gxm-probe.vpk` (title ID
`TRRA00003`) with the project VitaSDK and its SDL3 package. The build checks
that the executable imports `sceGxmDraw` and has no OpenGL implementation
symbols. The program requests SDL3's `VITA gxm` renderer explicitly.

Install the VPK on a Vita or run it on the private Vita3K display:

```sh
VITA3K_RENDERER=Vulkan bash tools/vita3k-virtual.sh run --frontend sdl \
  "$PWD/smoke/gxm-vita/build/gxm-probe.vpk"
```

The screen should show four blocks: blue-green and red above blue and yellow.
The app uploads one small texture, composites it over blue with alpha blending
into a render target and then draws that target to the screen. Check the image
itself for correct rendering. `ux0:data/gxm-probe.log` reports whether the app
submitted the frame. Press Start to exit.

The probe exercises the SDK's native graphics path independently of FNA3D.
It has no gameplay workload or performance comparison.
