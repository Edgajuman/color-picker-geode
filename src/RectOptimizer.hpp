#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <vector>

namespace picker::opt {
constexpr double precision=1024.;
constexpr double minScale=.0625, maxScale=6.;
using Coord=std::int64_t;
inline double units(Coord value) { return double(value)/precision; }
inline std::optional<Coord> coordinate(double f) {
    if (!std::isfinite(f) || std::abs(f)>2000000.) return {};
    auto rounded=static_cast<Coord>(std::llround(f*precision));
    return rounded;
}
struct Rect {
    Coord left=0,bottom=0,right=0,top=0;
    bool operator==(Rect const&) const=default;
    double width() const { return units(right-left); }
    double height() const { return units(top-bottom); }
    bool valid() const { return left<right && bottom<top; }
};
struct Transform {
    double x=0,y=0,sx=1,sy=1;
};
inline std::pair<double,double> savePosition(double savedX,double savedY,double nodeX,double nodeY,
    Transform const& target,double offset=0.) {
    return {savedX+(target.x-nodeX)+offset,savedY+(target.y-nodeY)};
}
inline bool intersects(Rect a,Rect b) {
    return a.left<b.right && b.left<a.right && a.bottom<b.top && b.bottom<a.top;
}
inline Rect bounds(Rect a,Rect b) {
    return {std::min(a.left,b.left),std::min(a.bottom,b.bottom),std::max(a.right,b.right),std::max(a.top,b.top)};
}
inline bool contains(Rect a,Rect b) {
    return a.left<=b.left && a.right>=b.right && a.bottom<=b.bottom && a.top>=b.top;
}
struct Silhouette {
    static constexpr unsigned resolution=24;
    std::array<std::uint32_t,resolution> rows {};
    bool rectangular=false, binary=false, simpleInk=false;
    bool stretchX=false,stretchY=false;
    double diskCore=0.,diskOuter=0.;
    bool covers(double x,double y) const {
        if (x<0. || x>=1. || y<0. || y>=1.) return false;
        return rows[static_cast<unsigned>(y*resolution)]&(1u<<static_cast<unsigned>(x*resolution));
    }
};
struct Piece {
    Rect rect;
    std::size_t source=0;
    std::size_t order=0;
    unsigned style=0;
    double unitWidth=0,unitHeight=0;
    bool merged=false;
    unsigned duplicate=0;
    std::int64_t depth=0;
    Silhouette const* shape=nullptr;
    bool hitbox=false;
    bool approximate=false;
    std::optional<Transform> transform {};
};
struct Plan {
    std::vector<Piece> pieces;
    std::size_t removed=0;
    std::size_t visualMerges=0;
};
inline bool fits(Rect rect,Piece const& base) {
    if (base.unitWidth<=0 || base.unitHeight<=0) return false;
    double x=rect.width()/base.unitWidth,y=rect.height()/base.unitHeight;
    return x>=minScale && x<=maxScale && y>=minScale && y<=maxScale;
}
inline bool flat(Piece const& p) { return !p.shape || p.shape->rectangular; }
inline std::optional<Piece> join(Piece a,Piece b,bool vertical) {
    if (!a.style || a.style!=b.style || a.hitbox!=b.hitbox || !flat(a) || !flat(b) ||
        !a.rect.valid() || !b.rect.valid()) return {};
    bool touches=vertical ? a.rect.left==b.rect.left && a.rect.right==b.rect.right && a.rect.top==b.rect.bottom
        : a.rect.bottom==b.rect.bottom && a.rect.top==b.rect.top && a.rect.right==b.rect.left;
    if (!touches) return {};
    auto rect=bounds(a.rect,b.rect);
    if (!fits(rect,a) && !fits(rect,b)) return {};
    auto result=fits(rect,a) ? a : b;
    result.rect=rect;
    result.order=std::min(a.order,b.order);
    result.merged=true;
    return result;
}
inline void guardOverlaps(std::vector<Piece>& pieces,std::vector<Rect> const& footprints) {
    for (auto& a:pieces) {
        if (!a.style) continue;
        for (std::size_t i=0;i<footprints.size();++i) {
            if (a.source!=i && footprints[i].valid() && intersects(a.rect,footprints[i])) {
                a.style=0;
                break;
            }
        }
    }
}
inline void guardDrawOrder(std::vector<Piece>& pieces) {
    std::vector<bool> blocked(pieces.size(),false);
    for (std::size_t i=0;i<pieces.size();++i) for (std::size_t j=i+1;j<pieces.size();++j) {
        auto const& a=pieces[i];
        auto const& b=pieces[j];
        if (a.depth==b.depth && intersects(a.rect,b.rect) &&
            (!a.style || a.style!=b.style) && (!a.duplicate || a.duplicate!=b.duplicate)) {
            blocked[i]=true; blocked[j]=true;
        }
    }
    for (std::size_t i=0;i<pieces.size();++i) if (blocked[i]) pieces[i].style=0;
}
inline bool covers(Piece const& outer,Piece const& inner) {
    if (!outer.style || outer.style!=inner.style || outer.hitbox!=inner.hitbox || !contains(outer.rect,inner.rect))
        return false;
    if (flat(outer) && flat(inner)) return true;
    if (!outer.shape || !inner.shape || outer.hitbox || outer.shape->diskCore<.6 || inner.shape->diskOuter<=0.)
        return false;
    auto dx=double(inner.rect.left+inner.rect.right-outer.rect.left-outer.rect.right)/double(outer.rect.right-outer.rect.left);
    auto dy=double(inner.rect.bottom+inner.rect.top-outer.rect.bottom-outer.rect.top)/double(outer.rect.top-outer.rect.bottom);
    auto ratio=std::max(inner.rect.width()/outer.rect.width(),inner.rect.height()/outer.rect.height());
    return std::hypot(dx,dy)+ratio*inner.shape->diskOuter<outer.shape->diskCore-.002;
}
inline std::optional<Piece> visualJoin(Piece const& a,Piece const& b) {
    if (!a.style || a.style!=b.style || a.hitbox || b.hitbox || !a.shape || !b.shape ||
        !a.shape->simpleInk || !b.shape->simpleInk || a.approximate || b.approximate || !intersects(a.rect,b.rect))
        return {};
    auto hull=bounds(a.rect,b.rect);
    auto const& base=fits(hull,a)?a:b;
    if (!fits(hull,base)) return {};
    double aw=double(a.rect.right-a.rect.left), ah=double(a.rect.top-a.rect.bottom);
    double bw=double(b.rect.right-b.rect.left), bh=double(b.rect.top-b.rect.bottom);
    if (!(aw>0 && ah>0 && bw>0 && bh>0)) return {};
    unsigned different=0,total=0;
    constexpr unsigned samples=28;
    for (unsigned y=0;y<samples;++y) for (unsigned x=0;x<samples;++x) {
        auto u=(x+.5)/samples,v=(y+.5)/samples;
        auto wx=double(hull.left)+u*double(hull.right-hull.left);
        auto wy=double(hull.bottom)+v*double(hull.top-hull.bottom);
        bool before=a.shape->covers((wx-double(a.rect.left))/aw,(wy-double(a.rect.bottom))/ah) ||
            b.shape->covers((wx-double(b.rect.left))/bw,(wy-double(b.rect.bottom))/bh);
        bool after=base.shape->covers(u,v);
        total+=before || after;
        different+=before!=after;
    }
    if (total<40 || different*100>total*3) return {};
    auto result=base;
    result.rect=hull;
    result.order=std::min(a.order,b.order);
    result.merged=true;
    result.approximate=true;
    return result;
}
inline Plan shrink(std::vector<Piece> pieces,unsigned percent,bool visual=false) {
    Plan result{std::move(pieces),0,0};
    if (result.pieces.size()<2) return result;
    const auto wanted=std::min(result.pieces.size()-1,result.pieces.size()*std::min(percent,100u)/100);
    if (wanted) {
        auto& all=result.pieces;
        std::vector<bool> removed(all.size(),false);
        for (std::size_t j=all.size();j>0 && result.removed<wanted;--j) {
            auto i=j-1;
            if (!all[i].duplicate || removed[i]) continue;
            for (std::size_t k=0;k<i && result.removed<wanted;++k) {
                if (!removed[k] && all[i].duplicate==all[k].duplicate && all[i].hitbox==all[k].hitbox) {
                    removed[k]=true;
                    ++result.removed;
                }
            }
        }
        for (std::size_t i=0;i<all.size() && result.removed<wanted;++i) {
            if (removed[i] || !all[i].style) continue;
            for (std::size_t j=0;j<all.size() && result.removed<wanted;++j) {
                if (i==j || removed[j] || !covers(all[j],all[i])) continue;
                removed[i]=true;
                ++result.removed;
                break;
            }
        }
        std::vector<Piece> kept;
        kept.reserve(all.size()-result.removed);
        for (std::size_t i=0;i<all.size();++i) if (!removed[i]) kept.push_back(all[i]);
        all=std::move(kept);
    }
    for (bool ran=true;ran && result.removed<wanted;) {
        ran=false;
        for (bool vertical:{false,true}) {
            auto key=[vertical](Piece const& p) {
                auto const& r=p.rect;
                return vertical ? std::tuple{p.style,r.left,r.right,r.bottom,p.order}
                    : std::tuple{p.style,r.bottom,r.top,r.left,p.order};
            };
            std::stable_sort(result.pieces.begin(),result.pieces.end(),[&](auto const& a,auto const& b){return key(a)<key(b);});
            std::vector<Piece> next;
            next.reserve(result.pieces.size());
            for (auto const& current:result.pieces) {
                if (result.removed<wanted && !next.empty()) {
                    if (auto fused=join(next.back(),current,vertical)) {
                        next.back()=*fused;
                        ++result.removed;
                        ran=true;
                        continue;
                    }
                }
                next.push_back(current);
            }
            result.pieces=std::move(next);
            if (result.removed==wanted) break;
        }
    }
    if (visual && result.removed<wanted) {
        auto& all=result.pieces;
        std::vector<bool> removed(all.size(),false);
        unsigned attempts=0;
        for (std::size_t i=0;i<all.size() && result.removed<wanted && attempts<700;++i) {
            if (removed[i] || all[i].hitbox || !all[i].style) continue;
            for (std::size_t j=i+1;j<all.size() && attempts<700;++j) {
                if (removed[j] || all[i].style!=all[j].style || !intersects(all[i].rect,all[j].rect)) continue;
                ++attempts;
                auto pair=visualJoin(all[i],all[j]);
                if (!pair) continue;
                bool blocked=false;
                for (std::size_t k=0;k<all.size();++k) {
                    if (k!=i && k!=j && !removed[k] && all[k].depth==pair->depth && all[k].style!=pair->style &&
                        intersects(all[k].rect,pair->rect)) { blocked=true; break; }
                }
                if (blocked) continue;
                all[i]=*pair;
                removed[j]=true;
                ++result.removed;
                ++result.visualMerges;
                break;
            }
        }
        std::vector<Piece> kept;
        kept.reserve(all.size());
        for (std::size_t i=0;i<all.size();++i) if (!removed[i]) kept.push_back(all[i]);
        all=std::move(kept);
    }
    std::stable_sort(result.pieces.begin(),result.pieces.end(),[](auto const& a,auto const& b){return a.order<b.order;});
    return result;
}
}
