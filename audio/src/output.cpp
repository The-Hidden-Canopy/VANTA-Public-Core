#include "vanta/public_audio/audio.hpp"
#include "wave_backend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace vanta::public_audio {
namespace {
bool fail(std::string* error, const char* message) { if (error) *error = message; return false; }
#ifdef _WIN32
bool mm_ok(MMRESULT result, std::string* error) {
    if (result == MMSYSERR_NOERROR) return true;
    if (error) {
        char text[MAXERRORLENGTH]{};
        waveOutGetErrorTextA(result, text, MAXERRORLENGTH);
        *error = "waveOut: " + std::string(text);
    }
    return false;
}
class WaveOutput final : public Output {
    struct Slot { std::vector<std::int16_t> samples; WAVEHDR header{}; bool prepared{false}, pending{false}; };
    struct DeviceState {
        detail::WaveApi api;
        HWAVEOUT device{nullptr};
        HANDLE event{nullptr};
        std::array<Slot, 3> slots{};
    };
    Config config_;
    std::unique_ptr<DeviceState> state_;
    std::size_t next_{0};
    bool failed_{false};
    bool wait(Slot& slot, std::string* error) {
        if (!slot.pending) return true;
        const auto deadline = GetTickCount64() + 5000;
        while (!(slot.header.dwFlags & WHDR_DONE)) {
            const auto now = GetTickCount64();
            if (now >= deadline || WaitForSingleObject(state_->event, static_cast<DWORD>(deadline - now)) == WAIT_FAILED) {
                failed_ = true; return fail(error, "waveOut output timed out or device wait failed");
            }
        }
        slot.pending = false; return true;
    }
public:
    WaveOutput(Config config, detail::WaveApi api) : config_(config), state_(std::make_unique<DeviceState>()) { state_->api = api; }
    ~WaveOutput() override {
        bool released = true;
        auto& state = *state_;
        if (state.device) {
            // Reset alone is not proof of release. Check every unprepare and
            // close result before freeing headers, PCM or the callback event.
            state.api.reset(state.device);
            for (auto& slot : state.slots) if (slot.prepared) {
                if (state.api.unprepare(state.device, &slot.header, sizeof(WAVEHDR)) == MMSYSERR_NOERROR)
                    slot.prepared = false;
                else released = false;
            }
            if (released && state.api.close(state.device) != MMSYSERR_NOERROR) released = false;
        }
        if (released) {
            if (state.event) CloseHandle(state.event);
        } else {
            // A broken driver may still own memory or signal the event. Retain
            // this bounded device allocation until process exit rather than
            // cause use-after-free or block shutdown indefinitely. No retries.
            (void)state_.release();
        }
    }
    bool open(std::string* error) {
        auto& state = *state_;
        state.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!state.event) return fail(error, "could not create audio completion event");
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM; format.nChannels = 2; format.nSamplesPerSec = config_.sample_rate;
        format.wBitsPerSample = 16; format.nBlockAlign = 4; format.nAvgBytesPerSec = format.nSamplesPerSec * 4;
        if (!mm_ok(state.api.open(&state.device, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(state.event), 0, CALLBACK_EVENT), error)) return false;
        for (auto& slot : state.slots) {
            slot.samples.resize(config_.max_block_frames * 2);
            slot.header.lpData = reinterpret_cast<LPSTR>(slot.samples.data());
            slot.header.dwBufferLength = static_cast<DWORD>(slot.samples.size() * sizeof(std::int16_t));
            if (!mm_ok(state.api.prepare(state.device, &slot.header, sizeof(WAVEHDR)), error)) return false;
            slot.prepared = true;
        }
        return true;
    }
    bool submit(std::span<const float> stereo, std::string* error) override {
        if (error) error->clear();
        auto& state = *state_;
        if (failed_ || !state.device || stereo.empty() || stereo.size() % 2 || stereo.size() / 2 > config_.max_block_frames ||
            std::any_of(stereo.begin(), stereo.end(), [](float x) { return !std::isfinite(x) || x < -1 || x > 1; }))
            return fail(error, "output requires a healthy device and finite normalized stereo block within its frame limit");
        auto& slot = state.slots[next_];
        if (!wait(slot, error)) return false;
        for (std::size_t i = 0; i < stereo.size(); ++i)
            slot.samples[i] = static_cast<std::int16_t>(std::lround(stereo[i] * (stereo[i] < 0 ? 32768.0F : 32767.0F)));
        slot.header.dwBufferLength = static_cast<DWORD>(stereo.size() * sizeof(std::int16_t));
        if (!mm_ok(state.api.write(state.device, &slot.header, sizeof(WAVEHDR)), error)) { failed_ = true; return false; }
        slot.pending = true; next_ = (next_ + 1) % state.slots.size();
        return true;
    }
    bool drain(std::string* error) override {
        if (error) error->clear();
        if (failed_) return fail(error, "audio device failed");
        for (auto& slot : state_->slots) if (!wait(slot, error)) return false;
        return true;
    }
};
#endif
}
#ifdef _WIN32
std::unique_ptr<Output> detail::open_wave_output(Config config, detail::WaveApi api, std::string* error) {
    if (error) error->clear();
    if (!config.valid() || config.max_block_frames > config.sample_rate || !api.open || !api.prepare || !api.write ||
        !api.reset || !api.unprepare || !api.close) {
        (void)fail(error, "invalid waveOut configuration or backend"); return {};
    }
    auto output = std::make_unique<WaveOutput>(config, api);
    if (!output->open(error)) return {};
    return output;
}
#endif
std::unique_ptr<Output> open_default_output(Config config, std::string* error) {
    if (error) error->clear();
    if (!config.valid() || config.max_block_frames > config.sample_rate) {
        (void)fail(error, "invalid audio device configuration or buffer longer than one second"); return {};
    }
#ifdef _WIN32
    return detail::open_wave_output(config, {}, error);
#else
    (void)fail(error, "default audio device output is implemented only on Windows; provide an Output backend");
    return {};
#endif
}
} // namespace vanta::public_audio
