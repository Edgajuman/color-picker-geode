#pragma once

#include <algorithm>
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
    return std::abs(units(rounded)-f)<=.00012 ? std::optional<Coord>(rounded) : std::nullopt;
}
struct Rect {
    Coord left=0,bottom=0,right=0,top=0;
    bool operator==(Rect const&) const=default;
    double width() const { return units(right-left); }
    double height() const { return units(top-bottom); }
    bool valid() const { return left<right && bottom<top; }
};
inline bool intersects(Rect a,Rect b) {
    return a.left<b.right && b.left<a.right && a.bottom<b.top && b.bottom<a.top;
}
inline Rect bounds(Rect a,Rect b) {
    return {std::min(a.left,b.left),std::min(a.bottom,b.bottom),std::max(a.right,b.right),std::max(a.top,b.top)};
}
struct Piece {
    Rect rect;
    std::size_t source=0;
    std::size_t order=0;
    unsigned style=0;
    double unitWidth=0,unitHeight=0;
    bool merged=false;
};
struct Plan {
    std::vector<Piece> pieces;
    std::size_t removed=0;
};
inline bool fits(Rect rect,Piece const& base) {
    double x=rect.width()/base.unitWidth,y=rect.height()/base.unitHeight;
    return base.unitWidth>0 && base.unitHeight>0 && x>=minScale && x<=maxScale && y>=minScale && y<=maxScale;
}
inline std::optional<Piece> join(Piece a,Piece b,bool vertical) {
    if (!a.style || a.style!=b.style || !a.rect.valid() || !b.rect.valid()) return {};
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
inline Plan shrink(std::vector<Piece> pieces,unsigned percent) {
    Plan result{std::move(pieces),0};
    if (result.pieces.size()<2) return result;
    const auto wanted=std::min(result.pieces.size()-1,result.pieces.size()*std::min(percent,100u)/100);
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
    std::stable_sort(result.pieces.begin(),result.pieces.end(),[](auto const& a,auto const& b){return a.order<b.order;});
    return result;
}
}
