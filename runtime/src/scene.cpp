#include "vanta/public_runtime/scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace vanta::public_runtime {
namespace {
bool fail(std::string* error, std::string text) {
    if (error) *error = std::move(text);
    return false;
}
bool in_range(float value, float low, float high) noexcept {
    return std::isfinite(value) && value >= low && value <= high;
}
bool name_valid(const std::string& name, std::size_t limit) {
    return name.size() <= limit && name.find('\0') == std::string::npos;
}
Mat4 matrix(const Transform& t) {
    // Compute normalization in double precision, then form R*S explicitly.
    const auto& q = t.rotation;
    const double n = std::sqrt(double(q.x)*q.x + double(q.y)*q.y + double(q.z)*q.z + double(q.w)*q.w);
    const double x=q.x/n, y=q.y/n, z=q.z/n, w=q.w/n;
    Mat4 out;
    out.elements = {
        float((1-2*(y*y+z*z))*t.scale.x), float(2*(x*y-z*w)*t.scale.y), float(2*(x*z+y*w)*t.scale.z), t.position.x,
        float(2*(x*y+z*w)*t.scale.x), float((1-2*(x*x+z*z))*t.scale.y), float(2*(y*z-x*w)*t.scale.z), t.position.y,
        float(2*(x*z-y*w)*t.scale.x), float(2*(y*z+x*w)*t.scale.y), float((1-2*(x*x+y*y))*t.scale.z), t.position.z,
        0,0,0,1
    };
    return out;
}
bool nonsingular(const Mat4& matrix) {
    // Test the composed FP32 values, not the ideal product of local scales.
    // This matches the public renderer's double-precision normal-matrix
    // determinant. Exact zero rejects float underflow and rank loss without
    // imposing an arbitrary epsilon that would reject small valid scenes.
    const auto& m=matrix.elements;
    const double a=m[0], b=m[1], c=m[2], d=m[4], e=m[5], f=m[6], g=m[8], h=m[9], i=m[10];
    const double determinant=a*(e*i-f*h)+b*(f*g-d*i)+c*(d*h-e*g);
    return std::isfinite(determinant) && determinant != 0.0;
}
std::optional<Mat4> multiply(const Mat4& a, const Mat4& b) {
    Mat4 out;
    for (std::size_t r=0; r<4; ++r) for (std::size_t c=0; c<4; ++c) {
        double sum=0;
        for (std::size_t k=0; k<4; ++k) sum += double(a.elements[r*4+k])*b.elements[k*4+c];
        // A conservative public numerical envelope, not a large-world system.
        if (!std::isfinite(sum) || std::abs(sum) > 1.0e30) return {};
        out.elements[r*4+c] = static_cast<float>(sum);
    }
    if (!nonsingular(out)) return {};
    return out;
}
}

