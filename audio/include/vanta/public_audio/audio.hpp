#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vanta::public_audio {
using ClipId = std::uint64_t;
struct Config {
    std::uint32_t sample_rate{48000};
    std::size_t max_block_frames{4096};
    std::size_t max_clips{128};
    std::size_t max_clip_frames{480000};
    std::size_t max_total_samples{8000000};
    std::size_t max_voices{64}; // includes scheduled voices, not only audible ones
    [[nodiscard]] bool valid() const noexcept;
};
struct Clip {
    std::uint32_t sample_rate{48000};
    std::uint16_t channels{1};
    std::vector<float> samples; // interleaved, finite, [-1, 1]
};
struct WaveLimits {
    std::size_t max_file_bytes{64 * 1024 * 1024};
    std::size_t max_frames{480000};
};
// RIFF/WAVE PCM16 or IEEE float32, mono/stereo, little endian. No resampling.
// On rejection, destination remains unchanged. Unknown chunks are skipped.
[[nodiscard]] bool decode_wave(std::span<const std::byte> bytes, Clip& destination,
                               std::string* error = nullptr, WaveLimits limits = {});
struct Play {
    ClipId clip{0};
    std::uint64_t frame{0}; // absolute stereo-output frame, >= Mixer::frame()
    float gain{1};          // [0, 1]; summed output is hard-clamped to [-1, 1]
};
// Single caller thread. Owns clips. No callback thread, device or hidden clock.
class Mixer {
public:
    explicit Mixer(Config config = {});
    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] const Config& config() const noexcept { return config_; }
    [[nodiscard]] std::uint64_t frame() const noexcept { return frame_; }
    [[nodiscard]] std::size_t voice_count() const noexcept { return voices_.size(); }
    [[nodiscard]] ClipId add_clip(const Clip& clip, std::string* error = nullptr);
    [[nodiscard]] bool has_clip(ClipId id) const noexcept;
    // Atomic admission. A slot remains reserved until its one-shot clip ends.
    [[nodiscard]] bool play(std::span<const Play> commands, std::string* error = nullptr);
    [[nodiscard]] bool play(Play command, std::string* error = nullptr) {
        return play(std::span<const Play>(&command, 1), error);
    }
    // Exact interleaved stereo size; zero frames is allowed. No allocation.
    // Rejection changes neither output nor mixer position/voices.
    [[nodiscard]] bool render(std::span<float> stereo, std::string* error = nullptr);
    void stop_all() noexcept { voices_.clear(); }
private:
    Config config_;
    bool valid_{false};
    std::vector<Clip> clips_;
    std::vector<Play> voices_;
    std::size_t total_samples_{0};
    std::uint64_t frame_{0};
};
// Replaceable output contract. submit copies the block before returning.
// Calls may block for device backpressure. No real-time safety guarantee.
class Output {
public:
    virtual ~Output() = default;
    [[nodiscard]] virtual bool submit(std::span<const float> stereo, std::string* error = nullptr) = 0;
    [[nodiscard]] virtual bool drain(std::string* error = nullptr) = 0;
};
// Windows waveOut, default output, PCM16 stereo, three preallocated buffers.
// max_block_frames must be <= sample_rate (one second per device buffer).
// Other platforms return null with an explicit unsupported diagnostic.
// Timeout is bounded (5 seconds per pending buffer); destruction cancels audio.
[[nodiscard]] std::unique_ptr<Output> open_default_output(Config config = {}, std::string* error = nullptr);
} // namespace vanta::public_audio
