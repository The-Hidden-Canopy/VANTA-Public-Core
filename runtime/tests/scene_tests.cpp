#include "vanta/public_runtime/scene.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace p=vanta::public_runtime;
void require(bool value,const char* text) { if(!value) throw std::runtime_error(text); }
int main() {
    try {
        p::Scene scene;
        p::CommandBuffer make;
        p::Transform root; root.position={1,2,3}; root.scale={2,3,4};
        require(make.create("parent",root),"queue parent");
        auto result=scene.apply(make); require(result.accepted && result.created.size()==1,"create parent");
        const auto parent=result.created[0];
        p::CommandBuffer child_commands;
        p::Transform child; child.position={1,1,1};
        require(child_commands.create("child",child,parent,p::MeshInstance{7,{0.2F,0.4F,0.6F,1}}),"queue child");
        result=scene.apply(child_commands); require(result.accepted,"create child"); const auto id=result.created[0];
        const auto view=scene.frame_view(); require(view.instances.size()==1,"only mesh nodes extracted");
        const auto& m=view.instances[0].world_matrix.elements;
        require(m[3]==3 && m[7]==5 && m[11]==7,"parent TRS composed");
        require(view.instances[0].mesh.mesh_id==7 && view.revision==scene.revision(),"mesh and revision extracted");
        const auto original=scene.snapshot();
        p::CommandBuffer cycle; require(cycle.set_parent(parent,id),"queue cycle");
        require(!scene.apply(cycle).accepted && scene.snapshot()==original,"cycle rejected atomically");
        p::CommandBuffer dead_parent; require(dead_parent.destroy(parent),"queue parent destroy");
        require(!scene.apply(dead_parent).accepted && scene.snapshot()==original,"orphaning rejected atomically");
        p::CommandBuffer invalid_batch; p::Transform moved; moved.position={9,0,0};
        require(invalid_batch.set_transform(id,moved),"queue valid prefix");
        require(invalid_batch.destroy({999,1}),"queue unknown identity");
        require(!scene.apply(invalid_batch).accepted && scene.snapshot()==original,"invalid suffix rolls back valid prefix");
        p::CommandBuffer over(1); require(over.set_transform(id,moved),"queue bounded item");
        require(!over.destroy(id),"reject queue overflow");
        require(!scene.apply(over).accepted && scene.snapshot()==original,"overflow poisons entire batch");
        auto bad=original; bad.nodes.push_back(bad.nodes[0]); std::string error;
        require(!scene.restore(bad,&error) && scene.snapshot()==original && !error.empty(),"duplicate snapshot rejected");
        bad=original; bad.registry[parent.index].alive=false;
        require(!scene.restore(bad,&error) && scene.snapshot()==original,"dead snapshot identity rejected");
        bad=original; bad.nodes[1].transform.rotation={0,0,0,0};
        require(!scene.restore(bad,&error) && scene.snapshot()==original,"zero quaternion rejected");
        p::Scene restored; require(restored.restore(original,&error) && restored.snapshot()==original,"snapshot roundtrip");
        p::CommandBuffer remove; require(remove.destroy(id),"queue child delete"); require(scene.apply(remove).accepted,"delete child");
        require(!scene.alive(id) && !scene.find(id) && scene.frame_view().instances.empty(),"destroy clears node and frame");
        require(!scene.apply(remove).accepted,"dead handle rejected");
        p::CommandBuffer next; require(next.create("next"),"queue next"); auto allocated=scene.apply(next);
        require(allocated.accepted && allocated.created[0]!=id,"slots are not reused");
        require(view.instances.size()==1 && view.instances[0].world_matrix.elements==m,"copied view survives mutations");
        p::Scene tiny({2,2,8}); p::CommandBuffer two; require(two.create("a") && two.create("b"),"queue two");
        require(tiny.apply(two).accepted,"fill slot budget"); p::CommandBuffer third; require(third.create("c"),"queue third");
        require(!tiny.apply(third).accepted && tiny.size()==2,"slot budget enforced");
        p::Scene depth({4,1,8}); p::CommandBuffer one; require(one.create("a"),"queue depth root"); auto a=depth.apply(one);
        p::CommandBuffer nested; require(nested.create("b",{},a.created[0]),"queue nested");
        require(!depth.apply(nested).accepted,"depth budget enforced");
        p::Transform invalid; invalid.position.x=std::numeric_limits<float>::infinity();
        require(!invalid.valid(),"nonfinite transform rejected"); invalid={}; invalid.scale.x=0; require(!invalid.valid(),"zero scale rejected");
        require(!p::Color{1,1,1,2}.valid() && !p::MeshInstance{}.valid(),"invalid color and zero mesh rejected");
        p::Scene shear; p::CommandBuffer acommand; p::Transform nonuniform; nonuniform.scale={2,1,1};
        require(acommand.create("scale",nonuniform),"queue scale"); const auto ap=shear.apply(acommand);
        p::CommandBuffer bcommand; p::Transform rotate; rotate.rotation={0,0,std::sqrt(0.5F),std::sqrt(0.5F)};
        require(bcommand.create("rotation",rotate,ap.created[0],p::MeshInstance{1,{}}),"queue rotation");
        auto bp=shear.apply(bcommand); require(bp.accepted,"rotation accepted");
        auto sm=shear.world_matrix(bp.created[0]); require(sm && std::abs(sm->elements[1]+2)<1.0e-5F && std::abs(sm->elements[4]-1)<1.0e-5F,"full matrix multiplication preserves nonuniform parent scale");
        // Seven nested minimum scales remain representable in float; the
        // eighth underflows. Admission, editing and restore must agree with
        // the renderer instead of publishing a scene that poisons every frame.
        p::Scene small_scene; p::Transform minimum; minimum.scale={1.0e-6F,1.0e-6F,1.0e-6F};
        std::optional<vanta::core::EntityId> small_parent;
        for (int level=0; level<7; ++level) {
            p::CommandBuffer add; require(add.create("small",minimum,small_parent,p::MeshInstance{1,{}}),"queue small hierarchy");
            const auto added=small_scene.apply(add); require(added.accepted,"representable small hierarchy accepted");
            small_parent=added.created[0];
        }
        auto small_world=small_scene.world_matrix(*small_parent);
        require(small_world && small_world->elements[0]>0 && small_world->elements[5]>0 && small_world->elements[10]>0,
                "small nonzero matrices retained without arbitrary epsilon");
        const auto before_underflow=small_scene.snapshot();
        p::CommandBuffer underflow; auto moved_minimum=minimum; moved_minimum.position.x=2;
        require(underflow.set_transform(before_underflow.nodes[0].entity,moved_minimum),"queue valid prefix before underflow");
        require(underflow.create("underflow",minimum,small_parent,p::MeshInstance{1,{}}),"queue underflow child");
        const auto refused=small_scene.apply(underflow);
        require(!refused.accepted && refused.created.empty() && small_scene.snapshot()==before_underflow,
                "underflow creation rejects entire batch without changing scene or revision");
        p::CommandBuffer representable_leaf; require(representable_leaf.create("leaf",{},small_parent,p::MeshInstance{1,{}}),"queue representable leaf");
        const auto leaf_result=small_scene.apply(representable_leaf); require(leaf_result.accepted,"unit leaf remains representable");
        const auto leaf_id=leaf_result.created[0]; const auto before_edit=small_scene.snapshot();
        p::CommandBuffer shrink; require(shrink.set_transform(leaf_id,minimum),"queue underflow edit");
        require(!small_scene.apply(shrink).accepted && small_scene.snapshot()==before_edit,"underflow edit rejected atomically");
        auto underflow_snapshot=before_edit; underflow_snapshot.nodes.back().transform=minimum;
        require(!small_scene.restore(underflow_snapshot,&error) && small_scene.snapshot()==before_edit && !error.empty(),
                "underflow snapshot rejected without replacing scene");
        require(small_scene.frame_view().instances.size()==before_edit.nodes.size(),"all retained mesh nodes remain extractable");
        auto exhausted=original; exhausted.revision=std::numeric_limits<std::uint64_t>::max();
        require(restored.restore(exhausted),"restore exhausted revision"); require(!restored.apply(next).accepted,"revision overflow rejected");
        std::cout << "public scene: all checks passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}

