# Public audio and runtime connection

A small, new C++20 reference audio path. It does not copy the private engine's
audio implementation. The package owns normalized PCM clips, schedules one-shot
voices, mixes interleaved stereo, and can submit that output to the Windows
default audio device. The output interface is replaceable. No third-party audio
dependency, download, service, asset or proprietary synthesizer is included.

## Engine integration

`RuntimeAudio` wraps the actual public `Runtime::advance` and `Runtime::step`.
An update system calls `queue(tick, clip_id, gain, &error)` when its input or scene
logic triggers a sound. The bridge stages those requests until the runtime has
committed the scene commands. A rejected tick produces no sound; earlier ticks
successfully committed in the same advance retain their sounds. Queue errors
must be returned by the system if the tick should fail.

After advancing, check BOTH `result.runtime.accepted` and
`result.audio_accepted`. Audio voice-capacity failure drops the complete audio
batch and reports an error, without pretending to roll back the committed scene.
Render a bounded stereo block with `Mixer::render`, then submit it to an `Output`.
The caller owns the loop, output buffer, sample clock and error/recovery policy.

Tick 1 is anchored at the mixer's cursor when the bridge is created. Later tick
starts use the total tick offset times the configured fixed step and sample rate,
rounded to the nearest sample, avoiding per-tick rounding accumulation. Events
whose simulation time is behind already-rendered PCM start at the next available
audio frame. This is not audio/video clock synchronization or latency compensation.

Use the bridge for every advance/step. After scene restore or external ticking,
call `reset()` to discard pending events, stop old voices and reanchor the timeline.
Reset does not rewind submitted device audio. Stop/cancel the output as well when
already-queued device buffers must be silenced. Pause emits no new ticks, but
existing sounds continue if the application keeps rendering. A paused single-step
can trigger a sound. All objects are single-caller-thread, not thread-safe.

## WAV import and storage

`decode_wave` imports one complete little-endian RIFF/WAVE file. Supported:
PCM16 or IEEE float32, one or two interleaved channels, 8000-192000 Hz, standard
16-byte format or an 18-byte format with zero extension. Float samples must be
finite and normalized to [-1, 1]. Data must be frame-aligned and nonempty. Unknown
chunks are skipped with strict bounds/padding checks. Duplicate format/data
chunks, compressed/extensible WAVE, RF64 and trailing bytes are rejected.

The caller supplies bytes, so importing does not open files or resolve paths.
The decoder checks configured file/frame budgets before allocating samples and
leaves its destination unchanged on rejection. `Mixer::add_clip` takes an owned
copy, requires the exact output sample rate and checks clip/storage budgets.
It returns a stable nonzero clip ID, or zero with an error. There is no resampling,
streaming, codec pipeline, clip unloading, channel conversion beyond mono-to-stereo
duplication, MIDI instrument, effects, spatialization or private DSP.

## Mixing and output

`Mixer::play` atomically admits one command or a batch, with an absolute start
frame and gain [0, 1]. Future events reserve a voice slot until completion, a
deliberately conservative bound. There is no voice stealing or hidden overflow
policy. Addition is deterministic for fixed commands and block boundaries do not
change samples. Mono duplicates to stereo; stereo retains left/right. The final
sum is hard-clamped to [-1, 1], not a dynamics processor. Rendering allocates no
memory and validates the complete output block before changing state.

`open_default_output` uses Windows waveOut, the default output device and PCM16
stereo. Device buffers are limited to at most one second each. Three buffers are allocated/prepared on open; submission copies floats to
PCM16 and waits only when reusing an outstanding buffer. `drain` waits for queued
playback. Each pending buffer wait is capped at five seconds; device errors and
unsupported formats are reported. Destruction cancels queued audio and releases
the device. If a broken driver refuses to unprepare buffers or close the handle,
the bounded device allocation and callback event are retained until process exit
rather than freeing memory still owned by the driver or blocking forever. This
exceptional failure path has no automatic recovery. This basic buffered backend is not a low-latency real-time engine;
there is no device selection, hot-plug recovery, capture, exclusive mode, ASIO or
sample-clock query. The application must keep the queue fed to avoid gaps.
Non-Windows builds retain WAV/mixer/runtime support but report that the default
device backend is unsupported. Other platforms can implement `Output`.

## Build and example

This package is not yet registered in the root build or its Core umbrella
target. Build/install it separately after Runtime; standalone builds find an
installed `VantaPublicRuntime` through `CMAKE_PREFIX_PATH`. Consumers use
`find_package(VantaPublicAudio 0.1 CONFIG REQUIRED)` and `VantaPublicAudio::Audio`.
The installed example at `share/vanta-public-audio/examples` builds separately.

`vanta_public_audio_demo` runs headlessly by default. It imports a quiet in-memory
WAV fixture, feeds a platform key event through runtime input mapping, commits an
actual scene transform and sound event, renders the resulting PCM, and checks
completion. `--play` routes exactly that loop to the real default audio device.
`--wave path.wav` imports a caller-selected, supported 48000 Hz clip instead of
the fixture, up to ten seconds. Combining these options plays the imported clip.
No test opens a device automatically. Device completion is API evidence, not a
measurement that the user's physical speakers were audible or unmuted.

The focused test covers WAV bounds/transactionality, normalized samples, clip and
voice budgets, atomic batch rejection, exact sample offsets, stereo gain,
block-independent mixing, pause/single-step/reset, rejected ticks and committed
partial advances. Windows lifecycle tests use a fake waveOut API to cover buffer
reuse, partial-open cleanup, reset failure and retained memory/event lifetime
after failed unprepare/close without opening a physical device. See root
VERIFICATION.md for actual run receipts and limits.
