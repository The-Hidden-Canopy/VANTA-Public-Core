#include "support.hpp"
#include <algorithm>
#include <iostream>

using namespace example;
void input_and_retry_tests() {
    Scene scene;check(scene.graphics.render_current(scene.target()));const auto before=scene.display;
    require(scene.runtime.start(),"start");scene.key(true,1);
    auto update=scene.audio.advance(0.004,1);check(update);
    require(update.runtime.ticks_completed==0 && scene.mixer.voice_count()==0,"zero-step frame preserves pending input");
    check(scene.graphics.render_current(scene.target()));require(scene.display==before,"zero-step image unchanged");
    update=scene.audio.advance(0.026,2);check(update);
    require(update.runtime.ticks_completed==3 && scene.runtime.tick()==3 && scene.mixer.voice_count()==1,"catch-up ticks do not repeat pressed sound");
    auto video=scene.graphics.render_current(scene.target());check(video);
    require(video.tick==3 && video.scene_revision==scene.runtime.scene().revision() && scene.display!=before,"same committed scene reaches pixels");
    const auto display=scene.display;const auto first=scene.mix(480);
    require(energy(first)>0 && scene.mixer.voice_count()==1,"first half of sound renders");
    auto short_target=scene.target();short_target.destination=std::span(scene.display).first(4);
    video=scene.graphics.render_current(short_target);
    require(video.stage==pr::FrameStage::display && scene.display==display,"bad display buffer preserves last complete display");
    check(scene.graphics.render_current(scene.target()));
    require(scene.runtime.tick()==3 && scene.mixer.frame()==480 && scene.mixer.voice_count()==1,"display retry neither ticks nor consumes PCM");
    require(scene.renderer.erase_mesh(1),"remove test mesh");video=scene.graphics.render_current(scene.target());
    require(video.stage==pr::FrameStage::render && scene.display==display,"missing mesh preserves display");
    require(scene.renderer.put_mesh(1,triangle()).succeeded(),"repair mesh");check(scene.graphics.render_current(scene.target()));
    require(scene.runtime.tick()==3 && scene.mixer.voice_count()==1,"resource repair does not duplicate sound");
    const auto second=scene.mix(480);require(energy(second)>0 && scene.mixer.voice_count()==0,"one-shot ends once");
    const auto tail=scene.mix(480);require(energy(tail)==0,"no duplicate audio after render retries");
}
void pause_step_restore_tests() {
    Scene scene;check(scene.graphics.render_current(scene.target()));const auto initial=scene.display;
    require(scene.runtime.start(true),"start paused");scene.key(true,1);
    auto update=scene.audio.advance(0.1,1);check(update);
    require(update.runtime.ticks_completed==0 && scene.mixer.voice_count()==0,"paused advance creates no sound");
    scene.key(false,2);check(scene.audio.advance(0,2));scene.key(true,3);
    update=scene.audio.step(3);check(update);check(scene.graphics.render_current(scene.target()));
    require(scene.runtime.tick()==1 && scene.display!=initial && scene.mixer.voice_count()==1,"paused single step drives both outputs");
    const auto first=scene.mix(480);check(scene.audio.advance(0.1,4));const auto second=scene.mix(480);
    require(energy(first)>0 && energy(second)>0 && scene.mixer.voice_count()==0,"existing sound can finish while simulation stays paused");
    const auto cursor=scene.mixer.frame();require(scene.runtime.restore(scene.initial),"restore scene");
    require(!scene.audio.step(5).audio_accepted,"restore requires bridge reset");scene.audio.reset();
    check(scene.graphics.render_current(scene.target()));
    require(scene.display==initial && scene.runtime.tick()==0 && scene.mixer.frame()==cursor,"restore recovers pixels without rewinding PCM");
    scene.key(false,6);check(scene.audio.advance(0,6));scene.key(true,7);
    check(scene.audio.step(7));check(scene.graphics.render_current(scene.target()));
    const auto fresh=scene.mix(1);
    require(fresh[0]==0.125F && fresh[1]==0.125F && scene.runtime.tick()==1,"reset anchors new sound at current audio cursor");
}
void partial_commit_tests() {
    Scene scene;scene.every_tick=true;scene.reject_tick=2;
    check(scene.graphics.render_current(scene.target()));const auto before=scene.display;
    require(scene.runtime.start(),"start partial failure");const auto update=scene.audio.advance(0.02,1);
    require(!update.runtime.accepted && update.runtime.ticks_completed==1 && update.audio_accepted &&
            scene.runtime.tick()==1 && scene.mixer.voice_count()==1,"only earlier committed tick keeps its sound");
    // Explicit recovery choice: show the surviving scene without replaying ticks.
    check(scene.graphics.render_current(scene.target()));
    require(scene.display!=before && scene.runtime.tick()==1,"partial recovery displays committed scene only");
    const auto pcm=scene.mix(960);
    require(std::all_of(pcm.begin(),pcm.end(),[](float sample){return std::abs(sample)==0.125F;}),"rejected tick did not leak a second voice");
    require(scene.mixer.voice_count()==0,"partial sound completes");
}
void audio_capacity_tests() {
    pa::Config config;config.max_voices=1;Scene scene(config);scene.every_tick=true;scene.sounds_per_tick=2;
    check(scene.graphics.render_current(scene.target()));const auto before=scene.display;
    require(scene.runtime.start(),"start capacity test");auto update=scene.audio.advance(0.01,1);
    require(update.runtime.accepted && !update.audio_accepted && scene.runtime.tick()==1 && scene.mixer.voice_count()==0,"audio rejection does not roll back scene");
    check(scene.graphics.render_current(scene.target()));require(scene.display!=before,"explicit recovery can show committed scene after audio error");
    require(energy(scene.mix(480))==0,"rejected audio batch is silent");
    scene.sounds_per_tick=1;update=scene.audio.advance(0.01,2);check(update);
    check(scene.graphics.render_current(scene.target()));
    require(scene.runtime.tick()==2 && energy(scene.mix(480))>0,"later valid audio continues on shared timeline");
}
void wrong_owner_detection_test() {
    Scene scene;require(scene.runtime.start(),"start negative control");
    // Deliberate negative control: direct graphics ticking bypasses RuntimeAudio.
    const auto wrong=scene.graphics.advance(0.01,1,scene.target());require(wrong.succeeded(),"silent external tick");
    require(!scene.audio.advance(0.01,2).audio_accepted && scene.runtime.tick()==1,"bridge detects external tick ownership");
    scene.audio.reset();scene.every_tick=true;check(scene.audio.advance(0.01,3));
    check(scene.graphics.render_current(scene.target()));
    require(scene.runtime.tick()==2 && energy(scene.mix(480))>0,"explicit reset restores correct ownership without double ticking");
}
int main() {
    try {
        input_and_retry_tests();pause_step_restore_tests();partial_commit_tests();audio_capacity_tests();wrong_owner_detection_test();
        std::cout<<"Combined public audio/render ownership and recovery contracts passed\n";return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
