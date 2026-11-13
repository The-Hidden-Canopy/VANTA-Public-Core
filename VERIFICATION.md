# Verification status on 2026-11-13

## Current standalone package validation

The implementation snapshot of Foundation, Utilities, UI, Runtime, Renderer, Audio and
examples/audio-renderer sources were validated as separately built and installed
packages in isolated Linux Debug builds with GCC 14.2 and CMake 4.4.4. Package
registries were disabled. The source snapshot was matched to
the local candidate by file hashes; the final Foundation lifetime fix and
Utilities portability fix were applied with pre/post hash checks. Documentation
and review-manifest changes do not represent an additional compiler run. Later
legal-install rules and SDK replacement checks are reported separately below;
they are not a fresh aggregate or seven-package implementation run.

- All seven selected packages built and installed. Across package, installed
  example and downstream-consumer checks, 55 CTest executions passed with no
  failures or skips. This is not a root aggregate or all-platform test count.
  Breakdown: Foundation 6, Utilities 23, UI 5, Runtime 2, Renderer 3, Audio 2,
  source audio-renderer 6, relocated installed audio-renderer 6, external
  exported-package consumers 2. Repeated installed checks are executions, not
  55 distinct source tests.
- The original POSIX nested-timeout cleanup failure is fixed. The hardened
  Foundation checks passed 6/6 under ASan/UBSan and 6/6 with descriptor fallback
  forced, including an open FD 4096 above a lowered hard limit of 256. Eight
  repeated process runs and a strict warnings-as-errors build also passed.
  Leak detection was disabled; these results do not validate memory leaks.
- Process regressions cover nested and concurrent invocations, normal return,
  timeout/cancellation/callback failure, stopped or HUP-ignoring descendants,
  signal-mask preservation, automatic-reap rejection and executable exit status.
  This is cooperative child ownership, not hostile-process isolation.
- Utilities' integer-array portability correction passed all 23 Utilities tests.
  Foundation's complete version check matched all 18 expected metadata files
  in the actual local tree at release version 0.1.0.
- The connected memory-output example exercises Loop, committed runtime/scene
  state, FrameRunner, Mixer and OutputPump without a second simulation tick or
  implicit PCM replay. Output errors remain distinct from scene rollback.

The documented standalone route installs these source directories in dependency
order: foundation, utilities, ui, runtime, renderer, audio,
examples/audio-renderer. For each, use a separate build directory and the same
absolute installation prefix, keeping both outside this source tree:

    cmake -S <package> -B <build-for-package> -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF -DCMAKE_PREFIX_PATH=<install-prefix>
    cmake --build <build-for-package> --parallel 1
    ctest --test-dir <build-for-package> --output-on-failure -j 1
    cmake --install <build-for-package> --prefix <install-prefix>

An installed consumer uses find_package(VantaPublicAudioRender 0.1.0 EXACT
CONFIG REQUIRED) and links VantaPublicAudioRender::Loop. Its exported dependencies
resolve Audio, Renderer, Runtime, UI, Utilities and Foundation. The installed
prefix was relocated with its original prefix unavailable; both external
consumers used only the exported Loop target. The final consumer confirmed
version 0.1.0, one committed tick, changed pixels and 960 stereo PCM frames.
Installed example sources are at share/vanta-public-core/examples/audio-renderer.

The separate Foundation sanitizer build used
CMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie"
and CMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined -no-pie". Its tests used
ASAN_OPTIONS="detect_leaks=0:halt_on_error=1" and
UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1". A separate fallback build used
CMAKE_CXX_FLAGS="-DVANTA_PROCESS_FORCE_DESCRIPTOR_FALLBACK=1". Both ran all six
Foundation tests. The process repetitions used ctest -R "^platform_process$"
--repeat until-fail:8. Changed process source/tests also passed a C++20 syntax
check with -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror.

## Acceptance work still open

- Root CMake and VantaPublicCore::Core still omit Audio and the Loop package.
  The current aggregate root build has not been accepted. The standalone route
  above does not silently repair or validate that integration.
- No fresh native Windows build accepts the latest POSIX/audio/coordinator
  expansion. Linux results do not exercise Windows-only presentation or fake
  waveOut lifecycle tests, let alone physical device playback. Other POSIX
  platforms require independent validation of process lifetime ownership.
- The audio-only example has explicit --play and --wave options. The integrated
  audio/render coordinator remains headless and uses memory output; it is not a
  live native window/input/audio host.
- No general format-to-runtime/renderer mesh/scene import bridge is implemented.
  Parsed Wavefront records, GLB payloads and USDA text are not a complete asset
  pipeline. Runtime snapshots are in-memory, not general scene persistence.
