#include "../src/ColorMath.hpp"
#include <cassert>

int main() {
    using namespace picker;
    constexpr std::array<RGB,12> samples{{{0,0,0},{255,255,255},{128,128,128},{178,190,201},{230,0,0},{0,255,101},
        {0,0,254},{161,72,230},{183,141,2},{3,197,183},{7,5,7},{51,61,4}}};
    for (auto src:samples) {
        assert(src==RGB::fromPacked(src.packed()));
        assert(src==toRGB(toHSV(src)));
        for (auto dest:samples) {
            const auto matched=solve(src,dest,model);
            assert(matched.error==0);
            assert(matched.color==dest);
            assert(matched.delta.h>=-180.f && matched.delta.h<=180.f);
        }
    }
    assert(hueDifference(350,10)==20);
    assert(hueDifference(10,350)==-20);
    ChannelSet channels;
    reserve(channels,0); reserve(channels,1000); reserve(channels,17);
    assert(freeChannel(channels,17)==1);
    assert(freeChannel(channels,40)==40);
    channels.set(); channels.reset(999);
    assert(freeChannel(channels,1000)==999);
    channels.set();
    assert(freeChannel(channels,999)==0);
}