bool Color::valid() const noexcept {
    return in_range(r,0,1) && in_range(g,0,1) && in_range(b,0,1) && in_range(a,0,1);
}
bool Transform::valid() const noexcept {
    if (!in_range(position.x,-1.0e6F,1.0e6F) || !in_range(position.y,-1.0e6F,1.0e6F) ||
        !in_range(position.z,-1.0e6F,1.0e6F) || !in_range(scale.x,1.0e-6F,1.0e4F) ||
        !in_range(scale.y,1.0e-6F,1.0e4F) || !in_range(scale.z,1.0e-6F,1.0e4F) || !rotation.finite()) return false;
    const double length = double(rotation.x)*rotation.x + double(rotation.y)*rotation.y +
                          double(rotation.z)*rotation.z + double(rotation.w)*rotation.w;
    return std::isfinite(length) && length > 1.0e-8 && length <= 1.0e12;
}
bool Mat4::finite() const noexcept {
    return std::all_of(elements.begin(),elements.end(),[](float x){ return std::isfinite(x); });
}
bool MeshInstance::valid() const noexcept { return mesh_id != 0 && color.valid(); }
bool SceneLimits::valid() const noexcept {
    return max_entity_slots > 0 && max_entity_slots <= 65536 && max_hierarchy_depth > 0 &&
           max_hierarchy_depth <= 256 && max_name_bytes > 0 && max_name_bytes <= 1024;
}
CommandBuffer::CommandBuffer(std::size_t limit) noexcept : limit_(limit) {
    rejected_ = limit == 0 || limit > kMaxCommandsPerBatch;
}
bool CommandBuffer::push(Command command) {
    if (rejected_ || commands_.size() >= limit_) { rejected_=true; return false; }
    commands_.push_back(std::move(command));
    return true;
}
bool CommandBuffer::create(std::string name, Transform transform,
                           std::optional<core::EntityId> parent, std::optional<MeshInstance> mesh) {
    Command c; c.kind=CommandKind::create; c.name=std::move(name); c.transform=transform; c.parent=parent; c.mesh=mesh;
    return push(std::move(c));
}
bool CommandBuffer::destroy(core::EntityId entity) {
    Command c; c.kind=CommandKind::destroy; c.entity=entity; return push(std::move(c));
}
bool CommandBuffer::set_transform(core::EntityId entity, Transform transform) {
    Command c; c.kind=CommandKind::transform; c.entity=entity; c.transform=transform; return push(std::move(c));
}
bool CommandBuffer::set_parent(core::EntityId entity, std::optional<core::EntityId> parent) {
    Command c; c.kind=CommandKind::parent; c.entity=entity; c.parent=parent; return push(std::move(c));
}
bool CommandBuffer::set_mesh(core::EntityId entity, std::optional<MeshInstance> mesh) {
    Command c; c.kind=CommandKind::mesh; c.entity=entity; c.mesh=mesh; return push(std::move(c));
}
Scene::Scene(SceneLimits limits) : limits_(limits) {}
bool Scene::alive(core::EntityId entity) const noexcept { return registry_.matches(entity); }
const Node* Scene::find(core::EntityId entity) const noexcept {
    return alive(entity) ? nodes_.get(entity) : nullptr;
}
std::optional<Mat4> Scene::world_matrix(core::EntityId entity) const {
    if (!valid()) return {};
    const Node* node=find(entity);
    if (!node) return {};
    Mat4 out=matrix(node->transform);
    if (!out.finite() || !nonsingular(out)) return {};
    std::size_t depth=1;
    while (node->parent) {
        if (++depth > limits_.max_hierarchy_depth) return {};
        node=find(*node->parent);
        if (!node) return {};
        const auto product=multiply(matrix(node->transform),out);
        if (!product) return {};
        out=*product;
    }
    return out.finite() ? std::optional<Mat4>{out} : std::nullopt;
}
FrameView Scene::frame_view() const {
    FrameView out; out.revision=revision_;
    for (const auto& entry : nodes_.entries()) {
        if (!entry.value.mesh) continue;
        const auto world=world_matrix(entry.entity);
        if (world) out.instances.push_back({entry.entity,*world,*entry.value.mesh});
    }
    return out;
}
SceneSnapshot Scene::snapshot() const {
    SceneSnapshot out; out.revision=revision_; out.registry=registry_.records();
    out.nodes.reserve(nodes_.entries().size());
    for (const auto& entry : nodes_.entries()) out.nodes.push_back(entry.value);
    return out;
}
bool Scene::validate(std::string& error) const {
    if (!valid() || revision_ == 0 || registry_.records().size() > limits_.max_entity_slots)
        return fail(&error,"invalid scene limits, revision or entity slot budget");
    std::size_t live=0;
    for (const auto& record : registry_.records()) if (record.alive) ++live;
    if (live != nodes_.entries().size()) return fail(&error,"entity registry and node storage disagree");
    for (const auto& entry : nodes_.entries()) {
        const auto& n=entry.value;
        if (n.entity != entry.entity || !alive(n.entity)) return fail(&error,"node refers to a dead or mismatched entity");
        if (!name_valid(n.name,limits_.max_name_bytes) || !n.transform.valid() || (n.mesh && !n.mesh->valid()))
            return fail(&error,"invalid node name, transform or mesh");
        if (n.parent && (!alive(*n.parent) || *n.parent == n.entity)) return fail(&error,"invalid parent identity");
        if (!world_matrix(n.entity)) return fail(&error,"hierarchy cycle, depth limit or nonrepresentable world matrix");
    }
    return true;
}
bool Scene::execute(const Command& command, SceneResult& result) {
    if (command.kind == CommandKind::create) {
        if (registry_.records().size() >= limits_.max_entity_slots) return fail(&result.error,"entity slot budget exhausted");
        if (!name_valid(command.name,limits_.max_name_bytes) || !command.transform.valid() ||
            (command.mesh && !command.mesh->valid()) || (command.parent && !alive(*command.parent)))
            return fail(&result.error,"invalid create command");
        const auto entity=registry_.create();
        if (!entity.valid()) return fail(&result.error,"entity allocation failed");
        Node n{entity,command.name,command.transform,command.parent,command.mesh};
        if (!nodes_.set(entity,n)) return fail(&result.error,"node storage rejected identity");
        result.created.push_back(entity);
        return true;
    }
    if (!alive(command.entity)) return fail(&result.error,"command refers to a dead or unknown entity");
    Node* node=nodes_.get_mut(command.entity);
    if (!node) return fail(&result.error,"node storage missing live entity");
    switch (command.kind) {
    case CommandKind::destroy:
        if (!registry_.destroy(command.entity) || !nodes_.erase(command.entity)) return fail(&result.error,"destroy failed");
        return true;
    case CommandKind::transform:
        if (!command.transform.valid()) return fail(&result.error,"invalid transform");
        node->transform=command.transform; return true;
    case CommandKind::parent:
        if (command.parent && !alive(*command.parent)) return fail(&result.error,"parent refers to a dead or unknown entity");
        node->parent=command.parent; return true;
    case CommandKind::mesh:
        if (command.mesh && !command.mesh->valid()) return fail(&result.error,"invalid mesh reference or color");
        node->mesh=command.mesh; return true;
    default: return fail(&result.error,"unknown scene command");
    }
}
SceneResult Scene::apply(const CommandBuffer& commands) {
    if (!commands.valid()) return {false,"command buffer limit was exceeded",{}};
    return apply(commands.commands());
}
SceneResult Scene::apply(std::span<const Command> commands) {
    SceneResult out;
    if (!valid() || commands.size() > kMaxCommandsPerBatch) { out.error="invalid scene or command count"; return out; }
    if (commands.empty()) { out.accepted=true; return out; }
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) { out.error="scene revision exhausted"; return out; }
    Scene candidate=*this;
    for (const auto& c : commands) {
        // Existing-entity references belong to the scene at batch entry. A
        // caller cannot guess and address an ID allocated earlier in this batch.
        if ((c.kind != CommandKind::create && !alive(c.entity)) ||
            ((c.kind == CommandKind::create || c.kind == CommandKind::parent) && c.parent && !alive(*c.parent))) {
            out.error="command references an entity absent at batch entry";
            out.created.clear(); return out;
        }
        if (!candidate.execute(c,out)) { out.created.clear(); return out; }
    }
    if (!candidate.validate(out.error)) { out.created.clear(); return out; }
    candidate.revision_=revision_+1;
    *this=std::move(candidate);
    out.accepted=true;
    return out;
}
bool Scene::restore(const SceneSnapshot& snapshot, std::string* error) {
    if (error) error->clear();
    if (!valid() || snapshot.registry.size() > limits_.max_entity_slots || snapshot.nodes.size() > limits_.max_entity_slots)
        return fail(error,"snapshot exceeds scene limits");
    // Reject oversized/invalid strings and values before making owned copies.
    for (const auto& node : snapshot.nodes) {
        if (!name_valid(node.name,limits_.max_name_bytes) || !node.transform.valid() || (node.mesh && !node.mesh->valid()))
            return fail(error,"invalid snapshot node values");
    }
    Scene candidate(limits_); candidate.revision_=snapshot.revision;
    if (!candidate.registry_.restore(snapshot.registry)) return fail(error,"invalid snapshot registry");
    std::vector<world::ComponentStore<Node>::Entry> entries;
    entries.reserve(snapshot.nodes.size());
    for (const auto& node : snapshot.nodes) entries.push_back({node.entity,node});
    if (!candidate.nodes_.restore(std::move(entries))) return fail(error,"duplicate or invalid snapshot node identity");
    std::string diagnostic;
    if (!candidate.validate(diagnostic)) return fail(error,std::move(diagnostic));
    *this=std::move(candidate);
    return true;
}
} // namespace vanta::public_runtime


