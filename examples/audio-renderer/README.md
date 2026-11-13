# Combined public audio/render loop

This standalone, headless example connects the public WAV importer, input mapper,
Runtime, RuntimeAudio, PCM mixer, FrameRunner and CPU renderer. It uses a tiny
synthetic in-memory PCM16 fixture and caller-authored triangle. No physical audio
device, visible window, network service or output file is opened.

## One owner of simulation time

For a runtime whose systems queue audio, always call RuntimeAudio::advance or
RuntimeAudio::step. Check both runtime.accepted and audio_accepted. Then call
FrameRunner::render_current on that same runtime. Do not call FrameRunner's
advance/step as well: that would tick again and bypass audio collection.
Finally render the desired stereo PCM block through Mixer::render. The example
uses 10 ms fixed ticks and 480-frame blocks at 48000 Hz. This simple choice is
not a general audio/video synchronization or device-latency solution.

The example checks that mapped input changes both the actual scene pixels and
PCM output, that render-only work never advances the simulation, and that the
one-shot voice finishes. A real host owns message pumping, device submission,
backpressure, native presentation and clock selection.

## Failure and recovery

Stages commit separately. RuntimeAudio reports scene/tick and audio admission
results separately. If a later tick fails, earlier committed ticks and their
sounds remain. If audio admission fails, the scene may already be committed.
Rendering or display conversion can fail after sound was admitted. None of those
failures authorizes a second simulation step as a retry.

The main example stops on failure. The regression program makes explicit recovery
choices and calls render_current after repairing a display or mesh problem.
That retry neither queues a new sound nor advances the mixer cursor. Applications
can keep rendering audio for already committed voices while repairing video.
After a scene restore or external tick, reset RuntimeAudio to discard old voices
and reanchor future sounds. Reset never rewinds audio already submitted to a
device; cancelling such output is a separate host responsibility.

## Build status and independent use

This folder is not yet registered in the aggregate root CMake build. Audio is
also not currently added by that root. This example instead finds separately
installed VantaPublicAudio and VantaPublicRenderer packages. Both must come from
current sources, including the renderer's FrameRunner implementation.

    cmake -S examples/audio-renderer -B ../vanta-audio-renderer-example -DCMAKE_PREFIX_PATH=<public-install>
    cmake --build ../vanta-audio-renderer-example --config Release --parallel 1
    ctest --test-dir ../vanta-audio-renderer-example -C Release --output-on-failure -j 1

The original two CTests are public_audio_renderer_loop and public_audio_renderer_recovery.
They cover zero-step/catch-up input edges, changed pixels and PCM, pause/single
step, render/display retry without duplicate sound, restore/reset, partial
commits, voice-capacity failure and detection of an incorrect second tick owner.
These headless checks have passed in isolated Linux validation.
This example is licensed under Apache-2.0; see LICENSE.
It remains a development candidate, with engineering limits stated here.

## Reusable single-owner coordinator

The header-only vanta::public_audio_render::Loop implements the same sequence.
Its constructor accepts one Runtime, Mixer and Renderer and creates both bridges
around that Runtime. queue forwards sound requests from update callbacks;
advance/step first commit runtime/audio, then render_current. Its result keeps
optional audio and video stage results, so skipped video cannot appear passed.
Runtime or audio rejection skips automatic video; explicit render_current is the
recovery choice when the host wants to show surviving committed scene state.

Render-only retries and reset do not create extra ticks. Reentry across update,
render and reset is rejected. Renderer/allocation exceptions can propagate and
release the guard, without undoing a committed tick or sound. The host still
renders PCM separately and must not externally tick this shared Runtime without
resetting. This is a cooperative ownership contract, not a sandbox.

This folder can independently install VantaPublicAudioRender::Loop and its
package configuration. Consumers use find_package(VantaPublicAudioRender 0.1
CONFIG REQUIRED) and include vanta/public_audio_render/loop.hpp. The package
requires separately installed VantaPublicAudio and VantaPublicRenderer. It is
not added to the existing umbrella package by this isolated change.

The coordinator adds public_audio_render_coordinator_demo and
public_audio_render_coordinator CTests plus an independent-header compile target.
Coverage includes stage skipping, resource/display retries, pending-event and
voice limits, partial commits, pause/step/restore, reentry and exception recovery.
These targets have passed isolated Linux compilation and execution.

