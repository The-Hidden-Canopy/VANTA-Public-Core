#include "vanta/input/rebind.hpp"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

using namespace vanta;
using input::ActionBinding;
using input::DeviceControlKind;
using input::Gesture;
using input::MappingSet;
namespace {
int failures = 0;
constexpr std::uint32_t kW = 0x57U, kS = 0x53U, kE = 0x45U, kEscape = 0x1BU, kShiftKey = 0x10U;
std::uint64_t g_sequence = 0;
void check(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

platform::InputEvent key(std::uint32_t code, bool down, std::uint64_t t, platform::ModifierMask modifiers = 0,
                         bool repeat = false) {
    return {.timestamp = t,
            .type = down ? platform::InputEventType::key_down : platform::InputEventType::key_up,
            .modifiers = modifiers,
            .payload = platform::KeyInput{.virtual_key = code, .repeat = repeat},
            .sequence = ++g_sequence};
}

platform::InputEvent pad_axis(std::uint32_t control, float value, std::uint64_t t, platform::DeviceId device = 1U) {
    return {.timestamp = t,
            .device = device,
            .type = platform::InputEventType::gamepad_axis,
            .payload = platform::GamepadInput{.control = control, .value = value},
            .sequence = ++g_sequence};
}

platform::InputEvent simple(platform::InputEventType type, std::uint64_t t) {
    return {.timestamp = t, .type = type, .sequence = ++g_sequence};
}

MappingSet context(std::string name, std::int32_t priority, std::vector<ActionBinding> bindings, bool modal = false) {
    MappingSet set{};
    set.name = std::move(name);
    set.priority = priority;
    set.modal = modal;
    set.bindings = std::move(bindings);
    return set;
}

ActionBinding bind(DeviceControlKind kind, std::uint32_t code, std::string action, Gesture gesture = Gesture::level) {
    ActionBinding b{};
    b.kind = kind;
    b.code = code;
    b.action = std::move(action);
    b.gesture = gesture;
    return b;
}

input::UserProfile sample_profile() {
    input::UserProfile p{};
    p.name = "profile-one";
    ActionBinding look = bind(DeviceControlKind::gamepad_axis, 2U, "scroll.x");
    look.dead_zone = 0.1F;
    look.exponent = 1.5F;
    ActionBinding save = bind(DeviceControlKind::key, kS, "save");
    save.modifiers = platform::modifier_control;
    save.chord = {{DeviceControlKind::key, kShiftKey, 0}};
    p.contexts = {context("primary", 10, {bind(DeviceControlKind::key, kW, "navigate.next"), look, save}),
                  context("secondary", 20, {bind(DeviceControlKind::gamepad_button, 3U, "activate", Gesture::tap)})};
    p.accessibility.pointer_sensitivity = 1.5F;
    p.accessibility.toggle_actions = {"pin"};
    return p;
}

void test_profile_round_trip_and_corruption_rejection() {
    std::string error;
    const input::UserProfile profile = sample_profile();
    const auto text = input::serialize_profile(profile, &error);
    check(text.has_value(), "profile serializes");
    if (!text) return;
    const auto parsed = input::parse_profile(*text, &error);
    check(parsed.has_value(), "serialized profile parses");
    check(parsed && input::serialize_profile(*parsed) == text, "round trip is byte-stable");

    check(!input::parse_profile(text->substr(0, text->size() / 2), &error), "a truncated profile is rejected");
    check(!input::parse_profile("", &error), "an empty profile is rejected");
    std::string extra = *text;
    extra.insert(1, "\"surprise\":1,");
    check(!input::parse_profile(extra, &error), "unknown top-level fields are rejected");
    std::string version = *text;
    // Whatever the writer's spacing, swap the version number for 9.
    if (const auto at = version.find("\"version\""); at != std::string::npos) {
        const auto digit = version.find_first_of("0123456789", at);
        if (digit != std::string::npos) version[digit] = '9';
    }
    check(!input::parse_profile(version, &error), "an unsupported profile version is rejected");
    check(!input::parse_profile(std::string(input::kMaxProfileBytes + 1U, ' '), &error), "an over-budget profile is rejected");

    input::UserProfile reserved = profile;
    reserved.contexts[0].name = "ui.sneaky";
    check(reserved.valid(), "caller-chosen ui.* context names are valid");
    input::UserProfile priority = profile;
    priority.contexts[0].priority = 1000;
    check(priority.valid(), "caller-chosen priorities are not engine-reserved");
    input::UserProfile bad_prefs = profile;
    bad_prefs.accessibility.pointer_sensitivity = 100.0F;
    check(!bad_prefs.valid(), "out-of-range sensitivity is rejected");
    auto maximum = profile;
    maximum.contexts.clear();
    for (std::size_t i=0; i<input::kMaxMappingContexts; ++i)
        maximum.contexts.push_back(context("caller."+std::to_string(i),static_cast<std::int32_t>(i),{}));
    check(maximum.valid() && input::parse_profile(*input::serialize_profile(maximum)).has_value(), "full declared context limit round-trips");
    maximum.contexts.push_back(context("one-too-many",0,{}));
    check(!maximum.valid(), "context limit still enforced");
    check(text->find("look_axis")==std::string::npos && text->find("haptics_gain")==std::string::npos &&
          text->find("camera_shake_scale")==std::string::npos && text->find("color_filter")==std::string::npos &&
          text->find("show_captions")==std::string::npos, "profile schema contains no product presentation fields");
}

void test_rebind_conflicts_and_capture_noise() {
    input::UserProfile p = sample_profile();
    p.contexts[0].bindings.push_back(bind(DeviceControlKind::key, kE, "interact"));
    std::string error;
    const input::BindingAddress forward{"primary", 0};

    ActionBinding to_e = p.contexts[0].bindings[0];
    to_e.code = kE;
    check(!input::rebind(p, forward, to_e, &error) && error.find("interact") != std::string::npos,
          "rebinding onto a same-context control with the same predicate is rejected naming the conflict");
    ActionBinding to_activate = p.contexts[0].bindings[0];
    to_activate.kind = DeviceControlKind::gamepad_button;
    to_activate.code = 3U;
    const auto conflicts = input::binding_conflicts(p, forward, to_activate);
    check(conflicts.size() == 1U && conflicts[0].shadowed && conflicts[0].action == "activate",
          "cross-context overlaps are reported as shadowed");
    check(input::rebind(p, forward, to_activate, &error), "a shadowed cross-context rebind is allowed");
    ActionBinding renamed = p.contexts[0].bindings[0];
    renamed.action = "something.else";
    check(!input::rebind(p, forward, renamed, &error), "a rebind cannot change the bound action");
    check(!input::rebind(p, {"primary", 99}, to_e, &error), "an out-of-range rebind target is rejected");

    input::RebindCapture capture;
    check(capture.begin(p, forward, &error) && capture.active(), "capture begins");
    check(!capture.observe(key(kW, true, 1, 0, true)), "OS key repeats are ignored");
    check(!capture.observe(key(kShiftKey, true, 2)), "bare modifier keys are ignored");
    check(!capture.observe(pad_axis(1U, 0.3F, 3)), "small axis noise is ignored");
    const auto axis = capture.observe(pad_axis(1U, -0.9F, 4));
    check(axis && axis->kind == DeviceControlKind::gamepad_axis && axis->invert && axis->gesture == Gesture::level,
          "a deliberate negative axis movement is captured inverted");
    const auto ctrl_s = capture.observe(key(kS, true, 5, platform::modifier_control));
    check(ctrl_s && ctrl_s->code == kS && ctrl_s->modifiers == platform::modifier_control && ctrl_s->device == 0,
          "a modified key is captured with its modifiers");
    check(!capture.observe(key(kEscape, true, 6)) && !capture.active(), "Escape cancels the capture");
    check(capture.begin(p, forward, &error), "capture restarts");
    check(!capture.observe(simple(platform::InputEventType::window_blur, 7)) && !capture.active(),
          "focus loss cancels the capture");
}

void test_explicit_profile_storage() {
    namespace fs = std::filesystem;
    const auto path = fs::temp_directory_path() / ("foundation-profile-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
    auto first = sample_profile();
    auto second = first;
    second.name = "second";
    bool a = false, b = false;
    std::thread left([&] { a = input::save_profile(path, first, nullptr, input::ProfileWriteMode::create_only); });
    std::thread right([&] { b = input::save_profile(path, second, nullptr, input::ProfileWriteMode::create_only); });
    left.join(); right.join();
    check(a != b, "exactly one concurrent create-only writer wins");
    const auto loaded = input::load_profile(path);
    check(loaded && loaded->name == (a ? first.name : second.name), "winner reloads intact");
    check(input::save_profile(path, second), "explicit replacement succeeds");
    check(input::load_profile(path)->name == second.name, "replacement reloads");
    check(!input::save_profile(path, first, nullptr, input::ProfileWriteMode::create_only), "create-only preserves existing data");
    { std::ofstream out(path, std::ios::binary | std::ios::trunc); out << "{"; }
    check(!input::load_profile(path), "malformed file rejected");
    check(fs::file_size(path) == 1, "failed load leaves malformed file unchanged");
    std::error_code error;
    fs::remove(path, error);
    check(!error, "test file cleanup succeeds");
}
}
int main() {
    test_profile_round_trip_and_corruption_rejection();
    test_rebind_conflicts_and_capture_noise();
    test_explicit_profile_storage();
    if (!failures) std::puts("Input profile tests passed");
    return failures ? 1 : 0;
}
