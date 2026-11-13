#include "vanta/public_audio/runtime_audio.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace pa = vanta::public_audio;
namespace rt = vanta::public_runtime;
namespace {
void check(bool pass, const char* what) { if (!pass) throw std::runtime_error(what); }
void put16(std::vector<std::byte>& b, unsigned n) { b.push_back(static_cast<std::byte>(n & 255)); b.push_back(static_cast<std::byte>((n >> 8) & 255)); }
void put32(std::vector<std::byte>& b, unsigned n) { put16(b, n & 65535); put16(b, n >> 16); }
void patch32(std::vector<std::byte>& b, std::size_t p, unsigned n) { for (unsigned i = 0; i < 4; ++i) b[p + i] = static_cast<std::byte>((n >> (i * 8)) & 255); }
void tag(std::vector<std::byte>& b, const char* t) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::byte>(t[i])); }
std::vector<std::byte> wave(bool floating = false) {
    std::vector<std::byte> b;
    tag(b, "RIFF"); put32(b, 0); tag(b, "WAVE");
    tag(b, "JUNK"); put32(b, 1); b.push_back(std::byte{42}); b.push_back(std::byte{0});
    tag(b, "fmt "); put32(b, 16); put16(b, floating ? 3 : 1); put16(b, 1);
    put32(b, 48000); put32(b, floating ? 192000 : 96000); put16(b, floating ? 4 : 2); put16(b, floating ? 32 : 16);
    tag(b, "data"); put32(b, floating ? 16 : 8);
    if (floating) for (float v : {0.0F, 0.5F, -1.0F, 1.0F}) put32(b, std::bit_cast<unsigned>(v));
    else for (unsigned v : {0U, 16384U, 32768U, 32767U}) put16(b, v);
    patch32(b, 4, static_cast<unsigned>(b.size() - 8)); return b;
}
void wave_tests() {
    for (bool floating : {false, true}) {
        auto b = wave(floating); pa::Clip clip;
        check(pa::decode_wave(b, clip), "WAVE decode");
        check(clip.channels == 1 && clip.sample_rate == 48000 && clip.samples.size() == 4 && clip.samples[1] == 0.5F && clip.samples[2] == -1, "WAVE values");
        const auto good = clip.samples;
        for (std::size_t size = 0; size < b.size(); ++size) {
            check(!pa::decode_wave(std::span<const std::byte>(b.data(), size), clip), "truncated WAVE accepted");
            check(clip.samples == good, "rejected WAVE changed destination");
        }
        check(!pa::decode_wave(b, clip, nullptr, {b.size() - 1, 4}), "byte budget");
        check(!pa::decode_wave(b, clip, nullptr, {b.size(), 3}), "frame budget");
        auto bad = b; patch32(bad, 26, 0xffffffff); check(!pa::decode_wave(bad, clip), "huge chunk");
        bad = b; patch32(bad, 38, 1); check(!pa::decode_wave(bad, clip), "bad byte rate");
        if (floating) {
            bad = b; patch32(bad, 54, 0x7fc00000); check(!pa::decode_wave(bad, clip), "NaN sample");
            bad = b; patch32(bad, 54, std::bit_cast<unsigned>(1.1F)); check(!pa::decode_wave(bad, clip), "unnormalized float sample");
        }
        bad = b; tag(bad, "data"); put32(bad, 0); patch32(bad, 4, static_cast<unsigned>(bad.size() - 8));
        check(!pa::decode_wave(bad, clip), "duplicate data");
        bad = b; tag(bad, "JUNK"); put32(bad, 1); bad.push_back(std::byte{0}); patch32(bad, 4, static_cast<unsigned>(bad.size() - 8));
        check(!pa::decode_wave(bad, clip), "missing odd padding");
    }
}
void mixer_tests() {
    pa::Config config; config.max_voices = 2; config.max_clips = 2; config.max_total_samples = 20;
    pa::Mixer mixer(config);
    auto id = mixer.add_clip({48000, 1, {0.25F, 0.5F, -0.25F, -0.5F}});
    check(id == 1, "clip admission");
    check(!mixer.add_clip({44100, 1, {0.2F}}), "mismatched rate");
    check(!mixer.add_clip({48000, 1, {std::numeric_limits<float>::infinity()}}), "nonfinite clip");
    check(!mixer.play({id, std::numeric_limits<std::uint64_t>::max(), 1}), "frame overflow");
    std::array<pa::Play, 2> invalid{{{id, 2, 1}, {999, 0, 1}}};
    check(!mixer.play(invalid) && mixer.voice_count() == 0, "atomic invalid batch");
    check(mixer.play({id, 2, 1}) && mixer.play({id, 2, 1}), "queue two voices");
    check(!mixer.play({id, 0, 1}), "voice budget");
    std::array<float, 3> invalid_block{9, 9, 9};
    check(!mixer.render(invalid_block) && invalid_block[0] == 9 && mixer.frame() == 0, "invalid block atomicity");
    std::array<float, 16> block{}; check(mixer.render(block), "render");
    check(block[0] == 0 && block[3] == 0 && block[4] == 0.5F && block[6] == 1 && block[8] == -0.5F && block[10] == -1 && block[12] == 0, "sample-accurate mixing");
    check(mixer.frame() == 8 && mixer.voice_count() == 0, "voice completion");
    check(!mixer.play({id, 7, 1}), "past start");
    const auto stereo = mixer.add_clip({48000, 2, {0.2F, -0.4F, 0.8F, -0.8F}});
    check(stereo != 0 && mixer.play({stereo, 8, 0.5F}), "stereo admission");
    check(mixer.render(block) && block[0] == 0.1F && block[1] == -0.2F && block[2] == 0.4F, "channel/gain mapping");
    pa::Mixer whole, split;
    pa::Clip source{48000, 1, {0.1F, 0.2F, 0.3F, 0.4F, 0.5F}};
    const auto one = whole.add_clip(source), two = split.add_clip(source);
    check(whole.play({one, 2, 1}) && split.play({two, 2, 1}), "chunk schedule");
    std::array<float, 20> a{}, b{}; check(whole.render(a), "whole render");
    check(split.render(std::span<float>(b.data(), 6)) && split.render(std::span<float>(b.data() + 6, 14)), "split render");
    check(a == b, "chunk-independent rendering");
    pa::Config bad; bad.max_voices = 0; pa::Mixer invalid_mixer(bad);
    check(!invalid_mixer.valid() && !invalid_mixer.render(block) && !pa::open_default_output(bad), "invalid configuration");
}
void runtime_tests() {
    pa::Mixer mixer; rt::Runtime runtime; pa::RuntimeAudio audio(runtime, mixer);
    const auto clip = mixer.add_clip({48000, 1, {0.5F, 0.5F}});
    check(runtime.add_system("sound", [&](const rt::TickContext& tick, rt::CommandBuffer&, std::string& error) {
        return audio.queue(tick, clip, 1, &error);
    }), "register audio system");
    check(runtime.start(), "start");
    auto r = audio.advance(2.0 / 60.0, 1);
    check(r.runtime.accepted && r.runtime.ticks_completed == 2 && r.audio_accepted, "bridged multi-tick advance");
    std::vector<float> block(1600 * 2); check(mixer.render(block), "runtime render");
    check(block[0] == 0.5F && block[1598] == 0 && block[1600] == 0.5F && block[1604] == 0, "runtime tick sample offsets");
    check(runtime.set_paused(true), "pause");
    r = audio.advance(1.0 / 60.0, 2); check(r.runtime.accepted && r.runtime.ticks_completed == 0 && mixer.voice_count() == 0, "pause emits no new events");
    r = audio.step(3); check(r.runtime.accepted && r.audio_accepted && mixer.voice_count() == 1, "single step schedules");
    const auto snapshot = runtime.scene().snapshot();
    check(runtime.restore(snapshot), "restore");
    check(!audio.step(4).audio_accepted, "restore requires audio reset");
    audio.reset(); check(mixer.voice_count() == 0 && audio.step(5).audio_accepted, "reset stops/reanchors");
    // Earlier committed ticks survive a later rejected tick in one advance.
    pa::Mixer m2; rt::Runtime r2; pa::RuntimeAudio a2(r2, m2);
    const auto c2 = m2.add_clip({48000, 1, {0.25F}});
    check(r2.add_system("queue", [&](const rt::TickContext& tick, rt::CommandBuffer&, std::string& error) { return a2.queue(tick, c2, 1, &error); }), "queue system");
    check(r2.add_system("reject second", [](const rt::TickContext& tick, rt::CommandBuffer&, std::string&) { return tick.tick != 2; }), "reject system");
    check(r2.start(), "partial start"); r = a2.advance(2.0 / 60.0, 1);
    check(!r.runtime.accepted && r.runtime.ticks_completed == 1 && r.audio_accepted && m2.voice_count() == 1, "rejected tick leaked audio");
    // Audio capacity failure is separate from an already committed scene.
    pa::Config limited; limited.max_voices = 1; pa::Mixer m3(limited); rt::Runtime r3; pa::RuntimeAudio a3(r3, m3);
    const auto c3 = m3.add_clip({48000, 1, {0.25F}});
    check(r3.add_system("two sounds", [&](const rt::TickContext& tick, rt::CommandBuffer&, std::string& error) {
        return a3.queue(tick, c3, 1, &error) && a3.queue(tick, c3, 1, &error);
    }), "capacity system");
    check(r3.start(), "capacity start"); r = a3.advance(1.0 / 60.0, 1);
    check(r.runtime.accepted && !r.audio_accepted && m3.voice_count() == 0 && r3.tick() == 1, "audio batch admission not atomic");
    // Pending budget rejection propagates through Runtime and emits nothing.
    pa::Mixer m4; rt::Runtime r4; pa::RuntimeAudio a4(r4, m4, 1); const auto c4 = m4.add_clip({48000, 1, {0.25F}});
    check(r4.add_system("overflow", [&](const rt::TickContext& tick, rt::CommandBuffer&, std::string& error) {
        return a4.queue(tick, c4, 1, &error) && a4.queue(tick, c4, 1, &error);
    }), "budget system");
    check(r4.start(), "budget start"); r = a4.advance(1.0 / 60.0, 1);
    check(!r.runtime.accepted && r.runtime.ticks_completed == 0 && m4.voice_count() == 0, "pending budget rejection");
    pa::Mixer m5; rt::Runtime r5; pa::RuntimeAudio a5(r5, m5); const auto c5 = m5.add_clip({48000, 1, {0.25F}});
    check(r5.add_system("invalid scene command", [&](const rt::TickContext& tick, rt::CommandBuffer& commands, std::string& error) {
        return a5.queue(tick, c5, 1, &error) && commands.destroy({900, 1});
    }), "scene rejection system");
    check(r5.start(), "scene rejection start"); r = a5.advance(1.0 / 60.0, 1);
    check(!r.runtime.accepted && r5.tick() == 0 && m5.voice_count() == 0, "failed scene commit leaked sound");
}
}
int main() {
    try { wave_tests(); mixer_tests(); runtime_tests(); std::cout << "Audio import, mixer and runtime regression checks passed.\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
