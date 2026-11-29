#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace picker {
struct RGB {
    uint8_t r=0,g=0,b=0;
    bool operator==(RGB const&) const=default;
    unsigned packed() const { return (unsigned(r)<<16) | (unsigned(g)<<8) | unsigned(b); }
    static RGB fromPacked(unsigned n) { return {uint8_t(n>>16),uint8_t(n>>8),uint8_t(n)}; }
};
struct HSV { float h=0,s=0,v=0; };
struct Delta { float h=0,s=1,v=1; bool addS=false,addV=false; };
struct Match { Delta delta; RGB color; unsigned error; };

inline float wrap(float h) {
    auto turns=std::fmod(h,360.f);
    return turns < 0 ? turns+360.f : turns;
}
inline float hueDifference(float from,float to) {
    auto h=wrap(to-from);
    return h>180.f ? h-360.f : h;
}
inline HSV toHSV(RGB rgb) {
    float r=rgb.r/255.f,g=rgb.g/255.f,b=rgb.b/255.f;
    float max=std::max({r,g,b}),min=std::min({r,g,b}),range=max-min;
    if (!range) return {0,0,max};
    float hue=max==r ? (g-b)/range : max==g ? (b-r)/range+2 : (r-g)/range+4;
    return {wrap(hue*60),range/max,max};
}
inline RGB toRGB(HSV hsv) {
    auto h=wrap(hsv.h)/60.f;
    auto s=std::clamp(hsv.s,0.f,1.f),v=std::clamp(hsv.v,0.f,1.f);
    auto c=v*s, x=c*(1.f-std::abs(std::fmod(h,2.f)-1.f)), m=v-c;
    std::array<std::array<float,3>,6> sectors {{{c,x,0},{x,c,0},{0,c,x},{0,x,c},{x,0,c},{c,0,x}}};
    auto rgb=sectors[std::clamp(static_cast<int>(h),0,5)];
    auto quantize=[m](float n) { return static_cast<uint8_t>(std::lround(std::clamp(n+m,0.f,1.f)*255)); };
    return {quantize(rgb[0]),quantize(rgb[1]),quantize(rgb[2])};
}
inline unsigned error(RGB a,RGB b) {
    auto r=int(a.r)-b.r,g=int(a.g)-b.g,bl=int(a.b)-b.b;
    return static_cast<unsigned>(r*r+g*g+bl*bl);
}
inline RGB model(RGB base,Delta d) {
    auto src=toHSV(base);
    return toRGB({src.h+d.h,d.addS?src.s+d.s:src.s*d.s,d.addV?src.v+d.v:src.v*d.v});
}

template <class Transform>
Match solve(RGB base,RGB target,Transform evaluate) {
    const auto start=toHSV(base),want=toHSV(target);
    const auto hue=want.s==0.f ? 0.f : hueDifference(start.h,want.h);
    struct Option { float n; bool additive; };
    auto options=[](float b,float t) {
        const auto ratio=b>0.000001f?std::clamp(t/b,0.f,2.f):1.f;
        return std::array<Option,5>{{{ratio,false},{t-b,true},{t,true},{1.f,false},{0.f,false}}};
    };
    auto sat=options(start.s,want.s), val=options(start.v,want.v);
    Match best {{},base,std::numeric_limits<unsigned>::max()};
    auto offer=[&](Delta d) {
        auto rendered=evaluate(base,d);
        auto diff=error(rendered,target);
        if (diff<best.error) best={d,rendered,diff};
    };
    for (auto s:sat) for (auto v:val) {
        offer({hue,s.n,v.n,s.additive,v.additive});
        if (!best.error) return best;
    }
    for (float step:{1.f,.25f,.06f}) {
        const auto seed=best.delta;
        for (int a=-1;a<=1;++a) for (int b=-1;b<=1;++b) for (int c=-1;c<=1;++c) {
            auto d=seed;
            d.h=hueDifference(0.f,d.h+a*step);
            d.s=std::clamp(d.s+b*step*.0125f,d.addS?-1.f:0.f,d.addS?1.f:2.f);
            d.v=std::clamp(d.v+c*step*.0125f,d.addV?-1.f:0.f,d.addV?1.f:2.f);
            offer(d);
            if (!best.error) return best;
        }
    }
    return best;
}

using ChannelSet=std::bitset<1000>;
inline bool userChannel(int value) { return value>0 && value<1000; }
inline void reserve(ChannelSet& occupied,int id) { if (userChannel(id)) occupied.set(static_cast<std::size_t>(id)); }
inline int freeChannel(ChannelSet const& occupied,int nativePreference) {
    if (userChannel(nativePreference) && !occupied.test(static_cast<std::size_t>(nativePreference))) return nativePreference;
    for (int i=1;i<1000;++i) if (!occupied.test(static_cast<std::size_t>(i))) return i;
    return 0;
}
}
