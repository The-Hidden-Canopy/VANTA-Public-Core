# Public runtime

A small, conventional C++20 scene and application loop, written for this public
candidate. It does not initialize or depend on the private VANTA engine. It uses
only the public Foundation and Utilities packages. This addition does not change
the root candidate's pending licensing or publication status.

## What it connects

`platform events -> input::Mapper -> fixed-step systems -> scene commands -> FrameView`

- Scene owns generational entity identity, names, local TRS, parent links and
  renderer-owned mesh identifiers with linear RGBA color.
- Parent transforms compose as full matrices, preserving nonuniform-scale
  composition. Matrices are row-major and multiply column vectors.
- Systems run synchronously in registration order. They read the same pre-tick
  scene and queue commands. The combined batch validates and commits once.
- `FrameView` is a copied, immutable-by-convention render input. It contains only
  mesh-bearing nodes and their composed matrices, independent of runtime lifetime.
- `SceneSnapshot` is an ordinary value representation, including dead identity
  slots. Restore validates a candidate before replacing the live scene.
- Runtime supports start/stop, pause, single-step, bounded catch-up, and editing
  or restoring while stopped or paused.

The public renderer resolves mesh IDs. This package does not decode assets,
render pixels, open windows, run physics, provide network authority or claim
private engine ABI compatibility. A caller owns event pumping and presentation.

## Using the interface

Include `vanta/public_runtime/runtime.hpp` and link `VantaPublicRuntime::Runtime`.
A separately installed consumer uses `find_package(VantaPublicRuntime CONFIG REQUIRED)`.

1. Create a Runtime with suitable limits.
2. Create a CommandBuffer, enqueue nodes, then pass it to `Runtime::edit`.
   Successful results return newly created entity IDs in order.
3. Register input contexts and named C++ update callbacks before starting.
4. Feed native events with `ingest_input`, or synthetic events with `queue_input`.
5. Call `advance(elapsed_seconds, monotonic_nanoseconds)` each display frame.
6. Render `frame_view()`. Use `set_paused(true)` and `step(timestamp)` to inspect
   one update at a time. Save `scene().snapshot()` through a chosen public codec.

Existing-entity references in a command batch must exist at batch entry. Newly
created IDs are available in its result for later batches. Destroying a parent
requires reparenting or destroying its children in the same batch. Destroy erases
its node/component data; stale handles cannot address a replacement entity.

## Explicit behavior and limits

- Default maximums: 4096 lifetime entity slots, 64 hierarchy levels, 128 bytes per
  name, 1024 commands per tick, 32 systems and 8 catch-up steps per display frame.
  Identity slots are not recycled. A scene restore starts an explicit new identity
  domain; handles from an older scene must not be reused by the application.
- Positions are limited to +/-1e6; positive scales to [1e-6, 1e4]. Rotations must
  be finite and nondegenerate. Composed matrix elements are bounded to +/-1e30. Float composition must also
  retain a nonzero 3x3 determinant, matching the renderer; underflow or rank loss
  rejects the entire edit or restore before it can affect a rendered frame.
  This is intentionally not a large-world or precision-management subsystem.
- Invalid commands, hierarchy cycles, stale/dead IDs, oversized snapshots and
  malformed values reject the whole batch. Queue overflow poisons that buffer,
  even if a callback ignores the individual failed enqueue result.
- Systems are trusted caller code, not isolated plugins. No concurrency is
  supported. Do not retain TickContext references. Reentrant scene/runtime/input
  mutations are rejected. Callback external effects cannot be rolled back.
- A rejected or throwing system stops scheduling. Its scene commands do not
  commit. Earlier successful ticks in the same display frame remain committed.
  Input consumed by a failed tick is not replayed automatically.
- Input is evaluated when a tick runs, so zero-step frames preserve edges and
  multiple catch-up steps do not repeat them. Paused display frames consume input
  without executing systems. Stop only stops scheduling; applications still own
  input focus and must forward window-blur/capture-loss events when appropriate.
- Pause/resume transitions clear accumulated time. Reapplying the current pause
  state is a no-op, so callers may synchronize UI pause state each display frame
  without losing fractional fixed-step progress. Stopped/reentrant calls still fail.
- Frame elapsed time is clamped to max_frame_seconds. Excess catch-up whole ticks
  are dropped and reported as dropped_seconds; the fractional remainder is kept.
  Timestamps must be monotonic. Determinism means the same callback/input/tick
  sequence, not bit-identical floating-point behavior across every machine.
- Revisions and snapshots are inspectable data, not signatures, permissions,
  provenance records or private engine journals. User callbacks can throw or
  allocate; ordinary resource-allocation failures are not a durability guarantee.

## Focused tests

The package adds `public_scene` and `public_runtime` CTests plus independent
header compilation. Tests cover hierarchy composition, cycle/depth/slot bounds,
atomic rejection, stale identities, snapshot restoration, input edges across
zero/multiple steps, pause/step, time bounds, callback failure and reentrancy.
They do not prove interactive presentation, private engine behavior or sandboxing.

