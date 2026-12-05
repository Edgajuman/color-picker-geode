#include "../src/Timeline.hpp"
#include <array>
#include <cassert>

using namespace picker::timeline;

int main() {
    assert(std::abs(mix({{0,0},350,1,1},{{20,10},10,2,.5},.5).angle-360.)<.0001);
    std::vector<Frame> poses={{{{{10,20},0,1,1},{{40,20},0,1,1}},0},
        {{{{25,40},90,2,2},{{25,-20},90,2,2}},.75}};
    auto coherent=sharedPath(poses);
    assert(coherent && moving(*coherent));
    assert(equal(coherent->back().pose,{{25,40},90,2,2}));
    assert(std::abs(value(*coherent,.375).p.x-17.5)<.0001);
    poses[1].poses[1].p.x+=3;
    assert(!sharedPath(poses));
    assert(equal(objectPath(poses,1).back().pose,{{28,-20},90,2,2}));

    Rect body{0,20,10,30};
    std::array obstacles{box({-100,-25,100,0}),box({45,0,60,75})};
    auto result=simulate(body,{5,25},obstacles,{120,85,0,.68,.12,1.9});
    assert(!result.obstructed && result.contacts>=2 && result.keys.size()>5);
    assert(std::abs(result.keys.back().at-1.9)<.00001);
    for (auto const& k:result.keys) {
        assert(valid(k.pose) && k.pose.p.x<=40.001 && k.pose.p.y>=4.999);
    }
    assert(simulate({0,-2,10,20},{5,9},obstacles,{}).obstructed);
    auto swept=sweep(box({0,10,10,20}),{1000,0},obstacles[1]);
    assert(std::abs(swept.time-.035)<.0001 && swept.normal.x==-1. && swept.normal.y==0.);
    auto free=simulate(body,{5,25},{},{0,10,0,0,0,1});
    assert(free.keys.size()==2 && std::abs(free.keys.back().pose.p.x-15.)<.00001);

    std::array rise{ramp({60,30},120,60,0)};
    Rect above{67,98,77,108};
    Vec pivot{72,103};
    auto diagonal=sweep(box(above),{0,-700},rise[0]);
    assert(diagonal.time>0 && diagonal.time<.2 && diagonal.normal.x<-.4 && diagonal.normal.y>.8);
    auto slide=simulate(above,pivot,rise,{240,0,0,0,.12,1.2});
    auto noRamp=simulate(above,pivot,{},{240,0,0,0,.12,1.2});
    assert(slide.touchedRamp && !slide.obstructed && slide.keys.back().pose.p.x<55);
    assert(slide.keys.back().pose.p.y>10 && noRamp.keys.back().pose.p.y<0 && noRamp.keys.back().pose.p.x==72);
    for (auto const& key:slide.keys) {
        assert(key.pose.angle==0);
        assert(norm(separation(box(above.translated(key.pose.p-pivot)),rise[0],.03))==0.);
    }

    std::array mirrored{ramp({60,30},120,60,0,true)};
    auto right=simulate({43,98,53,108},{48,103},mirrored,{240,0,0,0,.12,1.2});
    assert(right.touchedRamp && right.keys.back().pose.p.x>65);
    auto ninety=ramp({0,0},120,60,90);
    assert(std::abs((ninety.bounds.r-ninety.bounds.l)-60.)<.001 && std::abs((ninety.bounds.t-ninety.bounds.b)-120.)<.001);
    assert(project(ninety,{1.,1.}).second<60.1);

    auto rolling=simulate(above,pivot,rise,{240,0,0,0,.12,1.2,true});
    assert(rolling.touchedRamp && std::abs(rolling.keys.back().pose.angle)>10.);
    for (auto const& key:rolling.keys) {
        auto moved=oriented(above.translated(key.pose.p-pivot),key.pose.p,key.pose.angle);
        assert(norm(separation(moved,rise[0],.035))==0.);
    }
    Track spinning;
    for (unsigned i=0;i<9;++i) spinning.push_back({{{0,0},45.*i,1,1},i*.1});
    auto kept=simplify(spinning);
    assert(kept.size()>2 && std::abs(kept.back().pose.angle-360.)<.001);
}
