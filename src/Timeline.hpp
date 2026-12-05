#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace picker::timeline {
struct Vec { double x=0,y=0; };
inline Vec operator+(Vec a,Vec b) { return {a.x+b.x,a.y+b.y}; }
inline Vec operator-(Vec a,Vec b) { return {a.x-b.x,a.y-b.y}; }
inline Vec operator*(Vec a,double scale) { return {a.x*scale,a.y*scale}; }
inline double norm(Vec a) { return std::hypot(a.x,a.y); }
inline double shortest(double degrees) { return std::remainder(degrees,360.); }
inline Vec rotate(Vec p,double clockwise) {
    auto angle=clockwise*std::numbers::pi/180.;
    auto c=std::cos(angle),s=std::sin(angle);
    return {c*p.x+s*p.y,-s*p.x+c*p.y};
}
struct Pose {
    Vec p;
    double angle=0,sx=1,sy=1;
};
inline bool valid(Pose const& p) {
    return std::isfinite(p.p.x) && std::isfinite(p.p.y) && std::abs(p.p.x)<2000000. &&
        std::abs(p.p.y)<2000000. && std::isfinite(p.angle) && std::isfinite(p.sx) && std::isfinite(p.sy) &&
        p.sx>=.01 && p.sy>=.01 && p.sx<=100. && p.sy<=100.;
}
struct Key { Pose pose; double at=0; };
using Track=std::vector<Key>;
struct Frame { std::vector<Pose> poses; double at=0; };
inline Vec center(std::span<Pose const> poses) {
    Vec sum {};
    for (auto const& pose:poses) sum=sum+pose.p;
    return poses.empty()?sum:sum*(1./static_cast<double>(poses.size()));
}
inline Pose mix(Pose a,Pose b,double t) {
    return {a.p+(b.p-a.p)*t,a.angle+shortest(b.angle-a.angle)*t,
        std::lerp(a.sx,b.sx,t),std::lerp(a.sy,b.sy,t)};
}
inline Pose value(Track const& keys,double time) {
    if (keys.empty()) return {};
    if (keys.size()==1 || time<=keys.front().at) return keys.front().pose;
    auto it=std::lower_bound(keys.begin(),keys.end(),time,[](auto const& key,double t){return key.at<t;});
    if (it==keys.end()) return keys.back().pose;
    auto const& from=*(it-1);
    return mix(from.pose,it->pose,std::clamp((time-from.at)/(it->at-from.at),0.,1.));
}
inline bool equal(Pose a,Pose b,double distance=.025) {
    return norm(a.p-b.p)<=distance && std::abs(shortest(a.angle-b.angle))<.05 &&
        std::abs(a.sx-b.sx)<.001 && std::abs(a.sy-b.sy)<.001;
}
inline std::optional<Track> sharedPath(std::vector<Frame> const& frames) {
    if (frames.size()<2 || frames.front().poses.empty()) return {};
    auto const& initial=frames.front().poses;
    auto origin=initial.front().p;
    Track shared;
    for (auto const& frame:frames) {
        if (frame.poses.size()!=initial.size()) return {};
        auto pivot=frame.poses.front().p;
        auto rotation=shortest(frame.poses[0].angle-initial[0].angle);
        double sx=frame.poses[0].sx/initial[0].sx,sy=frame.poses[0].sy/initial[0].sy;
        // Nonuniform scaling of rotated groups is not reliably representable by a single pivot.
        if (initial.size()>1 && std::abs(sx-sy)>.001) return {};
        for (std::size_t i=0;i<initial.size();++i) {
            auto base=initial[i];
            auto local=base.p-origin;
            auto predicted=Pose{pivot+rotate({local.x*sx,local.y*sy},rotation),base.angle+rotation,base.sx*sx,base.sy*sy};
            if (!equal(predicted,frame.poses[i],.10)) return {};
        }
        shared.push_back({{pivot,rotation,sx,sy},frame.at});
    }
    return shared;
}
inline Track objectPath(std::vector<Frame> const& frames,std::size_t slot) {
    Track path;
    if (frames.empty() || slot>=frames[0].poses.size()) return path;
    auto const& base=frames[0].poses[slot];
    for (auto const& frame:frames) {
        auto const& p=frame.poses[slot];
        path.push_back({{p.p,shortest(p.angle-base.angle),p.sx/base.sx,p.sy/base.sy},frame.at});
    }
    return path;
}
inline bool moving(Track const& t) {
    return t.size()>1 && std::ranges::any_of(t,[&](auto const& k){return !equal(t.front().pose,k.pose);});
}

