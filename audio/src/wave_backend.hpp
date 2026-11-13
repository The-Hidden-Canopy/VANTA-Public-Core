#pragma once

// Internal OS-call seam for deterministic device-failure tests. Not installed.
#include "vanta/public_audio/audio.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
namespace vanta::public_audio::detail {
struct WaveApi {
    decltype(&waveOutOpen) open{&waveOutOpen};
    decltype(&waveOutPrepareHeader) prepare{&waveOutPrepareHeader};
    decltype(&waveOutWrite) write{&waveOutWrite};
    decltype(&waveOutReset) reset{&waveOutReset};
    decltype(&waveOutUnprepareHeader) unprepare{&waveOutUnprepareHeader};
    decltype(&waveOutClose) close{&waveOutClose};
};
[[nodiscard]] std::unique_ptr<Output> open_wave_output(Config config, WaveApi api, std::string* error);
}
#endif
