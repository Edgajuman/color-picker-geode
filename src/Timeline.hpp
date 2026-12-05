#pragma once

#include <algorithm>
#include <array>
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
inline double dot(Vec a,Vec b) { return a.x*b.x+a.y*b.y; }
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
inline Rect united(Rect a,Rect b) {
    return {std::min(a.l,b.l),std::min(a.b,b.b),std::max(a.r,b.r),std::max(a.t,b.t)};
}
inline bool overlap(Rect a,Rect b,double tolerance=.00001) {
    return a.l<b.r-tolerance && b.l<a.r-tolerance && a.b<b.t-tolerance && b.b<a.t-tolerance;
}
struct Collider {
    std::array<Vec,4> points{},axes{};
    Rect bounds;
    std::size_t size=0;
    std::size_t axisCount=0;
    bool ramp=false;
};
inline Collider polygon(std::array<Vec,4> points,std::size_t count,bool ramp=false) {
    Collider result;
    result.points=points;
    result.size=count;
    result.ramp=ramp;
    result.bounds={points[0].x,points[0].y,points[0].x,points[0].y};
    for (std::size_t i=0;i<count;++i) {
        auto p=points[i];
        result.bounds=united(result.bounds,{p.x,p.y,p.x,p.y});
        auto edge=points[(i+1)%count]-p;
        auto length=norm(edge);
        if (length<1.e-8) continue;
        auto axis=Vec{-edge.y/length,edge.x/length};
        bool duplicate=false;
        for (std::size_t j=0;j<result.axisCount;++j) if (std::abs(dot(axis,result.axes[j]))>1.-1.e-10) duplicate=true;
        if (!duplicate) result.axes[result.axisCount++]=axis;
    }
    return result;
}
inline Collider box(Rect bounds) {
    return polygon({Vec{bounds.l,bounds.b},{bounds.r,bounds.b},{bounds.r,bounds.t},{bounds.l,bounds.t}},4);
}
inline Collider oriented(Rect bounds,Vec pivot,double angle) {
    if (std::abs(shortest(angle))<1.e-9) return box(bounds);
    auto shape=box(bounds);
    for (auto& point:shape.points) point=pivot+rotate(point-pivot,angle);
    return polygon(shape.points,4);
}
inline Collider ramp(Vec center,double width,double height,double angle,bool flipX=false,bool flipY=false) {
    auto x=width*.5,y=height*.5;
    std::array<Vec,4> points{Vec{-x,-y},{x,-y},{x,y},{}};
    for (std::size_t i=0;i<3;++i) {
        auto p=points[i];
        points[i]=center+rotate({flipX?-p.x:p.x,flipY?-p.y:p.y},angle);
    }
    return polygon(points,3,true);
}
inline std::pair<double,double> project(Collider const& poly,Vec axis) {
    double a=dot(poly.points[0],axis),b=a;
    for (std::size_t i=1;i<poly.size;++i) {
        auto next=dot(poly.points[i],axis);
        a=std::min(a,next); b=std::max(b,next);
    }
    return {a,b};
}
template<class Test>
bool axes(Collider const& a,Collider const& b,Test test) {
    for (std::size_t i=0;i<a.axisCount;++i) if (!test(a.axes[i])) return false;
    for (std::size_t i=0;i<b.axisCount;++i) if (!test(b.axes[i])) return false;
    return true;
}
struct Impact { double time=2.; Vec normal; };
inline Impact sweep(Collider const& moving,Vec delta,Collider const& wall) {
    double enter=-1.e30,leave=1.e30;
    Vec normal{};
    bool possible=axes(moving,wall,[&](Vec axis) {
        auto [lo,hi]=project(moving,axis);
        auto [nearEdge,farEdge]=project(wall,axis);
        auto speed=dot(delta,axis);
        if (std::abs(speed)<1.e-10) return lo<farEdge-1.e-8 && nearEdge<hi-1.e-8;
        auto first=(nearEdge-hi)/speed,last=(farEdge-lo)/speed;
        if (first>last) std::swap(first,last);
        if (first>enter) {enter=first;normal=axis*(speed>0?-1.:1.);}
        leave=std::min(leave,last);
        return enter<=leave+1.e-8;
    });
    if (!possible || enter<-.00001 || enter>1. || leave<std::max(enter,0.)+1.e-8) return {};
    return {std::max(0.,enter),normal};
}
inline Vec separation(Collider const& moving,Collider const& wall,double margin=1.e-5) {
    if (!overlap(moving.bounds,wall.bounds,margin)) return {};
    auto depth=1.e30;
    Vec normal{};
    bool hit=axes(moving,wall,[&](Vec axis) {
        auto [lo,hi]=project(moving,axis);
        auto [nearEdge,farEdge]=project(wall,axis);
        auto forward=farEdge-lo,back=hi-nearEdge;
        if (std::min(forward,back)<=margin) return false;
        if (forward<depth) {depth=forward;normal=axis;}
        if (back<depth) {depth=back;normal=axis*-1.;}
        return true;
    });
    return hit?normal*depth:Vec{};
}
struct Physics {
    double gravity=980,velocityX=0,velocityY=0,bounce=.32,friction=.22,seconds=3.;
    bool rotateOnContact=false;
};
struct PhysicalPath { Track keys; unsigned contacts=0; bool obstructed=false,touchedRamp=false; };
inline Track simplify(Track const& points,double epsilon=.43) {
    if (points.size()<3) return points;
    std::vector<bool> keep(points.size());
    keep[0]=keep.back()=true;
    std::vector<std::pair<std::size_t,std::size_t>> rest{{0,points.size()-1}};
    while (!rest.empty()) {
        auto [a,b]=rest.back();
        rest.pop_back();
        double limit=1.;
        auto split=a;
        const auto rotation=points[b].pose.angle-points[a].pose.angle;
        for (auto i=a+1;i<b;++i) {
            auto const& x=points[i];
            auto t=(x.at-points[a].at)/(points[b].at-points[a].at);
            auto ideal=mix(points[a].pose,points[b].pose,t);
            auto angleError=std::abs(x.pose.angle-(points[a].pose.angle+rotation*t));
            auto err=std::max({norm(x.pose.p-ideal.p)/epsilon,angleError/1.1,
                std::abs(rotation)>150.?2.-std::abs(t-.5):0.});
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
inline PhysicalPath simulate(Rect body,Vec origin,std::span<Collider const> obstacles,Physics input) {
    PhysicalPath run;
    if (!body.valid()) { run.obstructed=true; return run; }
    auto initial=box(body);
    for (auto const& wall:obstacles) if (norm(separation(initial,wall,.012))>0) { run.obstructed=true; return run; }
    auto safe=[](double x,double lo,double hi,double fallback){return std::isfinite(x)?std::clamp(x,lo,hi):fallback;};
    auto velocity=Vec{safe(input.velocityX,-6000.,6000.,0),safe(input.velocityY,-6000.,6000.,0)};
    auto gravity=safe(input.gravity,-6000.,6000.,980);
    auto bounce=safe(input.bounce,0.,.95,.32),friction=safe(input.friction,0.,1.,.22);
    auto seconds=safe(input.seconds,.1,12.,3.);
    auto steps=static_cast<unsigned>(std::ceil(seconds*180.));
    auto step=seconds/steps;
    Vec offset {};
    double angle=0.,spin=0.;
    double radius=std::max(1.,((body.r-body.l)+(body.t-body.b))*.25);
    auto emit=[&](double time) {
        if (run.keys.empty() || time-run.keys.back().at>.00001) run.keys.push_back({{origin+offset,angle,1,1},time});
    };
    emit(0.);
    for (unsigned i=0;i<steps;++i) {
        velocity.y+=gravity*-step;
        auto left=step;
        bool impact=false,rolling=false;
        for (int j=0;j<4 && left>1.e-7;++j) {
            auto delta=velocity*left;
            if (dot(delta,delta)<1.e-16) break;
            auto current=oriented(body.translated(offset),origin+offset,angle);
            auto swept=united(current.bounds,current.bounds.translated(delta));
            Impact closest;
            Collider const* support=nullptr;
            for (auto const& wall:obstacles) if (overlap(swept,wall.bounds,-.001)) {
                auto hit=sweep(current,delta,wall);
                if (hit.time<closest.time) {closest=hit;support=&wall;}
            }
            if (!support) { offset=offset+delta; break; }
            auto normal=closest.normal;
            auto speed=std::max(0.,-dot(velocity,normal));
            if (speed>12.) {++run.contacts;impact=true;}
            run.touchedRamp|=support->ramp;
            offset=offset+delta*closest.time+normal*.001;
            auto rebound=speed<18.?0.:speed*bounce;
            auto tangent=velocity+normal*speed;
            auto tangentSpeed=norm(tangent);
            if (tangentSpeed>1.e-8) tangent=tangent*std::max(0.,1.-friction*(speed+rebound)/tangentSpeed);
            velocity=tangent+normal*rebound;
            if (input.rotateOnContact && (gravity<0.?normal.y<-.05:normal.y>.05)) {
                auto target=dot(tangent,{normal.y,-normal.x})/radius*180./std::numbers::pi;
                spin=std::lerp(spin,std::clamp(target,-1080.,1080.),impact?.62:.14);
                rolling=true;
            }
            left*=1.-closest.time;
        }
        if (input.rotateOnContact && std::abs(spin)>.08) {
            auto next=angle+spin*step;
            Vec correction{};
            auto limit=std::hypot(body.r-body.l,body.t-body.b)*.5*std::abs(next-angle)*std::numbers::pi/180.+.025;
            for (int j=0;j<5;++j) {
                auto shape=oriented(body.translated(offset+correction),origin+offset+correction,next);
                Vec push{};
                for (auto const& wall:obstacles) {
                    auto v=separation(shape,wall);
                    if (dot(v,v)>dot(push,push)) push=v;
                }
                auto depth=norm(push);
                if (depth<1.e-7) {angle=next;offset=offset+correction;break;}
                correction=correction+push*(1.+.001/depth);
                if (norm(correction)>limit) {spin*=.6;break;}
            }
            if (!rolling) spin*=std::exp(-step*1.3);
        }
        if ((i+1)%6==0 || i+1==steps || impact) emit((i+1)*step);
    }
    run.keys=simplify(run.keys);
    return run;
}
}
