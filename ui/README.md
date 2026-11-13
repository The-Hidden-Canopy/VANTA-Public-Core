# CPU UI Models: local source-review candidate

This is a source candidate licensed under Apache-2.0. Source
relationships and provenance limits are described in ATTRIBUTION.md.
No Git history is included.

## Scope

- CPU UI rectangles, colors, affine transforms and row/column/grid/anchor layout.
- In-memory draw-list construction from quads and simple polygon fans. These
  are ordinary presentation geometry commands, not rasterization or GPU work.
- Retained control state, focus, pointer-capture and IME routing models.
- Localized string lookup and interpolation with caller-supplied plural category.
- Semantic accessibility snapshots, typed activation callbacks and theme state.
- Docking trees, two-axis frame translation, DPI geometry and caller-supplied menu colors.
- An optional abstract text-shaping service adapter. It implements no shaping,
  font parsing, font rasterization, bidi algorithm or glyph coverage lookup.

The CPU boundary is `vanta/ui/primitives.hpp`. It does not expose a GPU renderer,
RHI, frame graph, shader, GPU cache or native application host. The text-shaping
adapter is not needed by layout, retained state, accessibility or themes.

## Generic presentation contract

Applications supply their own labels, commands, themes, colors, content and rendering.
The default UiTheme has no rules, transparent fill, black foreground and no animation.
Its duration and all style fields are configurable. UiMenuColors is a validated,
opaque RGB palette with neutral defaults, not an application theme or accent preset.
No appearance persistence format, preference storage, fixed caption-button layout,
product font, product asset, application command IDs or built-in application shell
is included. Package names and the vanta::ui namespace identify the library only.
Dock split ratios are caller-selected within (0, 1), without a hidden application
minimum. Accessibility preferences cover UI presentation and input only; camera,
audio-channel and media-caption preferences belong to an application, not this model.

UiActionId, UiActionBinding, UiActivation, UiActionSink and UiActionBindings describe
local caller callbacks. They do not implement an engine command bus or a wire protocol.
The accessibility bridge validates semantic generations; a host must still decide
which requested actions to perform. Native accessibility and text-shaping services
are supplied and owned by the caller, including their lifetime and thread affinity.
The shaping binding is non-owning and implements no font or rendering backend.

## Build

Requires C++20, CMake 3.25+ and installed VantaUtilities/VantaFoundation review
packages. Utilities supplies the existing TextBuffer implementation, so this
package does not copy or duplicate text.cpp or file_browser.cpp.

    cmake -S . -B ../ui-models-build -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release -DCMAKE_PREFIX_PATH=<public-install>
    cmake --build ../ui-models-build --parallel 2
    ctest --test-dir ../ui-models-build --output-on-failure

The CMake project does not fetch dependencies or contact external services.

## Limits

This is conventional UI support, not a full GUI toolkit or a certified accessibility
implementation. There is no native screen-reader adapter, font service, renderer,
locale plural-rule resolver or full Unicode segmentation engine included here.

Several original APIs are noexcept despite allocating/copying containers. Allocation
failure can terminate the process in those UI APIs. TextBuffer undo/redo instead
return false on allocation failure without changing state; active IME preedit is
limited by max_codepoints and selection capacity before it is retained. Rejected
staging/commit preserves prior text and preedit; explicit cancellation clears it.
Draw-list construction is validated after construction; it is not a realtime-safe
or adversarial-memory-safe producer. This extraction does not claim those properties.

Local unit tests do not establish cross-platform GUI acceptance, complete security
or ownership clearance, or a full-engine test pass.

The private string-table wire format is deliberately omitted. Installed consumers
link VantaUiModels::Models. Apache-2.0 applies; production acceptance remains separate.