struct Rect {
    double l=0,b=0,r=0,t=0;
    bool valid() const { return std::isfinite(l) && std::isfinite(r) && std::isfinite(b) && std::isfinite(t) && l<r && b<t; }
    Rect translated(Vec p) const { return {l+p.x,b+p.y,r+p.x,t+p.y}; }
};
inline bool overlap(Rect a,Rect b,double tolerance=.00001) {
    return a.l<b.r-tolerance && b.l<a.r-tolerance && a.b<b.t-tolerance && b.b<a.t-tolerance;
}
struct Impact { double time=2.; Vec normal; };
inline Impact sweep(Rect a,Vec delta,Rect b) {
    auto axis=[](double left,double right,double min,double max,double d) {
        constexpr double inf=1.e30;
        if (std::abs(d)<1.e-12) return (left>=max-1.e-9 || right<=min+1.e-9)?
            std::pair{inf,-inf}:std::pair{-inf,inf};
        double first=(min-right)/d,last=(max-left)/d;
        return std::pair{std::min(first,last),std::max(first,last)};
    };
    auto [x0,x1]=axis(a.l,a.r,b.l,b.r,delta.x);
    auto [y0,y1]=axis(a.b,a.t,b.b,b.t,delta.y);
    auto in=std::max(x0,y0),out=std::min(x1,y1);
    if (out<in || in<-.000001 || in>1. || out<0.) return {};
    Vec normal=x0>y0?Vec{delta.x>0?-1.:1.,0}:Vec{0,delta.y>0?-1.:1.};
    return {std::max(0.,in),normal};
}
struct Physics {
    double gravity=980,velocityX=0,velocityY=0,bounce=.32,friction=.22,seconds=3.;
};
struct PhysicalPath { Track keys; unsigned contacts=0; bool obstructed=false; };
inline Track simplify(Track const& points,double epsilon=.43) {
    if (points.size()<3) return points;
    std::vector<bool> keep(points.size());
    keep[0]=keep.back()=true;
    std::vector<std::pair<std::size_t,std::size_t>> rest{{0,points.size()-1}};
    while (!rest.empty()) {
        auto [a,b]=rest.back();
        rest.pop_back();
        double limit=epsilon;
        auto split=a;
        for (auto i=a+1;i<b;++i) {
            auto const& x=points[i];
            auto ideal=mix(points[a].pose,points[b].pose,(x.at-points[a].at)/(points[b].at-points[a].at));
            auto err=norm(x.pose.p-ideal.p);
            if (err>limit) { limit=err; split=i; }
        }
        if (split!=a) {
            keep[split]=true;
            rest.emplace_back(a,split);
            rest.emplace_back(split,b);
        }
    }
    Track result;
    for (std::size_t i=0;i<keep.size();++i) if (keep[i]) result.push_back(points[i]);
    return result;
}
inline PhysicalPath simulate(Rect body,Vec origin,std::span<Rect const> obstacles,Physics input) {
    PhysicalPath run;
    if (!body.valid()) { run.obstructed=true; return run; }
    for (auto const& wall:obstacles) if (wall.valid() && overlap(body,wall,.04)) { run.obstructed=true; return run; }
    auto safe=[](double x,double lo,double hi,double fallback){return std::isfinite(x)?std::clamp(x,lo,hi):fallback;};
    auto velocity=Vec{safe(input.velocityX,-6000.,6000.,0),safe(input.velocityY,-6000.,6000.,0)};
    auto gravity=safe(input.gravity,-6000.,6000.,980);
    auto bounce=safe(input.bounce,0.,.95,.32),friction=safe(input.friction,0.,1.,.22);
    auto seconds=safe(input.seconds,.1,12.,3.);
    auto steps=static_cast<unsigned>(std::ceil(seconds*180.));
    auto step=seconds/steps;
    Vec offset {};
    auto emit=[&](double time) {
        if (run.keys.empty() || time-run.keys.back().at>.00001) run.keys.push_back({{origin+offset,0,1,1},time});
    };
    emit(0.);
    for (unsigned i=0;i<steps;++i) {
        velocity.y+=gravity*-step;
        auto left=step;
        bool collided=false;
        for (int j=0;j<4 && left>1.e-7;++j) {
            auto delta=velocity*left;
            if (norm(delta)<1.e-9) break;
            auto current=body.translated(offset);
            Impact closest;
            for (auto const& wall:obstacles) if (wall.valid()) {
                auto hit=sweep(current,delta,wall);
                if (hit.time<closest.time) closest=hit;
            }
            if (closest.time>1.) { offset=offset+delta; break; }
            collided=true;
            bool vertical=closest.normal.y!=0.;
            auto speed=vertical?std::abs(velocity.y):std::abs(velocity.x);
            if (speed>12.) ++run.contacts;
            offset=offset+delta*closest.time+closest.normal*.0001;
            if (vertical) {
                velocity.y=speed<18.?0.:-velocity.y*bounce;
                velocity.x*=1.-friction;
            } else {
                velocity.x=speed<18.?0.:-velocity.x*bounce;
                velocity.y*=1.-friction;
            }
            left*=1.-closest.time;
        }
        if ((i+1)%6==0 || i+1==steps || (collided && norm(velocity)>14.)) emit((i+1)*step);
    }
    run.keys=simplify(run.keys);
    return run;
}
}
