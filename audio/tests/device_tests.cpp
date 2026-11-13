#include "../src/wave_backend.hpp"

#include <array>
#include <iostream>
#include <stdexcept>

#ifdef _WIN32
namespace pa = vanta::public_audio;
namespace {
void check(bool pass, const char* why) { if (!pass) throw std::runtime_error(why); }
struct Fake {
    std::array<WAVEHDR*, 3> headers{};
    HANDLE event{};
    int prepares{0}, unprepares{0}, closes{0}, writes{0}, resets{0};
    int fail_prepare{-1};
    MMRESULT reset_result{MMSYSERR_NOERROR}, unprepare_result{MMSYSERR_NOERROR}, close_result{MMSYSERR_NOERROR};
} fake;
MMRESULT WINAPI open_device(LPHWAVEOUT device, UINT, LPCWAVEFORMATEX format, DWORD_PTR event, DWORD_PTR, DWORD flags) {
    check(format->nChannels == 2 && format->wBitsPerSample == 16 && flags == CALLBACK_EVENT, "device format");
    *device = reinterpret_cast<HWAVEOUT>(static_cast<std::uintptr_t>(1));
    fake.event = reinterpret_cast<HANDLE>(event); return MMSYSERR_NOERROR;
}
MMRESULT WINAPI prepare(HWAVEOUT, LPWAVEHDR header, UINT) {
    const auto i = fake.prepares++;
    if (i == fake.fail_prepare) return MMSYSERR_NOMEM;
    fake.headers[static_cast<std::size_t>(i)] = header; header->dwFlags |= WHDR_PREPARED; return MMSYSERR_NOERROR;
}
MMRESULT WINAPI write(HWAVEOUT, LPWAVEHDR header, UINT) { ++fake.writes; header->dwFlags |= WHDR_DONE; return MMSYSERR_NOERROR; }
MMRESULT WINAPI reset(HWAVEOUT) { ++fake.resets; return fake.reset_result; }
MMRESULT WINAPI unprepare(HWAVEOUT, LPWAVEHDR header, UINT) {
    ++fake.unprepares;
    if (fake.unprepare_result == MMSYSERR_NOERROR) header->dwFlags &= ~WHDR_PREPARED;
    return fake.unprepare_result;
}
MMRESULT WINAPI close_device(HWAVEOUT) { ++fake.closes; return fake.close_result; }
pa::detail::WaveApi api() { return {&open_device, &prepare, &write, &reset, &unprepare, &close_device}; }
void retained_lifetime(bool unprepare_failure) {
    fake = {};
    fake.reset_result = MMSYSERR_NOMEM;
    if (unprepare_failure) fake.unprepare_result = WAVERR_STILLPLAYING;
    else fake.close_result = WAVERR_STILLPLAYING;
    auto output = pa::detail::open_wave_output({}, api(), nullptr);
    check(output != nullptr, "fake open failed");
    const std::array<float, 2> block{0.25F, -0.25F};
    check(output->submit(block), "fake submit failed");
    output.reset();
    check(fake.unprepares == 3 && fake.closes == (unprepare_failure ? 0 : 1), "bounded failed cleanup");
    // A fault-injection build with ASan catches an early header/PCM release.
    check(fake.headers[0]->dwBufferLength == 4 && fake.headers[0]->lpData != nullptr, "header lifetime lost");
    const auto* pcm = reinterpret_cast<const std::int16_t*>(fake.headers[0]->lpData);
    check(pcm[0] == 8192 && pcm[1] == -8192, "retained PCM lifetime lost");
    check(SetEvent(fake.event) != FALSE && WaitForSingleObject(fake.event, 0) == WAIT_OBJECT_0, "callback event closed while still owned");
    // This mock has no driver, so release the test event. Production deliberately
    // retains the complete bounded allocation on this catastrophic driver path.
    CloseHandle(fake.event);
}
}
int main() {
    try {
        fake = {};
        auto output = pa::detail::open_wave_output({}, api(), nullptr);
        check(output != nullptr && fake.prepares == 3, "prepared buffer count");
        const std::array<float, 2> block{0.25F, -0.25F};
        for (int i = 0; i < 7; ++i) check(output->submit(block), "ring reuse");
        check(output->drain() && fake.writes == 7, "drain");
        output.reset();
        check(fake.resets == 1 && fake.unprepares == 3 && fake.closes == 1, "normal cleanup");
        check(WaitForSingleObject(fake.event, 0) == WAIT_FAILED, "normal event not released");
        fake = {}; fake.fail_prepare = 1;
        check(!pa::detail::open_wave_output({}, api(), nullptr), "prepare failure not reported");
        check(fake.unprepares == 1 && fake.closes == 1, "partial-open cleanup");
        fake = {}; fake.reset_result = MMSYSERR_NOMEM;
        output = pa::detail::open_wave_output({}, api(), nullptr); output.reset();
        check(fake.unprepares == 3 && fake.closes == 1 && WaitForSingleObject(fake.event, 0) == WAIT_FAILED, "confirmed release after reset failure");
        retained_lifetime(true); retained_lifetime(false);
        std::cout << "Mock waveOut lifecycle and failure-lifetime checks passed; no physical device opened.\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#else
int main() { return 0; }
#endif
