#include "vanta/input/rebind.hpp"
#include "vanta/project/json.hpp"

#include <array>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace vanta::input {
namespace {
using project::json::Value;
const ActionBinding* find(const UserProfile& p, const BindingAddress& a) {
    for (const auto& c : p.contexts) if (c.name == a.context)
        return a.binding < c.bindings.size() ? &c.bindings[a.binding] : nullptr;
    return nullptr;
}
bool fail(std::string* error, std::string message) { if (error) *error = std::move(message); return false; }
bool fields(const Value& value, std::initializer_list<std::string_view> names) {
    const auto* object = value.as_object();
    if (!object || object->size() != names.size()) return false;
    for (const auto name : names) if (!value.find(name)) return false;
    return true;
}
bool string(const Value& value, std::string_view key, std::string& result) {
    const auto* v = value.find(key);
    if (!v || !v->as_string() || v->as_string()->size() > 96) return false;
    result = *v->as_string(); return true;
}
template<class T> bool integer(const Value& value, std::string_view key, T& result) {
    const auto* v = value.find(key);
    const auto* text = v ? v->as_number_text() : nullptr;
    if (!text) return false;
    const auto parsed = std::from_chars(text->data(), text->data()+text->size(), result);
    return parsed.ec == std::errc{} && parsed.ptr == text->data()+text->size();
}
bool real(const Value& value, std::string_view key, float& result) {
    const auto* v = value.find(key); const auto number = v ? v->as_float() : std::nullopt;
    if (!number) return false;
    result = *number; return true;
}
bool boolean(const Value& value, std::string_view key, bool& result) {
    const auto* v = value.find(key); const auto b = v ? v->as_bool() : std::nullopt;
    if (!b) return false;
    result = *b; return true;
}
Value encode_control(ControlReference c) {
    auto v = Value::object();
    v.set("kind", Value::integer(static_cast<unsigned>(c.kind)));
    v.set("code", Value::integer(c.code)); v.set("device", Value::integer(c.device)); return v;
}
bool decode_control(const Value& v, ControlReference& c) {
    std::uint32_t kind = 0;
    if (!fields(v, {"kind","code","device"}) || !integer(v,"kind",kind) || kind > 4 ||
        !integer(v,"code",c.code) || !integer(v,"device",c.device)) return false;
    c.kind = static_cast<DeviceControlKind>(kind); return c.valid();
}

bool atomic_write(const std::filesystem::path& path, std::string_view text, std::string* error, ProfileWriteMode mode) {
    if (path.empty() || path.filename().empty()) return fail(error, "input profile path is empty");
    std::error_code ec;
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return fail(error, "cannot create input profile directory: " + ec.message());
    static std::atomic<std::uint64_t> sequence{0};
    auto temp = path;
    temp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
            "-" + std::to_string(sequence.fetch_add(1));
#ifdef _WIN32
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail(error, "cannot create input profile temporary file");
    DWORD written = 0;
    bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
              written == text.size() && FlushFileBuffers(file);
    if (!CloseHandle(file)) ok = false;
    if (ok) ok = MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH |
                             (mode == ProfileWriteMode::replace ? MOVEFILE_REPLACE_EXISTING : 0)) != 0;
#else
    const int file = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (file < 0) return fail(error, "cannot create input profile temporary file");
    bool ok = true;
    std::size_t offset = 0;
    while (offset < text.size()) {
        const auto n = ::write(file, text.data()+offset, text.size()-offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ok = false; break; }
        offset += static_cast<std::size_t>(n);
    }
    if (::fsync(file) != 0) ok = false;
    if (::close(file) != 0) ok = false;
    if (ok) {
        if (mode == ProfileWriteMode::replace) ok = ::rename(temp.c_str(), path.c_str()) == 0;
        else {
            ok = ::link(temp.c_str(), path.c_str()) == 0;
            if (ok) (void)::unlink(temp.c_str());
        }
    }
#endif
    if (!ok) {
        std::filesystem::remove(temp, ec);
        return fail(error, "input profile write/flush/replace failed; previous profile retained");
    }
    if (error) error->clear();
    return true;
}
}

std::vector<BindingConflict> binding_conflicts(const UserProfile& profile, const BindingAddress& target,
                                             const ActionBinding& replacement) {
    std::vector<BindingConflict> conflicts;
    for (const auto& c : profile.contexts) for (std::size_t i = 0; i < c.bindings.size(); ++i) {
        if (c.name == target.context && i == target.binding) continue;
        const auto& b = c.bindings[i];
        if (b.kind != replacement.kind || b.code != replacement.code ||
            (b.device && replacement.device && b.device != replacement.device)) continue;
        const bool exact_predicate = b.modifiers == replacement.modifiers &&
            std::is_permutation(b.chord.begin(),b.chord.end(),replacement.chord.begin(),replacement.chord.end());
        conflicts.push_back({{c.name,i},b.action,c.name != target.context || !exact_predicate});
    }
    return conflicts;
}

