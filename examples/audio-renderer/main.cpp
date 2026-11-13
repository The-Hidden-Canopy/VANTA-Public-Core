#include "support.hpp"
#include <iostream>

int main() {
    try {
        example::Scene scene;
        example::check(scene.graphics.render_current(scene.target()));
        const auto before=scene.display;
        example::require(scene.runtime.start(),"start shared runtime");scene.key(true,1);
        double pcm_energy=0;
        for(std::uint64_t frame=1;frame<=6;++frame) {
            // Exactly one runtime owner. Do not call graphics.advance/step here.
            const auto update=scene.audio.advance(scene.runtime.config().fixed_step_seconds,frame);
            example::check(update); // Check runtime and audio admission separately.
            const auto video=scene.graphics.render_current(scene.target());
            example::check(video);
            const auto pcm=scene.mix(480); // Example's 10 ms audio block, caller clock.
            pcm_energy+=example::energy(pcm);
        }
        example::require(scene.runtime.tick()==6 && scene.display!=before,"one input reaches six ticks and changed pixels");
        example::require(pcm_energy>0 && scene.mixer.voice_count()==0,"imported sound reaches PCM and finishes");
        std::uint64_t checksum=0;for(const auto byte:scene.display) checksum=checksum*131U+byte;
        std::cout<<"WAVE import + mapped input -> shared committed scene/audio -> BGRA8 and stereo PCM\n"
                 <<"ticks="<<scene.runtime.tick()<<", scene revision="<<scene.runtime.scene().revision()
                 <<", display checksum="<<checksum<<", PCM frames="<<scene.mixer.frame()<<", energy="<<pcm_energy<<'\n'
                 <<"Headless: no native window, device playback, network or file output.\n";
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
