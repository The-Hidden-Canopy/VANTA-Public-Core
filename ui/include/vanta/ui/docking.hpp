#pragma once

#include "vanta/ui/primitives.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vanta::ui {

using DockNodeId = std::uint64_t;
inline constexpr DockNodeId kInvalidDockNodeId = 0;

enum class DockSplitAxis : std::uint8_t {
    horizontal,
    vertical,
};

struct DockTab {
    WidgetId widget{kInvalidWidgetId};
    std::string title{};

    [[nodiscard]] bool valid() const noexcept { return widget != kInvalidWidgetId && !title.empty() && title.size() <= 512U; }
};

enum class DockNodeKind : std::uint8_t {
    tabs,
    split,
};

struct DockNode {
    DockNodeId id{kInvalidDockNodeId};
    DockNodeId parent{kInvalidDockNodeId};
    DockNodeKind kind{DockNodeKind::tabs};
    DockSplitAxis axis{DockSplitAxis::horizontal};
    float ratio{0.5F};
    DockNodeId first{kInvalidDockNodeId};
    DockNodeId second{kInvalidDockNodeId};
    std::vector<DockTab> tabs{};
    std::size_t active_tab{0};
};

struct DockPanelRect {
    WidgetId widget{kInvalidWidgetId};
    UiRect bounds{};
    bool active{false};
};

struct DockLayoutResult {
    bool success{false};
    std::string message{};
    std::vector<DockPanelRect> panels{};

    [[nodiscard]] bool laid_out() const noexcept { return success; }
};

// An in-memory docking tree with caller-provided tab identifiers and titles.
// Persistence, rendering, and application state remain the caller's responsibility.
class DockTree {
public:
    DockTree();

    [[nodiscard]] DockNodeId root() const noexcept { return root_; }
    [[nodiscard]] const std::vector<DockNode>& nodes() const noexcept { return nodes_; }
    [[nodiscard]] const DockNode* node(DockNodeId id) const noexcept;

    [[nodiscard]] bool add_tab(DockNodeId node, DockTab tab);
    [[nodiscard]] bool set_active_tab(DockNodeId node, std::size_t index) noexcept;
    [[nodiscard]] DockNodeId split(DockNodeId node, DockSplitAxis axis, float ratio);
    [[nodiscard]] bool valid(std::string* message = nullptr) const;
    [[nodiscard]] DockLayoutResult layout(UiRect bounds) const;

private:
    [[nodiscard]] DockNode* mutable_node(DockNodeId id) noexcept;
    [[nodiscard]] DockNodeId next_id() noexcept;

    DockNodeId root_{1};
    DockNodeId next_id_{2};
    std::vector<DockNode> nodes_{};
};

} // namespace vanta::ui
