#include "../src/Palette.hpp"
#include "../src/RectOptimizer.hpp"
#include <cassert>
#include <set>

using picker::RGB;
using namespace picker::opt;
using picker::palette::Catalog;
using picker::palette::Flag;
using picker::palette::Source;
using picker::palette::View;

Piece tile(std::size_t i,Coord x,Coord y,Coord w=1,Coord h=1,unsigned style=1,double base=1) {
    const auto u=static_cast<Coord>(precision);
    return {{x*u,y*u,(x+w)*u,(y+h)*u},i,i,style,base,base};
}
std::set<std::pair<Coord,Coord>> cells(std::vector<Piece> const& pieces) {
    std::set<std::pair<Coord,Coord>> result;
    const auto u=static_cast<Coord>(precision);
    for (auto const& p:pieces) for (auto x=p.rect.left;x<p.rect.right;x+=u)
        for (auto y=p.rect.bottom;y<p.rect.top;y+=u) result.emplace(x,y);
    return result;
}

int main() {
    Catalog library;
    RGB berry{172,72,231};
    library.record(berry,Source::Game);
    assert(library.toggle(berry,Flag::Pin));
    assert(library.toggle(berry,Flag::Favorite));
    for (unsigned i=0;i<200;++i) library.record(RGB::fromPacked(i),Source::Windows);
    assert(library.entries(View::Recent).size()==121);
    assert(library.get(berry)->has(Flag::Pin) && library.get(berry)->has(Flag::Favorite));
    library.record(berry,Source::Windows);
    auto restored=Catalog::load(library.save());
    assert(restored.entries(View::Pinned).size()==1 && restored.entries(View::Favorites).size()==1);
    assert(restored.entries(View::Recent).front().color==berry && restored.get(berry)->source==Source::Windows);
    assert(restored.toggle(berry,Flag::Pin) && restored.entries(View::Pinned).empty());
    assert(Catalog::load("0:1:0;0:2:2;16777216:0:0;17:5:0;12:1:8;garbage").entries(View::Recent).size()==1);
    Catalog filled;
    for (unsigned i=0;i<120;++i) assert(filled.toggle(RGB::fromPacked(i),Flag::Favorite));
    assert(!filled.toggle(RGB::fromPacked(210),Flag::Pin));
    assert(filled.toggle(RGB::fromPacked(30),Flag::Pin));
    assert(filled.entries(View::Favorites).size()==120);

    std::vector<Piece> square{tile(0,0,0),tile(1,1,0),tile(2,0,1),tile(3,1,1)};
    auto max=shrink(square,100);
    assert(max.removed==3 && max.pieces.size()==1 && cells(max.pieces)==cells(square));
    auto partial=shrink(square,25);
    assert(partial.removed==1 && partial.pieces.size()==3 && cells(partial.pieces)==cells(square));
    assert(shrink(square,0).removed==0);
    auto stair=std::vector<Piece>{tile(0,0,0),tile(1,1,0),tile(2,0,1)};
    auto stairs=shrink(stair,100);
    assert(stairs.removed==1 && cells(stairs.pieces)==cells(stair));
    auto islands=std::vector<Piece>{tile(0,0,0),tile(1,2,0),tile(2,3,0,1,1,2)};
    assert(shrink(islands,100).removed==0);
    auto overlap=std::vector<Piece>{tile(0,0,0),tile(1,1,0),tile(2,0,0,1,1,0)};
    guardOverlaps(overlap,{overlap[0].rect,overlap[1].rect,overlap[2].rect});
    assert(shrink(overlap,100).removed==0);
    auto equalStyleDifferentNativeSizes=std::vector<Piece>{tile(0,0,0,5,1,1,1),tile(1,5,0,3,1,1,2)};
    auto fitsNative=shrink(equalStyleDifferentNativeSizes,100);
    assert(fitsNative.removed==1 && fitsNative.pieces.front().source==1);
    assert(shrink({tile(0,0,0,6),tile(1,6,0,1)},100).removed==0);
    assert(!coordinate(1.0003).has_value() && coordinate(8.5).has_value());
}
