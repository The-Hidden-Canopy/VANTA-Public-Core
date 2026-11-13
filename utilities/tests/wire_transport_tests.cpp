#include "vanta/net/wire_io.hpp"
#include "vanta/net/native_socket_transport.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>
void require(bool ok,const char* m){if(!ok)throw std::runtime_error(m);}
int main(){try{
 using namespace vanta::net;
 using namespace vanta::net::wire;
 std::vector<std::byte> data;ByteWriter w(data);w.u16(0x1234);w.u32(0x12345678);w.u64(UINT64_MAX);
 for(auto x:{std::uint64_t(0),std::uint64_t(127),std::uint64_t(128),UINT64_MAX})w.varint(x);
 w.svarint(INT64_MIN);w.f32(-0.0F);w.text8("test");ByteReader r(data);
 std::uint16_t a;std::uint32_t b;std::uint64_t c;require(r.u16(a)&&a==0x1234&&r.u32(b)&&b==0x12345678&&r.u64(c)&&c==UINT64_MAX,"fixed fields");
 for(auto x:{std::uint64_t(0),std::uint64_t(127),std::uint64_t(128),UINT64_MAX})require(r.varint(c)&&c==x,"varint round trip");
 std::int64_t signed_value;float f;std::string text;
 require(r.svarint(signed_value)&&signed_value==INT64_MIN&&r.f32(f)&&f==0&&r.text8(4,text)&&text=="test"&&r.at_end(),"remaining fields");
 for(auto bad:std::vector<std::vector<std::byte>>{{std::byte{0x80}},{std::byte{0x80},std::byte{0}},{std::byte{0xff},std::byte{0xff},std::byte{0xff},std::byte{0xff},std::byte{0xff},std::byte{0xff},std::byte{0xff},std::byte{0xff},std::byte{0xff},std::byte{0x02}}}){
  ByteReader invalid(bad);require(!invalid.varint(c),"noncanonical varint accepted");
 }
 const std::array<std::byte,2> payload{std::byte{1},std::byte{2}};
 MemorySocketTransport memory;require(!memory.send(0,payload).sent && !memory.send(1,{}).sent,"memory rejects invalid");
 require(memory.send(3,payload).sent,"memory send");auto packets=memory.poll();require(packets.size()==1&&packets[0].peer==3&&packets[0].sequence==1&&memory.poll().empty(),"memory drain");
 require(!NativeUdpSocketTransport::create({}),"empty endpoint table");
 NativeUdpTransportConfig config;config.peers={{1,"127.0.0.1",1}};std::string error;
 auto probe=NativeUdpSocketTransport::create(config,&error);require(bool(probe),"loopback ephemeral bind");auto port=probe->bound_port();probe.reset();
 config.bind_port=port;config.peers={{1,"127.0.0.1",port}};
 auto socket=NativeUdpSocketTransport::create(config,&error);require(bool(socket),"loopback rebind");
 require(!socket->send(2,payload).sent && !socket->send(1,{}).sent,"unknown peer and empty payload");
 require(socket->send(1,payload).sent,"loopback send");
 packets.clear();auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
 while(packets.empty()&&std::chrono::steady_clock::now()<deadline){packets=socket->poll();std::this_thread::sleep_for(std::chrono::milliseconds(5));}
 require(packets.size()==1&&packets[0].payload==std::vector<std::byte>(payload.begin(),payload.end())&&packets[0].peer==1,"loopback receive");
 auto moved=std::move(*socket);require(socket->bound_port()==0&&!socket->send(1,payload).sent&&moved.bound_port()==port,"move lifecycle");
 config.bind_address="localhost";require(!NativeUdpSocketTransport::create(config),"DNS names must not resolve");
 std::cout<<"Wire and loopback transport tests passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
