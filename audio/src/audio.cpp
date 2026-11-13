#include "vanta/public_audio/audio.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace vanta::public_audio {
namespace {
bool fail(std::string* error, const char* message) { if (error) *error = message; return false; }
bool rate_ok(std::uint32_t rate) { return rate >= 8000 && rate <= 192000; }
std::uint16_t u16(std::span<const std::byte> b, std::size_t p) {
    return static_cast<std::uint16_t>(std::to_integer<unsigned>(b[p]) |
                                     (std::to_integer<unsigned>(b[p + 1]) << 8));
}
std::uint32_t u32(std::span<const std::byte> b, std::size_t p) {
    return static_cast<std::uint32_t>(u16(b, p)) | (static_cast<std::uint32_t>(u16(b, p + 2)) << 16);
}
bool tag(std::span<const std::byte> b, std::size_t p, const char* name) {
    for (std::size_t i = 0; i < 4; ++i)
        if (std::to_integer<unsigned char>(b[p + i]) != static_cast<unsigned char>(name[i])) return false;
    return true;
}
}
bool Config::valid() const noexcept {
    return rate_ok(sample_rate) && max_block_frames > 0 && max_block_frames <= 65536 &&
           max_clips > 0 && max_clips <= 4096 && max_clip_frames > 0 && max_clip_frames <= 32000000 &&
           max_total_samples > 0 && max_total_samples <= 128000000 &&
           max_voices > 0 && max_voices <= 4096;
}
bool decode_wave(std::span<const std::byte> bytes, Clip& destination, std::string* error, WaveLimits limits) {
    if (error) error->clear();
    if (!limits.max_file_bytes || limits.max_file_bytes > 256 * 1024 * 1024 ||
        !limits.max_frames || limits.max_frames > 32000000 || bytes.size() > limits.max_file_bytes)
        return fail(error, "WAVE limits invalid or input exceeds byte limit");
    if (bytes.size() < 12 || !tag(bytes, 0, "RIFF") || !tag(bytes, 8, "WAVE") ||
        static_cast<std::uint64_t>(u32(bytes, 4)) + 8 != bytes.size())
        return fail(error, "expected one complete little-endian RIFF/WAVE file");
    std::size_t fmt = 0, data = 0, data_size = 0;
    for (std::size_t at = 12; at < bytes.size();) {
        if (bytes.size() - at < 8) return fail(error, "truncated WAVE chunk header");
        const std::size_t size = u32(bytes, at + 4);
        const auto body = at + 8;
        if (size > bytes.size() - body) return fail(error, "truncated WAVE chunk payload");
        if (tag(bytes, at, "fmt ")) {
            if (fmt || size < 16) return fail(error, "duplicate or short WAVE format");
            // Only ordinary WAVEFORMAT/zero-extension WAVEFORMATEX is supported.
            if (size != 16 && (size != 18 || u16(bytes, body + 16) != 0))
                return fail(error, "unsupported WAVE format extension");
            fmt = body;
        } else if (tag(bytes, at, "data")) {
            if (data) return fail(error, "duplicate WAVE data chunk");
            data = body; data_size = size;
        }
        at = body + size;
        if (size & 1U) {
            if (at == bytes.size()) return fail(error, "missing WAVE chunk padding");
            ++at;
        }
    }
    if (!fmt || !data) return fail(error, "WAVE needs format and data chunks");
    const auto encoding = u16(bytes, fmt), channels = u16(bytes, fmt + 2);
    const auto rate = u32(bytes, fmt + 4), bytes_per_second = u32(bytes, fmt + 8);
    const auto alignment = u16(bytes, fmt + 12), bits = u16(bytes, fmt + 14);
    if (!((encoding == 1 && bits == 16) || (encoding == 3 && bits == 32)) ||
        (channels != 1 && channels != 2) || !rate_ok(rate))
        return fail(error, "WAVE supports PCM16/float32 mono or stereo at 8000-192000 Hz");
    const auto sample_bytes = static_cast<std::size_t>(bits / 8);
    if (alignment != channels * sample_bytes || bytes_per_second != rate * alignment ||
        !data_size || data_size % alignment || data_size / alignment > limits.max_frames)
        return fail(error, "WAVE data alignment, rate or frame limit invalid");
    Clip candidate{rate, channels, {}};
    candidate.samples.reserve(data_size / sample_bytes);
    for (std::size_t p = data; p < data + data_size; p += sample_bytes) {
        float value;
        if (encoding == 1) {
            const auto raw = u16(bytes, p);
            const auto signed_value = raw < 32768 ? static_cast<int>(raw) : static_cast<int>(raw) - 65536;
            value = static_cast<float>(signed_value) / 32768.0F;
        } else value = std::bit_cast<float>(u32(bytes, p));
        if (!std::isfinite(value) || value < -1 || value > 1)
            return fail(error, "WAVE float samples must be finite and normalized to [-1, 1]");
        candidate.samples.push_back(value);
    }
    destination = std::move(candidate);
    return true;
}
Mixer::Mixer(Config config) : config_(config), valid_(config.valid()) {
    if (valid_) { clips_.reserve(config_.max_clips); voices_.reserve(config_.max_voices); }
}
bool Mixer::has_clip(ClipId id) const noexcept { return id > 0 && id <= clips_.size(); }
ClipId Mixer::add_clip(const Clip& clip, std::string* error) {
    if (error) error->clear();
    if (!valid_ || clip.sample_rate != config_.sample_rate || (clip.channels != 1 && clip.channels != 2) ||
        clip.samples.empty() || clip.samples.size() % clip.channels ||
        clip.samples.size() / clip.channels > config_.max_clip_frames || clips_.size() >= config_.max_clips ||
        clip.samples.size() > config_.max_total_samples - total_samples_) {
        (void)fail(error, "clip format/rate or configured storage limit rejected"); return 0;
    }
    if (std::any_of(clip.samples.begin(), clip.samples.end(), [](float v) { return !std::isfinite(v) || v < -1 || v > 1; })) {
        (void)fail(error, "clip samples must be finite and normalized"); return 0;
    }
    clips_.push_back(clip); total_samples_ += clip.samples.size();
    return static_cast<ClipId>(clips_.size());
}
bool Mixer::play(std::span<const Play> commands, std::string* error) {
    if (error) error->clear();
    if (!valid_ || commands.size() > config_.max_voices - voices_.size())
        return fail(error, "audio voice capacity exhausted or configuration invalid");
    for (const auto& command : commands) {
        if (!has_clip(command.clip) || command.frame < frame_ || !std::isfinite(command.gain) || command.gain < 0 || command.gain > 1)
            return fail(error, "invalid clip, start frame or gain");
        const auto& clip = clips_[static_cast<std::size_t>(command.clip - 1)];
        if (command.frame > std::numeric_limits<std::uint64_t>::max() - clip.samples.size() / clip.channels)
            return fail(error, "audio end frame would overflow");
    }
    voices_.insert(voices_.end(), commands.begin(), commands.end());
    return true;
}
bool Mixer::render(std::span<float> stereo, std::string* error) {
    if (error) error->clear();
    const auto frames = stereo.size() / 2;
    if (!valid_ || stereo.size() % 2 || frames > config_.max_block_frames ||
        frames > std::numeric_limits<std::uint64_t>::max() - frame_)
        return fail(error, "invalid stereo block size or audio clock overflow");
    const auto end = frame_ + frames;
    std::fill(stereo.begin(), stereo.end(), 0.0F);
    for (const auto& voice : voices_) {
        const auto& clip = clips_[static_cast<std::size_t>(voice.clip - 1)];
        const auto clip_end = voice.frame + clip.samples.size() / clip.channels;
        const auto begin = std::max(frame_, voice.frame), stop = std::min(end, clip_end);
        for (auto at = begin; at < stop; ++at) {
            const auto source = static_cast<std::size_t>(at - voice.frame) * clip.channels;
            const auto output = static_cast<std::size_t>(at - frame_) * 2;
            stereo[output] += clip.samples[source] * voice.gain;
            stereo[output + 1] += clip.samples[source + (clip.channels == 2 ? 1 : 0)] * voice.gain;
        }
    }
    for (auto& sample : stereo) sample = std::clamp(sample, -1.0F, 1.0F);
    frame_ = end;
    std::erase_if(voices_, [&](const Play& voice) {
        const auto& clip = clips_[static_cast<std::size_t>(voice.clip - 1)];
        return voice.frame + clip.samples.size() / clip.channels <= frame_;
    });
    return true;
}
} // namespace vanta::public_audio