- Formats and Windows package checks below are earlier snapshot evidence,
  not part of the current seven-package run. The replaced SDK is documented
  separately below; previous private-compatible SDK checks do not accept it. No full fuzzing, security audit,
  cross-machine acceptance or private-engine equivalence is claimed.
- Apache-2.0 is applied to this included public source, with the existing Open
  Canopy boundary contract. ATTRIBUTION.md records evidence and unresolved
  historical attribution, not a complete ownership audit. Source publication is separate;
  official release status is separate from downstream Apache rights.

## Source integrity and accounting

Run python -B tools/verify_manifest.py and python -B tools/test_verify_manifest.py.
The manifest hashes every current file except itself and checks physical-line,
code/test-file and per-package totals. Audio and the reusable package at
examples/audio-renderer are counted; other root examples, review documents/tools
the generated SDK manifest and replicated legal documents do not inflate those
package totals. These checks
establish consistency of this snapshot, not authenticity, ownership, legal
clearance, compiler acceptance or publication permission.

## License packaging verification

The selected Apache-2.0 license and existing Open Canopy public/private boundary
contract are applied locally. Existing source attribution is retained. No new
copyright owner/year, unrelated upstream NOTICE or private-engine grant is
invented. ATTRIBUTION.md identifies the recorded origins, narrow font comparison
and limits of the historical provenance review. These checks do not constitute production acceptance.

Fresh legal-packaging checks passed on the local Windows environment:

- All 28 source/package/example legal-document scopes have byte-identical legal
  texts and the required native/Python/Rust/.NET metadata.
- Ten native legal-install rules passed in separate compiler-free CMake projects,
  exercising their exact install blocks and checking all installed bytes. This
  is not an engine compile or an aggregate native package installation test.
- A fresh standalone SDK packaging run completed all 11 recorded commands:
  two .NET packs and external restore/build/run, Rust tests and packaged/relocated
  consumers, and Python offline install/import/template checks. No downloads
  were required. These consumers exercise public local services, not a scene bridge.
- Both NuGet packages contain Apache license-expression metadata and all three
  exact legal documents. Both Rust kit crates contain the expression, documents
  and matching directory-source checksum entries.
- The Python wheel contains Metadata 2.4, Apache License-Expression, all three
  License-File entries and exact dist-info/licenses payloads. Hashes/sizes for
  all seven RECORD entries were verified. Its standard-library packaging route
  does not require external Python build dependencies.
- All eighteen source-manifest regression tests and both legal-packaging tests
  passed. Replicated legal files remain hashed but do not inflate package line
  targets. These checks establish delivery consistency, not complete ownership,
  security clearance, binary-runtime redistribution review or release approval.

Reproduce source/legal checks with tools/verify_manifest.py,
tools/test_verify_manifest.py, tools/verify_licenses.py and
tools/test_license_packaging.py, using python -B. Build the standalone wrapper
artifacts with python -B sdk/tools/package_bindings.py --source sdk --output
<new-output-directory>; installed .NET, Rust/Cargo and Python are required.

## Clean-break SDK integration

The previous private-compatible SDK was replaced with a separately named public
callback ABI and caller-registered local services. Private context/catalog/wire
and World/proposal compatibility surfaces were removed. Native load/create/
destroy conformance remains. This intentionally breaks previous source/API
compatibility; it is not a private-engine integration claim.

The integrated 41-file SDK snapshot matched its validated source bytes before
legal/documentation packaging changes. Its native build and two tests passed,
as did Rust's three tests, Python bounds/native checks, .NET NuGet external
consumption, Rust packaged/relocated consumption and a standard-library-generated
Python wheel installed offline with native/template checks. Runtime/audio/render
implementation was unchanged and not rerun as part of that replacement. No
automatic runtime scene-service bridge is present.

## Prior foundation snapshot evidence (2026-11-11)

The following checks were recorded for the earlier foundation snapshot. They are
not a fresh aggregate result for the current Runtime/Renderer integration.

- MSVC 19.44 x64 Release build, all 51 CTests and installation passed.
- LLVM-MinGW Clang 22.1.8 x64 Release build and all 51 CTests passed on the same host.
- All 69 Foundation/Utilities/UI/Windows/Formats headers compiled independently
  as installed C++20 headers. SDK header checks passed in the combined builds.
- A consumer compiled, linked and ran using freshly installed, relocated packages.
  Removed product-specific UI headers are absent from the fresh installation.
- Source checks found no excluded feature markers, credential patterns, private
  local paths, missing local headers, links, binaries or Git history. The one
  embedded test header is generated explicitly by its CMake helper.