## Output submission and uncertain failures

Mixer::render commits its sample cursor before a host calls Output::submit.
Output only returns bool, and a custom backend can report failure or throw after
accepting a block. A failed drain also does not undo already accepted samples.
Therefore this coordinator does not automatically render, submit or replay PCM.
A host must not use another simulation tick, another mix operation, or an
unverified resubmission as recovery for an ambiguous device outcome.

public_audio_render_output adds a memory-only Output integration test. It checks
that the exact imported clip reaches stereo output once, that video repairs do
not resubmit audio, and that before-accept, after-accept, exception and drain
failures remain distinct from scene/mixer rollback. The demonstrated host policy
stops the failed output path and makes no automatic replay. It also checks stopped
runtimes, invalid elapsed time, backward timestamps and retained fractional time.
No physical device is opened. This target has passed memory-only Linux validation.

## Verified standalone package path

The pre-OutputPump baseline used an isolated Linux Debug build with GCC 14.2
and CMake 4.4.4. It compiled and
installed Foundation, Utilities, UI, Runtime, Renderer, Audio and this Loop
package in dependency order. After relocating the installation, all five
installed-example tests passed. An external consumer also built and ran using
only the exported Loop package and its transitive dependencies:

    find_package(VantaPublicAudioRender 0.1.0 EXACT CONFIG REQUIRED)
    target_link_libraries(my_app PRIVATE VantaPublicAudioRender::Loop)

Across the focused Foundation/runtime/renderer/audio checks, source and installed
examples, and downstream consumers, 23 CTest executions passed with no failures
or skipped tests. The installed coordinator produced a committed tick, changed
pixels and completed stereo PCM. The tested integer-type portability fix is now
present in Utilities.

This verifies the standalone package route, not registration in the aggregate
root build. Native Windows presentation, physical audio devices, full private
engine behavior and publication remain outside this verification.

## Bounded Mixer-to-Output pump

`vanta/public_audio_render/output_pump.hpp` adds a separate, caller-driven
`OutputPump` beside `Loop`. The host supplies a Mixer, matching stereo Output and
an even, nonempty scratch span. PCM capacity is bounded by both scratch and the
Mixer configuration. The pump creates no device, thread or clock and does not
advance Runtime. The host still chooses when and how many frames to mix.

    std::array<float, 480 * 2> scratch{};
    vanta::public_audio_render::OutputPump output(mixer, backend, scratch);
    const auto result = output.pump(480);

Check the result before continuing. `first_frame`/`next_frame` and `mixed_frames`
report PCM committed by this call, not what became audible. `output_attempted`
means submit or drain was invoked; false/exception can follow partial or complete
backend acceptance. A rejected oversized block is recoverable while state stays
`ready`. Zero frames is a no-op only on a ready, non-reentrant path.

Any backend false/exception or detected external cursor change permanently
latches `failed`. There is no reset, retry, rewind or implicit resubmission.
Mixing/backend exceptions propagate after latching. Resolve or replace the
backend explicitly before creating a new pump at the Mixer's current cursor.
A video-only retry through `Loop::render_current` never invokes this pump.

`finish()` drains once and permanently finishes; it does not render remaining
voices, tick simulation or cancel backend buffers. Destruction makes no output
calls. The host owns backend shutdown and decides how much PCM to render before
finishing. Dependencies and scratch must remain alive and stable. Serialize
calls, give one active pump exclusive Mixer-render/output ownership, and do not
assign/move/replace Mixer or mutate it/scratch from backend callbacks. Cursor
checks cannot detect same-frame replacement or other direct Output calls.
Backend operations and diagnostics may allocate or block; this is not a
real-time callback, resampler or audio/video synchronization policy.

The coordinator demo now uses two bounded 480-frame pump calls and one explicit
drain to deliver the committed 960-frame voice to a memory output, without
another simulation tick. `public_audio_render_output_pump` covers exact PCM and
scratch boundaries, invalid inputs, ambiguous failures, exceptions, terminal
states, reentry, external cursor changes and video recovery without replay.

The pump follow-up passed source and installed-package CTests, external consumer
checks and ASan/UBSan runs. These remain headless memory-output checks; they do
not verify device playback or leak detection.
