# VANTA Public Core: 0.1.0 source candidate

[English](README.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md) · [Français](README.fr.md)

### English overview

VANTA Public Core is the public source foundation and standalone SDK for VANTA. It includes base libraries and a native plugin interface. It is a development candidate, separate from the VANTA desktop alpha.

### 简体中文

VANTA Public Core 是 VANTA 的公开源码基础与独立 SDK，包含基础库和原生插件接口。这是一个开发候选版本，与 VANTA 桌面 Alpha 版分别发布。

### 日本語

VANTA Public Core は、VANTA の公開ソース基盤と独立した SDK です。基盤ライブラリとネイティブプラグイン用インターフェースを含む開発候補版で、VANTA デスクトップのアルファ版とは別です。

### Français

VANTA Public Core est le socle de code public et le SDK autonome de VANTA. Il comprend des bibliothèques de base et une interface pour les extensions natives. Cette version de développement est distincte de l’alpha de bureau VANTA.

This is a source development candidate, not a complete production release.
Its included public source and documentation are licensed under
Apache-2.0; see LICENSE. The existing Open Canopy boundary contract is included
as project commitments, not additional restrictions on Apache rights.
The goal is a small, inspectable, usable
baseline that people can extend. The requested 7.5-10% scope is a size guideline,
not a disclosure guarantee or a measured claim. Source is not padded to reach a
line target; the manifest records the actual counts and their definitions.

## VANTA Alpha v0.1 and Public Core

The VANTA desktop Alpha v0.1 is targeted for December 11, 2026. It is a
separate distribution from this Apache-2.0 source candidate. The Public Core
and its standalone SDK remain available for independent use and extension.
The initial desktop alpha is planned as an ordinary local runtime: optional
separately licensed runtime providers are not part of its default package.
Additional provider builds may be offered separately over time when ready.
The public SDK is not a promise of ABI compatibility with the internal engine,
and does not require or expose the internal implementation. The desktop alpha
and Public Core have separate acceptance and publication status.

## Included packages

- Foundation: byte codecs, basic math, typed handles, SHA-256, status values,
  clocks, dynamic-library/process wrappers and Windows window/input/gamepad support.
- SDK: separately named public callback ABI, caller-owned buffers, local service
  registries and Rust/.NET/Python wrappers. Generic native plugin lifecycle remains.
  This is an intentional source/API break from the previous private-compatible
  SDK. There is no private catalog, transport, World proxy, proposal codec,
  automatic engine connection or runtime scene-service bridge.
- Utilities: input mapping, memory/UDP packets and bounded wire formats; JSON,
  asset references, import metadata, file polling and text/file-browser models;
  rational time/timecode, audio automation/mix/time metadata, MIDI data and standard
  MIDI file parsing; entity/component storage; MP4 metadata/sample tables; ordinary
  file I/O, digest-named blob storage and chunk transfers; plain values/buffers;
  bounded throughput counters and lexical relative-path normalization.
- CPU UI models: layout, draw-command geometry, focus/pointer/text-input state,
  accessibility snapshots, theme interpolation, docking, text-shaping adapters,
  generic frame/DPI transforms and caller-controlled styling. No GPU renderer.
  Product appearance presets, captions and persistence are omitted.
- Windows support: optional DPI/GDI/menu/DWM wrappers for caller-owned handles
  and two small build helpers. No application host, registry settings or assets.

- Formats: USDA text layers, glTF/GLB containers, photo/font metadata, print-page
  geometry, Broadcast Wave metadata, stored ZIP, structural XML, Wavefront
  records, caption text and PDF syntax subsets, with no asset decoding pipeline.
  See formats/README.md for the exact supported subsets and limits.
- Public runtime: bounded scene hierarchy, transactional commands, snapshots,
  input mapping and caller-defined fixed-step update systems. This is a new
  ordinary implementation, not the private World or service host.
- Public renderer: replaceable interface plus a bounded CPU triangle rasterizer,
  ordinary diffuse lighting, textures, depth, alpha and UI overlay. Completed
  images use real linear RGBA binary16 storage. Computation uses float/double on
  the CPU; no GPU performance or native FP16 arithmetic is claimed.
- Public audio: bounded PCM16/float32 WAV import, owned PCM clips, stereo mixing,
  tick-committed sound requests and a replaceable output interface. Windows
  waveOut is available explicitly; tests never open a physical device.
- Audio/render coordinator: independently installable header-only Loop and
  OutputPump in examples/audio-renderer. Loop has one owner of runtime ticks
  and renders the committed scene; OutputPump separately submits bounded PCM
  without replaying an ambiguous output failure. Neither owns a host clock.

The examples/runtime-renderer program connects input through the actual runtime,
scene commands and hierarchy to rendered pixels. It checks visual movement,
release/pause/single-step, snapshot restoration, HDR storage and resource failure.
It runs headlessly with synthetic input. On Windows, an optional developer-only native preview target in the same example presents a synthetic scene through the public Win32 presenter; see its README. The separate examples/audio-renderer
coordinator connects mapped input, committed scene pixels and PCM output using
an in-memory WAV fixture, caller-authored triangle and memory output backend.
It does not open a native window or play through a physical audio device.

