#include "ring.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static int checks=0;
#define CHECK(x) do { ++checks; if(!(x)) { std::fprintf(stderr,"FAIL ring line %d: %s\n",__LINE__,#x); std::exit(1); } } while(0)
struct Header { uint64_t unused=0,buffer_count=17,tail=0,count=0; };
struct State { uint64_t sampling_number=0,buttons=0; int32_t left=0,right=0; };
struct Cell { uint64_t sampling_number=0; State state; };
struct Ring { Header header; Cell storage[17]; };
void produce(Ring& ring,uint64_t sample) {
    auto next=(ring.header.tail+1)%17;
    ring.storage[next].state={sample,0x12345678,100,200};
    tpnx::release(ring.storage[next].sampling_number,sample);
    tpnx::release(ring.header.tail,next);
    tpnx::release(ring.header.count,std::min(ring.header.count+1,uint64_t{16}));
}
void verify(const Ring& ring) {
    uint64_t prev=0;
    for(uint64_t i=0;i<ring.header.count;++i) {
        const auto index=(ring.header.tail+18-ring.header.count+i)%17;
        const auto& s=ring.storage[index].state;
        CHECK(s.buttons==0x12345678); CHECK(s.left==100); CHECK(s.right==-300);
        if(i) CHECK(s.sampling_number==prev+1);
        prev=s.sampling_number;
    }
}
int main() {
    Ring src{},dst{}; int calls=0;
    auto transform=[&](State& state,uint64_t){++calls;state.right=-300;};
    CHECK(tpnx::mirror_ring(dst,src,transform)); CHECK(dst.header.count==0);
    for(uint64_t i=1;i<=250;++i) {
        produce(src,i);
        if(i%3==0) {
            CHECK(tpnx::mirror_ring(dst,src,transform)); verify(dst);
            auto saved=dst; auto called=calls;
            CHECK(tpnx::mirror_ring(dst,src,transform));
            CHECK(std::memcmp(&saved,&dst,sizeof(dst))==0); CHECK(called==calls);
        }
    }
    CHECK(calls==249);
    for(uint64_t i=251;i<=400;++i) produce(src,i);
    CHECK(tpnx::mirror_ring(dst,src,transform)); verify(dst);
    CHECK(dst.storage[dst.header.tail].state.sampling_number==400);
    CHECK(dst.header.count==16);
    src.header.count=0; CHECK(tpnx::mirror_ring(dst,src,transform)); CHECK(dst.header.count==0);
    produce(src,1); CHECK(tpnx::mirror_ring(dst,src,transform)); CHECK(dst.storage[dst.header.tail].state.sampling_number==1);
    auto saved=dst;
    src.header.tail=99; CHECK(!tpnx::mirror_ring(dst,src,transform)); CHECK(std::memcmp(&saved,&dst,sizeof(dst))==0);
    src.header.tail=0; src.header.count=99; CHECK(!tpnx::mirror_ring(dst,src,transform));
    std::printf("PASS: %d ring checks (history, wrap, gaps, malformed headers, duplicate polls)\n",checks);
}
