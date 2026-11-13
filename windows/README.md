# Windows UI Support: local source-review candidate

Windows-only support code licensed under Apache-2.0. See LICENSE and
ATTRIBUTION.md for source relationships and provenance limits. The native adapters accept caller-provided style and contain no
application registry preferences, branded assets, file-picker application,
GPU renderer, shaders, private file-publication protocol or engine host.

## Included

- DPI queries, native non-client metrics, GDI mapping and logical control bounds.
- Styling adapters for caller-owned native menu bars and popup menu handles.
- DWM caption-color preferences for caller-owned windows, retaining native controls.
- Standalone target-architecture selection and non-empty binary-to-C++ embedding.

The UI headers depend on standard C++, Win32 user32/gdi32/dwmapi, and the
installed CPU UI color model. They do not read or write application settings.
The caller owns windows, menus, their lifetime and message forwarding. Keep the
attached root menu structure stable until detach; this is not an application shell.

## Caller-controlled native appearance

NativeMenuBar and NativePopupMenus take NativeMenuStyle. An omitted color palette
uses system menu colors. An explicit UiMenuColors palette supplies every color;
there are no built-in accent presets or tint formulas. High-contrast mode always
uses system colors. Hosts must refresh styles when system appearance changes.
Logical padding and minimum dimensions come from the caller, while native menu
font, minimum height and indicator dimensions come from Windows. Check/radio/arrow
indicators use DrawFrameControl, so native glyph colors may differ from custom text.
Owner-draw support is intentionally simple and does not replace native menus.

NativeCaptionStyle has optional foreground/background/border and dark-controls
fields. apply_caption_style changes only supplied fields; an empty style is a no-op.
It does not force rounded corners, change window styles, create caption buttons,
save preferences or run an application message loop. High contrast refuses custom
overrides. The caller owns restoration of any requested DWM changes, and must handle
partial failure and reapply or reset attributes on system-appearance changes.

Call these adapters on the owning window thread, forward the relevant menu draw,
measure and mnemonic messages, and detach before destroying or replacing native
handles. Colors must be finite, normalized and opaque; alpha blending is unsupported.

## Build and test

Use installed VantaUiModels, VantaUtilities and VantaFoundation review packages.

    cmake -S . -B ../windows-ui-build -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release -DCMAKE_PREFIX_PATH=<public-install>
    cmake --build ../windows-ui-build --parallel 2
    ctest --test-dir ../windows-ui-build --output-on-failure

Tests create an asserted-invisible synthetic window and use an offscreen GDI DC.
They never show a window, display a popup menu, open a dialog, modify application
preferences, or operate on existing user windows. Header compilation, menu-state
restoration, mnemonics, DPI mapping and build helper output are covered.

Interactive acceptance is untested: visual quality, keyboard traversal, screen
reader behavior, real monitor transitions, high-contrast UI and older Windows
DWM behavior require separate acceptance. Allocation/failure rollback is not
exhaustively tested; partial styling changes may persist until detach after failure.

The binary helper requires non-empty input and a valid C++ identifier for ARRAY_NAME.
Its generated namespace remains vanta::web, and the output requires C++17 or later.
The public helper rejects empty inputs and malformed identifiers before generating
a header. The architecture helper selects SDK architecture strings
only; it neither installs nor distributes a WebView2 SDK.
