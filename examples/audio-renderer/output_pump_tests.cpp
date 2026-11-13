#include "support.hpp"
#include "vanta/public_audio_render/output_pump.hpp"
#include <array>
#include <functional>
#include <iostream>
#include <limits>
#include <new>
#include <optional>
#include <type_traits>

using namespace example;
namespace av=vanta::public_audio_render;
static_assert(!std::is_copy_constructible_v<av::OutputPump>);
static_assert(!std::is_move_constructible_v<av::OutputPump>);
namespace {
struct Sink final : pa::Output {
    enum class Failure { none, before_accept, after_accept, throw_after_accept, allocation_after_accept };
    Failure failure{Failure::none};
    bool reject_drain{false},throw_drain{false};
    unsigned submits{0},drains{0};
    std::vector<float> accepted;
    std::function<void()> on_submit,on_drain;
    bool submit(std::span<const float> pcm,std::string* error=nullptr) override {
        ++submits;if(error) error->clear();
        if(failure==Failure::before_accept) return false;
        accepted.insert(accepted.end(),pcm.begin(),pcm.end());
        if(on_submit) on_submit();
        if(failure==Failure::throw_after_accept) throw std::runtime_error("accepted then threw");
        if(failure==Failure::allocation_after_accept) throw std::bad_alloc();
        return failure!=Failure::after_accept;
    }
    bool drain(std::string* error=nullptr) override {
        ++drains;if(error) error->clear();if(on_drain) on_drain();
        if(throw_drain) throw std::runtime_error("completion unknown");
        return !reject_drain;
    }
};
pa::Config bounded_config() {pa::Config c;c.max_block_frames=480;return c;}
struct Fixture {
    pa::Mixer mixer{bounded_config()};Sink sink;
    std::vector<float> scratch=std::vector<float>(1024,9.0F);
    av::OutputPump pump{mixer,sink,scratch};pa::Clip clip;
    Fixture() {
        require(pa::decode_wave(wave_fixture(),clip),"decode pump WAVE fixture");
        const auto id=mixer.add_clip(clip);require(id!=0 && mixer.play({id,0,0.5F}),"admit pump voice");
    }
};
void bounded_exact_pcm() {
    Fixture f;require(f.pump.state()==av::PumpState::ready && f.pump.capacity_frames()==480,"bounded caller scratch");
    const auto result=f.pump.pump(128);
    require(result && result.first_frame==0 && result.next_frame==128 && result.mixed_frames==128 && result.output_attempted,"committed PCM range reported");
    require(f.sink.submits==1 && f.sink.accepted.size()==256 && f.mixer.frame()==128,"one exact block submitted");
    for(std::size_t i=0;i<128;++i)
        require(f.sink.accepted[i*2]==f.clip.samples[i]*0.5F && f.sink.accepted[i*2+1]==f.clip.samples[i]*0.5F,"exact imported PCM");
    for(std::size_t i=256;i<f.scratch.size();++i) require(f.scratch[i]==9.0F,"scratch tail untouched");
    const auto done=f.pump.finish();
    require(done && done.mixed_frames==0 && done.first_frame==128 && done.next_frame==128 && done.output_attempted,"drain has no hidden PCM");
    require(f.sink.drains==1 && f.pump.state()==av::PumpState::finished && f.mixer.voice_count()==1,"finish only drains submitted audio");
    require(!f.pump.finish() && !f.pump.pump(1) && !f.pump.pump(0),"finished path cannot be reused");
    require(f.sink.submits==1 && f.sink.drains==1 && f.mixer.frame()==128,"finished calls have no side effects");
}
void admission() {
    Fixture f;const auto before=f.scratch;
    require(!f.pump.pump(481) && !f.pump.pump(std::numeric_limits<std::size_t>::max()),"invalid sizes rejected before multiplication/mix");
    const auto zero=f.pump.pump(0);
    require(zero && !zero.output_attempted && zero.mixed_frames==0 && f.pump.state()==av::PumpState::ready,"zero is an open-path no-op");
    require(f.mixer.frame()==0 && f.sink.submits==0 && f.scratch==before,"admission preserves mixer and scratch");
    require(f.pump.pump(1).succeeded(),"valid request recovers after size rejection");
    pa::Config invalid;invalid.sample_rate=0;pa::Mixer bad(invalid);Sink sink;std::array<float,4> buffer{7,7,7,7};
    av::OutputPump a(bad,sink,buffer),b(f.mixer,sink,{}),c(f.mixer,sink,std::span<float>(buffer).first(3));
    for(auto* pump:{&a,&b,&c}) {
        require(pump->state()==av::PumpState::invalid && pump->capacity_frames()==0,"invalid constructor input exposed");
        require(!pump->pump(0) && !pump->pump(1) && !pump->finish(),"invalid pump never calls backend");
    }
    require(sink.submits==0 && sink.drains==0 && buffer==std::array<float,4>{7,7,7,7},"invalid storage unchanged");
}
void terminal_submission_failures() {
    for(auto failure:{Sink::Failure::before_accept,Sink::Failure::after_accept,Sink::Failure::throw_after_accept,Sink::Failure::allocation_after_accept}) {
        Fixture f;f.sink.failure=failure;bool threw=false;std::optional<av::PumpResult> result;
        try {result=f.pump.pump(480);} catch(const std::exception&) {threw=true;}
        if(result) require(!*result && result->stage==av::PumpStage::submit && result->output_attempted && result->mixed_frames==480 &&
                           result->first_frame==0 && result->next_frame==480 && !result->error.empty(),"failed submission retains committed range");
        require(threw==(failure==Sink::Failure::throw_after_accept || failure==Sink::Failure::allocation_after_accept),"backend exceptions propagate");
        require(f.pump.state()==av::PumpState::failed && f.mixer.frame()==480 && f.sink.submits==1,"failure permanently latches after PCM commit");
        const auto received=f.sink.accepted;
        require(received.size()==(failure==Sink::Failure::before_accept?0U:960U),"false does not establish acceptance");
        require(!f.pump.pump(480) && !f.pump.pump(0) && !f.pump.finish(),"failed path cannot replay or implicitly drain");
        require(f.sink.submits==1 && f.sink.drains==0 && f.sink.accepted==received && f.mixer.frame()==480,"failed calls preserve evidence");
        Sink replacement;av::OutputPump restarted(f.mixer,replacement,f.scratch);
        require(restarted.pump(480).succeeded() && restarted.finish().succeeded(),"explicit new backend starts at current cursor");
        require(replacement.accepted.size()==960 && replacement.accepted[0]==f.clip.samples[480]*0.5F &&
                f.mixer.frame()==960 && f.mixer.voice_count()==0,"replacement never replays failed block");
    }
}
void committed_runtime_audio_survives_video_retry() {
    Scene scene;scene.every_tick=true;Sink sink;std::array<float,480*2> scratch{};
    av::OutputPump pump(scene.mixer,sink,scratch);
    require(scene.runtime.start(),"start coupled output scene");check(scene.audio.advance(0.01,1));check(scene.graphics.render_current(scene.target()));
    require(pump.pump(480).succeeded(),"committed sound reaches output");
    require(scene.renderer.erase_mesh(1),"remove presentation mesh");
    require(!scene.graphics.render_current(scene.target()),"presentation fails without another tick");
    require(scene.renderer.put_mesh(1,triangle()).succeeded(),"repair presentation mesh");check(scene.graphics.render_current(scene.target()));
    require(scene.runtime.tick()==1 && scene.mixer.frame()==480 && sink.submits==1,"video recovery cannot advance or resubmit PCM");
    require(pump.pump(480).succeeded() && pump.finish().succeeded(),"remaining committed voice delivered");
    require(scene.runtime.tick()==1 && scene.mixer.frame()==960 && scene.mixer.voice_count()==0 &&
            sink.accepted.size()==1920 && sink.submits==2 && sink.drains==1 && energy(sink.accepted)>0,"complete output without reticking");
}
void drain_failures() {
    for(bool throws:{false,true}) {
        Fixture f;require(f.pump.pump(128).succeeded(),"submit before drain failure");
        f.sink.reject_drain=!throws;f.sink.throw_drain=throws;bool threw=false;std::optional<av::PumpResult> result;
        try {result=f.pump.finish();} catch(const std::runtime_error&) {threw=true;}
        if(result) require(!*result && result->stage==av::PumpStage::drain && result->output_attempted && result->mixed_frames==0,"drain failure has no PCM rollback");
        require(threw==throws && f.pump.state()==av::PumpState::failed,"drain failure latched");
        require(!f.pump.finish() && !f.pump.pump(1) && f.sink.drains==1 && f.sink.submits==1 && f.mixer.frame()==128,"drain never retried");
    }
}
void reentry_and_ownership() {
    Fixture f;unsigned callbacks=0;
    const auto nested=[&] {
        ++callbacks;const auto frame=f.mixer.frame();
        require(!f.pump.pump(0) && !f.pump.pump(1) && !f.pump.finish(),"backend reentry rejected");
        require(f.mixer.frame()==frame,"reentry does not mix");
    };
    f.sink.on_submit=nested;f.sink.on_drain=nested;
    require(f.pump.pump(128).succeeded() && f.pump.finish().succeeded() && callbacks==2,"reentry does not poison valid outer calls");
    for(bool finish:{false,true}) {
        Fixture external;std::array<float,2> stolen{};require(external.mixer.render(stolen),"external PCM render");
        const auto result=finish?external.pump.finish():external.pump.pump(0);
        require(!result && !result.output_attempted && external.pump.state()==av::PumpState::failed &&
                external.sink.submits==0 && external.sink.drains==0,"external cursor ownership loss terminally rejected");
    }
    for(bool drain:{false,true}) {
        Fixture malicious;std::array<float,2> stolen{};
        const auto mutate=[&] {require(malicious.mixer.render(stolen),"test backend advanced Mixer");};
        if(drain) malicious.sink.on_drain=mutate;else malicious.sink.on_submit=mutate;
        const auto result=drain?malicious.pump.finish():malicious.pump.pump(128);
        require(!result && result.output_attempted && malicious.pump.state()==av::PumpState::failed,"post-callback cursor mutation detected");
        require(result.next_frame==(drain?0U:128U) && malicious.mixer.frame()==result.next_frame+1,"result separates own commit from backend mutation");
        require(!malicious.pump.pump(1) && !malicious.pump.finish(),"ownership loss cannot restart output");
    }
}
}
int main() {
    try {bounded_exact_pcm();admission();terminal_submission_failures();committed_runtime_audio_survives_video_retry();drain_failures();reentry_and_ownership();
        std::cout<<"Bounded output pump: exact PCM, fail-closed submission, drain, ownership and reentry checks passed.\n";return 0;}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