- The review manifest hashes every delivered file. Integrity checking does not
  establish authenticity, ownership, licensing or publication permission.

Tests cover byte/wire/JSON/UTF-8 boundaries; local UDP; entity/file/storage behavior;
MIDI and MP4 metadata; generic UI state, geometry and style; input profile capture,
conflict checking and concurrent create-only persistence; USDA/GLB/photo/font/print
format subsets; Broadcast Wave metadata with malformed/truncated RIFF checks; and stored ZIP/XML
structure checks.
Windows tests use an asserted-invisible synthetic host and offscreen GDI only.
No visible windows, dialogs or existing user windows are used by those tests.

## Additional focused checks

The alternative-format/input extraction passed seven Clang Debug CTests and seven
ASan+UBSan CTests before aggregate integration. One missing standard array include
was repaired for MSVC integration. BWF passed Debug/Release warnings-as-errors
builds, one focused CTest in each, and compiler-derived standard-library-only
closure. Stored ZIP/XML passed two tests each with MSVC Release, Clang Debug
and ASan+UBSan, plus independent headers. These focused regressions are not
comprehensive fuzzing or an audit.

Fifteen earlier SDK exporter regression
tests covered C++, Rust, .NET and Python consumers and export-integrity refusal
paths. Those results concern the now-replaced private-compatible SDK, not the
current public callback ABI. Current SDK checks are reported above. Foundation application/window defaults were
changed to neutral labels and tested. Private engine sources were not edited.

## Public runtime and reference renderer checks

The new packages were tested independently before root integration:

- Runtime: focused Clang tests, independent headers and relocated consumption
  passed. Its earlier standalone MSVC attempt was cancelled and is not a pass.
- Renderer: Clang 22.1.8 Debug package, independent header and both CTests passed.
  MSVC 19.44 optimized focused tests also passed. ASan+UBSan passed with leak
  detection disabled. The standalone installed consumer ran after relocation
  with its original installation prefix absent.
- Binary16 tests cover every 65,536 bit pattern, every positive finite midpoint
  and adjacent float, plus HDR retention, texture orientation, depth, clipping,
  shared-edge alpha, UI and transactional budget/resource failures. An additional
  512 deterministic extreme-coordinate clipping cases passed under sanitizers.
- The renderer consumer retained HDR red=2 in actual binary16 framebuffer data.
  These checks do not establish native FP16 arithmetic or GPU performance.

These earlier component checks do not constitute a fresh aggregate root
pass. The current standalone seven-package route is described above; Audio
and Loop are still absent from root registration. The runtime/renderer
example uses synthetic input and opens no native window.

## Generic UI boundary

Applications provide labels, commands, content, rendering and styles. Product
appearance presets, tint formulas, appearance persistence, fixed caption layout,
camera/audio/media-caption preferences, branded assets and native product file
picker remain excluded. Local action callbacks do not implement engine command
transport. Native adapters use caller styling or system colors.

## Limits

- Windows-only checks do not establish Linux/macOS or independent-machine behavior.
  Interactive UI, physical gamepad, monitor/DPI transitions, screen readers,
  high-contrast and older-Windows DWM acceptance remain untested.
- Parser subsets are documented in formats/README.md. Those parsers provide no
  scene composition, media/pixel decoding, font outline processing, shaping,
  font rasterization or DSP. The separate public Audio package does decode
  its documented PCM WAV subset and mix stereo. The public runtime composes
  its own small hierarchy, and the renderer rasterizes caller-provided triangles.
- File polling may miss same-size edits with unchanged timestamps. Lexical paths
  and trusted roots are not a symlink/race isolation or security sandbox.
- Transfer journals use native-endian fields. Storage wrappers do not promise
  transactional crash durability. Callers impose memory budgets and input limits.
- Buffer leases borrow spans; caller lifetime/concurrency obligations remain.
  Some UI noexcept paths allocate and may terminate on allocation failure.
  IME composition storage is capped at commit, not while composition is buffered.
  Native failure/rollback behavior is not exhaustively verified.
- The existing Windows wchar-to-char fallback warning remains. No comprehensive
  security or legal ownership clearance is claimed. These checks do not constitute production acceptance.

## Checkout metadata verification

Source verification supports an ordinary Git checkout or regular worktree
administrative file without traversing Git metadata or its referenced target.
Regression coverage includes metadata pruning, nested-Git unexpected files,
source symlinks, Git symlinks/junctions and all earlier integrity/count checks.
Link branches are simulated in deterministic tests; actual source inspection
separately checks that no symlinks/junctions are present. This is not a Git-history
or repository-configuration audit and does not weaken the source file hashes.
