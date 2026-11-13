# Public reference renderer

This is a small independent CPU implementation over the public runtime's copied
FrameView and the public UiDrawList. It is an inspectable starting point and a
replaceable Renderer interface, not the private engine renderer. It has no
private World, reconstruction, proprietary scheduling or shader dependencies.

VantaPublicRenderer::Renderer provides caller-owned mesh and texture resources,
triangle rasterization, six-plane homogeneous clipping, perspective-correct
attributes, FP32 depth, ordinary vertex diffuse lighting, nearest/clamp texture
sampling, alpha blending and optional UI overlay. UI texture handles share the
uploaded texture ID namespace; zero selects white. UI batches are stably ordered
by z_order and honor per-batch pixel-space clipping.

## Precision and display

Each completed framebuffer pixel is eight bytes: four actual IEEE binary16
channels in linear, straight-alpha RGBA. float_to_binary16 implements round to
nearest, ties to even; binary16_to_float decodes every binary16 bit pattern.
Renderer computations use ordinary float/double arithmetic on the CPU. There
is no native FP16 arithmetic claim, GPU backend or performance claim.

Scene transforms remain FP32. Double intermediates make clipping and normal
transforms less vulnerable to finite-input overflow. Depth storage is FP32.
Depth comparison and storage both use the same quantized FP32 value; equal-depth
fragments fail the strict less-than test. The framebuffer saturates finite RGB
to [0,65504] and alpha to [0,1]. It preserves
HDR values above one. Each blend is rounded back to binary16; it is not a hidden
FP32 color framebuffer. copy_rgba8 explicitly applies optional linear exposure,
Reinhard tone mapping and sRGB encoding, then quantizes for display. Native
binary16 words are an in-memory contract, not an endian-independent file format.

copy_display8 connects completed images to caller-owned display buffers. It
supports RGBA8 or BGRA8 byte order, padded row stride and top-down or bottom-up
rows. A zero stride means tightly packed. The destination may omit padding after
the final pixel row; all padding and extra destination bytes stay unchanged.
Alpha remains straight and linear, never premultiplied. Source/destination
overlap, invalid formats, short buffers, overflowing strides, invalid exposure
and nonfinite source pixels reject before any destination write. Successful
conversion does not allocate. copy_rgba8 is the strict, exact-size RGBA wrapper.
These are memory adapters, not a window presenter, swapchain or GPU upload.

## Runtime-to-display frame runner

Include vanta/public_renderer/frame_runner.hpp to use FrameRunner with a
caller-owned Runtime, any Renderer implementation and a display buffer. advance
runs fixed ticks, extracts the current scene, renders it and copies its pixels
through copy_display8. step follows the same path for a paused single tick.
render_current skips simulation, including while the runtime is stopped, so
applications can display editor changes or retry a repaired renderer resource.
The runtime's input, pause, timestamp and scheduling contracts remain in force.

FrameRunResult records the failed/completed stage, attempted stage results,
current tick and scene revision. The stages are not one transaction. A rejected
update skips rendering even if earlier ticks in that advance succeeded. A
render failure keeps committed simulation changes; a display failure leaves its
target unchanged but can follow a successful new renderer image. Use
render_current after repairing a render/display error to avoid a second update.
A successful result means pixel copying completed, not that a native display
presented them. The runner does not create a window, input pump, clock or thread.

Dependencies and the caller's destination must remain live through each call.
Destination storage must be independent of memory the runtime, renderer or
callbacks can invalidate. Calls require external serialization. Reentry through
the same runner is rejected. Allocation/backend exceptions can propagate and
reset its guard, but do not undo completed ticks or backend work. The package's
public_frame_runner test exercises real scene movement into pixels, zero-step
and paused frames, single stepping, partial tick failures, render/display errors,
render-only retries, reentry and exception recovery.

## Caller-owned Windows presentation

On Windows, present_bgra8_win32 from present_win32.hpp copies completed display
bytes to a caller-owned ordinary or memory GDI device context. Use FrameRunner
with DisplayFormat::bgra8, top-down rows and zero/tight stride, then pass that
buffer and its dimensions to the presenter. The byte count must be exact and
all alpha bytes must be 255. GDI SRCCOPY does not composite alpha; render onto
an opaque clear color or compose transparency before presentation.

The caller supplies the DC and destination rectangle in its logical units and
owns window creation, paint/DC lifetime, input, message pumping, DPI policy and
threading. Existing mapping, clipping and stretching modes are respected and
not changed. No staging allocation is performed. The source buffer must stay
live and separate from the destination bitmap. Source and destination are each
limited to 8192 per dimension and 16 million pixels. Fully clipped operations
succeed without drawing. The result reports native scanline count and an error
code when available, not a hardware scanout or refresh guarantee.

Validation failures draw nothing. A native GDI failure can have partially
changed destination pixels and is not transactional. The public_present_win32
test uses only newly created offscreen memory DCs and DIB sections. It checks
channel/row order, clipping, scaling, validation, unchanged DC state and actual
Runtime scene pixels through FrameRunner into GDI. It creates no window and
never acquires or touches an existing user window or desktop DC.

## Ownership, bounds and behavior

Resource uploads make owned copies. Nonzero resource IDs are caller assigned;
put_mesh/put_texture replace an existing ID transactionally. Erasing a texture
does not silently repair referring meshes: rendering reports a missing resource.
Borrowed image() remains valid until the next successful render or destruction.
Calls require external serialization. Allocation exceptions can propagate.

Limits cap aggregate resource vertices, indices, texture bytes and counts,
frame dimensions/pixels, instances, triangles, and candidate pixel tests including
overdraw. Default candidate work is capped at 32 million tests. Invalid limits
throw invalid_argument at construction. A frame renders to temporary storage;
invalid inputs, missing resources and exhausted work budgets preserve the last
completed framebuffer. Temporary and previous frame storage can coexist.

Matrices are row-major and multiply column vectors. Object matrices must be
finite, nonsingular and affine. Camera clipping uses -w<=x,y<=w and 0<=z<=w.
look_at is right-handed and perspective looks down negative Z. No camera matrix
is inferred from scene content. Geometry accepts either winding. Samples use
pixel centers and a top-left edge rule, without MSAA or antialiasing.

Opaque fragments write depth. Translucent fragments blend without depth writes;
submit opaque objects first, then translucent geometry back to front. There is
no transparency sorting, shadowing, PBR material graph, animation, asset decoder,
texture filtering beyond nearest/clamp, font rasterizer or automatic LOD.
Diffuse lighting is per vertex (Gouraud). Material color is supplied by the
public scene, textures by the renderer, and all alpha values are straight alpha.

The package builds with C++20, the public runtime and UI Models packages. Its
tests cover all binary16 patterns, midpoint rounding, HDR retention, clipping,
textures, depth, shared edges/alpha, UI, admission limits and transactional errors.
Build and install this package independently against an installed public prefix,
or add it after runtime and ui in the root project. It fetches no dependencies.
The installed share/vanta-public-renderer/examples project is a standalone
consumer. Its frame runner advances a real public Runtime scene, renders the
moving triangle and UI overlay, verifies HDR retention, and writes padded
bottom-up BGRA display bytes entirely in memory. It opens no window and writes
no image file. A display host supplies native presentation separately.

This local source candidate is licensed under Apache-2.0; see LICENSE.
It has not been accepted as a complete production release.
