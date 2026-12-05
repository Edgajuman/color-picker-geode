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
    std::array obstacles{Rect{-100,-25,100,0},Rect{45,0,60,75}};
    auto result=simulate(body,{5,25},obstacles,{120,85,0,.68,.12,1.9});
    assert(!result.obstructed && result.contacts>=2 && result.keys.size()>5);
    assert(std::abs(result.keys.back().at-1.9)<.00001);
    for (auto const& k:result.keys) {
        assert(valid(k.pose) && k.pose.p.x<=40.001 && k.pose.p.y>=4.999);
    }
    assert(simulate({0,-2,10,20},{5,9},obstacles,{}).obstructed);
    auto swept=sweep({0,10,10,20},{1000,0},obstacles[1]);
    assert(std::abs(swept.time-.035)<.0001 && swept.normal.x==-1. && swept.normal.y==0.);
    auto free=simulate(body,{5,25},{},{0,10,0,0,0,1});
    assert(free.keys.size()==2 && std::abs(free.keys.back().pose.p.x-15.)<.00001);
}