bool rebind(UserProfile& profile, const BindingAddress& target, ActionBinding replacement, std::string* error) {
    const auto* original = find(profile, target);
    if (!profile.valid(error) || !original || !replacement.valid() || replacement.action != original->action)
        return fail(error,"input rebind target or replacement is invalid");
    for (const auto& conflict : binding_conflicts(profile,target,replacement)) if (!conflict.shadowed)
        return fail(error,"input binding conflicts with " + conflict.address.context + ": " + conflict.action);
    auto candidate = profile;
    for (auto& context : candidate.contexts) if (context.name == target.context)
        context.bindings[target.binding] = std::move(replacement);
    if (!candidate.valid(error)) return false;
    profile = std::move(candidate);
    return true;
}

bool RebindCapture::begin(const UserProfile& profile, BindingAddress target, std::string* error) {
    cancel();
    const auto* binding = find(profile,target);
    if (!profile.valid(error) || !binding) return fail(error,"input capture target is invalid");
    original_ = *binding; target_ = std::move(target); return true;
}

std::optional<ActionBinding> RebindCapture::observe(const platform::InputEvent& event) {
    if (!active()) return std::nullopt;
    if (event.type == platform::InputEventType::window_blur) { cancel(); return std::nullopt; }
    auto candidate = original_;
    candidate.modifiers = event.modifiers;
    candidate.chord.clear();
    if (event.type == platform::InputEventType::key_down) {
        const auto* key = std::get_if<platform::KeyInput>(&event.payload);
        if (!key || key->repeat) return std::nullopt;
        if (key->virtual_key == 0x1B) { cancel(); return std::nullopt; }
        if (key->virtual_key == 0x10 || key->virtual_key == 0x11 || key->virtual_key == 0x12 ||
            (key->virtual_key >= 0xA0 && key->virtual_key <= 0xA5)) return std::nullopt;
        candidate.kind = DeviceControlKind::key; candidate.code = key->virtual_key;
    } else if (event.type == platform::InputEventType::pointer_down) {
        const auto* pointer = std::get_if<platform::PointerInput>(&event.payload);
        if (!pointer) return std::nullopt;
        candidate.kind = DeviceControlKind::pointer_button; candidate.code = pointer->button;
    } else if (event.type == platform::InputEventType::gamepad_button || event.type == platform::InputEventType::gamepad_axis) {
        const auto* pad = std::get_if<platform::GamepadInput>(&event.payload);
        if (!pad || !std::isfinite(pad->value) || (event.type == platform::InputEventType::gamepad_button ? !pad->pressed : std::fabs(pad->value) < 0.6F)) return std::nullopt;
        candidate.kind = event.type == platform::InputEventType::gamepad_button ? DeviceControlKind::gamepad_button : DeviceControlKind::gamepad_axis;
        candidate.code = pad->control;
        candidate.device = original_.device ? event.device : 0;
        if (candidate.kind == DeviceControlKind::gamepad_axis) { candidate.gesture = Gesture::level; candidate.invert = pad->value < 0; }
    } else return std::nullopt;
    if (candidate.kind != DeviceControlKind::gamepad_axis && candidate.kind != DeviceControlKind::gamepad_button) candidate.device = 0;
    if (!candidate.valid()) return std::nullopt;
    return candidate;
}

std::optional<std::string> serialize_profile(const UserProfile& profile, std::string* error) {
    if (!profile.valid(error)) return std::nullopt;
    auto root = Value::object();
    root.set("version",Value::integer(profile.version)); root.set("name",Value::string(profile.name));
    auto contexts = Value::array();
    for (const auto& c : profile.contexts) {
        auto context = Value::object(); context.set("name",Value::string(c.name));
        context.set("priority",Value::number_text(std::to_string(c.priority))); context.set("modal",Value::boolean(c.modal));
        auto bindings = Value::array();
        for (const auto& b : c.bindings) {
            auto binding = Value::object();
            binding.set("control",encode_control({b.kind,b.code,b.device})); binding.set("action",Value::string(b.action));
            binding.set("scale",*Value::real(b.scale)); binding.set("threshold",*Value::real(b.axis_threshold));
            binding.set("gesture",Value::integer(static_cast<unsigned>(b.gesture))); binding.set("modifiers",Value::integer(b.modifiers));
            auto chord = Value::array(); for (const auto& control : b.chord) chord.push_back(encode_control(control));
            binding.set("chord",std::move(chord)); binding.set("dead_zone",*Value::real(b.dead_zone));
            binding.set("saturation",*Value::real(b.saturation)); binding.set("exponent",*Value::real(b.exponent));
            binding.set("invert",Value::boolean(b.invert));
            binding.set("tap_ns",Value::integer(b.tap_ns)); binding.set("hold_ns",Value::integer(b.hold_ns));
            binding.set("double_tap_ns",Value::integer(b.double_tap_ns)); bindings.push_back(std::move(binding));
        }
        context.set("bindings",std::move(bindings)); contexts.push_back(std::move(context));
    }
    root.set("contexts",std::move(contexts));
    auto preferences = Value::object(); const auto& p = profile.accessibility;
    preferences.set("pointer_sensitivity",*Value::real(p.pointer_sensitivity));
    preferences.set("gamepad_sensitivity",*Value::real(p.gamepad_sensitivity));
    auto toggles = Value::array(); for (const auto& action : p.toggle_actions) toggles.push_back(Value::string(action));
    preferences.set("toggle_actions",std::move(toggles)); root.set("accessibility",std::move(preferences));
    auto text = project::json::write(root);
    if (text.size() > kMaxProfileBytes) { fail(error,"encoded input profile exceeds byte budget"); return std::nullopt; }
    return text;
}