Applications still provide a window/message loop, presentation, clocks, asset
resolution and specialized systems or renderer backends. Format records do
not yet form a general mesh/scene import bridge. Runtime snapshots are
in-memory state, not a general scene-file persistence format.

## Build and verify

These are reproduction commands, not a claim that the current aggregate
build has passed. Use CMake 3.25+, a C compiler and a C++20 compiler for the complete project.
Foundation,
Utilities, Formats, UI, Public Runtime and Public Renderer independently require C++20. On Windows use an x64
MSVC developer terminal. The project does not fetch dependencies, require
credentials or contact services. Keep build/install directories outside this folder:

    cmake -S . -B ../vanta-public-build -DCMAKE_BUILD_TYPE=Release
    cmake --build ../vanta-public-build --config Release --parallel 1
    ctest --test-dir ../vanta-public-build -C Release --output-on-failure -j 1
    cmake --install ../vanta-public-build --config Release --prefix ../vanta-public-install
    python -B tools/verify_manifest.py
    python -B tools/test_verify_manifest.py
    python -B tools/verify_licenses.py
    python -B tools/test_license_packaging.py

For the connected baseline, installed consumers use find_package(VantaPublicCore
CONFIG REQUIRED) and link VantaPublicCore::Core. That target combines the public
runtime and reference renderer, including their Foundation/Utilities/UI dependencies.
Formats and the separate SDK contracts remain optional packages; this umbrella
does not activate private SDK-host services.

Audio and examples/audio-renderer are NOT registered in this root build or
the Core umbrella target. Build/install Foundation, Utilities, UI, Runtime,
Renderer, Audio and examples/audio-renderer independently in that order,
using one install prefix through CMAKE_PREFIX_PATH. See VERIFICATION.md for
the tested standalone route and its platform limits. Consumers of that route
can link VantaPublicAudio::Audio or VantaPublicAudioRender::Loop; the latter
brings the audio/renderer dependencies through its exported package.

Individual consumers can use VantaFoundation::Foundation, VantaUtilities::Utilities,
VantaUiModels::Models, VantaFormats::Formats, optional VantaWindowsUiSupport::Support,
VantaPublicRuntime::Runtime, VantaPublicRenderer::Renderer, and the SDK targets
Vanta::Contracts, Vanta::Support and Vanta::Game. The examples find their installed
packages through CMAKE_PREFIX_PATH. The end-to-end example is also installed at
share/vanta-public-core/examples/runtime-renderer and builds independently there.
Optional wrapper packaging uses public language toolchains; see sdk/BINDINGS.md.

## Boundary and licensing

No private compute kernels, production renderer, full World runtime, internal
provenance map, private service host, specialized simulation, synthesizer,
private DSP/codec pipeline, font rasterizer, private wire formats,
authority/evidence systems or history are included. The ordinary public PCM
WAV decoder, mixer, small runtime hierarchy and CPU rasterizer are included;
their presence does not imply those private implementations are present.
Broader engine modules remain outside this candidate. Dependency closure
and a clean marker scan do not establish ownership or permission to distribute.

Apache-2.0 applies to the included public source and documentation. Existing
attributions are preserved; ATTRIBUTION.md records source relationships and the
limits of the provenance review without inventing ownership or third-party
notices. No unrelated project NOTICE is copied. The Open Canopy contract does
not require disclosure of separately held private material. Official publication
and engineering acceptance remain separate from licensed redistribution rights.
The SDK runtime checklist does not require
shipping private engine implementations with this public reference core.

REVIEW-MANIFEST.json records physical lines, including blank lines, comments,
tests, build files and package docs. It also reports code/test-file lines separately.
The accounting includes Audio and the independently installable Loop package
at examples/audio-renderer. Replicated LICENSE, OPEN_CANOPY_CONTRACT.md and
ATTRIBUTION.md files, generated package manifests, root review
tooling/docs and other examples are excluded from package totals. All files,
including those excluded from package totals, are integrity-hashed except
REVIEW-MANIFEST.json itself. The historical gap-to-40,000 field is arithmetic,
not a completion requirement or permission to add private source.
Code-file counts include physical lines in source/test files, not only
executable statements. Identical headers in independently installable packages remain in both
package counts. These are not executable-code counts or a full-engine release.

Read VERIFICATION.md and individual package notes for limitations.

## License delivery

Each native package installs LICENSE, OPEN_CANOPY_CONTRACT.md and ATTRIBUTION.md
under its share/<package>/legal directory. The same bytes accompany independently
copied source examples and Python/Rust/.NET packages. Legal documents are excluded
from source-line targets, but remain integrity-hashed. License tests exercise the
isolated native legal-install rules without building the engine; they do not
establish native compilation or complete binary redistributable contents.

The snapshot verifier ignores only root .git administrative metadata in ordinary
clones/worktrees, without reading it or following a worktree target. Source
symlinks/junctions and unexpected files are rejected; nested .git directories
are not exempt. The manifest describes delivered source, not repository history.
Publication of source does not imply production or platform acceptance.
