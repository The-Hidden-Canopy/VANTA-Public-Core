# Runtime-to-renderer headless example

This is an actual public-runtime consumer. It creates parent/child scene nodes,
uploads a triangle and checker texture, maps platform-shaped key events into a
named action, and updates the parent through fixed-step command callbacks.
FrameView extracts the child's composed transform and the CPU reference renderer
produces binary16 RGBA pixels and an explicit RGBA8 display conversion.

Checks require real pixel movement, HDR values above one, one pressed edge across
multiple ticks, no movement after release, pause/single-step behavior, identical
pixels after snapshot restore, and transactional rejection of a missing texture.
The example prints centroids and display checksums. Checksums are diagnostics,
not cross-platform golden values or authenticity evidence.

The root build creates vanta_public_core_demo and CTest public_core_end_to_end.
After installing the packages, this directory is also a standalone consumer:

    cmake -S . -B ../public-core-example-build -DCMAKE_PREFIX_PATH=/your/public/install
    cmake --build ../public-core-example-build --config Release --parallel 1
    ctest --test-dir ../public-core-example-build -C Release --output-on-failure -j 1

The installed location is share/vanta-public-core/examples/runtime-renderer.
Its CMake project finds VantaPublicCore and links VantaPublicCore::Core; the
exported target resolves the public runtime, renderer and their dependencies.
Input is synthetic and deterministic, not captured from a physical keyboard.
There is no visible window, file output, networking, GPU or native-half arithmetic.
Applications supply their own event pump, display host and optional renderer
implementation. This example does not activate private SDK-host services.
