#include "vanta/public_runtime/runtime.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
namespace p=vanta::public_runtime;
void require(bool value,const char* text) { if(!value) throw std::runtime_error(text); }
void test_pause_transitions() {
    p::RuntimeConfig cfg; cfg.fixed_step_seconds=0.1; cfg.max_frame_seconds=0.5;
    p::Runtime runtime(cfg); unsigned calls=0;
    require(runtime.add_system("count",[&](const auto&,auto&,auto&) {
        ++calls;
        require(!runtime.set_paused(false),"same-state pause call is still rejected inside a callback");
        return true;
    }),"register pause regression system");
    require(runtime.start(),"start pause regression");
    for(std::uint64_t frame=1;frame<=5;++frame) {
        require(runtime.set_paused(false),"reapply playing state");
        const auto result=runtime.advance(0.02,frame);
        require(result.accepted,"advance synchronized playing state");
        require(result.ticks_completed==(frame==5?1U:0U),"same-state calls retain fractional fixed-step time");
    }
    require(calls==1 && runtime.tick()==1,"repeated playing-state updates do not starve fixed ticks");
    require(runtime.advance(0.04,6).accepted,"accumulate partial tick before pause");
    const auto alpha=runtime.interpolation_alpha();
    require(std::abs(alpha-0.4)<1.0e-8,"partial tick exists before no-op");
    require(runtime.set_paused(false) && runtime.interpolation_alpha()==alpha,"no-op preserves exact accumulator");
    require(runtime.set_paused(true) && runtime.interpolation_alpha()==0,"transition to paused clears accumulator");
    require(runtime.set_paused(true),"repeated paused state accepted");
    const auto paused=runtime.advance(0.5,7);
    require(paused.accepted && paused.ticks_completed==0 && calls==1,"paused time does not run systems");
    require(runtime.set_paused(false),"transition back to playing");
    const auto partial=runtime.advance(0.06,8);
    require(partial.accepted && partial.ticks_completed==0,"pre-pause remainder was discarded");
    require(runtime.set_paused(false),"reapply playing state after resume");
    const auto resumed=runtime.advance(0.04,9);
    require(resumed.accepted && resumed.ticks_completed==1 && calls==2,"post-resume fractional time is retained");
    require(runtime.stop() && !runtime.set_paused(false),"same-state calls still reject stopped runtime");
}
int main() {
    try {
        test_pause_transitions();
        p::RuntimeConfig cfg; cfg.fixed_step_seconds=0.1; cfg.max_frame_seconds=0.5; cfg.max_steps_per_frame=2;
        p::Runtime runtime(cfg); p::CommandBuffer create; require(create.create("moving"),"queue object");
        auto made=runtime.edit(create); require(made.accepted,"create object"); const auto id=made.created[0];
        vanta::input::Context keys; keys.name="game";
        vanta::input::Binding key; key.action="move"; key.control={vanta::input::ControlKind::key,65,0}; keys.bindings.push_back(key);
        require(runtime.add_input_context(keys),"register key mapping");
        unsigned pressed=0, released=0, calls=0;
        require(runtime.add_system("movement",[&](const p::TickContext& context,p::CommandBuffer& commands,std::string&) {
            ++calls; if(const auto* action=context.input.find("move")) {
                if(action->pressed) ++pressed; if(action->released) ++released;
                if(action->down) { auto t=context.scene.find(id)->transform; t.position.x+=static_cast<float>(context.seconds); return commands.set_transform(id,t); }
            }
            return true;
        }),"register system");
        require(!runtime.add_system("movement",[](const auto&,auto&,auto&){return true;}),"duplicate system rejected");
        require(runtime.start(),"start"); require(!runtime.start(),"double start rejected");
        require(runtime.queue_input({1,{vanta::input::ControlKind::key,65,0},vanta::input::RawEventKind::button_down,1}),"queue down");
        auto frame=runtime.advance(0.04,1); require(frame.accepted && frame.ticks_completed==0,"zero tick frame");
        frame=runtime.advance(0.16,2); require(frame.accepted && frame.ticks_completed==2 && calls==2,"two fixed steps");
        require(pressed==1 && std::abs(runtime.scene().find(id)->transform.position.x-0.2F)<1.0e-6F,"edge preserved through zero tick and not repeated");
        require(!runtime.edit(create).accepted,"live edits rejected");
        require(!runtime.advance(-1,3).accepted && !runtime.advance(std::numeric_limits<double>::infinity(),3).accepted,"bad frame times rejected");
        require(!runtime.advance(0.1,1).accepted,"backward timestamp rejected");
        require(runtime.queue_input({3,{vanta::input::ControlKind::key,65,0},vanta::input::RawEventKind::button_up,0}),"queue up");
        frame=runtime.advance(0.1,3); require(frame.accepted && released==1,"release once");
        const auto before=runtime.tick(); require(runtime.set_paused(true),"pause");
        require(runtime.advance(0.5,4).accepted && runtime.tick()==before,"paused frame does not tick");
        require(runtime.step(5).accepted && runtime.tick()==before+1,"single step");
        require(runtime.set_paused(false),"resume"); require(!runtime.step(6).accepted,"step while playing rejected");
        frame=runtime.advance(1.0,7); require(frame.accepted && frame.ticks_completed==2 && std::abs(frame.dropped_seconds-0.8)<1.0e-8,"catchup and elapsed time bounded");
        require(runtime.interpolation_alpha()<1.0e-7,"catchup remainder bounded");
        require(runtime.stop() && runtime.stop(),"stop idempotent"); require(!runtime.advance(0.1,8).accepted,"stopped update rejected");
        auto snap=runtime.scene().snapshot(); require(runtime.restore(snap) && runtime.tick()==0,"restore resets tick");
        p::Runtime rejecting(cfg); require(rejecting.edit(create).accepted,"seed failure runtime"); const auto unchanged=rejecting.scene().snapshot();
        require(rejecting.add_system("invalid",[&](const auto&,p::CommandBuffer& commands,std::string&) {
            p::Transform t; t.position={4,5,6}; require(!rejecting.stop(),"reentrant stop rejected");
            require(!rejecting.edit(create).accepted,"reentrant edit rejected");
            return commands.set_transform(id,t) && commands.destroy({900,1});
        }),"failure system"); require(rejecting.start(),"start failure runtime");
        frame=rejecting.advance(0.1,1); require(!frame.accepted && !rejecting.running() && rejecting.tick()==0 && rejecting.scene().snapshot()==unchanged,"bad tick is atomic and stops runtime");
        p::Runtime throwing(cfg); require(throwing.add_system("throws",[](const auto&,auto&,auto&)->bool {throw std::runtime_error("expected");}),"throwing system");
        require(throwing.start(),"start throwing runtime"); frame=throwing.advance(0.1,1);
        require(!frame.accepted && !throwing.running() && frame.error.find("expected")!=std::string::npos,"callback exception reported");
        p::RuntimeConfig bad_config; bad_config.fixed_step_seconds=0; p::Runtime invalid(bad_config);
        require(!invalid.valid() && !invalid.start(),"invalid runtime configuration rejected");
        std::cout<<"public runtime: all checks passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
