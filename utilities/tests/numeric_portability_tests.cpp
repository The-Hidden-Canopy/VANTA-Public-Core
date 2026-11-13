#include "vanta/audio/transport.hpp"
#include "vanta/audio/midi.hpp"
#include "../src/audio_numeric_detail.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace vanta::audio::production;
#define CHECK(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << ": " #x "\n"; std::abort(); } } while(false)
int main() {
 const auto M=std::numeric_limits<std::uint64_t>::max();
 TempoMap m{.sample_rate=8000,.ticks_per_quarter=4000,.ramps={{0,M,120000,120000}}};
 for (auto tick : std::array<std::uint64_t,6>{0,1,2,(std::uint64_t{1}<<53)+1,M-1,M}) { CHECK(sample_at_beat(m,tick)->value==tick); CHECK(beat_at_sample(m,{tick})==tick); }
 CHECK(sample_at_beat_fractional(m,M,2)->value==(1ULL<<63)); CHECK(!sample_at_beat_fractional(m,M,0));
 m.sample_anchor={M-10}; CHECK(sample_at_beat(m,10)->value==M); CHECK(!sample_at_beat(m,11));
 m.sample_anchor={0}; m.ticks_per_quarter=2000; CHECK(!sample_at_beat(m,M));
 m.ticks_per_quarter=8000; CHECK(beat_at_sample(m,{M})==M);
 m={.sample_rate=48000,.ticks_per_quarter=960,.ramps={{0,960,120000,120000}}};
 CHECK(sample_at_beat(m,960)->value==24000); CHECK(sample_at_beat_fractional(m,1,2)->value==13);
 m.ramps={{0,960,120000,240000}}; CHECK(sample_at_beat(m,960)->value==16636);
 for (std::uint64_t tick=0;tick<4000;++tick) { const auto sample=sample_at_beat(m,tick); CHECK(sample); const auto back=beat_at_sample(m,*sample); CHECK(back); CHECK(*back<=tick+1 && *back+1>=tick); }
 m={.sample_rate=8000,.ticks_per_quarter=1,.ramps={{0,M,120000,120001}}}; CHECK(!sample_at_beat(m,M)); CHECK(sample_at_beat(m,1)->value==4000);
 m.sample_anchor={M-3999}; CHECK(!sample_at_beat(m,1));
 DeviceClockConfig c{.sample_rate=8000,.timestamp_units_per_second=1,.max_error_frames=0,.max_rate_error_ppm=0};
 DeviceClockSynchronizer clock(c); CHECK(clock.observe(0,0).accepted()); const auto t=M/8000, samples=t*8000;
 CHECK(clock.observe(t,samples+1).status==DeviceClockStatus::drift_exceeded); CHECK(clock.snapshot().last_timestamp==0); CHECK(clock.observe(t,samples).accepted());
 DeviceClockSynchronizer huge(c); CHECK(huge.observe(0,0).accepted()); CHECK(huge.observe(1,M).error_frames==M-8000);
 c.timestamp_units_per_second=3; DeviceClockSynchronizer fractional(c); CHECK(fractional.observe(0,0).accepted()); CHECK(!fractional.observe(1,2666).accepted());
 c.max_error_frames=1; DeviceClockSynchronizer tolerated(c); CHECK(tolerated.observe(0,0).accepted()); CHECK(tolerated.observe(1,2666).accepted());
 c={.sample_rate=10000,.timestamp_units_per_second=10000,.max_error_frames=0,.max_rate_error_ppm=100000};
 DeviceClockSynchronizer ppm(c); CHECK(ppm.observe(0,0).accepted()); CHECK(ppm.observe(10,11).accepted());
 DeviceClockSynchronizer ppm_bad(c); CHECK(ppm_bad.observe(0,0).accepted()); CHECK(!ppm_bad.observe(10,12).accepted());
 MidiClip invalid({.max_ticks=0xffffffffU}); CHECK(!invalid.valid()); CHECK(invalid.quantize({.grid_ticks=1}).status==MidiQuantizeStatus::invalid_config); MidiClip clip({.max_ticks=16000000U}); CHECK(clip.upsert({.id=1,.start_tick=15999999U,.duration_ticks=1})==MusicStatus::accepted);
 CHECK(clip.quantize({.grid_ticks=1}).accepted()); CHECK(clip.notes()[0].start_tick==15999999U);
 const auto before=clip.revision(); CHECK(clip.quantize({.grid_ticks=0xffffffffU}).status==MidiQuantizeStatus::invalid_config); CHECK(clip.revision()==before);
 MidiClip normal; CHECK(normal.upsert({.id=1,.start_tick=240,.duration_ticks=1})==MusicStatus::accepted); CHECK(normal.quantize({.grid_ticks=480}).accepted()); CHECK(normal.notes()[0].start_tick==480);
#ifdef __SIZEOF_INT128__
 using namespace numeric_detail; using U=unsigned __int128;
 std::uint64_t rng=1234567; auto next=[&] { rng^=rng<<13; rng^=rng>>7; rng^=rng<<17; return rng; };
 for(int i=0;i<10000;++i) { const auto a=next(),b=next(),d=next()|1; const auto product=mul(a,b); const U exact=U(a)*b;
 CHECK(product.hi==std::uint64_t(exact>>64) && product.lo==std::uint64_t(exact));
 const auto div=divide(product,{0,d}); CHECK(bool(div.quotient)==(exact/d<=M)); if(div.quotient) CHECK(*div.quotient==std::uint64_t(exact/d)); CHECK(div.remainder.hi==0 && div.remainder.lo==std::uint64_t(exact%d));
 const Wide wide_d{next(),next()}; const U dd=(U(wide_d.hi)<<64)|wide_d.lo; const auto wd=divide(product,wide_d); CHECK(wd.quotient && *wd.quotient==std::uint64_t(exact/dd)); CHECK(wd.remainder.hi==std::uint64_t((exact%dd)>>64) && wd.remainder.lo==std::uint64_t(exact%dd)); }
#endif
 // Half-tick tie toward the positive final timeline, including negative offsets.
 MidiClip negative; CHECK(negative.upsert({.id=1,.start_tick=1,.duration_ticks=1})==MusicStatus::accepted);
 CHECK(negative.quantize({.grid_ticks=4,.strength=0.5F}).accepted()); CHECK(negative.notes()[0].start_tick==1);
 CHECK(negative.quantize({.grid_ticks=4,.strength=std::numeric_limits<float>::denorm_min()}).accepted()); CHECK(negative.notes()[0].start_tick==1);
 CHECK(negative.quantize({.grid_ticks=4,.strength=std::numeric_limits<float>::infinity()}).status==MidiQuantizeStatus::invalid_config);
 // Nonuniform ramp inverse must saturate safely instead of casting 2^64 to u64.
 TempoMap fast{.sample_rate=8000,.ticks_per_quarter=1000000,.ramps={{0,1,599999,600000}}};
 CHECK(beat_at_sample(fast,{M})==M);
 // Fractional denominator product exceeds u64: still exact and bounded.
 TempoMap rational{.sample_rate=8000,.ticks_per_quarter=1000000,.ramps={{0,M,600000,600000}}};
 CHECK(sample_at_beat_fractional(rational,M,0xffffffffU)->value==3435974);
 std::cout << "numeric portability checks passed\n";
}