std::optional<UserProfile> parse_profile(std::string_view text, std::string* error) {
    const auto bad = [&]() -> std::optional<UserProfile> { fail(error,"invalid, unsupported, or over-budget input profile"); return std::nullopt; };
    if (text.empty() || text.size() > kMaxProfileBytes) return bad();
    const auto parsed = project::json::parse(text);
    if (!parsed.value || !fields(*parsed.value,{"version","name","contexts","accessibility"})) return bad();
    const auto& root = *parsed.value; UserProfile profile;
    if (!integer(root,"version",profile.version) || !string(root,"name",profile.name)) return bad();
    const auto* contexts = root.find("contexts")->as_array();
    if (!contexts || contexts->empty() || contexts->size() > kMaxMappingContexts) return bad();
    for (const auto& c : *contexts) {
        MappingSet context;
        if (!fields(c,{"name","priority","modal","bindings"}) || !string(c,"name",context.name) ||
            !integer(c,"priority",context.priority) || !boolean(c,"modal",context.modal)) return bad();
        const auto* bindings = c.find("bindings")->as_array();
        if (!bindings || bindings->size() > kMaxMappingBindings) return bad();
        for (const auto& b : *bindings) {
            ActionBinding binding; ControlReference control; std::uint32_t gesture = 0;
            if (!fields(b,{"control","action","scale","threshold","gesture","modifiers","chord","dead_zone","saturation","exponent","invert","tap_ns","hold_ns","double_tap_ns"}) ||
                !decode_control(*b.find("control"),control) || !string(b,"action",binding.action) ||
                !real(b,"scale",binding.scale) || !real(b,"threshold",binding.axis_threshold) ||
                !integer(b,"gesture",gesture) || gesture > 4 || !integer(b,"modifiers",binding.modifiers) ||
                !real(b,"dead_zone",binding.dead_zone) || !real(b,"saturation",binding.saturation) ||
                !real(b,"exponent",binding.exponent) || !boolean(b,"invert",binding.invert) ||
                !integer(b,"tap_ns",binding.tap_ns) ||
                !integer(b,"hold_ns",binding.hold_ns) || !integer(b,"double_tap_ns",binding.double_tap_ns)) return bad();
            binding.kind = control.kind; binding.code = control.code; binding.device = control.device;
            binding.gesture = static_cast<Gesture>(gesture);
            const auto* chord = b.find("chord")->as_array(); if (!chord || chord->size() > 4) return bad();
            for (const auto& item : *chord) { ControlReference key; if (!decode_control(item,key)) return bad(); binding.chord.push_back(key); }
            context.bindings.push_back(std::move(binding));
        }
        profile.contexts.push_back(std::move(context));
    }
    auto& p = profile.accessibility; const auto& prefs = *root.find("accessibility");
    if (!fields(prefs,{"pointer_sensitivity","gamepad_sensitivity","toggle_actions"}) ||
        !real(prefs,"pointer_sensitivity",p.pointer_sensitivity) || !real(prefs,"gamepad_sensitivity",p.gamepad_sensitivity)) return bad();
    const auto* toggles = prefs.find("toggle_actions")->as_array(); if (!toggles || toggles->size() > kMaxMappingBindings) return bad();
    for (const auto& action : *toggles) { if (!action.as_string() || action.as_string()->size() > 96) return bad(); p.toggle_actions.push_back(*action.as_string()); }
    if (!profile.valid(error)) return std::nullopt;
    return profile;
}

std::optional<UserProfile> load_profile(const std::filesystem::path& path, std::string* error) {
    std::ifstream stream(path,std::ios::binary);
    if (!stream) { fail(error,"cannot open input profile"); return std::nullopt; }
    std::string text; std::array<char,4096> buffer{};
    while (stream) {
        stream.read(buffer.data(),buffer.size());
        const auto size = static_cast<std::size_t>(stream.gcount());
        if (size > kMaxProfileBytes-text.size()) { fail(error,"input profile exceeds byte budget"); return std::nullopt; }
        text.append(buffer.data(),size);
    }
    if (!stream.eof()) { fail(error,"input profile read failed"); return std::nullopt; }
    return parse_profile(text,error);
}

bool save_profile(const std::filesystem::path& path, const UserProfile& profile, std::string* error, ProfileWriteMode mode) {
    if (mode != ProfileWriteMode::replace && mode != ProfileWriteMode::create_only) return fail(error,"invalid profile write mode");
    const auto text = serialize_profile(profile,error); return text && atomic_write(path,*text,error,mode);
}

} // namespace vanta::input
