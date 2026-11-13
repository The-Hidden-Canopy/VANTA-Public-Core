#include "vanta/ui/docking.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace vanta::ui {

namespace {

void set_error(std::string* message, const char* value) {
    if (message != nullptr) *message = value;
}

[[nodiscard]] const DockNode* find_node(const std::vector<DockNode>& nodes, DockNodeId id) noexcept {
    for (const DockNode& node : nodes) {
        if (node.id == id) return &node;
    }
    return nullptr;
}

void layout_node(const std::vector<DockNode>& nodes, DockNodeId id, UiRect bounds, std::size_t depth,
                 std::vector<DockPanelRect>& panels) {
    if (depth > nodes.size()) return;
    const DockNode* node = find_node(nodes, id);
    if (node == nullptr) return;
    if (node->kind == DockNodeKind::tabs) {
        for (std::size_t index = 0; index < node->tabs.size(); ++index) {
            panels.push_back({node->tabs[index].widget, bounds, index == node->active_tab});
        }
        return;
    }
    const float ratio = node->ratio; // Already validated; preserve the caller's layout choice.
    if (node->axis == DockSplitAxis::horizontal) {
        const float first_width = bounds.width * ratio;
        layout_node(nodes, node->first, {bounds.x, bounds.y, first_width, bounds.height}, depth + 1U, panels);
        layout_node(nodes, node->second,
                    {bounds.x + first_width, bounds.y, std::max(0.0F, bounds.width - first_width), bounds.height},
                    depth + 1U, panels);
    } else {
        const float first_height = bounds.height * ratio;
        layout_node(nodes, node->first, {bounds.x, bounds.y, bounds.width, first_height}, depth + 1U, panels);
        layout_node(nodes, node->second,
                    {bounds.x, bounds.y + first_height, bounds.width, std::max(0.0F, bounds.height - first_height)},
                    depth + 1U, panels);
    }
}

} // namespace

DockTree::DockTree() { nodes_.push_back({root_, kInvalidDockNodeId, DockNodeKind::tabs, DockSplitAxis::horizontal,
                                         0.5F, kInvalidDockNodeId, kInvalidDockNodeId, {}, 0U}); }

const DockNode* DockTree::node(DockNodeId id) const noexcept { return find_node(nodes_, id); }

DockNode* DockTree::mutable_node(DockNodeId id) noexcept {
    for (DockNode& node : nodes_) {
        if (node.id == id) return &node;
    }
    return nullptr;
}

DockNodeId DockTree::next_id() noexcept {
    while (next_id_ == kInvalidDockNodeId || node(next_id_) != nullptr) ++next_id_;
    return next_id_++;
}

bool DockTree::add_tab(DockNodeId node_id, DockTab tab) {
    if (!tab.valid()) return false;
    DockNode* target = mutable_node(node_id);
    if (target == nullptr || target->kind != DockNodeKind::tabs) return false;
    for (const DockTab& existing : target->tabs) {
        if (existing.widget == tab.widget) return false;
    }
    target->tabs.push_back(std::move(tab));
    return true;
}

bool DockTree::set_active_tab(DockNodeId node_id, std::size_t index) noexcept {
    DockNode* target = mutable_node(node_id);
    if (target == nullptr || target->kind != DockNodeKind::tabs || index >= target->tabs.size()) return false;
    target->active_tab = index;
    return true;
}

DockNodeId DockTree::split(DockNodeId node_id, DockSplitAxis axis, float ratio) {
    if (!std::isfinite(ratio) || ratio <= 0.0F || ratio >= 1.0F) return kInvalidDockNodeId;
    DockNode* target = mutable_node(node_id);
    if (target == nullptr || target->kind != DockNodeKind::tabs) return kInvalidDockNodeId;

    const DockNodeId first_id = next_id();
    const DockNodeId second_id = next_id();
    DockNode first{first_id, node_id, DockNodeKind::tabs, DockSplitAxis::horizontal, 0.5F,
                   kInvalidDockNodeId, kInvalidDockNodeId, std::move(target->tabs), target->active_tab};
    DockNode second{second_id, node_id, DockNodeKind::tabs, DockSplitAxis::horizontal, 0.5F,
                   kInvalidDockNodeId, kInvalidDockNodeId, {}, 0U};
    target->kind = DockNodeKind::split;
    target->axis = axis;
    target->ratio = ratio;
    target->first = first_id;
    target->second = second_id;
    target->tabs.clear();
    target->active_tab = 0;
    nodes_.push_back(std::move(first));
    nodes_.push_back(std::move(second));
    return second_id;
}

bool DockTree::valid(std::string* message) const {
    if (root_ == kInvalidDockNodeId || node(root_) == nullptr || nodes_.empty()) {
        set_error(message, "dock tree has no valid root");
        return false;
    }
    for (const DockNode& candidate : nodes_) {
        if (candidate.id == kInvalidDockNodeId || !std::isfinite(candidate.ratio) || candidate.ratio <= 0.0F ||
            candidate.ratio >= 1.0F) {
            set_error(message, "dock node has an invalid identity or ratio");
            return false;
        }
        if (candidate.kind == DockNodeKind::tabs) {
            if (candidate.active_tab >= candidate.tabs.size() && !candidate.tabs.empty()) {
                set_error(message, "dock tabs active index is outside its tab list");
                return false;
            }
            for (const DockTab& tab : candidate.tabs) {
                if (!tab.valid()) {
                    set_error(message, "dock tab is invalid");
                    return false;
                }
            }
        } else if (candidate.first == kInvalidDockNodeId || candidate.second == kInvalidDockNodeId ||
                   candidate.first == candidate.second || node(candidate.first) == nullptr ||
                   node(candidate.second) == nullptr || node(candidate.first)->parent != candidate.id ||
                   node(candidate.second)->parent != candidate.id) {
            set_error(message, "dock split does not reference two valid children");
            return false;
        }
    }

    std::vector<DockNodeId> visited;
    const std::function<bool(DockNodeId)> visit = [&](DockNodeId id) {
        if (std::find(visited.begin(), visited.end(), id) != visited.end()) return false;
        const DockNode* candidate = node(id);
        if (candidate == nullptr) return false;
        visited.push_back(id);
        if (candidate->kind == DockNodeKind::split) return visit(candidate->first) && visit(candidate->second);
        return true;
    };
    if (!visit(root_) || visited.size() != nodes_.size()) {
        set_error(message, "dock tree contains an unreachable node or cycle");
        return false;
    }
    return true;
}

DockLayoutResult DockTree::layout(UiRect bounds) const {
    DockLayoutResult result{};
    if (!bounds.valid()) {
        result.message = "dock layout requires finite bounds";
        return result;
    }
    if (!valid(&result.message)) return result;
    layout_node(nodes_, root_, bounds, 0U, result.panels);
    result.success = true;
    return result;
}

} // namespace vanta::ui
