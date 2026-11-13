#include "vanta/public_renderer/renderer.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace pr = vanta::public_renderer;
namespace rt = vanta::public_runtime;
void require(bool value, const char* message) { if(!value) throw std::runtime_error(message); }
template<class T> void ok(const T& result) { if(!result.succeeded()) throw std::runtime_error(result.message); }
float channel(const pr::FrameImage& image, unsigned x, unsigned y, unsigned c=0) {
    return pr::binary16_to_float(image.pixels[static_cast<std::size_t>(y)*image.width+x].channels[c]);
}
bool near(float a,float b,float epsilon=0.003F) { return std::abs(a-b)<epsilon; }
pr::MeshData quad(float z=0.5F) {
    return {{{{-1,-1,z},{0,0,1},{0,1}},{{1,-1,z},{0,0,1},{1,1}},
              {{1,1,z},{0,0,1},{1,0}},{{-1,1,z},{0,0,1},{0,0}}},{0,1,2,0,2,3},0};
}
rt::FrameView scene(unsigned mesh=1,rt::Color color={1,1,1,1}) {
    return {1,{{{0,1},{},{mesh,color}}}};
}
pr::RenderOptions options() {
    pr::RenderOptions result;result.width=32;result.height=32;
    result.clear={0,0,0,1};result.lighting.ambient=1;result.lighting.diffuse=0;return result;
}
void half_tests() {
    require(pr::float_to_binary16(1)==0x3c00,"half one");
    require(pr::float_to_binary16(-0.0F)==0x8000,"negative zero");
    require(std::signbit(pr::binary16_to_float(0x8000)),"decode negative zero");
    require(pr::float_to_binary16(65504)==0x7bff,"maximum half");
    require(pr::float_to_binary16(65520)==0x7c00,"overflow tie rounds to infinity");
    require(pr::float_to_binary16(std::ldexp(1.0F,-24))==1,"minimum subnormal");
    require(pr::float_to_binary16(std::ldexp(1.0F,-25))==0,"underflow even tie");
    require(pr::float_to_binary16(std::nextafter(std::ldexp(1.0F,-25),1.0F))==1,"above underflow tie");
    for(unsigned i=0;i<65536;++i) {
        const auto h=static_cast<std::uint16_t>(i);
        const float f=pr::binary16_to_float(h);
        if((h&0x7c00)==0x7c00&&(h&0x3ff)) require(std::isnan(f),"decode NaN");
        else require(pr::float_to_binary16(f)==h,"all finite half patterns round trip");
    }
    for(unsigned i=0;i<0x7bff;++i) {
        const float a=pr::binary16_to_float(static_cast<std::uint16_t>(i));
        const float b=pr::binary16_to_float(static_cast<std::uint16_t>(i+1));
        const float middle=(a+b)*0.5F;
        require(pr::float_to_binary16(middle)==((i&1)?i+1:i),"every positive midpoint ties to even");
        require(pr::float_to_binary16(std::nextafter(middle,-std::numeric_limits<float>::infinity()))==i,"below midpoint");
        require(pr::float_to_binary16(std::nextafter(middle,std::numeric_limits<float>::infinity()))==i+1,"above midpoint");
    }
}
void draw_tests() {
    pr::ReferenceRenderer renderer;
    ok(renderer.put_mesh(1,quad()));
    auto config=options();config.lighting.ambient=4;
    auto result=renderer.render(scene(),config);ok(result);
    require(result.statistics.shaded_samples==32*32,"fullscreen quad covers each sample exactly once");
    require(near(channel(renderer.image(),16,16),4),"real half framebuffer retains HDR above one");
    std::vector<std::uint8_t> display(32*32*4);
    ok(pr::copy_rgba8(renderer.image(),display));
    require(display[(16*32+16)*4]>220&&display[(16*32+16)*4]<235,"explicit tone mapping");
    const auto saved=renderer.image().pixels;
    auto missing=renderer.render(scene(999),config);
    require(missing.code==pr::Error::missing_resource&&renderer.image().pixels==saved,"missing mesh preserves prior frame");
    auto invalid=quad();invalid.indices[0]=100;
    require(!renderer.put_mesh(1,invalid),"bad upload rejected");
    ok(renderer.render(scene(),config));require(renderer.image().pixels==saved,"failed replacement preserves resource");
    auto reverse=quad();std::reverse(reverse.indices.begin(),reverse.indices.end());
    ok(renderer.put_mesh(2,reverse));ok(renderer.render(scene(2),config));
    require(renderer.image().pixels==saved,"two-sided winding agreement");
    config=options();config.clear={0,0,1,1};
    ok(renderer.render(scene(1,{1,0,0,0.5F}),config));
    for(unsigned y=0;y<32;++y) for(unsigned x=0;x<32;++x) {
        require(near(channel(renderer.image(),x,y,0),0.5F)&&near(channel(renderer.image(),x,y,2),0.5F),"shared edges do not double blend");
    }
    ok(renderer.put_mesh(3,quad(0.8F)));ok(renderer.put_mesh(4,quad(0.2F)));
    auto depth_scene=scene(4,{0,1,0,1});depth_scene.instances.push_back({{1,1},{},{3,{1,0,0,1}}});
    ok(renderer.render(depth_scene,options()));require(near(channel(renderer.image(),15,15,1),1),"near fragment wins depth");
    std::reverse(depth_scene.instances.begin(),depth_scene.instances.end());
    ok(renderer.render(depth_scene,options()));require(near(channel(renderer.image(),15,15,1),1),"depth independent of opaque submission order");
    // 0.2F + 0.1F in double lies below the rounded FP32 stored depth. The
    // second identical draw must still fail the strict equal-depth comparison.
    auto coplanar=scene(4,{1,0,0,1});
    coplanar.instances[0].world_matrix.elements[11]=0.1F;
    coplanar.instances.push_back(coplanar.instances[0]);
    coplanar.instances[1].entity={1,1};
    coplanar.instances[1].mesh.color={0,1,0,1};
    ok(renderer.render(coplanar,options()));
    for(unsigned y=0;y<32;++y) for(unsigned x=0;x<32;++x)
        require(near(channel(renderer.image(),x,y,0),1)&&near(channel(renderer.image(),x,y,1),0),
                "quantized equal-depth geometry must not overwrite the first draw");
    std::reverse(coplanar.instances.begin(),coplanar.instances.end());
    ok(renderer.render(coplanar,options()));
    require(near(channel(renderer.image(),16,16,1),1)&&near(channel(renderer.image(),16,16,0),0),
            "equal-depth first draw wins in either submission order");
    auto out=quad(-1);ok(renderer.put_mesh(5,out));
    ok(renderer.render(scene(5),options()));require(near(channel(renderer.image(),16,16),0),"near plane rejects outside geometry");
    out=quad(2);ok(renderer.put_mesh(5,out));ok(renderer.render(scene(5),options()));
    require(near(channel(renderer.image(),16,16),0),"far plane rejects outside geometry");
    out=quad();out.vertices[0].position.x=-10;out.vertices[0].position.z=-1;
    ok(renderer.put_mesh(5,out));ok(renderer.render(scene(5),options()));
    require(renderer.render(scene(5),options()).statistics.clipped_triangles>0,"cross-plane geometry clipped");
    auto singular=scene();singular.instances[0].world_matrix.elements[0]=0;
    require(renderer.render(singular,options()).code==pr::Error::invalid_argument,"singular object transform rejected");
    auto nonfinite=options();nonfinite.camera.clip_from_world.elements[0]=std::numeric_limits<float>::infinity();
    require(!renderer.render(scene(),nonfinite),"nonfinite camera rejected");
}
void texture_ui_tests() {
    pr::ReferenceRenderer renderer;auto mesh=quad();mesh.texture_id=7;
    ok(renderer.put_mesh(1,mesh));require(!renderer.render(scene(),options()),"missing texture rejected");
    pr::TextureData texture{2,2,{255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,255,255},false};
    ok(renderer.put_texture(7,texture));ok(renderer.render(scene(),options()));
    require(near(channel(renderer.image(),3,3,0),1)&&near(channel(renderer.image(),28,3,1),1)&&
        near(channel(renderer.image(),3,28,2),1),"nearest texture orientation and channels");
    require(renderer.erase_texture(7)&&!renderer.render(scene(),options()),"deleted texture fails closed");
    vanta::ui::UiDrawListBuilder builder({0,0,32,32});
    require(builder.push_clip({4,4,8,8})&&builder.add_rect({0,0,32,32},{1,0,0,0.5F}),"build UI");
    const auto overlay=std::move(builder).finish();
    ok(renderer.render({},options(),&overlay));
    require(near(channel(renderer.image(),5,5),0.5F)&&near(channel(renderer.image(),2,2),0),"UI clipping and shared-edge alpha");
    auto bad=overlay;bad.batches[0].texture=42;
    require(renderer.render({},options(),&bad).code==pr::Error::missing_resource,"UI resource errors");
    bad=overlay;bad.batches[0].blend=static_cast<vanta::ui::UiBlendMode>(99);
    require(renderer.render({},options(),&bad).code==pr::Error::invalid_argument,"unknown blend rejected");
    bad=overlay;bad.indices[0]=999;require(!renderer.render({},options(),&bad),"invalid UI index rejected");
}
void limit_camera_display_tests() {
    auto limits=pr::Limits{};limits.max_raster_samples=10;
    pr::ReferenceRenderer renderer(limits);ok(renderer.put_mesh(1,quad()));
    ok(renderer.render({},options()));const auto saved=renderer.image().pixels;
    require(renderer.render(scene(),options()).code==pr::Error::capacity_exceeded&&renderer.image().pixels==saved,"work limit transaction");
    auto config=options();config.width=3000;require(!renderer.render({},config),"extent bound");
    bool thrown=false;try{limits.max_pixels=0;pr::ReferenceRenderer invalid(limits);}catch(const std::invalid_argument&){thrown=true;}
    require(thrown,"invalid limits rejected");
    require(!pr::perspective(0,1,0.1F,100)&&!pr::perspective(1,1,1,1),"invalid perspective rejected");
    const auto projection=pr::perspective(1.2F,1,0.1F,100);require(projection.has_value(),"valid perspective");
    require(pr::look_at({0,0,2},{0,0,0}).has_value()&&!pr::look_at({0,0,0},{0,0,0})&&
        !pr::look_at({0,0,1},{0,0,0},{0,0,1}),"look-at admission");
    pr::ReferenceRenderer perspective_renderer;auto geometry=quad(-2);ok(perspective_renderer.put_mesh(1,geometry));
    config=options();config.camera.clip_from_world=*projection;
    ok(perspective_renderer.render(scene(),config));require(channel(perspective_renderer.image(),16,16)>0.9F,"perspective camera renders");
    geometry.vertices[0].position.z=0.2F;ok(perspective_renderer.put_mesh(1,geometry));
    ok(perspective_renderer.render(scene(),config)); // Crosses eye and near planes.
    pr::FrameImage image{1,1,{{{0x3c00,0x3800,0x0000,0x3c00}}}};
    std::array<std::uint8_t,4> output{};ok(pr::copy_rgba8(image,output,{1,false,false}));
    require(output[0]==255&&output[1]==128&&output[2]==0&&output[3]==255,"linear display conversion");
    output.fill(17);image.pixels[0].channels[1]=0x7c00;
    require(!pr::copy_rgba8(image,output)&&output==std::array<std::uint8_t,4>{17,17,17,17},"nonfinite display conversion is transactional");
    require(!pr::copy_rgba8(image,std::span(output).first(3)),"display size checked");
}
void display_surface_tests() {
    pr::FrameImage image{2,2,{
        {{0x3c00,0x3800,0x0000,0x3c00}}, {{0x0000,0x3c00,0x3800,0x3800}},
        {{0x3800,0x0000,0x3c00,0x3400}}, {{0x4000,0x3c00,0x0000,0x0000}}}};
    const pr::DisplayOptions linear{1,false,false};
    std::array<std::uint8_t,16> packed{};
    ok(pr::copy_rgba8(image,packed,linear));
    require(packed==std::array<std::uint8_t,16>{255,128,0,255, 0,255,128,128,
            128,0,255,64, 255,255,0,0},"known display channels and straight alpha");
    std::array<std::uint8_t,27> surface;
    for(const auto format:{pr::DisplayFormat::rgba8,pr::DisplayFormat::bgra8}) {
        for(const auto order:{pr::DisplayRowOrder::top_down,pr::DisplayRowOrder::bottom_up}) {
            surface.fill(73);
            ok(pr::copy_display8(image,surface,{12,format,order},linear));
            for(std::size_t y=0;y<2;++y) for(std::size_t x=0;x<2;++x) for(std::size_t c=0;c<4;++c) {
                const auto source_y=order==pr::DisplayRowOrder::top_down?y:1-y;
                const auto source_c=format==pr::DisplayFormat::bgra8 && c<3?2-c:c;
                require(surface[y*12+x*4+c]==packed[source_y*8+x*4+source_c],"display layout mapping");
            }
            for(std::size_t i=0;i<surface.size();++i)
                if((i>=8 && i<12) || i>=20) require(surface[i]==73,"padding and suffix preserved");
        }
    }
    surface.fill(19);
    ok(pr::copy_display8(image,std::span(surface).first(20),{12},linear));
    require(surface[20]==19,"last row needs no trailing padding");
    std::array<std::uint8_t,16> defaults{};
    ok(pr::copy_display8(image,defaults,{},linear));
    require(defaults==packed,"default layout matches packed compatibility helper");
    auto rejected=[&](pr::DisplayLayout layout,pr::DisplayOptions display,std::size_t bytes) {
        surface.fill(41);const auto before=surface;
        const auto result=pr::copy_display8(image,std::span(surface).first(bytes),layout,display);
        require(result.code==pr::Error::invalid_argument && surface==before,"display failure preserves all bytes");
    };
    rejected({7},linear,surface.size());
    rejected({12},linear,19);
    rejected({std::numeric_limits<std::size_t>::max()},linear,surface.size());
    rejected({0,static_cast<pr::DisplayFormat>(99)},linear,surface.size());
    rejected({0,pr::DisplayFormat::rgba8,static_cast<pr::DisplayRowOrder>(99)},linear,surface.size());
    rejected({}, {-1,false,false},surface.size());
    rejected({}, {65,false,false},surface.size());
    rejected({}, {std::numeric_limits<float>::quiet_NaN(),false,false},surface.size());
    const auto original=image;
    for(const auto word:{std::uint16_t{0x7c00},std::uint16_t{0xfc00},std::uint16_t{0x7e00}}) {
        image.pixels.back().channels[3]=word;
        rejected({},linear,surface.size());
    }
    image=original;image.width=0;rejected({},linear,surface.size());
    image=original;image.height=0;rejected({},linear,surface.size());
    image=original;image.width=3;rejected({},linear,surface.size());
    image=original;image.width=std::numeric_limits<std::uint32_t>::max();
    image.height=std::numeric_limits<std::uint32_t>::max();rejected({},linear,surface.size());
    image=original;
    auto bytes=std::span(reinterpret_cast<std::uint8_t*>(image.pixels.data()),image.pixels.size()*sizeof(pr::Pixel16));
    require(!pr::copy_display8(image,bytes.first(16),{},linear) && image.pixels==original.pixels,
            "aliased source is rejected before mutation");
    require(!pr::copy_display8(image,bytes.subspan(8,16),{0,pr::DisplayFormat::bgra8,pr::DisplayRowOrder::bottom_up},linear)
            && image.pixels==original.pixels,"offset alias rejected");
    require(!pr::copy_rgba8(image,bytes.first(16),linear) && image.pixels==original.pixels,
            "packed helper shares overlap protection");
    surface.fill(13);require(!pr::copy_rgba8(image,surface,linear) && surface[0]==13,
            "packed helper still rejects oversized buffers");
    // Both routes share the exact HDR/display transform, including linear alpha.
    for(const auto display:{pr::DisplayOptions{0,false,false},pr::DisplayOptions{64,true,true},pr::DisplayOptions{2,false,true}}) {
        ok(pr::copy_rgba8(image,packed,display));
        ok(pr::copy_display8(image,surface,{12,pr::DisplayFormat::bgra8,pr::DisplayRowOrder::bottom_up},display));
        for(std::size_t y=0;y<2;++y) for(std::size_t x=0;x<2;++x) for(std::size_t c=0;c<4;++c)
            require(surface[y*12+x*4+c]==packed[(1-y)*8+x*4+(c<3?2-c:c)],"HDR transform independent of surface layout");
        require(packed[3]==255 && packed[7]==128 && packed[11]==64 && packed[15]==0,
                "exposure and transfer do not modify alpha");
    }
}
void clipping_stress_tests() {
    pr::ReferenceRenderer renderer;
    auto config=options();config.width=16;config.height=16;
    const auto projection=*pr::perspective(1.1F,1,0.1F,100);
    std::uint32_t state=0x12345678U;
    auto coordinate=[&]() {state=state*1664525U+1013904223U;
        return (static_cast<float>(state>>8U)/16777216.0F)*8.0F-4.0F;};
    for(unsigned pass=0;pass<512;++pass) {
        pr::MeshData mesh;mesh.indices={0,1,2};
        const float scale=pass%19==0?1e30F:(pass%23==0?1e-30F:1.0F);
        for(unsigned i=0;i<3;++i) mesh.vertices.push_back({{coordinate()*scale,coordinate()*scale,coordinate()*scale},{0,0,1},{0,0}});
        if(pass%7==0) mesh.vertices[0].position.z=0; // Exact clipping/eye boundary.
        config.camera.clip_from_world=pass%2==0?projection:rt::Mat4{};
        ok(renderer.put_mesh(1,mesh));ok(renderer.render(scene(),config));
        for(const auto& pixel:renderer.image().pixels) for(auto word:pixel.channels)
            require(std::isfinite(pr::binary16_to_float(word)),"bounded random clipping produces finite pixels");
    }
}
int main() {
    try {half_tests();draw_tests();texture_ui_tests();limit_camera_display_tests();display_surface_tests();clipping_stress_tests();
        std::cout<<"public renderer binary16 and raster contracts passed\n";return 0;}
    catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
